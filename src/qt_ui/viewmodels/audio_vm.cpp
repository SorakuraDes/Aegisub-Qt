// ass_file.h first: agi::signal has a member named `slots`, which Qt's macros
// would mangle if a Qt header were parsed first (see docs/qt6-frontend.md #2).
#include "ass_file.h"

#include "ass_dialogue.h"
#include "subtitle_grid_model.h"
#include "undo_manager.h"

#include "../../options.h"
#include "../aegisub_core.h"
#include "audio_vm.h"

#include "../commit_bridge.h"
#include "../qt_path.h"

#include <libaegisub/ass/time.h>
#include <libaegisub/exception.h>
#include <libaegisub/log.h>

#include <QFileInfo>
#include <QScopedValueRollback>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <limits>
#include <string>
#include <vector>

namespace {

/// QML-friendly track list: each entry is {id, description, label}. `label` is
/// display-ready with a 1-based ordinal ("Track 2 — pcm_s16le").
QVariantList tracksToVariantList(const std::vector<aegisub_qt::MediaTrackInfo> &tracks) {
    QVariantList list;
    list.reserve(int(tracks.size()));
    for (size_t i = 0; i < tracks.size(); ++i) {
        QVariantMap track;
        track.insert(QStringLiteral("id"), tracks[i].id);
        track.insert(QStringLiteral("description"),
                     QString::fromStdString(tracks[i].description));
        track.insert(QStringLiteral("label"),
                     QStringLiteral("Track %1 \u2014 %2")
                         .arg(int(i) + 1)
                         .arg(QString::fromStdString(tracks[i].description)));
        list.append(track);
    }
    return list;
}

QString describeTrack(const std::vector<aegisub_qt::MediaTrackInfo> &tracks, int trackId) {
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == trackId) {
            return QStringLiteral("Track %1 \u2014 %2")
                .arg(int(i) + 1)
                .arg(QString::fromStdString(tracks[i].description));
        }
    }
    return QString();
}

/// Cubic scale used by original Aegisub (src/audio_box.cpp):
/// slider position 50 -> 1.0, 100 -> 8.0, 1 -> 0.000008.
double sliderToCubicScale(int position) {
    const int clamped = std::clamp(position, 1, 100);
    return std::pow(double(clamped) / 50.0, 3.0);
}

int cubicScaleToSlider(double gain) {
    const double clamped = std::clamp(gain, 0.0, 8.0);
    return std::clamp(int(std::lround(50.0 * std::cbrt(clamped))), 0, 100);
}

} // namespace

AudioViewModel::AudioViewModel(AssFile *file, SubtitleGridModel *gridModel,
                               UndoManager *undoManager, QObject *parent)
: QObject(parent)
, file_(file)
, grid_model_(gridModel)
, undo_manager_(undoManager)
{
    if (config::opt) {
        follow_playhead_ = OPT_GET("Audio/Lock Scroll on Cursor")->GetBool();
        auto_commit_ = OPT_GET("Audio/Auto/Commit")->GetBool();
        next_line_on_commit_ = OPT_GET("Audio/Next Line on Commit")->GetBool();
        snap_to_keyframes_ = OPT_GET("Audio/Snap/Enable")->GetBool();
        vertical_zoom_ = std::clamp<int>(int(OPT_GET("Audio/Zoom/Vertical")->GetInt()), 0, 100);
        link_vertical_zoom_ = OPT_GET("Audio/Link")->GetBool();
        volume_percent_ = link_vertical_zoom_
            ? vertical_zoom_
            : std::clamp<int>(int(OPT_GET("Audio/Volume")->GetInt()), 0, 100);
        volume_ = sliderToCubicScale(volume_percent_);
        bridge_.SetVolume(volume_);
        follow_option_ = OPT_SUB("Audio/Lock Scroll on Cursor", [this] {
            setFollowPlayhead(OPT_GET("Audio/Lock Scroll on Cursor")->GetBool());
        });
        auto_commit_option_ = OPT_SUB("Audio/Auto/Commit", [this] {
            setAutoCommit(OPT_GET("Audio/Auto/Commit")->GetBool());
        });
        next_line_on_commit_option_ = OPT_SUB("Audio/Next Line on Commit", [this] {
            setNextLineOnCommit(OPT_GET("Audio/Next Line on Commit")->GetBool());
        });
        snap_option_ = OPT_SUB("Audio/Snap/Enable", [this] {
            setSnapToKeyframes(OPT_GET("Audio/Snap/Enable")->GetBool());
        });
        vertical_zoom_option_ = OPT_SUB("Audio/Zoom/Vertical", [this] {
            setVerticalZoom(int(OPT_GET("Audio/Zoom/Vertical")->GetInt()));
        });
        volume_option_ = OPT_SUB("Audio/Volume", [this] {
            setVolumePercent(int(OPT_GET("Audio/Volume")->GetInt()));
        });
        link_option_ = OPT_SUB("Audio/Link", [this] {
            setLinkVerticalZoom(OPT_GET("Audio/Link")->GetBool());
        });
        refreshRenderOptions();
        static const char *render_options[] = {
            "Audio/Drag Timing", "Audio/Start Drag Sensitivity", "Audio/Line Boundaries Thickness",
            "Audio/Display/Draw/Keyframes in Dialogue Mode",
            "Audio/Display/Draw/Keyframes in Karaoke Mode",
            "Audio/Display/Draw/Cursor Time", "Audio/Display/Draw/Video Position",
            "Audio/Display/Draw/Seconds",
            "Audio/Auto/Focus", "Audio/Plays When Stepping Video",
            "Audio/Inactive Lines Display Mode", "Audio/Display/Draw/Inactive Comments",
            "Audio/Display/Waveform Style",
        };
        for (const auto *key : render_options)
            render_option_connections_.push_back(OPT_SUB(key, [this] { refreshRenderOptions(); }));
    }
    playback_timer_.setTimerType(Qt::PreciseTimer);
    playback_timer_.setInterval(16);
    connect(&playback_timer_, &QTimer::timeout, this, &AudioViewModel::onPlaybackTick);
    option_flush_timer_.setSingleShot(true);
    option_flush_timer_.setInterval(40);
    connect(&option_flush_timer_, &QTimer::timeout, this, [] { aegisub_qt::FlushOptions(); });

    if (file_)
        commit_connection_ = file_->AddCommitListener(&AudioViewModel::onFileCommitted, this);
    if (undo_manager_)
        connect(undo_manager_, &UndoManager::restored, this, &AudioViewModel::onRestored);
    if (grid_model_) {
        connect(grid_model_, &SubtitleGridModel::activeRowChanged,
                this, &AudioViewModel::onActiveRowChanged);
        connect(grid_model_, &QAbstractItemModel::modelReset, this, [this] {
            refreshActiveTimes();
            emit activeTimesChanged();
        });
        connect(grid_model_, &SubtitleGridModel::gridStructureUpdated, this, [this] {
            refreshActiveTimes();
            emit activeTimesChanged();
        });
    }
}

AudioViewModel::~AudioViewModel() {
    playback_timer_.stop();
    if (option_flush_timer_.isActive()) {
        option_flush_timer_.stop();
        aegisub_qt::FlushOptions();
    }
    bridge_.Stop();
}

void AudioViewModel::refreshRenderOptions() {
    if (!config::opt) return;
    line_thickness_ = std::clamp<int>(int(OPT_GET("Audio/Line Boundaries Thickness")->GetInt()), 1, 5);
    drag_sensitivity_px_ = std::clamp<int>(int(OPT_GET("Audio/Start Drag Sensitivity")->GetInt()), 1, 15);
    drag_moves_end_ = OPT_GET("Audio/Drag Timing")->GetBool();
    show_dialogue_keyframes_ = OPT_GET("Audio/Display/Draw/Keyframes in Dialogue Mode")->GetBool();
    show_karaoke_keyframes_ = OPT_GET("Audio/Display/Draw/Keyframes in Karaoke Mode")->GetBool();
    draw_cursor_time_ = OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool();
    draw_video_position_ = OPT_GET("Audio/Display/Draw/Video Position")->GetBool();
    draw_seconds_ = OPT_GET("Audio/Display/Draw/Seconds")->GetBool();
    auto_focus_ = OPT_GET("Audio/Auto/Focus")->GetBool();
    plays_when_stepping_video_ = OPT_GET("Audio/Plays When Stepping Video")->GetBool();
    inactive_lines_mode_ = std::clamp<int>(int(OPT_GET("Audio/Inactive Lines Display Mode")->GetInt()), 0, 3);
    draw_inactive_comments_ = OPT_GET("Audio/Display/Draw/Inactive Comments")->GetBool();
    waveform_style_ = std::clamp<int>(int(OPT_GET("Audio/Display/Waveform Style")->GetInt()), 0, 1);
    emit renderOptionsChanged();
}

std::vector<AudioViewModel::InactiveLineRange> AudioViewModel::inactiveLineRanges(
    int view_start_ms, int view_end_ms) const {
    std::vector<InactiveLineRange> ranges;
    if (inactive_lines_mode_ <= 0 || !grid_model_)
        return ranges;

    const int count = grid_model_->lineCount();
    const int active = grid_model_->activeRow();
    const bool filter_view = view_end_ms > view_start_ms;
    const auto eligible = [this](const AssDialogue *line) {
        return line && (draw_inactive_comments_ || !line->Comment);
    };
    const auto appendIfVisible = [&](const AssDialogue *line) {
        if (!line)
            return;
        const int start_ms = std::max(0, int(line->Start));
        const int end_ms = std::max(start_ms, int(line->End));
        // Untimed lines (0:00:00.00 -> 0:00:00.00) have no meaningful span to
        // mark on the timeline; skip them so they don't pile up at x = 0.
        if (start_ms == 0 && end_ms == 0)
            return;
        if (filter_view && (end_ms < view_start_ms || start_ms > view_end_ms))
            return;
        ranges.push_back({start_ms, end_ms});
    };

    if (inactive_lines_mode_ == 1 || inactive_lines_mode_ == 2) {
        const int start_prev = active >= 0 ? active - 1 : count - 1;
        for (int row = start_prev; row >= 0; --row) {
            const AssDialogue *line = grid_model_->dialogueAt(row);
            if (eligible(line)) {
                appendIfVisible(line);
                break;
            }
        }
        if (inactive_lines_mode_ == 2 && active >= 0) {
            for (int row = active + 1; row < count; ++row) {
                const AssDialogue *line = grid_model_->dialogueAt(row);
                if (eligible(line)) {
                    appendIfVisible(line);
                    break;
                }
            }
        }
        return ranges;
    }

    for (int row = 0; row < count; ++row) {
        if (row == active)
            continue;
        const AssDialogue *line = grid_model_->dialogueAt(row);
        if (eligible(line))
            appendIfVisible(line);
    }
    return ranges;
}

void AudioViewModel::setVideoTimeMs(int ms) {
    const bool video_changed = (video_time_ms_ != ms);
    if (video_changed) {
        video_time_ms_ = ms;
        emit videoTimeChanged();
    }
    if (hasAudio() && !playing_ && !seeking_playhead_ && ms >= 0) {
        const int clamped = std::clamp(ms, 0, std::max(0, durationMs()));
        if (playback_time_ms_ != clamped) {
            playback_time_ms_ = clamped;
            emit playbackTimeChanged();
        }
    }
}

bool AudioViewModel::saveSelectionClip(const QUrl &url) {
    if (!hasAudio() || !grid_model_ || !grid_model_->selectionCount() || !url.isLocalFile())
        return false;

    int start = std::numeric_limits<int>::max();
    int end = 0;
    for (const int row : grid_model_->sortedSelectedRows()) {
        const auto *line = grid_model_->dialogueAt(row);
        start = std::min(start, int(line->Start));
        end = std::max(end, int(line->End));
    }
    try {
        bridge_.SaveClip(aegisub_qt::ToNativePath(aegisub_qt::normalizeLocalFilePath(url)), start, end);
        return true;
    }
    catch (const agi::Exception &e) {
        setError(QString::fromStdString(e.GetMessage()));
    }
    catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
    }
    return false;
}

bool AudioViewModel::hasAudio() const { return bridge_.IsOpen(); }
QString AudioViewModel::audioName() const { return audio_name_; }
int AudioViewModel::durationMs() const { return bridge_.DurationMs(); }
int AudioViewModel::sampleRate() const { return bridge_.SampleRate(); }
bool AudioViewModel::isPlaying() const { return playing_; }
int AudioViewModel::playbackTimeMs() const { return playback_time_ms_; }
double AudioViewModel::zoomPxPerSec() const { return zoom_px_per_sec_; }
int AudioViewModel::viewStartMs() const { return view_start_ms_; }
int AudioViewModel::activeStartMs() const { return active_start_ms_; }
int AudioViewModel::activeEndMs() const { return active_end_ms_; }
double AudioViewModel::volume() const { return volume_; }
QString AudioViewModel::lastError() const { return last_error_; }
QString AudioViewModel::playerStatus() const {
    return QString::fromStdString(bridge_.PlayerStatus());
}

QString AudioViewModel::trackLabel() const { return track_label_; }

void AudioViewModel::setFollowPlayhead(bool enabled) {
    if (config::opt && OPT_GET("Audio/Lock Scroll on Cursor")->GetBool() != enabled) {
        OPT_SET("Audio/Lock Scroll on Cursor")->SetBool(enabled);
        aegisub_qt::FlushOptions();
        return;
    }
    if (follow_playhead_ == enabled)
        return;
    follow_playhead_ = enabled;
    if (advanceViewForPlayhead())
        emit viewChanged();
    emit followPlayheadChanged();
}

void AudioViewModel::setAutoCommit(bool enabled) {
    if (config::opt && OPT_GET("Audio/Auto/Commit")->GetBool() != enabled) {
        OPT_SET("Audio/Auto/Commit")->SetBool(enabled);
        aegisub_qt::FlushOptions();
        return;
    }
    if (auto_commit_ == enabled)
        return;
    auto_commit_ = enabled;
    auto_commit_id_ = -1;
    emit autoCommitChanged();
}

void AudioViewModel::setNextLineOnCommit(bool enabled) {
    if (config::opt && OPT_GET("Audio/Next Line on Commit")->GetBool() != enabled) {
        OPT_SET("Audio/Next Line on Commit")->SetBool(enabled);
        aegisub_qt::FlushOptions();
        return;
    }
    if (next_line_on_commit_ == enabled)
        return;
    next_line_on_commit_ = enabled;
    emit nextLineOnCommitChanged();
}

bool AudioViewModel::snapToKeyframes() const { return snap_to_keyframes_; }

int AudioViewModel::snapDistancePx() const {
    return config::opt ? int(std::clamp<int64_t>(OPT_GET("Audio/Snap/Distance")->GetInt(), 0, 25)) : 6;
}

bool AudioViewModel::wheelDefaultsToZoom() const {
    return config::opt && OPT_GET("Audio/Wheel Default to Zoom")->GetBool();
}

void AudioViewModel::setSnapToKeyframes(bool enabled) {
    if (config::opt && OPT_GET("Audio/Snap/Enable")->GetBool() != enabled) {
        OPT_SET("Audio/Snap/Enable")->SetBool(enabled);
        aegisub_qt::FlushOptions();
        return;
    }
    if (snap_to_keyframes_ == enabled)
        return;
    snap_to_keyframes_ = enabled;
    emit snapToKeyframesChanged();
}

int AudioViewModel::keyframeCount() const { return int(keyframe_times_ms_.size()); }

void AudioViewModel::setKeyframeTimesMs(const std::vector<int> &times) {
    std::vector<int> sorted = times;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    if (sorted == keyframe_times_ms_)
        return;
    keyframe_times_ms_.swap(sorted);
    emit keyframeTimesChanged();
}

std::vector<int> const &AudioViewModel::keyframeTimesMs() const {
    return keyframe_times_ms_;
}

int AudioViewModel::nearestKeyframeMs(int targetMs, int toleranceMs) const {
    if (keyframe_times_ms_.empty() || toleranceMs < 0)
        return -1;

    auto it = std::lower_bound(keyframe_times_ms_.begin(), keyframe_times_ms_.end(),
                               targetMs);
    int best = -1;
    int best_distance = std::numeric_limits<int>::max();
    if (it != keyframe_times_ms_.end()) {
        best = *it;
        best_distance = std::abs(*it - targetMs);
    }
    if (it != keyframe_times_ms_.begin()) {
        --it;
        const int distance = std::abs(*it - targetMs);
        if (distance < best_distance) {
            best = *it;
            best_distance = distance;
        }
    }
    return best_distance <= toleranceMs ? best : -1;
}

double AudioViewModel::amplitudeScale() const {
    return sliderToCubicScale(vertical_zoom_);
}

void AudioViewModel::applyVolumePercent(int value) {
    const int clamped = std::clamp(value, 0, 100);
    const double gain = sliderToCubicScale(clamped);
    const bool changed = (volume_percent_ != clamped) || !qFuzzyCompare(volume_ + 1.0, gain + 1.0);
    volume_percent_ = clamped;
    volume_ = gain;
    const bool was_silent = bridge_.UsingSilentFallback();
    bridge_.SetVolume(volume_);
    if (!was_silent && bridge_.UsingSilentFallback()) {
        stopPlayback(false);
        emit playerStatusChanged();
    }
    if (changed)
        emit volumeChanged();
}

void AudioViewModel::setVolume(double volume) {
    setVolumePercent(cubicScaleToSlider(volume));
}

void AudioViewModel::scheduleOptionFlush() {
    option_flush_timer_.start();
}

void AudioViewModel::setViewStartMsF(double ms) {
    const double visible = viewport_width_px_ > 0.0
        ? std::max(1.0, viewport_width_px_ * 1000.0 / std::max(1.0, zoom_px_per_sec_))
        : double(visibleMs());
    const double max_start = std::max(0.0, double(durationMs()) - visible);
    view_start_ms_f_ = std::clamp(ms, 0.0, max_start);
    view_start_ms_ = int(std::lround(view_start_ms_f_));
}

void AudioViewModel::setVolumePercent(int value) {
    const int clamped = std::clamp(value, 0, 100);
    if (config::opt && OPT_GET("Audio/Volume")->GetInt() != clamped) {
        OPT_SET("Audio/Volume")->SetInt(clamped);
        scheduleOptionFlush();
        return;
    }
    applyVolumePercent(clamped);
}

void AudioViewModel::setVerticalZoom(int value) {
    const int clamped = std::clamp(value, 0, 100);
    if (config::opt && OPT_GET("Audio/Zoom/Vertical")->GetInt() != clamped) {
        OPT_SET("Audio/Zoom/Vertical")->SetInt(clamped);
        if (link_vertical_zoom_ && OPT_GET("Audio/Volume")->GetInt() != clamped)
            OPT_SET("Audio/Volume")->SetInt(clamped);
        scheduleOptionFlush();
        return;
    }
    const bool zoom_changed = (vertical_zoom_ != clamped);
    vertical_zoom_ = clamped;
    if (link_vertical_zoom_) {
        if (config::opt && OPT_GET("Audio/Volume")->GetInt() != clamped)
            OPT_SET("Audio/Volume")->SetInt(clamped);
        applyVolumePercent(clamped);
    }
    if (zoom_changed)
        emit verticalZoomChanged();
}

void AudioViewModel::setLinkVerticalZoom(bool linked) {
    if (config::opt && OPT_GET("Audio/Link")->GetBool() != linked) {
        OPT_SET("Audio/Link")->SetBool(linked);
        if (linked && OPT_GET("Audio/Volume")->GetInt() != vertical_zoom_)
            OPT_SET("Audio/Volume")->SetInt(vertical_zoom_);
        aegisub_qt::FlushOptions();
        return;
    }
    if (link_vertical_zoom_ == linked)
        return;
    link_vertical_zoom_ = linked;
    if (link_vertical_zoom_) {
        if (config::opt && OPT_GET("Audio/Volume")->GetInt() != vertical_zoom_)
            OPT_SET("Audio/Volume")->SetInt(vertical_zoom_);
        applyVolumePercent(vertical_zoom_);
    }
    emit linkVerticalZoomChanged();
}

bool AudioViewModel::openAudio(const QUrl &url) {
    if (url.isLocalFile())
        return openLocalPathImpl(aegisub_qt::normalizeLocalFilePath(url), -1, true, false);
    setError(QStringLiteral("Only local files are supported"));
    return false;
}

bool AudioViewModel::openLocalPath(const QString &path) {
    return openLocalPathImpl(path, -1, false, false);
}

void AudioViewModel::updateAudioFromVideo(const QString &path, bool autoLoad) {
    if (hasAudio()) {
        if (!source_from_video_)
            return;
        // Reopening the same video (for example, switching video tracks) does
        // not need to reload or discard the current audio selection.
        if (!path.isEmpty() && QFileInfo(source_path_) == QFileInfo(path))
            return;
    }

    if (autoLoad && !path.isEmpty() && openLocalPathImpl(path, -1, false, true, true))
        return;

    // A missing track is normal. Do not leave the previous video's audio
    // playing against an unrelated picture, even if probing failed silently.
    if (source_from_video_)
        closeAudio();
}

bool AudioViewModel::openLocalPathWithTrack(const QString &path, int trackId) {
    if (trackId < 0) {
        setError(QStringLiteral("No audio track selected"));
        return false;
    }
    const QString localPath = aegisub_qt::normalizeLocalFilePath(path);
    const bool fromVideo = pending_track_from_video_ && pending_track_path_ == localPath;
    return openLocalPathImpl(localPath, trackId, false, false, fromVideo);
}

bool AudioViewModel::openAudioTrackPicker() {
    if (!hasAudio() || source_path_.isEmpty())
        return false;

    std::string probe_error;
    const auto tracks = aegisub_qt::AudioBridge::ProbeAudioTracks(
        aegisub_qt::ToNativePath(source_path_), &probe_error);
    if (tracks.size() > 1) {
        pending_track_path_ = source_path_;
        pending_track_from_video_ = source_from_video_;
        emit trackSelectionRequired(pending_track_path_, QStringLiteral("audio"),
                                    tracksToVariantList(tracks));
        return true;
    }

    // Single-track (or unprobeable) file: just re-open it, no dialog.
    const int only_track = tracks.empty() ? -1 : tracks.front().id;
    return openLocalPathImpl(source_path_, only_track, false, false, source_from_video_);
}

void AudioViewModel::cancelPendingTrackSelection() {
    pending_track_path_.clear();
    pending_track_from_video_ = false;
}

bool AudioViewModel::openLocalPathImpl(const QString &path, int trackId, bool interactive,
                                       bool quiet, bool fromVideo) {
    const QString localPath = aegisub_qt::normalizeLocalFilePath(path);
    if (localPath.isEmpty()) {
        if (!quiet)
            setError(QStringLiteral("No audio path given"));
        return false;
    }

    const QFileInfo info(localPath);
    if (!info.isFile()) {
        if (!quiet)
            setError(QStringLiteral("Audio file not found: ") + localPath);
        return false;
    }

    // Two-phase track selection (see VideoViewModel::openLocalPathImpl): probe
    // the container, ask QML when interactive and multi-track, then open the
    // chosen ffms2 track id. The provider never shows a wx dialog.
    const auto native_path = aegisub_qt::ToNativePath(info.absoluteFilePath());
    std::string probe_error;
    const auto tracks = aegisub_qt::AudioBridge::ProbeAudioTracks(native_path, &probe_error);
    if (tracks.empty()) {
        if (quiet) {
            LOG_D("qt/audio") << "automatic audio load skipped:"
                              << (probe_error.empty() ? "no audio tracks" : probe_error);
            return false;
        }
        setError(probe_error.empty() ? QStringLiteral("No audio tracks found")
                                     : QString::fromStdString(probe_error));
        return false;
    }

    int chosen_track = trackId;
    if (chosen_track < 0) {
        if (interactive && tracks.size() > 1) {
            pending_track_path_ = info.absoluteFilePath();
            pending_track_from_video_ = false;
            emit trackSelectionRequired(pending_track_path_, QStringLiteral("audio"),
                                        tracksToVariantList(tracks));
            return false;
        }
        chosen_track = tracks.front().id;
    }
    cancelPendingTrackSelection();
    stopPlayback();

    std::string error;
    if (!bridge_.OpenFile(native_path, &error, chosen_track)) {
        // The provider has already discarded its previous source.
        closeAudio();
        if (quiet)
            LOG_D("qt/audio") << "automatic audio load skipped:" << error;
        else
            setError(QString::fromStdString(error));
        return false;
    }

    audio_name_ = info.fileName();
    source_path_ = info.absoluteFilePath();
    source_from_video_ = fromVideo;
    source_track_count_ = int(tracks.size());
    track_label_ = tracks.size() > 1 ? describeTrack(tracks, chosen_track) : QString();
    view_start_ms_ = 0;
    view_start_ms_f_ = 0.0;
    if (!quiet)
        resetError();
    refreshActiveTimes();
    const int dur = std::max(0, durationMs());
    if (video_time_ms_ >= 0)
        playback_time_ms_ = std::clamp(video_time_ms_, 0, dur);
    else if (active_start_ms_ > 0 || active_end_ms_ > 0)
        playback_time_ms_ = std::clamp(active_start_ms_, 0, dur);
    else
        playback_time_ms_ = 0;
    centerOnActiveLine();

    emit audioChanged();
    emit playerStatusChanged();
    emit activeTimesChanged();
    emit viewChanged();
    emit playbackTimeChanged();
    emit fileOpened(source_path_);
    return true;
}

bool AudioViewModel::openDummyAudio() {
    stopPlayback();

    std::string error;
    if (!bridge_.OpenDummy(10, &error)) {
        closeAudio();
        setError(QString::fromStdString(error));
        return false;
    }

    audio_name_ = QStringLiteral("Dummy audio (10 s, 440 Hz sine)");
    source_path_.clear();
    source_from_video_ = false;
    cancelPendingTrackSelection();
    track_label_.clear();
    source_track_count_ = 0;
    view_start_ms_ = 0;
    view_start_ms_f_ = 0.0;
    resetError();
    refreshActiveTimes();
    const int dur = std::max(0, durationMs());
    if (video_time_ms_ >= 0)
        playback_time_ms_ = std::clamp(video_time_ms_, 0, dur);
    else if (active_start_ms_ > 0 || active_end_ms_ > 0)
        playback_time_ms_ = std::clamp(active_start_ms_, 0, dur);
    else
        playback_time_ms_ = 0;
    centerOnActiveLine();

    emit audioChanged();
    emit playerStatusChanged();
    emit activeTimesChanged();
    emit viewChanged();
    emit playbackTimeChanged();
    return true;
}

void AudioViewModel::closeAudio() {
    stopPlayback();
    bridge_.Close();
    audio_name_.clear();
    source_path_.clear();
    track_label_.clear();
    source_track_count_ = 0;
    source_from_video_ = false;
    cancelPendingTrackSelection();
    playback_time_ms_ = 0;
    view_start_ms_ = 0;
    view_start_ms_f_ = 0.0;
    zoom_px_per_sec_ = 100.0;

    emit audioChanged();
    emit playerStatusChanged();
    emit playbackTimeChanged();
    emit viewChanged();
}

void AudioViewModel::playSelection() {
    if (!hasAudio())
        return;

    stopPlayback();
    // Tell the video view model that an independent (Play Line) playback is
    // taking over the audio device; it pauses its own transport instead of the
    // two of them interleaving.
    emit linePlaybackStarted();
    refreshActiveTimes();

    int start_ms = active_start_ms_;
    int end_ms = active_end_ms_;
    if (end_ms <= start_ms)
        end_ms = start_ms + 500;

    const int duration = durationMs();
    if (duration <= 0)
        return;

    start_ms = std::clamp(start_ms, 0, std::max(0, duration - 1));
    end_ms = std::clamp(end_ms, start_ms + 1, duration);

    std::string error;
    if (!bridge_.PlayRange(msToSample(start_ms), msToSample(end_ms), &error)) {
        setError(QString::fromStdString(error));
        emit playerStatusChanged();
        return;
    }

    playing_ = true;
    playing_selection_ = true;
    sync_video_playback_ = true;
    playback_finished_naturally_ = false;
    playback_start_ms_ = start_ms;
    playback_end_ms_ = end_ms;
    playback_time_ms_ = start_ms;
    playback_timer_.start();
    if (advanceViewForPlayhead())
        emit viewChanged();
    emit playingChanged();
    emit playbackTimeChanged();
    // PlayRange may have switched to the silent fallback.
    emit playerStatusChanged();
}

void AudioViewModel::playSelectionBefore() {
    if (!hasAudio())
        return;
    refreshActiveTimes();
    playRangeMs(active_start_ms_ - 500, active_start_ms_, true);
}

void AudioViewModel::playSelectionAfter() {
    if (!hasAudio())
        return;
    refreshActiveTimes();
    playRangeMs(active_end_ms_, active_end_ms_ + 500, true);
}

void AudioViewModel::playSelectionBegin() {
    if (!hasAudio())
        return;
    refreshActiveTimes();
    const int length = std::max(0, active_end_ms_ - active_start_ms_);
    playRangeMs(active_start_ms_, active_start_ms_ + std::min(500, length), true);
}

void AudioViewModel::playSelectionEnd() {
    if (!hasAudio())
        return;
    refreshActiveTimes();
    const int length = std::max(0, active_end_ms_ - active_start_ms_);
    playRangeMs(active_end_ms_ - std::min(500, length), active_end_ms_, true);
}

void AudioViewModel::playToEndOfSelection() {
    if (!hasAudio())
        return;
    refreshActiveTimes();
    // This is an independent playback (like Play Line): let the video view
    // model pause its own transport instead of both using the audio device.
    emit linePlaybackStarted();
    playFrom(active_start_ms_, true);
}

bool AudioViewModel::hasPendingTimingFor(const AssDialogue *line) const {
    return line && line == pending_line_ && int(line->End) == 0;
}

void AudioViewModel::commitPendingTiming() {
    if (!file_ || !grid_model_ || !pending_line_)
        return;

    AssDialogue *line = grid_model_->getActiveDialogue();
    if (line != pending_line_) {
        pending_line_ = nullptr;
        return;
    }
    pending_line_ = nullptr;

    const int start = static_cast<int>(agi::Time(std::max(0, active_start_ms_)));
    const int end = static_cast<int>(agi::Time(std::max(start, active_end_ms_)));
    if (start == static_cast<int>(line->Start) && end == static_cast<int>(line->End))
        return;

    line->Start = start;
    line->End = end;
    aegisub_qt::commit(file_, "Set line timing", AssFile::COMMIT_DIAG_TIME, -1, line);
}

void AudioViewModel::advanceToNextLine(bool resetDefault) {
    if (!grid_model_ || !file_ || grid_model_->lineCount() <= 0)
        return;
    AssDialogue *current = grid_model_->getActiveDialogue();
    if (!current)
        return;

    const int previous_end = int(current->End);
    const int row = grid_model_->activeRow();
    if (row + 1 < grid_model_->lineCount())
        grid_model_->selectSingle(row + 1);
    else
        grid_model_->insertAfter(row, false);

    AssDialogue *next = grid_model_->getActiveDialogue();
    if (!next || next == current)
        return;

    const int duration = config::opt
        ? std::max(0, int(OPT_GET("Timing/Default Duration")->GetInt()))
        : 3000;
    const int new_start = previous_end;
    const int new_end = previous_end + duration;

    if (resetDefault) {
        const bool updated = int(next->Start) != new_start || int(next->End) != new_end;
        if (updated) {
            next->Start = new_start;
            next->End = new_end;
            aegisub_qt::commit(file_, "timing", AssFile::COMMIT_DIAG_TIME, -1, next);
            refreshActiveTimes();
            emit activeTimesChanged();
        }
        syncViewportAndPlayheadToActiveLine();
        if (updated)
            emit activeLineTimingPrimed();
        return;
    }

    // Match AudioTimingControllerDialogue::Next(LINE): an existing untimed line
    // (End == 0) primes the waveform selection without dirtying AssFile yet.
    if (int(next->End) == 0 && (new_start != int(next->Start) || new_end != int(next->End))) {
        pending_line_ = next;
        active_start_ms_ = std::max(0, new_start);
        active_end_ms_ = std::max(active_start_ms_, new_end);
        emit activeTimesChanged();
        syncViewportAndPlayheadToActiveLine();
        emit activeLineTimingPrimed();
    }
}

void AudioViewModel::commitTiming() {
    commitPendingTiming();
    if (next_line_on_commit_)
        advanceToNextLine(false);
}

void AudioViewModel::commitAndNext() {
    commitPendingTiming();
    advanceToNextLine(false);
}

void AudioViewModel::commitAndStay() {
    commitPendingTiming();
}

void AudioViewModel::commitDefaultAndNext() {
    commitPendingTiming();
    advanceToNextLine(true);
}

void AudioViewModel::adjustActiveTiming(int target, int delta_ms, bool shift_following) {
    if (!grid_model_ || !file_ || delta_ms == 0)
        return;
    AssDialogue *line = grid_model_->getActiveDialogue();
    if (!line)
        return;

    int start = int(line->Start);
    int end = int(line->End);
    if (target == 0)
        start = std::clamp(start + delta_ms, 0, std::max(0, end));
    else
        end = std::max(start, end + delta_ms);

    if (start == int(line->Start) && end == int(line->End))
        return;

    line->Start = start;
    line->End = end;
    // The dialogue timing controller ignores the "shift following" flag, so
    // the two /shift variants intentionally produce the same edit here.
    Q_UNUSED(shift_following);
    aegisub_qt::commit(file_, "timing", AssFile::COMMIT_DIAG_TIME, -1, line);
    refreshActiveTimes();
}

bool AudioViewModel::playRangeMs(int start_ms, int end_ms, bool sync_video) {
    if (!hasAudio())
        return false;

    stopPlayback();
    // Auditioning a range is an independent playback just like Play Line:
    // pause the video transport instead of letting both fight over the device.
    emit linePlaybackStarted();

    const int duration = durationMs();
    if (duration <= 0)
        return false;

    const int start = std::clamp(start_ms, 0, std::max(0, duration - 1));
    const int end = std::clamp(end_ms, start + 1, duration);
    if (end <= start)
        return false;

    std::string error;
    if (!bridge_.PlayRange(msToSample(start), msToSample(end), &error)) {
        setError(QString::fromStdString(error));
        emit playerStatusChanged();
        return false;
    }

    playing_ = true;
    playing_selection_ = true;
    sync_video_playback_ = sync_video;
    playback_finished_naturally_ = false;
    playback_start_ms_ = start;
    playback_end_ms_ = end;
    playback_time_ms_ = start;
    playback_timer_.start();
    if (advanceViewForPlayhead())
        emit viewChanged();
    emit playingChanged();
    emit playbackTimeChanged();
    // PlayRange may have switched to the silent fallback.
    emit playerStatusChanged();
    return true;
}

bool AudioViewModel::playFrom(int start_ms, bool sync_video) {
    if (!hasAudio())
        return false;

    stopPlayback();

    const int duration = durationMs();
    if (duration <= 0)
        return false;

    const int start = std::max(0, start_ms);
    const auto start_sample = msToSample(start);
    const auto end_sample = bridge_.SampleCount();
    if (start_sample >= end_sample)
        return false;

    std::string error;
    if (!bridge_.PlayRange(start_sample, end_sample, &error)) {
        setError(QString::fromStdString(error));
        emit playerStatusChanged();
        return false;
    }

    playing_ = true;
    playing_selection_ = false;
    sync_video_playback_ = sync_video;
    playback_finished_naturally_ = false;
    playback_start_ms_ = start;
    playback_end_ms_ = duration;
    playback_time_ms_ = start;
    playback_timer_.start();
    if (advanceViewForPlayhead())
        emit viewChanged();
    emit playingChanged();
    emit playbackTimeChanged();
    emit playerStatusChanged();
    return true;
}

void AudioViewModel::seekPlayhead(int ms) {
    if (!hasAudio())
        return;

    const int clamped = std::clamp(ms, 0, std::max(0, durationMs()));
    if (playing_)
        stopPlayback(false, /*suppress_video_sync=*/true);

    if (playback_time_ms_ != clamped) {
        playback_time_ms_ = clamped;
        emit playbackTimeChanged();
    }

    QScopedValueRollback<bool> guard(seeking_playhead_, true);
    emit playheadSeeked(clamped);
}

void AudioViewModel::stop() {
    if (!playing_)
        return;
    stopPlayback();
}

void AudioViewModel::zoomBy(double factor) {
    zoomByAt(factor, viewport_width_px_ * 0.5);
}

void AudioViewModel::zoomByAt(double factor, double anchor_x_px) {
    if (!hasAudio() || !std::isfinite(factor) || factor <= 0.0)
        return;

    const double old_zoom = std::max(1.0, zoom_px_per_sec_);
    const double width = viewport_width_px_ > 0.0 ? viewport_width_px_ : 600.0;
    const double anchor_x = std::clamp(anchor_x_px, 0.0, width);
    const double anchor_ms = view_start_ms_f_ + anchor_x * 1000.0 / old_zoom;
    setZoomAtAnchor(old_zoom * factor, anchor_x, anchor_ms);
}

void AudioViewModel::setZoomAtAnchor(double new_zoom_px_per_sec, double anchor_x_px, double anchor_ms) {
    if (!hasAudio() || !std::isfinite(new_zoom_px_per_sec) || new_zoom_px_per_sec <= 0.0)
        return;

    const double old_zoom = std::max(1.0, zoom_px_per_sec_);
    const double new_zoom = std::clamp(new_zoom_px_per_sec, 20.0, 800.0);
    const double width = viewport_width_px_ > 0.0 ? viewport_width_px_ : 600.0;
    const double anchor_x = std::clamp(anchor_x_px, 0.0, width);
    const double prev_start_f = view_start_ms_f_;

    zoom_px_per_sec_ = new_zoom;
    setViewStartMsF(anchor_ms - anchor_x * 1000.0 / new_zoom);
    if (std::abs(new_zoom - old_zoom) < 1e-9 && std::abs(view_start_ms_f_ - prev_start_f) < 1e-6)
        return;

    emit viewChanged();
}

void AudioViewModel::scrollByMs(int delta_ms) {
    if (!hasAudio() || delta_ms == 0)
        return;

    const double prev_f = view_start_ms_f_;
    const int prev_i = view_start_ms_;
    setViewStartMsF(view_start_ms_f_ + double(delta_ms));
    if (view_start_ms_ == prev_i && std::abs(view_start_ms_f_ - prev_f) < 1e-6)
        return;

    emit viewChanged();
}

void AudioViewModel::centerOnActiveLine() {
    if (!hasAudio())
        return;

    const int visible = visibleMs();
    const int center = active_end_ms_ > active_start_ms_
        ? active_start_ms_ + (active_end_ms_ - active_start_ms_) / 2
        : active_start_ms_;
    const int prev = view_start_ms_;
    setViewStartMsF(double(center - visible / 2));
    if (view_start_ms_ == prev)
        return;

    emit viewChanged();
}

void AudioViewModel::commitLineTiming(int new_start_ms, int new_end_ms) {
    auto_commit_id_ = -1;
    pending_line_ = nullptr;
    if (!file_ || !grid_model_)
        return;

    AssDialogue *line = grid_model_->getActiveDialogue();
    if (!line)
        return;

    if (playing_)
        stopPlayback();

    const int start = static_cast<int>(agi::Time(std::max(0, new_start_ms)));
    const int end = static_cast<int>(agi::Time(std::max(start, new_end_ms)));
    if (start == static_cast<int>(line->Start) && end == static_cast<int>(line->End)) {
        // Nothing changed; still refresh the preview values.
        active_start_ms_ = start;
        active_end_ms_ = end;
        emit activeTimesChanged();
        return;
    }

    line->Start = start;
    line->End = end;
    // One commit = one undo step; the grid / edit box / video view model all
    // subscribe to the same AssFile::Commit bus.
    aegisub_qt::commit(file_, "Set line timing", AssFile::COMMIT_DIAG_TIME, -1, line);

    active_start_ms_ = start;
    active_end_ms_ = end;
    emit activeTimesChanged();
    emit viewChanged();
}

void AudioViewModel::autoCommitLineTiming(int new_start_ms, int new_end_ms, bool finalize) {
    pending_line_ = nullptr;
    if (!auto_commit_ || !file_ || !grid_model_) {
        if (finalize)
            auto_commit_id_ = -1;
        return;
    }

    AssDialogue *line = grid_model_->getActiveDialogue();
    if (!line) {
        if (finalize)
            auto_commit_id_ = -1;
        return;
    }

    const int start = static_cast<int>(agi::Time(std::max(0, new_start_ms)));
    const int end = static_cast<int>(agi::Time(std::max(start, new_end_ms)));
    if (start != static_cast<int>(line->Start) || end != static_cast<int>(line->End)) {
        if (playing_)
            stopPlayback();
        line->Start = start;
        line->End = end;
        auto_commit_id_ = aegisub_qt::commit(file_, "timing", AssFile::COMMIT_DIAG_TIME,
                                             auto_commit_id_, line);
        active_start_ms_ = start;
        active_end_ms_ = end;
        emit activeTimesChanged();
        emit viewChanged();
    }

    if (finalize)
        auto_commit_id_ = -1;
}

void AudioViewModel::resetAutoCommit() {
    auto_commit_id_ = -1;
}

void AudioViewModel::addLeadIn() { applyLead(true); }
void AudioViewModel::addLeadOut() { applyLead(false); }

void AudioViewModel::applyLead(bool lead_in) {
    if (!file_ || !grid_model_)
        return;

    const int64_t configured = config::opt
        ? OPT_GET(lead_in ? "Audio/Lead/IN" : "Audio/Lead/OUT")->GetInt()
        : (lead_in ? 100 : 350);
    const int64_t duration = std::clamp<int64_t>(configured, 0, 36000);
    if (duration == 0)
        return;

    bool changed = false;
    for (int row : grid_model_->sortedSelectedRows()) {
        auto *line = grid_model_->dialogueAt(row);
        if (!line)
            continue;

        auto &endpoint = lead_in ? line->Start : line->End;
        const int old_ms = int(endpoint);
        const int64_t target = int64_t(old_ms) + (lead_in ? -duration : duration);
        const agi::Time updated(int(std::clamp<int64_t>(target, 0, std::numeric_limits<int>::max())));
        // Compare at ASS precision, after agi::Time applies its upper bound.
        if (int(updated) != old_ms) {
            endpoint = updated;
            changed = true;
        }
    }

    if (!changed)
        return;
    if (playing_)
        stopPlayback();
    aegisub_qt::commit(file_, lead_in ? "Add lead in" : "Add lead out", AssFile::COMMIT_DIAG_TIME);
}

QString AudioViewModel::formatTime(int ms) const {
    return QString::fromStdString(agi::Time(std::max(0, ms)).GetAssFormatted());
}

void AudioViewModel::setViewportWidthPx(double width) {
    const double clamped = std::max(0.0, width);
    if (clamped == viewport_width_px_)
        return;

    viewport_width_px_ = clamped;
    clampView();
    advanceViewForPlayhead();
    emit viewChanged();
}

double AudioViewModel::viewportWidthPx() const { return viewport_width_px_; }

void AudioViewModel::computePeaks(int64_t start_sample, int64_t end_sample, int width,
                                  std::vector<float> &out_min,
                                  std::vector<float> &out_max,
                                  std::vector<float> *out_rms) const {
    bridge_.ComputePeaks(start_sample, end_sample, width, out_min, out_max, out_rms);
}

void AudioViewModel::setSpectrumMode(bool enabled) {
    if (spectrum_mode_ == enabled) return;
    spectrum_mode_ = enabled;
    emit spectrumModeChanged();
}

void AudioViewModel::computeSpectrum(int64_t start, int64_t end, int width,
                                     std::vector<float> &levels) const {
    bridge_.ComputeSpectrum(start, end, width, levels);
}

int64_t AudioViewModel::msToSample(int ms) const {
    const int rate = sampleRate();
    if (rate <= 0)
        return 0;
    return int64_t(std::max(0, ms)) * rate / 1000;
}

int AudioViewModel::sampleToMs(int64_t sample) const {
    const int rate = sampleRate();
    if (rate <= 0)
        return 0;
    return int(std::max<int64_t>(0, sample) * 1000 / rate);
}

void AudioViewModel::handleDocumentReload() {
    auto_commit_id_ = -1;
    pending_line_ = nullptr;
    refreshActiveTimes();
    if (hasAudio())
        centerOnActiveLine();
    emit activeTimesChanged();
    emit viewChanged();
}

void AudioViewModel::refreshActiveTimes() {
    int start = 0;
    int end = 0;
    if (grid_model_) {
        const AssDialogue *line = grid_model_->getActiveDialogue();
        if (line && line == pending_line_ && int(line->End) == 0)
            return;
        if (line) {
            start = static_cast<int>(line->Start);
            end = static_cast<int>(line->End);
        }
    }

    active_start_ms_ = std::max(0, start);
    active_end_ms_ = std::max(active_start_ms_, end);
}

void AudioViewModel::setError(const QString &message) {
    if (last_error_ == message)
        return;
    last_error_ = message;
    LOG_E("qt/audio") << message.toStdString();
    emit lastErrorChanged();
}

void AudioViewModel::resetError() {
    if (last_error_.isEmpty())
        return;
    last_error_.clear();
    emit lastErrorChanged();
}

int AudioViewModel::visibleMs() const {
    const double visible = viewport_width_px_ * 1000.0 / zoom_px_per_sec_;
    return std::max(1, int(visible));
}

void AudioViewModel::clampView() {
    setViewStartMsF(view_start_ms_f_);
}

bool AudioViewModel::advanceViewForPlayhead() {
    if (!playing_ || !follow_playhead_ || viewport_width_px_ <= 0.0)
        return false;

    const double visible = viewport_width_px_ * 1000.0 / zoom_px_per_sec_;
    const int offset = playback_time_ms_ - view_start_ms_;
    if (offset >= 0 && offset <= visible * 0.85)
        return false;

    // Move in pages, landing near the left so the next ticks only repaint.
    const int previous_start = view_start_ms_;
    setViewStartMsF(playback_time_ms_ - visible * 0.15);
    return view_start_ms_ != previous_start;
}

void AudioViewModel::stopPlayback(bool capture_position, bool suppress_video_sync) {
    const bool was_playing = playing_;
    const bool was_selection = playing_selection_;
    const int prev_time = playback_time_ms_;
    if (was_playing && capture_position && !playback_finished_naturally_ && hasAudio()) {
        const int pos = std::clamp(sampleToMs(bridge_.CurrentSample()),
                                   playback_start_ms_, playback_end_ms_);
        playback_time_ms_ = pos;
    }

    bridge_.Stop();
    playback_timer_.stop();

    if (suppress_video_sync)
        sync_video_playback_ = false;

    if (was_playing) {
        playing_ = false;
        // Keep playing_selection_, sync_video_playback_ and
        // playback_finished_naturally_ visible during playingChanged() so
        // VideoViewModel can snap to the final/stopped frame cleanly.
        emit playingChanged();
    }

    playing_selection_ = false;
    sync_video_playback_ = false;
    playback_finished_naturally_ = false;

    if (hasAudio() && (was_selection || playback_time_ms_ != prev_time))
        emit playbackTimeChanged();
}

void AudioViewModel::onPlaybackTick() {
    if (!playing_)
        return;

    const bool was_silent = bridge_.UsingSilentFallback();
    const bool finished = !bridge_.IsPlaying();
    const int position = finished ? playback_end_ms_
        : std::clamp(sampleToMs(bridge_.CurrentSample()), playback_start_ms_, playback_end_ms_);
    const bool device_failed = !was_silent && bridge_.UsingSilentFallback();
    if (device_failed) {
        stopPlayback(false);
        emit playerStatusChanged();
        return;
    }
    const int ms = position;
    if (ms != playback_time_ms_) {
        playback_time_ms_ = ms;
        if (advanceViewForPlayhead())
            emit viewChanged();
        emit playbackTimeChanged();
    }

    if (finished) {
        playback_finished_naturally_ = true;
        stopPlayback(false);
    }
}

void AudioViewModel::onFileCommitted(int, const AssDialogue *single_line) {
    if (!single_line || single_line == pending_line_)
        pending_line_ = nullptr;
    refreshActiveTimes();
    emit activeTimesChanged();
}

void AudioViewModel::onRestored() {
    auto_commit_id_ = -1;
    pending_line_ = nullptr;
    // Undo/redo swapped the whole AssFile; defer until the grid has rebuilt its
    // row index (same pattern as EditBoxViewModel).
    QTimer::singleShot(0, this, [this] {
        refreshActiveTimes();
        emit activeTimesChanged();
        emit viewChanged();
    });
}

void AudioViewModel::syncViewportAndPlayheadToActiveLine() {
    if (!hasAudio())
        return;
    // Untimed lines (Start == 0 && End == 0) have no valid timing range yet;
    // keep the waveform viewport and playhead at their current positions so
    // clicking an untimed line does not jump the timeline back to 0:00.
    if (active_start_ms_ <= 0 && active_end_ms_ <= 0)
        return;
    const int visible = visibleMs();
    const bool outside = active_end_ms_ < view_start_ms_
        || active_start_ms_ > view_start_ms_ + visible;
    if (outside)
        centerOnActiveLine();

    // Park the playhead at the new line start so the next Play Line starts
    // exactly where the red line is.
    playback_time_ms_ = active_start_ms_;
    emit playbackTimeChanged();
}

void AudioViewModel::onActiveRowChanged() {
    auto_commit_id_ = -1;
    pending_line_ = nullptr;
    if (playing_)
        stopPlayback();

    refreshActiveTimes();
    emit activeTimesChanged();

    syncViewportAndPlayheadToActiveLine();
}
