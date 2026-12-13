// ass_file.h first: agi::signal has a member named `slots`, which Qt's macros
// would mangle if a Qt header were parsed first (see docs/qt6-frontend.md #2).
#include "ass_file.h"

#include "ass_attachment.h"
#include "ass_dialogue.h"

#include "subtitle_grid_model.h"
#include "undo_manager.h"

// config::path (for the ffms2 index cache directory) and the same config.json
// the wxWidgets frontend uses.
#include "../../options.h"

#include "video_vm.h"

#include "audio_vm.h"
#include "resample_vm.h"

#include "../video_bridge.h"
#include "../commit_bridge.h"
#include "../qt_path.h"
#include "../aegisub_core.h"
#include "../ffmpegsource_common_qt.h"
#include "../../video_frame.h"
#include "../../video_provider_dummy.h"

#include <QColor>
#include <QRegularExpression>
#include <limits>
#include <numeric>

#include <libaegisub/ass/time.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/vfr.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QWindow>
#include <QClipboard>
#include <QSaveFile>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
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

} // namespace

namespace {

/// Absolute, cleaned path for the file association stored in the project.
QString absolutePath(const QString &path) {
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

/// Match src/utils.cpp float_to_string(value, 2): two decimals, trailing zeros
/// and a trailing decimal point stripped. Used by video/copy_coordinates.
QString formatCoordinate(qreal value) {
    if (std::abs(value) < 0.0005)
        value = 0.0;
    QString text = QString::number(value, 'f', 2);
    if (text.contains(QLatin1Char('.'))) {
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
    }
    if (text == QLatin1String("-0"))
        text = QStringLiteral("0");
    return text;
}

/// Reduced integer ratio ("16:9") for the given pixel dimensions.
QString reducedRatio(int width, int height) {
    if (width <= 0 || height <= 0)
        return QStringLiteral("-");
    const int divisor = std::gcd(width, height);
    return QStringLiteral("%1:%2").arg(width / divisor).arg(height / divisor);
}

/// H:MM:SS.CC, the exact format the ASS time fields use.
QString formatAssTimeCm(int ms) {
    return QString::fromStdString(agi::Time(ms).GetAssFormatted(false));
}

/// Replace `path` with `data` through a same-directory temporary file plus an
/// explicit commit. QSaveFile never falls back to a direct write here, so a
/// locked/failed target keeps its previous bytes, and no destructor can throw.
bool writeFileAtomically(const QString &path, const QByteArray &data, QString *error) {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("Could not open the target file for writing: ") + path;
        return false;
    }
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        if (error)
            *error = QStringLiteral("Could not write the temporary file for: ") + path;
        return false;
    }
    if (!file.commit()) {
        if (error)
            *error = QStringLiteral("Could not replace the target file: ") + path;
        return false;
    }
    return true;
}

/// Number of frame entries in a VFR timecodes file, so saving can reproduce the
/// full v2 list (and extend it to the video length without truncating it).
int timecodeEntryCount(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    auto lines = file.readAll().split('\n');
    if (lines.isEmpty())
        return 0;
    int first = 0;
    while (first < lines.size() && lines[first].trimmed().isEmpty())
        ++first;
    if (first >= lines.size())
        return 0;
    auto header = lines[first].trimmed();
    if (header.startsWith("\xEF\xBB\xBF"))
        header = header.mid(3);
    if (header.startsWith("# timecode format v2")) {
        int count = 0;
        for (int i = first + 1; i < lines.size(); ++i) {
            const auto line = lines[i].trimmed();
            if (line.isEmpty())
                continue;
            bool ok = false;
            line.toInt(&ok);
            if (ok)
                ++count;
        }
        return count;
    }
    if (header.startsWith("# timecode format v1") || header.startsWith("Assume ")) {
        int max_end = -1;
        for (int i = first + 1; i < lines.size(); ++i) {
            const auto line = lines[i].trimmed();
            if (line.isEmpty() || line.startsWith('#'))
                continue;
            const auto chunks = QString::fromLatin1(line).split(',');
            if (chunks.size() != 3)
                continue;
            bool ok = false;
            const int end = chunks[1].trimmed().toInt(&ok);
            if (ok && end > max_end)
                max_end = end;
        }
        // v1_parse pushes frames 0..end inclusive plus the final frame time.
        return max_end + 2;
    }
    return 0;
}

/// Parse the Override AR "Custom..." syntax: decimal, ratio ("16:9") or
/// resolution ("853x480"). Values outside 0.5-5.0 are rejected like the wx
/// dialog does.
bool parseAspectRatioText(const QString &text, double *value) {
    const auto trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;

    bool ok = false;
    const double direct = trimmed.toDouble(&ok);
    double parsed = 0.0;
    if (ok)
        parsed = direct;
    else {
        const auto chunks = trimmed.split(QRegularExpression(QStringLiteral("[:/xX]")));
        if (chunks.size() != 2)
            return false;
        bool num_ok = false;
        bool den_ok = false;
        const double num = chunks[0].trimmed().toDouble(&num_ok);
        const double den = chunks[1].trimmed().toDouble(&den_ok);
        if (!num_ok || !den_ok || den == 0.0)
            return false;
        parsed = num / den;
    }

    if (!std::isfinite(parsed) || parsed < 0.5 || parsed > 5.0)
        return false;
    if (value)
        *value = parsed;
    return true;
}

/// AR presets, matching wx's AspectRatio enum.
double aspectRatioForMode(int mode, double custom) {
    switch (mode) {
        case 1: return 4.0 / 3.0;
        case 2: return 16.0 / 9.0;
        case 3: return 2.35;
        case 4: return custom;
        default: return 0.0;
    }
}

} // namespace

namespace {

/// agi::fs::CreateDirectory can fail-fast in this environment (see
/// docs/qt6-frontend.md pitfall 5), and FFmpegSourceProvider creates the cache
/// directory itself while opening a file. Pre-create it with QDir so the
/// original provider only ever sees an existing directory.
void ensureFfms2CacheDirectory() {
#ifdef _WIN32
    try {
        if (!config::path)
            return;
        const QString directory =
            QString::fromStdWString(config::path->Decode("?local/ffms2cache").wstring());
        if (!QDir().mkpath(directory))
            qWarning() << "[video] could not create the ffms2 cache directory" << directory;
    } catch (...) {
        // Not being able to prepare the cache only means ffms2 will index the
        // file again on the next open; it must not abort opening the video.
    }
#endif
}

} // namespace

VideoViewModel::VideoViewModel(AssFile *file, SubtitleGridModel *gridModel,
                               UndoManager *undoManager, QObject *parent)
: QObject(parent)
, file_(file)
, grid_model_(gridModel)
, undo_manager_(undoManager)
, bridge_(std::make_unique<aegisub_qt::VideoBridge>())
{
    if (config::opt) {
        ffms_log_option_ = OPT_SUB("Provider/FFmpegSource/Log Level", &aegisub_qt::ApplyFfmsLogLevel);
        auto_seek_ = OPT_GET("Video/Subtitle Sync")->GetBool();
        auto_seek_option_ = OPT_SUB("Video/Subtitle Sync", [this] {
            setAutoSeekToActiveLine(OPT_GET("Video/Subtitle Sync")->GetBool());
        });
        overscan_mask_ = OPT_GET("Video/Overscan Mask")->GetBool();
        overscan_option_ = OPT_SUB("Video/Overscan Mask", [this] {
            const bool enabled = OPT_GET("Video/Overscan Mask")->GetBool();
            if (enabled == overscan_mask_)
                return;
            overscan_mask_ = enabled;
            emit overscanMaskChanged();
        });
        show_slider_keyframes_ = OPT_GET("Video/Slider/Show Keyframes")->GetBool();
        slider_keyframes_option_ = OPT_SUB("Video/Slider/Show Keyframes", [this] {
            const bool enabled = OPT_GET("Video/Slider/Show Keyframes")->GetBool();
            if (enabled == show_slider_keyframes_)
                return;
            show_slider_keyframes_ = enabled;
            emit showSliderKeyframesChanged();
        });
    }
    playback_timer_.setTimerType(Qt::PreciseTimer);
    connect(&playback_timer_, &QTimer::timeout, this, &VideoViewModel::onPlaybackTick);

    subtitle_reload_timer_.setSingleShot(true);
    connect(&subtitle_reload_timer_, &QTimer::timeout,
            this, &VideoViewModel::reloadSubtitlesAndRedraw);

    if (file_)
        commit_connection_ = file_->AddCommitListener(&VideoViewModel::onFileCommitted, this);
    if (undo_manager_)
        connect(undo_manager_, &UndoManager::restored, this, &VideoViewModel::onRestored);
    if (grid_model_)
        connect(grid_model_, &SubtitleGridModel::activeRowChanged,
                this, &VideoViewModel::onActiveRowChanged);
}

VideoViewModel::~VideoViewModel() {
    playback_timer_.stop();
    subtitle_reload_timer_.stop();
    bridge_.reset();
}

bool VideoViewModel::hasVideo() const { return bridge_->IsOpen(); }
QString VideoViewModel::videoName() const { return video_name_; }
QString VideoViewModel::filePath() const { return file_path_; }
int VideoViewModel::frameCount() const { return bridge_->FrameCount(); }
int VideoViewModel::currentFrame() const { return current_frame_; }
bool VideoViewModel::isPlaying() const { return playing_; }
QString VideoViewModel::lastError() const { return last_error_; }
bool VideoViewModel::autoSeekToActiveLine() const { return auto_seek_; }
double VideoViewModel::fps() const { return bridge_->FPS(); }
agi::vfr::Framerate VideoViewModel::framerateSnapshot() const { return bridge_->FramerateSnapshot(); }
agi::vfr::Framerate VideoViewModel::providerFramerateSnapshot() const { return bridge_->ProviderFramerateSnapshot(); }
agi::vfr::Framerate VideoViewModel::effectiveFramerateSnapshot() const {
    return hasVideo() ? bridge_->FramerateSnapshot() : external_timecodes_;
}

bool VideoViewModel::decodeRawFrame(int frame, VideoFrame &output) const {
    return bridge_->DecodeFrameRaw(frame, output, nullptr);
}

bool VideoViewModel::decodeFrame(int frame, bool withSubtitles, VideoFrame &output) const {
    if (!hasVideo())
        return false;
    if (!withSubtitles)
        return bridge_->DecodeFrameRaw(frame, output, nullptr);
    const int clamped = std::clamp(frame, 0, std::max(0, frameCount() - 1));
    if (!bridge_->DecodeFrame(clamped, bridge_->TimeAtFrame(clamped), nullptr))
        return false;
    output.width = size_t(bridge_->FrameWidth());
    output.height = size_t(bridge_->FrameHeight());
    output.pitch = output.width * 4;
    output.flipped = bridge_->FrameFlipped();
    output.data = bridge_->FrameData();
    return output.width > 0 && output.height > 0 && !output.data.empty();
}
int VideoViewModel::videoWidth() const { return bridge_->Width(); }
double VideoViewModel::sourceDisplayAspectRatio() const { return bridge_->DisplayAspectRatio(); }
std::vector<int> VideoViewModel::sourceKeyframes() const {
    return keyframe_frames_;
}
int VideoViewModel::videoHeight() const { return bridge_->Height(); }

double VideoViewModel::displayAspectRatio() const {
    if (!hasVideo())
        return 0.0;
    if (aspect_ratio_mode_ == 0)
        return bridge_->NativeAspectRatio();
    if (aspect_ratio_mode_ == 4)
        return aspect_ratio_value_;
    return aspectRatioForMode(aspect_ratio_mode_, aspect_ratio_value_);
}

void VideoViewModel::storeAspectRatio() {
    if (!file_)
        return;
    file_->Properties.ar_mode = aspect_ratio_mode_;
    file_->Properties.ar_value = aspect_ratio_value_;
}

void VideoViewModel::applyProviderAspectRatio() {
    if (!hasVideo())
        return;
    const double dar = bridge_->ProviderAspectRatio();
    if (dar > 0.0) {
        // The wx frontend turns a positive provider DAR into Custom mode.
        aspect_ratio_mode_ = 4;
        aspect_ratio_value_ = std::clamp(dar, 0.5, 5.0);
    } else {
        aspect_ratio_mode_ = 0;
        aspect_ratio_value_ = 0.0;
    }
    storeAspectRatio();
    emit aspectRatioChanged();
    emit videoDetailsChanged();
}

void VideoViewModel::applyDocumentAspectRatio() {
    if (!hasVideo() || !file_)
        return;
    const int mode = std::clamp(int(file_->Properties.ar_mode), 0, 4);
    aspect_ratio_mode_ = mode;
    if (mode == 4)
        aspect_ratio_value_ = std::clamp(double(file_->Properties.ar_value), 0.5, 5.0);
    else if (mode == 0)
        aspect_ratio_value_ = bridge_->NativeAspectRatio();
    else
        aspect_ratio_value_ = aspectRatioForMode(mode, 0.0);
    storeAspectRatio();
    emit aspectRatioChanged();
    emit videoDetailsChanged();
}

void VideoViewModel::setAspectRatio(int mode) {
    if (!hasVideo() || mode < 0 || mode > 4 || mode == 4)
        return;
    aspect_ratio_mode_ = mode;
    aspect_ratio_value_ = mode == 0 ? bridge_->NativeAspectRatio()
                                    : aspectRatioForMode(mode, 0.0);
    aspect_ratio_value_ = std::clamp(aspect_ratio_value_, 0.5, 5.0);
    storeAspectRatio();
    emit aspectRatioChanged();
    emit videoDetailsChanged();
}

bool VideoViewModel::setCustomAspectRatio(const QString &text) {
    if (!hasVideo())
        return false;
    double value = 0.0;
    if (!parseAspectRatioText(text, &value))
        return false;
    aspect_ratio_mode_ = 4;
    aspect_ratio_value_ = std::clamp(value, 0.5, 5.0);
    storeAspectRatio();
    emit aspectRatioChanged();
    emit videoDetailsChanged();
    return true;
}

void VideoViewModel::setOverscanMask(bool enabled) {
    if (enabled == overscan_mask_)
        return;
    overscan_mask_ = enabled;
    if (config::opt) {
        OPT_SET("Video/Overscan Mask")->SetBool(enabled);
        aegisub_qt::FlushOptions();
    }
    emit overscanMaskChanged();
}

void VideoViewModel::setShowSliderKeyframes(bool enabled) {
    if (enabled == show_slider_keyframes_)
        return;
    show_slider_keyframes_ = enabled;
    if (config::opt) {
        OPT_SET("Video/Slider/Show Keyframes")->SetBool(enabled);
        aegisub_qt::FlushOptions();
    }
    emit showSliderKeyframesChanged();
}

void VideoViewModel::snapToScene() {
    if (!hasVideo() || !grid_model_ || keyframe_frames_.empty() || current_frame_ < 0)
        return;

    const int current = current_frame_;
    int previous = 0;
    int next = 0;
    if (current < keyframe_frames_.front()) {
        previous = 0;
        next = keyframe_frames_.front();
    } else if (current >= keyframe_frames_.back()) {
        previous = keyframe_frames_.back();
        next = frameCount();
    } else {
        const auto it = std::lower_bound(keyframe_frames_.begin(), keyframe_frames_.end(), current);
        if (*it == current) {
            previous = *it;
            next = (it + 1) != keyframe_frames_.end() ? *(it + 1) : frameCount();
        } else {
            previous = *(it - 1);
            next = *it;
        }
    }

    if (next <= 0)
        return;

    grid_model_->snapSelectionToRange(bridge_->TimeAtFrameStart(previous),
                                      bridge_->TimeAtFrameEnd(next - 1));
}

void VideoViewModel::clearTimecodesOverride() {
    has_external_timecodes_ = false;
    timecodes_file_.clear();
    external_timecodes_ = agi::vfr::Framerate{};
    emit timecodesChanged();
}

void VideoViewModel::clearKeyframesOverride() {
    has_external_keyframes_ = false;
    keyframes_file_.clear();
    external_keyframes_.clear();
    emit keyframesChanged();
}

bool VideoViewModel::loadTimecodesFile(const QString &rawPath) {
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (path.isEmpty()) {
        setError(QStringLiteral("No timecodes file selected"));
        return false;
    }
    const QFileInfo info(path);
    if (!info.isFile()) {
        setError(QStringLiteral("Timecodes file not found: ") + path);
        emit timecodesFileRejected(path);
        return false;
    }

    try {
        const agi::vfr::Framerate framerate(
            aegisub_qt::ToNativePath(info.absoluteFilePath()));
        external_timecodes_ = framerate;
        has_external_timecodes_ = true;
        timecodes_file_ = absolutePath(path);
        if (hasVideo())
            bridge_->SetExternalTimecodes(framerate);
        resetError();
        rebuildKeyframeData();
        emit timecodesChanged();
        emit timecodesFileUsed(timecodes_file_);
        return true;
    } catch (agi::fs::FileSystemError const &e) {
        setError(QStringLiteral("Could not read the timecodes file: ")
                 + QString::fromStdString(e.GetMessage()));
    } catch (agi::vfr::Error const &e) {
        setError(QStringLiteral("Failed to parse timecodes file: ")
                 + QString::fromStdString(e.GetMessage()));
    } catch (agi::Exception const &e) {
        setError(QStringLiteral("Failed to load timecodes file: ")
                 + QString::fromStdString(e.GetMessage()));
    } catch (std::exception const &e) {
        setError(QStringLiteral("Failed to load timecodes file: ")
                 + QString::fromUtf8(e.what()));
    } catch (...) {
        setError(QStringLiteral("Failed to load timecodes file"));
    }
    emit timecodesFileRejected(path);
    return false;
}

bool VideoViewModel::saveTimecodesFile(const QString &rawPath) {
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (path.isEmpty()) {
        setError(QStringLiteral("No timecodes file selected"));
        return false;
    }

    int count = has_external_timecodes_ ? timecodeEntryCount(timecodes_file_) : 0;
    if (hasVideo())
        count = std::max(count, frameCount());
    if (count <= 0) {
        setError(QStringLiteral("No timecodes are loaded"));
        return false;
    }

    const agi::vfr::Framerate framerate = hasVideo()
        ? bridge_->FramerateSnapshot()
        : external_timecodes_;
    if (!framerate.IsLoaded()) {
        setError(QStringLiteral("No timecodes are loaded"));
        return false;
    }

    // Same bytes agi::vfr::Framerate::Save() writes, but through QSaveFile so
    // no destructor can throw and a locked target keeps its old contents.
    QByteArray data("# timecode format v2\n");
    for (int frame = 0; frame < count; ++frame) {
        data += QByteArray::number(framerate.TimeAtFrame(frame));
        data += '\n';
    }

    QString error;
    if (!writeFileAtomically(path, data, &error)) {
        setError(error);
        return false;
    }
    resetError();
    emit timecodesFileUsed(absolutePath(path));
    return true;
}

void VideoViewModel::closeTimecodesFile() {
    if (!has_external_timecodes_ && timecodes_file_.isEmpty())
        return;
    has_external_timecodes_ = false;
    timecodes_file_.clear();
    external_timecodes_ = agi::vfr::Framerate{};
    if (hasVideo())
        bridge_->ClearExternalTimecodes();
    rebuildKeyframeData();
    emit timecodesChanged();
}

bool VideoViewModel::loadKeyframesFile(const QString &rawPath) {
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (path.isEmpty()) {
        setError(QStringLiteral("No keyframes file selected"));
        return false;
    }
    const QFileInfo info(path);
    if (!info.isFile()) {
        setError(QStringLiteral("Keyframes file not found: ") + path);
        emit keyframesFileRejected(path);
        return false;
    }

    try {
        auto frames = agi::keyframe::Load(aegisub_qt::ToNativePath(info.absoluteFilePath()));
        external_keyframes_ = std::move(frames);
        has_external_keyframes_ = true;
        keyframes_file_ = absolutePath(path);
        if (hasVideo())
            bridge_->SetExternalKeyframes(external_keyframes_);
        resetError();
        rebuildKeyframeData();
        emit keyframesChanged();
        emit keyframesFileUsed(keyframes_file_);
        return true;
    } catch (agi::fs::FileSystemError const &e) {
        setError(QStringLiteral("Could not read the keyframes file: ")
                 + QString::fromStdString(e.GetMessage()));
    } catch (agi::keyframe::KeyframeFormatParseError const &e) {
        setError(QStringLiteral("Failed to parse keyframes file: ")
                 + QString::fromStdString(e.GetMessage()));
    } catch (agi::keyframe::UnknownKeyframeFormatError const &e) {
        setError(QStringLiteral("Keyframes file in unknown format: ")
                 + QString::fromStdString(e.GetMessage()));
    } catch (agi::Exception const &e) {
        setError(QStringLiteral("Failed to load keyframes file: ")
                 + QString::fromStdString(e.GetMessage()));
    } catch (std::exception const &e) {
        setError(QStringLiteral("Failed to load keyframes file: ")
                 + QString::fromUtf8(e.what()));
    } catch (...) {
        setError(QStringLiteral("Failed to load keyframes file"));
    }
    emit keyframesFileRejected(path);
    return false;
}

bool VideoViewModel::saveKeyframesFile(const QString &rawPath) {
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (path.isEmpty()) {
        setError(QStringLiteral("No keyframes file selected"));
        return false;
    }

    std::vector<int> frames;
    if (has_external_keyframes_)
        frames = external_keyframes_;
    else if (hasVideo())
        frames = bridge_->GetKeyframes();
    if (frames.empty()) {
        setError(QStringLiteral("No keyframes are loaded"));
        return false;
    }

    QByteArray data("# keyframe format v1\nfps 0\n");
    for (int frame : frames) {
        data += QByteArray::number(frame);
        data += '\n';
    }

    QString error;
    if (!writeFileAtomically(path, data, &error)) {
        setError(error);
        return false;
    }
    resetError();
    emit keyframesFileUsed(absolutePath(path));
    return true;
}

void VideoViewModel::closeKeyframesFile() {
    if (!has_external_keyframes_ && keyframes_file_.isEmpty())
        return;
    has_external_keyframes_ = false;
    keyframes_file_.clear();
    external_keyframes_.clear();
    if (hasVideo())
        bridge_->ClearExternalKeyframes();
    rebuildKeyframeData();
    emit keyframesChanged();
}

int VideoViewModel::currentTimeMs() const {
    if (!hasVideo() || current_frame_ < 0)
        return 0;
    return bridge_->TimeAtFrame(current_frame_);
}

QString VideoViewModel::currentTimeText() const {
    return QString::fromStdString(agi::Time(currentTimeMs()).GetAssFormatted());
}

void VideoViewModel::setZoomPercent(int percent) {
    // Fit (0) or an explicit percentage. The original zoom commands step by
    // 12.5%, so values other than the menu presets are legal.
    if (percent < 0 || percent > 1000 || zoom_percent_ == percent)
        return;
    // SetWindowZoom() keeps the pan proportional to the zoom change.
    if (zoom_percent_ > 0 && percent > 0) {
        const qreal factor = qreal(percent) / zoom_percent_;
        pan_x_ *= factor;
        pan_y_ *= factor;
        emit panChanged();
    }
    zoom_percent_ = percent;
    zoom_exact_percent_ = percent;
    emit zoomPercentChanged();
}

void VideoViewModel::zoomStep(int direction) {
    if (!hasVideo() || direction == 0)
        return;
    const qreal base = zoom_percent_ == 0
        ? 100.0
        : (zoom_exact_percent_ > 0.0 ? zoom_exact_percent_ : qreal(zoom_percent_));
    const qreal next = std::clamp(base + direction * 12.5, 12.5, 1000.0);
    const int rounded = int(std::lround(next));
    if (rounded == zoom_percent_ && qFuzzyCompare(next, zoom_exact_percent_))
        return;

    if (zoom_percent_ > 0 && rounded > 0) {
        const qreal factor = qreal(rounded) / zoom_percent_;
        pan_x_ *= factor;
        pan_y_ *= factor;
        emit panChanged();
    }
    zoom_percent_ = rounded;
    zoom_exact_percent_ = next;
    emit zoomPercentChanged();
}

void VideoViewModel::panBy(qreal dx, qreal dy) {
    if (!hasVideo() || (dx == 0.0 && dy == 0.0))
        return;
    pan_x_ += dx;
    pan_y_ += dy;
    emit panChanged();
}

void VideoViewModel::resetPan() {
    if (pan_x_ == 0.0 && pan_y_ == 0.0)
        return;
    pan_x_ = 0.0;
    pan_y_ = 0.0;
    emit panChanged();
}

void VideoViewModel::stepToKeyframe(int direction) {
    if (!hasVideo() || frameCount() <= 0 || direction == 0)
        return;
    stopPlayback();

    if (keyframe_frames_.empty()) {
        seekFrame(direction < 0 ? 0 : frameCount() - 1);
        return;
    }

    if (direction < 0) {
        auto pos = std::lower_bound(keyframe_frames_.begin(), keyframe_frames_.end(),
                                    current_frame_);
        if (pos != keyframe_frames_.begin())
            --pos;
        seekFrame(*pos);
    } else {
        const auto pos = std::lower_bound(keyframe_frames_.begin(), keyframe_frames_.end(),
                                          current_frame_ + 1);
        seekFrame(pos == keyframe_frames_.end() ? frameCount() - 1 : *pos);
    }
}

void VideoViewModel::stepToBoundary(int direction) {
    if (!hasVideo() || !grid_model_ || direction == 0)
        return;
    AssDialogue *line = grid_model_->getActiveDialogue();
    if (!line)
        return;

    stopPlayback();
    const int current = current_frame_;
    if (direction > 0) {
        int target = bridge_->FrameAtTimeStart(line->Start);
        if (target > current) {
            seekFrame(target);
            return;
        }
        target = bridge_->FrameAtTimeEnd(line->End);
        if (target > current) {
            seekFrame(target);
            return;
        }
        const int row = grid_model_->activeRow();
        if (row + 1 >= grid_model_->lineCount())
            return;
        grid_model_->selectSingle(row + 1);
        if (AssDialogue *next = grid_model_->getActiveDialogue(); next && next != line)
            seekFrame(bridge_->FrameAtTimeStart(next->Start));
    } else {
        int target = bridge_->FrameAtTimeEnd(line->End);
        if (target < current) {
            seekFrame(target);
            return;
        }
        target = bridge_->FrameAtTimeStart(line->Start);
        if (target < current) {
            seekFrame(target);
            return;
        }
        const int row = grid_model_->activeRow();
        if (row <= 0)
            return;
        grid_model_->selectSingle(row - 1);
        if (AssDialogue *previous = grid_model_->getActiveDialogue(); previous && previous != line)
            seekFrame(bridge_->FrameAtTimeEnd(previous->End));
    }
}

QString VideoViewModel::defaultSnapshotPath(const QString &) const {
    QString base_dir;
    QString option = QStringLiteral("?video");
    if (config::opt) {
        option = QString::fromStdString(OPT_GET("Path/Screenshot")->GetString());
        if (option.isEmpty())
            option = QStringLiteral("?video");
    }

    if (option.startsWith(QLatin1Char('?'))) {
        QString decoded;
        if (config::path) {
            const auto path = config::path->Decode(option.toStdString());
            decoded = QString::fromStdWString(path.wstring());
        }
        // libaegisub reports an undefined specifier as the filesystem root.
        if (decoded.isEmpty() || decoded == QLatin1String("\\") || decoded == QLatin1String("/"))
            decoded = QDir::homePath();
        if (option.startsWith(QLatin1String("?video")) && !file_path_.isEmpty())
            decoded = QFileInfo(file_path_).absolutePath();
        else if (option.startsWith(QLatin1String("?video")))
            decoded = QDir::homePath();
        base_dir = decoded;
    } else {
        if (QDir::isRelativePath(option) && config::path) {
            const auto user = config::path->Decode("?user");
            base_dir = QDir(QString::fromStdWString(user.wstring())).filePath(option);
        } else {
            base_dir = QDir(option).absolutePath();
        }
    }
    if (base_dir.isEmpty())
        base_dir = QDir::homePath();

    const QString stem = file_path_.isEmpty()
        ? QStringLiteral("dummy")
        : QFileInfo(file_path_).completeBaseName();
    const int frame = current_frame_ < 0 ? 0 : current_frame_;

    QString path;
    for (int session = 1; session < 100000; ++session) {
        path = QDir(base_dir).filePath(QStringLiteral("%1_%2_%3.png")
                                           .arg(stem)
                                           .arg(session, 3, 10, QLatin1Char('0'))
                                           .arg(frame));
        if (!QFileInfo::exists(path))
            break;
    }
    return path;
}

QImage VideoViewModel::imageFromBridge(bool force_opaque) {
    const int width = bridge_->FrameWidth();
    const int height = bridge_->FrameHeight();
    const size_t line_bytes = size_t(width) * 4;
    const auto &data = bridge_->FrameData();
    if (width <= 0 || height <= 0 || data.size() < line_bytes * size_t(height))
        return {};

    // Format_ARGB32 on Windows (little endian) maps straight onto the provider's
    // BGRA8 bytes, so this is a plain row copy; pitch is already width * 4.
    QImage image(width, height, QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    for (int y = 0; y < height; ++y)
        std::memcpy(image.scanLine(y), data.data() + size_t(y) * line_bytes, line_bytes);

    if (force_opaque) {
        // libass' blender writes 0 into the alpha byte of the pixels it touches,
        // while the preview is always opaque; force alpha back to 255.
        auto *pixels = reinterpret_cast<QRgb *>(image.bits());
        const int pixel_count = width * height;
        for (int i = 0; i < pixel_count; ++i)
            pixels[i] |= 0xFF000000u;
    }

    if (bridge_->FrameFlipped())
        image = image.mirrored(false, true);
    return image;
}

QImage VideoViewModel::frameImage(const QString &kind, QString *error) {
    if (!hasVideo() || current_frame_ < 0) {
        if (error)
            *error = QStringLiteral("No video frame is available");
        return {};
    }

    const QString normalized = kind.trimmed().toLower();
    const bool subs_only = normalized == QLatin1String("subs");
    const bool raw = normalized == QLatin1String("raw");
    if (!subs_only && !raw && normalized != QLatin1String("composite")) {
        if (error)
            *error = QStringLiteral("Unknown snapshot kind: ") + kind;
        return {};
    }

    std::string bridge_error;
    bool ok = false;
    if (subs_only)
        ok = bridge_->DecodeSubtitlesOnly(currentTimeMs(), &bridge_error);
    else if (raw)
        ok = bridge_->DecodeFrameRaw(current_frame_, &bridge_error);
    else
        ok = bridge_->DecodeFrame(current_frame_, currentTimeMs(), &bridge_error);

    if (!ok) {
        if (error)
            *error = QString::fromStdString(bridge_error);
        return {};
    }

    QImage image = imageFromBridge(!subs_only);
    if (image.isNull() && error)
        *error = QStringLiteral("The decoded frame has an unexpected size");
    return image;
}

void VideoViewModel::setLastSnapshotPath(const QString &path) {
    if (last_snapshot_path_ == path)
        return;
    last_snapshot_path_ = path;
    emit snapshotChanged();
}

bool VideoViewModel::saveFrameSnapshotToPath(const QString &kind, const QString &rawPath) {
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (path.trimmed().isEmpty()) {
        setError(QStringLiteral("No snapshot path given"));
        return false;
    }

    QString error;
    const QImage image = frameImage(kind, &error);
    if (image.isNull()) {
        setError(error.isEmpty() ? QStringLiteral("Could not decode the frame") : error);
        return false;
    }

    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        setError(QStringLiteral("Could not create the snapshot directory: ") + info.absolutePath());
        return false;
    }

    // Explicit atomic write: QSaveFile must never fall back to writing the
    // target directly, so a failed save keeps the previous bytes.
    QSaveFile file(info.absoluteFilePath());
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(QStringLiteral("Could not open the snapshot file: ") + info.absoluteFilePath());
        return false;
    }
    if (!image.save(&file, "PNG")) {
        file.cancelWriting();
        setError(QStringLiteral("Could not encode the PNG snapshot: ") + info.absoluteFilePath());
        return false;
    }
    if (!file.commit()) {
        setError(QStringLiteral("Could not replace the snapshot file: ") + info.absoluteFilePath());
        return false;
    }

    resetError();
    setLastSnapshotPath(info.absoluteFilePath());
    emit snapshotSaved(last_snapshot_path_);
    return true;
}

bool VideoViewModel::saveFrameSnapshot(const QString &kind) {
    if (!hasVideo()) {
        setError(QStringLiteral("No video is open"));
        return false;
    }
    return saveFrameSnapshotToPath(kind, defaultSnapshotPath(kind));
}

bool VideoViewModel::copyFrameSnapshot(const QString &kind) {
    QString error;
    const QImage image = frameImage(kind, &error);
    if (image.isNull()) {
        setError(error.isEmpty() ? QStringLiteral("Could not decode the frame") : error);
        return false;
    }
    if (QClipboard *clipboard = QGuiApplication::clipboard())
        clipboard->setImage(image);
    resetError();
    return true;
}

bool VideoViewModel::copyCoordinates(qreal x, qreal y) {
    if (!std::isfinite(x) || !std::isfinite(y)) {
        setError(QStringLiteral("The mouse coordinates are not valid"));
        return false;
    }
    const QString text = formatCoordinate(x) + QLatin1Char(',') + formatCoordinate(y);
    if (QClipboard *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
    return true;
}

void VideoViewModel::setAutoSeekToActiveLine(bool enabled) {
    if (config::opt && OPT_GET("Video/Subtitle Sync")->GetBool() != enabled) {
        OPT_SET("Video/Subtitle Sync")->SetBool(enabled);
        aegisub_qt::FlushOptions();
        return;
    }
    if (auto_seek_ == enabled)
        return;

    auto_seek_ = enabled;
    emit autoSeekToActiveLineChanged();

    if (enabled && hasVideo() && !playing_)
        seekToActiveLine();
}

bool VideoViewModel::openVideo(const QUrl &url) {
    if (url.isLocalFile())
        return openLocalPathImpl(aegisub_qt::normalizeLocalFilePath(url), -1, true, true);
    setError(QStringLiteral("Only local files are supported"));
    return false;
}

bool VideoViewModel::openVideoPath(const QString &path) {
    return openLocalPathImpl(path, -1, true, true);
}

bool VideoViewModel::openLocalPath(const QString &path) {
    return openLocalPathImpl(path, -1, false, false);
}

bool VideoViewModel::openLocalPathWithTrack(const QString &path, int trackId) {
    if (trackId < 0) {
        setError(QStringLiteral("No video track selected"));
        return false;
    }
    return openLocalPathImpl(path, trackId, false, true);
}

void VideoViewModel::cancelPendingTrackSelection() {
    pending_track_path_.clear();
}

bool VideoViewModel::openLocalPathImpl(const QString &rawPath, int trackId,
                                       bool allowTrackPicker, bool allowMismatchPrompt) {
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (path.isEmpty()) {
        setError(QStringLiteral("No video path given"));
        return false;
    }

    const QFileInfo info(path);
    if (!info.isFile()) {
        setError(QStringLiteral("Video file not found: ") + path);
        return false;
    }

    ensureFfms2CacheDirectory();

    // Two-phase track selection: probe the container first (cheap, no index),
    // ask QML for a track if there is more than one and the caller is an
    // interactive menu action, then open with the chosen ffms2 track id. The
    // provider therefore never has to ask the user itself (no wx dialog).
    const auto native_path = aegisub_qt::ToNativePath(info.absoluteFilePath());
    std::string probe_error;
    const auto tracks = aegisub_qt::VideoBridge::ProbeVideoTracks(native_path, &probe_error);
    if (tracks.empty() && !probe_error.empty()) {
        setError(QString::fromStdString(probe_error));
        return false;
    }

    int chosen_track = trackId;
    if (chosen_track < 0) {
        if (allowTrackPicker && tracks.size() > 1) {
            pending_track_path_ = info.absoluteFilePath();
            emit trackSelectionRequired(pending_track_path_, QStringLiteral("video"),
                                        tracksToVariantList(tracks));
            return false;
        }
        if (!tracks.empty())
            chosen_track = tracks.front().id;
    }
    pending_track_path_.clear();

    std::string error;
    if (!bridge_->OpenFile(native_path, &error, chosen_track)) {
        setError(QString::fromStdString(error));
        return false;
    }

    file_path_ = info.absoluteFilePath();
    dummy_video_ = false;
    dummy_fps_string_.clear();
    dummy_color_.clear();
    dummy_pattern_ = false;
    onVideoOpened(info.fileName(), allowMismatchPrompt);
    applyProviderAspectRatio();

    if (audio_vm_)
        audio_vm_->updateAudioFromVideo(file_path_, !config::opt || OPT_GET("Video/Open Audio")->GetBool());

    emit fileOpened(file_path_);
    return true;
}

bool VideoViewModel::openDummyVideo(int width, int height, double fps_value, int length) {
    // Preserve the historical quick-open behaviour (used by the command line and
    // by the headless tests): the script resolution is the default and the
    // original dark checkerboard is drawn. A zero/negative fps means "default".
    if (fps_value <= 0.0)
        fps_value = 23.976;
    return openDummyParams(width, height, QString::number(fps_value, 'f', 3), length,
                           31, 31, 31, true, false);
}

bool VideoViewModel::openDummyVideoOptions(int width, int height, const QString &fps,
                                           int length, const QString &color,
                                           bool pattern) {
    const QColor parsed(color);
    if (!parsed.isValid()) {
        setError(QStringLiteral("Invalid dummy video colour: ") + color);
        return false;
    }
    return openDummyParams(width, height, fps.trimmed(), length, parsed.red(), parsed.green(),
                           parsed.blue(), pattern, true);
}

bool VideoViewModel::openDummyParams(int width, int height, QString fps, int length,
                                     int red, int green, int blue, bool pattern, bool persist) {
    int resolved_width = width;
    int resolved_height = height;
    if (resolved_width <= 0 || resolved_height <= 0) {
        if (file_) {
            resolved_width = file_->GetScriptInfoAsInt("PlayResX");
            resolved_height = file_->GetScriptInfoAsInt("PlayResY");
        }
    }
    if (resolved_width <= 0 || resolved_height <= 0) {
        resolved_width = config::opt
            ? int(std::clamp<int64_t>(OPT_GET("Subtitle/Default Resolution/Width")->GetInt(), 1, 16384))
            : 1280;
        resolved_height = config::opt
            ? int(std::clamp<int64_t>(OPT_GET("Subtitle/Default Resolution/Height")->GetInt(), 1, 16384))
            : 720;
    }

    if (fps.isEmpty())
        fps = QStringLiteral("23.976");
    if (length <= 0)
        length = 36000;

    std::string error;
    if (!bridge_->OpenDummy(resolved_width, resolved_height, fps.toStdString(), length,
                            red, green, blue, pattern, &error)) {
        setError(QString::fromStdString(error));
        return false;
    }

    dummy_video_ = true;
    dummy_fps_string_ = fps;
    dummy_color_ = QColor(red, green, blue).name(QColor::HexRgb).toUpper();
    dummy_pattern_ = pattern;
    file_path_.clear();

    if (persist && config::opt) {
        OPT_SET("Video/Dummy/FPS String")->SetString(fps.toStdString());
        OPT_SET("Video/Dummy/Last/Width")->SetInt(resolved_width);
        OPT_SET("Video/Dummy/Last/Height")->SetInt(resolved_height);
        OPT_SET("Video/Dummy/Last/Length")->SetInt(length);
        OPT_SET("Video/Dummy/Pattern")->SetBool(pattern);
        OPT_SET("Colour/Video Dummy/Last Colour")
            ->SetColor(agi::Color(static_cast<unsigned char>(std::clamp(red, 0, 255)),
                                  static_cast<unsigned char>(std::clamp(green, 0, 255)),
                                  static_cast<unsigned char>(std::clamp(blue, 0, 255))));
        // The dialog promises "remember last choice", so persist immediately
        // instead of waiting for application exit.
        aegisub_qt::FlushOptions();
    }

    onVideoOpened(QStringLiteral("Dummy %1x%2 @ %3 fps")
                      .arg(resolved_width)
                      .arg(resolved_height)
                      .arg(dummy_fps_string_));
    // Like the wx frontend, a positive provider DAR selects Custom.
    applyProviderAspectRatio();
    if (audio_vm_)
        audio_vm_->updateAudioFromVideo({}, false);
    emit videoInfoChanged();
    emit videoDetailsChanged();
    return true;
}

QVariantMap VideoViewModel::dummyVideoDefaults() const {
    QVariantMap values;
    if (!config::opt) {
        values.insert(QStringLiteral("fpsString"), QStringLiteral("24000/1001"));
        values.insert(QStringLiteral("width"), 1280);
        values.insert(QStringLiteral("height"), 720);
        values.insert(QStringLiteral("length"), 40000);
        values.insert(QStringLiteral("color"), QStringLiteral("#2FA3FE"));
        values.insert(QStringLiteral("pattern"), false);
        return values;
    }
    values.insert(QStringLiteral("fpsString"),
                  QString::fromStdString(OPT_GET("Video/Dummy/FPS String")->GetString()));
    values.insert(QStringLiteral("width"), int(OPT_GET("Video/Dummy/Last/Width")->GetInt()));
    values.insert(QStringLiteral("height"), int(OPT_GET("Video/Dummy/Last/Height")->GetInt()));
    values.insert(QStringLiteral("length"), int(OPT_GET("Video/Dummy/Last/Length")->GetInt()));
    const auto &color = OPT_GET("Colour/Video Dummy/Last Colour")->GetColor();
    values.insert(QStringLiteral("color"),
                  QColor(color.r, color.g, color.b).name(QColor::HexRgb).toUpper());
    values.insert(QStringLiteral("pattern"), OPT_GET("Video/Dummy/Pattern")->GetBool());
    return values;
}

QString VideoViewModel::dummyDurationText(const QString &fps, int frames) const {
    agi::vfr::Framerate framerate;
    if (frames <= 0 || !DummyVideoProvider::TryParseFramerate(fps.toStdString(), framerate) ||
        !framerate.IsLoaded())
        return QStringLiteral("-");
    return formatAssTimeCm(framerate.TimeAtFrame(frames));
}

QString VideoViewModel::providerName() const {
    if (!hasVideo())
        return QString();
    if (dummy_video_)
        return QStringLiteral("DummyVideoProvider");
    const auto decoder = bridge_->DecoderName();
    return decoder.empty() ? QStringLiteral("FFmpegSource")
                           : QStringLiteral("FFmpegSource (%1)").arg(QString::fromStdString(decoder));
}

QString VideoViewModel::colorSpace() const {
    if (!hasVideo())
        return QString();
    const auto value = bridge_->ColorSpace();
    return value.empty() ? QStringLiteral("None") : QString::fromStdString(value);
}

QString VideoViewModel::realColorSpace() const {
    if (!hasVideo())
        return QString();
    const auto value = bridge_->RealColorSpace();
    return value.empty() ? QStringLiteral("None") : QString::fromStdString(value);
}

QString VideoViewModel::videoDurationText() const {
    if (!hasVideo() || frameCount() <= 0)
        return QStringLiteral("-");
    // TimeAtFrame(frameCount) is the end of the last frame; the bridge clamps
    // frame numbers to the provider range, so query the framerate directly.
    const auto framerate = framerateSnapshot();
    if (!framerate.IsLoaded())
        return QStringLiteral("-");
    return formatAssTimeCm(framerate.TimeAtFrame(frameCount()));
}

QString VideoViewModel::frameRateText() const {
    if (!hasVideo())
        return QStringLiteral("-");
    const auto snapshot = framerateSnapshot();
    const QString rate = QString::number(bridge_->FPS(), 'f', 3);
    if (has_external_timecodes_)
        return QStringLiteral("%1 fps (external timecodes, %2)")
            .arg(rate, snapshot.IsVFR() ? QStringLiteral("VFR") : QStringLiteral("CFR"));
    return QStringLiteral("%1 fps (%2)")
        .arg(rate, snapshot.IsVFR() ? QStringLiteral("VFR") : QStringLiteral("CFR"));
}

QString VideoViewModel::aspectRatioText() const {
    if (!hasVideo())
        return QStringLiteral("-");
    static const char *modes[] = {"Default", "Fullscreen (4:3)", "Widescreen (16:9)",
                                  "Cinematic (2.35)", "Custom"};
    const int mode = std::clamp(aspect_ratio_mode_, 0, 4);
    return QStringLiteral("%1 (%2 native, mode: %3)")
        .arg(displayAspectRatio(), 0, 'f', 3)
        .arg(reducedRatio(videoWidth(), videoHeight()), QLatin1String(modes[mode]));
}

int VideoViewModel::displayWidth() const {
    if (!hasVideo() || videoHeight() <= 0)
        return 0;
    const double sar = double(videoWidth()) / videoHeight();
    const double dar = displayAspectRatio();
    return int(std::lround(videoWidth() * std::max(1.0, dar / sar)));
}

int VideoViewModel::displayHeight() const {
    if (!hasVideo() || videoWidth() <= 0)
        return 0;
    const double sar = double(videoWidth()) / videoHeight();
    const double dar = displayAspectRatio();
    return int(std::lround(videoHeight() * std::max(1.0, sar / dar)));
}

QString VideoViewModel::keyframeSourceText() const {
    if (!hasVideo())
        return QStringLiteral("-");
    if (has_external_keyframes_)
        return QStringLiteral("External (%1 keyframes)").arg(keyframeCount());
    if (keyframeCount() > 0)
        return QStringLiteral("Provider (%1 keyframes)").arg(keyframeCount());
    return QStringLiteral("None");
}

QString VideoViewModel::videoDetailsText() const {
    if (!hasVideo())
        return QStringLiteral("No video open.");
    QString text;
    const auto add = [&text](const QString &label, const QString &value) {
        text += label + QLatin1Char(' ') + value + QLatin1Char('\n');
    };
    add(QStringLiteral("File name:"), videoName());
    add(QStringLiteral("Path:"), filePath().isEmpty() ? QStringLiteral("(Dummy video)") : filePath());
    add(QStringLiteral("Provider:"), providerName());
    add(QStringLiteral("Resolution:"),
        QStringLiteral("%1x%2").arg(videoWidth()).arg(videoHeight()));
    add(QStringLiteral("Display size:"),
        QStringLiteral("%1x%2").arg(displayWidth()).arg(displayHeight()));
    add(QStringLiteral("Aspect ratio:"), aspectRatioText());
    add(QStringLiteral("Frame rate:"), frameRateText());
    add(QStringLiteral("Frames:"), QString::number(frameCount()));
    add(QStringLiteral("Duration:"), videoDurationText());
    add(QStringLiteral("Keyframes:"), keyframeSourceText());
    add(QStringLiteral("Color space:"), colorSpace());
    add(QStringLiteral("Real color space:"), realColorSpace());
    add(QStringLiteral("Timecodes:"), has_external_timecodes_
            ? timecodesFilePath() : QStringLiteral("Built-in"));
    add(QStringLiteral("Keyframes file:"), has_external_keyframes_
            ? keyframesFilePath() : QStringLiteral("Built-in"));
    return text.trimmed();
}

bool VideoViewModel::copyVideoDetails() {
    if (!hasVideo()) {
        setError(QStringLiteral("No video is open"));
        return false;
    }
    if (QClipboard *clipboard = QGuiApplication::clipboard())
        clipboard->setText(videoDetailsText());
    return true;
}

bool VideoViewModel::preferDetached() const {
    return config::opt && OPT_GET("Video/Detached/Enabled")->GetBool();
}

void VideoViewModel::setDetached(bool detached, bool remember) {
    if (detached && !hasVideo()) return;
    if (remember && config::opt)
        OPT_SET("Video/Detached/Enabled")->SetBool(detached);
    if (detached_ == detached) return;
    detached_ = detached;
    emit detachedChanged();
}

bool VideoViewModel::restoreDetachedGeometry(QObject *object, QObject *parent, int panelWidth, int panelHeight) {
    auto *window = qobject_cast<QWindow *>(object);
    auto *owner = qobject_cast<QWindow *>(parent);
    if (!window || !owner) return false;

    const auto x = OPT_GET("Video/Detached/Last/X")->GetInt();
    const auto y = OPT_GET("Video/Detached/Last/Y")->GetInt();
    const auto coordinate = [](int64_t value) {
        return int(std::clamp<int64_t>(value, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
    };
    const QPoint saved(coordinate(x), coordinate(y));
    auto *screen = saved == QPoint(-1, -1) ? nullptr : QGuiApplication::screenAt(saved);
    const bool restorePosition = screen != nullptr;
    if (!screen) screen = owner->screen();
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (!screen) return false;

    const auto workArea = screen->availableGeometry();
    QSize size(panelWidth, panelHeight);
    if (size.isEmpty() && videoWidth() > 0 && videoHeight() > 0)
        size = QSize(videoWidth() + 36, videoHeight() + 72);
    if (size.isEmpty()) size = QSize(400, 300);

    window->setScreen(screen);
    window->create();
    const auto frame = window->frameMargins();
    const auto clientArea = workArea.marginsRemoved(frame);
    if (clientArea.isEmpty()) return false;
    size = size.expandedTo(window->minimumSize()).boundedTo(clientArea.size());
    const QPoint origin = restorePosition ? saved : owner->geometry().center() - QPoint(size.width() / 2, size.height() / 2);
    const QPoint position(
        std::clamp(origin.x(), clientArea.left(), clientArea.right() - size.width() + 1),
        std::clamp(origin.y(), clientArea.top(), clientArea.bottom() - size.height() + 1));

    window->setWindowStates(Qt::WindowNoState);
    window->setGeometry(QRect(position, size));
    OPT_SET("Video/Detached/Last/X")->SetInt(position.x());
    OPT_SET("Video/Detached/Last/Y")->SetInt(position.y());
    return OPT_GET("Video/Detached/Maximized")->GetBool();
}

void VideoViewModel::rememberDetachedGeometry(QObject *object) {
    auto *window = qobject_cast<QWindow *>(object);
    if (!config::opt || !window || !window->isVisible() ||
        window->windowStates().testFlag(Qt::WindowMinimized)) return;

    const bool maximized = window->windowStates().testFlag(Qt::WindowMaximized);
    OPT_SET("Video/Detached/Maximized")->SetBool(maximized);
    if (!maximized) {
        OPT_SET("Video/Detached/Last/X")->SetInt(window->x());
        OPT_SET("Video/Detached/Last/Y")->SetInt(window->y());
    }
}

bool VideoViewModel::detachedWheelZoom(int delta) {
    return wheelZoom(delta, false, true);
}

bool VideoViewModel::wheelZoom(int delta, bool controlDown, bool detachedWindow) {
    if (!hasVideo() || !delta || (config::opt && OPT_GET("Video/Disable Scroll Zoom")->GetBool()))
        return false;
    int direction = delta > 0 ? 1 : -1;
    if (config::opt && OPT_GET("Video/Reverse Zoom")->GetBool())
        direction = -direction;
    const bool defaultToVideo = config::opt && OPT_GET("Video/Default to Video Zoom")->GetBool();
    const bool videoZoomMode = (controlDown != defaultToVideo);
    if (!detachedWindow && !videoZoomMode)
        return false;
    zoomStep(direction);
    return true;
}

void VideoViewModel::closeVideo() {
    // Also stops a synced audio playback (see stopPlayback()).
    stopPlayback();
    subtitle_reload_timer_.stop();
    visual_reload_pending_ = false;

    bridge_->Close();
    resetPan();

    video_name_.clear();
    file_path_.clear();
    dummy_video_ = false;
    dummy_fps_string_.clear();
    dummy_color_.clear();
    dummy_pattern_ = false;
    current_frame_ = -1;
    pending_track_path_.clear();

    // External timecodes/keyframes outlive the video (the wx project keeps
    // them); provider-derived keyframes stay visible as well, matching the
    // original CloseVideo() which does not clear them.
    updateCurrentFrameIsKeyframe();

    // CloseVideo() drops the project's aspect ratio override.
    aspect_ratio_mode_ = 0;
    aspect_ratio_value_ = 0.0;
    storeAspectRatio();
    emit aspectRatioChanged();
    emit videoDetailsChanged();

    emit hasVideoChanged();
    emit videoNameChanged();
    emit videoInfoChanged();
    emit currentFrameChanged();
    emit videoDetailsChanged();
    current_image_ = {};
    emit frameReady(current_image_);
}

void VideoViewModel::seekFrame(int frame) {
    if (!hasVideo())
        return;

    // A manual seek stops the transport on both sides of an A/V sync; a half
    // stopped pair (video paused while the audio still runs) must not happen.
    if (playing_)
        stopPlayback();

    const int last = frameCount() - 1;
    const int target = std::clamp(frame, 0, last);

    setCurrentFrame(target, true);
}

void VideoViewModel::stepFrame(int delta) {
    if (!hasVideo())
        return;

    stopPlayback();
    seekFrame(current_frame_ + delta);
    if (bridge_) {
        const int start_ms = std::max(0, bridge_->TimeAtFrame(current_frame_));
        int end_ms = current_frame_ + 1 < frameCount()
            ? bridge_->TimeAtFrame(current_frame_ + 1)
            : start_ms + 40;
        if (end_ms <= start_ms)
            end_ms = start_ms + 40;
        emit frameStepped(start_ms, end_ms);
    }
}

void VideoViewModel::stepFrameLarge(int direction) {
    const int count = frameCount();
    if (direction == 0 || count <= 0)
        return;

    const qint64 configured = config::opt ? OPT_GET("Video/Slider/Fast Jump Step")->GetInt() : 10;
    const qint64 step = std::clamp<qint64>(configured, 1, 1000);
    const qint64 target = qint64(current_frame_) + (direction < 0 ? -step : step);
    seekFrame(int(std::clamp<qint64>(target, 0, count - 1)));
}

void VideoViewModel::seekToTimeMs(int ms) {
    if (!hasVideo())
        return;
    seekFrame(bridge_->FrameAtTime(ms));
}

bool VideoViewModel::jumpTo(const QString &value) {
    if (!hasVideo() || frameCount() <= 0)
        return false;

    const QString input = value.trimmed();
    static const QRegularExpression framePattern(QStringLiteral("\\A[0-9]+\\z"));
    if (framePattern.match(input).hasMatch()) {
        bool ok = false;
        const int frame = input.toInt(&ok);
        if (!ok || frame >= frameCount())
            return false;
        seekFrame(frame);
        return true;
    }

    static const QRegularExpression timePattern(
        QStringLiteral("\\A([0-9]+):([0-5][0-9]):([0-5][0-9])\\.([0-9]{2})\\z"));
    const auto match = timePattern.match(input);
    if (!match.hasMatch())
        return false;

    bool ok = false;
    const int hours = match.captured(1).toInt(&ok);
    if (!ok)
        return false;
    const qint64 ms = hours * 3600000LL + match.captured(2).toInt() * 60000LL
        + match.captured(3).toInt() * 1000LL + match.captured(4).toInt() * 10LL;
    if (ms > std::numeric_limits<int>::max())
        return false;
    const int frame = bridge_->FrameAtTime(int(ms));
    if (frame < 0 || frame >= frameCount())
        return false;
    seekFrame(frame);
    return true;
}

void VideoViewModel::seekToActiveLine() {
    if (!hasVideo())
        return;

    const int start_ms = activeLineStartMs();
    if (start_ms < 0)
        return;

    // START semantics: land on the first frame on which the line is visible.
    seekFrame(bridge_->FrameAtTimeStart(start_ms));
}

void VideoViewModel::seekToActiveLineEnd() {
    if (!hasVideo() || !grid_model_)
        return;
    if (const auto *line = grid_model_->getActiveDialogue())
        seekFrame(bridge_->FrameAtTimeEnd(line->End));
}

void VideoViewModel::togglePlay() {
    if (!hasVideo())
        return;

    if (playing_) {
        stopPlayback();
        return;
    }

    if (current_frame_ >= frameCount() - 1)
        seekFrame(0);

    startPlayback(currentTimeMs());
}

void VideoViewModel::playActiveLine() {
    const auto *line = grid_model_ ? grid_model_->getActiveDialogue() : nullptr;
    if (!hasVideo() || !line)
        return;

    const bool primed = audio_vm_ && audio_vm_->hasPendingTimingFor(line);
    const int startMs = std::max(0, primed ? audio_vm_->activeStartMs() : int(line->Start));
    const int endMs = primed ? audio_vm_->activeEndMs() : int(line->End);
    seekToActiveLine();
    if (endMs <= startMs)
        return;
    const int last = std::max(0, frameCount() - 1);
    const int startFrame = std::clamp(bridge_->FrameAtTimeStart(startMs), 0, last);
    const int endFrame = std::clamp(bridge_->FrameAtTimeEnd(endMs), 0, last);
    if (endMs > currentTimeMs() || endFrame >= startFrame)
        startPlayback(startMs, endMs);
}

void VideoViewModel::startPlayback(int startMs, int endMs) {
    // Prefer the audio clock: when an audio track is open, start it at the
    // current video position and let its playback position drive the frames.
    // Long playbacks then cannot drift apart (wall-clock + decode jitter would
    // accumulate on the video side).
    playback_end_ms_ = endMs;
    audio_sync_ = audio_vm_ && audio_vm_->hasAudio() && (endMs < 0
        ? audio_vm_->playFrom(startMs, false)
        : (startMs < audio_vm_->durationMs() && audio_vm_->playRangeMs(startMs, endMs, false)));

    playing_ = true;
    playback_start_ms_ = startMs;
    playback_elapsed_.start();

    const double frames_per_second = fps() > 0.0 ? fps() : 24.0;
    playback_timer_.start(std::max(1, int(1000.0 / frames_per_second + 0.5)));
    emit isPlayingChanged();
}

void VideoViewModel::setAudioViewModel(AudioViewModel *audio) {
    if (audio_vm_ == audio)
        return;

    if (audio_vm_)
        disconnect(audio_vm_, nullptr, this, nullptr);

    audio_vm_ = audio;
    if (!audio_vm_)
        return;

    connect(audio_vm_, &AudioViewModel::audioChanged,
            this, &VideoViewModel::onAudioAvailabilityChanged);
    connect(audio_vm_, &AudioViewModel::linePlaybackStarted,
            this, &VideoViewModel::onAudioLinePlaybackStarted);
    connect(audio_vm_, &AudioViewModel::playbackTimeChanged,
            this, &VideoViewModel::onAudioPlaybackTimeChanged);
    connect(audio_vm_, &AudioViewModel::playingChanged,
            this, &VideoViewModel::onAudioPlayingChanged);
    connect(audio_vm_, &AudioViewModel::playheadSeeked,
            this, &VideoViewModel::onAudioPlayheadSeeked);
    connect(audio_vm_, &AudioViewModel::activeLineTimingPrimed,
            this, &VideoViewModel::onAudioActiveLinePrimed);
}

void VideoViewModel::setResampleViewModel(ResampleViewModel *resample) {
    resample_vm_ = resample;
}

bool VideoViewModel::setScriptResolutionToVideo() {
    if (!file_ || !hasVideo() || videoWidth() <= 0 || videoHeight() <= 0)
        return false;
    const int vx = videoWidth();
    const int vy = videoHeight();
    const int lx = displayWidth() > 0 ? displayWidth() : vx;
    const int ly = displayHeight() > 0 ? displayHeight() : vy;
    if (file_->GetScriptInfoAsInt("PlayResX") == vx &&
        file_->GetScriptInfoAsInt("PlayResY") == vy &&
        file_->GetScriptInfoAsInt("LayoutResX") == lx &&
        file_->GetScriptInfoAsInt("LayoutResY") == ly)
        return true;
    file_->SetScriptInfo("PlayResX", std::to_string(vx));
    file_->SetScriptInfo("PlayResY", std::to_string(vy));
    file_->SetScriptInfo("LayoutResX", std::to_string(lx));
    file_->SetScriptInfo("LayoutResY", std::to_string(ly));
    aegisub_qt::commit(file_, "change script resolution", AssFile::COMMIT_SCRIPTINFO);
    reloadSubtitlesAndRedraw();
    return true;
}

bool VideoViewModel::setLayoutResolutionToVideo() {
    if (!file_ || !hasVideo() || videoWidth() <= 0 || videoHeight() <= 0)
        return false;
    const int lx = displayWidth() > 0 ? displayWidth() : videoWidth();
    const int ly = displayHeight() > 0 ? displayHeight() : videoHeight();
    if (file_->GetScriptInfoAsInt("LayoutResX") == lx &&
        file_->GetScriptInfoAsInt("LayoutResY") == ly)
        return true;
    file_->SetScriptInfo("LayoutResX", std::to_string(lx));
    file_->SetScriptInfo("LayoutResY", std::to_string(ly));
    aegisub_qt::commit(file_, "set layout resolution from video", AssFile::COMMIT_SCRIPTINFO);
    reloadSubtitlesAndRedraw();
    return true;
}

bool VideoViewModel::setLayoutResolutionToScript() {
    if (!file_)
        return false;
    const int sx = file_->GetScriptInfoAsInt("PlayResX");
    const int sy = file_->GetScriptInfoAsInt("PlayResY");
    if (sx <= 0 || sy <= 0)
        return setLayoutResolutionToVideo();
    if (file_->GetScriptInfoAsInt("LayoutResX") == sx &&
        file_->GetScriptInfoAsInt("LayoutResY") == sy)
        return true;
    file_->SetScriptInfo("LayoutResX", std::to_string(sx));
    file_->SetScriptInfo("LayoutResY", std::to_string(sy));
    aegisub_qt::commit(file_, "set layout resolution", AssFile::COMMIT_SCRIPTINFO);
    if (hasVideo())
        reloadSubtitlesAndRedraw();
    return true;
}

bool VideoViewModel::resampleScriptToVideo(int arMode) {
    if (!resample_vm_ || !hasVideo() || videoWidth() <= 0 || videoHeight() <= 0)
        return false;
    const int clampedMode = std::clamp(arMode, 0, 2);
    const bool ok = resample_vm_->applyWithArMode(videoWidth(), videoHeight(), clampedMode);
    if (ok)
        reloadSubtitlesAndRedraw();
    return ok;
}

int VideoViewModel::lastResolutionMismatchChoice() const {
    if (!config::opt)
        return 2;
    return std::clamp<int>(int(OPT_GET("Video/Last Script Resolution Mismatch Choice")->GetInt()), 1, 4);
}

void VideoViewModel::setLastResolutionMismatchChoice(int choice) {
    if (!config::opt)
        return;
    const int clamped = std::clamp(choice, 1, 4);
    OPT_SET("Video/Last Script Resolution Mismatch Choice")->SetInt(clamped);
    QString err;
    aegisub_qt::FlushOptions(&err);
}

int VideoViewModel::frameAtTimeMs(int ms, bool end) const {
    if (!hasVideo())
        return 0;
    return end ? bridge_->FrameAtTimeEnd(ms) : bridge_->FrameAtTimeStart(ms);
}

int VideoViewModel::timeAtFrameMs(int frame, bool end) const {
    if (!hasVideo())
        return 0;
    return end ? bridge_->TimeAtFrameEnd(frame) : bridge_->TimeAtFrameStart(frame);
}

void VideoViewModel::handleDocumentReload() {
    if (!hasVideo())
        return;
    reloadSubtitlesAndRedraw();
}

void VideoViewModel::syncScriptResolution(bool allowPrompt,
                                          bool *emitMismatch, int *mismatchSx, int *mismatchSy) {
    if (!file_ || !config::opt || videoWidth() <= 0 || videoHeight() <= 0)
        return;

    const int sx = file_->GetScriptInfoAsInt("PlayResX");
    const int sy = file_->GetScriptInfoAsInt("PlayResY");
    const int lx = file_->GetScriptInfoAsInt("LayoutResX");
    const int ly = file_->GetScriptInfoAsInt("LayoutResY");
    const int vx = videoWidth();
    const int vy = videoHeight();
    const double video_sar = double(vx) / vy;
    const double provider_dar = bridge_->ProviderAspectRatio();
    const double video_dar = provider_dar > 0.0 ? std::clamp(provider_dar, 0.5, 5.0) : video_sar;
    const int lvx = int(std::lround(vx * std::max(1.0, video_dar / video_sar)));
    const int lvy = int(std::lround(vy * std::max(1.0, video_sar / video_dar)));

    // Upstream src/dialog_video_properties.cpp: if script resolution is unset,
    // always populate it from the opened video (including dummy video) and
    // keep LayoutResX/Y aligned so saved files never trigger "LayoutRes not set".
    if (sx <= 0 && sy <= 0) {
        file_->SetScriptInfo("PlayResX", std::to_string(vx));
        file_->SetScriptInfo("PlayResY", std::to_string(vy));
        if (lx <= 0) file_->SetScriptInfo("LayoutResX", std::to_string(lvx));
        if (ly <= 0) file_->SetScriptInfo("LayoutResY", std::to_string(lvy));
        aegisub_qt::commit(file_, "set script resolution from video", AssFile::COMMIT_SCRIPTINFO);
        return;
    }
    if (sx <= 0 || sy <= 0) {
        if (sx <= 0) file_->SetScriptInfo("PlayResX", std::to_string(vx));
        if (sy <= 0) file_->SetScriptInfo("PlayResY", std::to_string(vy));
        if (lx <= 0) file_->SetScriptInfo("LayoutResX", std::to_string(lvx));
        if (ly <= 0) file_->SetScriptInfo("LayoutResY", std::to_string(lvy));
        aegisub_qt::commit(file_, "set script resolution from video", AssFile::COMMIT_SCRIPTINFO);
        return;
    }

    // Match upstream ShouldSetVideoProperties(): dummy video does not alter an
    // existing script resolution or prompt about mismatches.
    if (dummy_video_ || file_path_.isEmpty())
        return;

    const int mode = std::clamp<int>(int(OPT_GET("Video/Script Resolution Mismatch")->GetInt()), 0, 3);
    if (!(sx % vx == 0 && sy % vy == 0)) {
        const double script_ar = double(sx) / sy;
        const bool ar_changed = std::abs(script_ar - video_sar) / video_sar > .01;
        if (mode == 2) {
            file_->SetScriptInfo("PlayResX", std::to_string(vx));
            file_->SetScriptInfo("PlayResY", std::to_string(vy));
            file_->SetScriptInfo("LayoutResX", std::to_string(lvx));
            file_->SetScriptInfo("LayoutResY", std::to_string(lvy));
            aegisub_qt::commit(file_, "change script resolution", AssFile::COMMIT_SCRIPTINFO);
        } else if (mode == 3 && (!ar_changed || !allowPrompt) && resample_vm_) {
            resample_vm_->apply(QString::number(vx), QString::number(vy));
        } else if ((mode == 1 || (mode == 3 && ar_changed)) && allowPrompt) {
            if (emitMismatch) *emitMismatch = true;
            if (mismatchSx) *mismatchSx = sx;
            if (mismatchSy) *mismatchSy = sy;
        }
        return;
    }

    // Script PlayRes matches (or is an integer multiple of) the video, but
    // LayoutResX/Y are missing (legacy ASS): under Always Set / Always Resample
    // populate LayoutRes immediately; under Ask / Never keep the open document
    // clean and non-blocking until save, when DocumentViewModel::saveToPath()
    // persists the effective layout resolution unless explicitly cleared.
    if ((lx <= 0 || ly <= 0) && (mode == 2 || mode == 3)) {
        if (lx <= 0) file_->SetScriptInfo("LayoutResX", std::to_string(lvx));
        if (ly <= 0) file_->SetScriptInfo("LayoutResY", std::to_string(lvy));
        aegisub_qt::commit(file_, "set layout resolution from video", AssFile::COMMIT_SCRIPTINFO);
    }
}

void VideoViewModel::onVideoOpened(const QString &name, bool allowMismatchPrompt) {
    video_name_ = name;
    resetError();
    resetPan();

    // Video/Default Zoom is a 12.5% step index in the original dialog. The wx
    // default (index 7, "100%") is mapped to Qt's Fit mode so opening a video
    // never renders it at native size and crops it in a smaller panel. Other
    // explicit steps still apply native 12.5%-300% zoom.
    if (config::opt) {
        const int default_zoom = std::clamp<int>(int(OPT_GET("Video/Default Zoom")->GetInt()), 0, 23);
        if (default_zoom == 7)
            setZoomPercent(0);
        else
            setZoomPercent(int(std::lround((default_zoom + 1) * 12.5)));
    }

    stopPlayback();
    current_frame_ = -1;
    pending_track_path_.clear();

    bool check_mismatch = false;
    int mismatch_sx = 0;
    int mismatch_sy = 0;
    syncScriptResolution(allowMismatchPrompt,
                         &check_mismatch, &mismatch_sx, &mismatch_sy);
    subtitle_reload_timer_.stop();
    visual_reload_pending_ = false;
    loadSubtitleTrack();

    // Opening a video resets both external overrides (the wx project drops the
    // timecodes/keyframes file associations at the same point).
    clearTimecodesOverride();
    clearKeyframesOverride();
    rebuildKeyframes();

    emit hasVideoChanged();
    emit videoNameChanged();
    emit videoInfoChanged();
    emit currentFrameChanged();

    // Open on the active line (like the wxWidgets frontend's auto-seek), or on
    // the first frame when no line is selected.
    const int start_ms = auto_seek_ ? activeLineStartMs() : -1;
    if (start_ms >= 0)
        seekFrame(bridge_->FrameAtTimeStart(start_ms));
    else
        seekFrame(0);

    if (check_mismatch)
        emit resolutionMismatchDetected(mismatch_sx, mismatch_sy, videoWidth(), videoHeight());
}

void VideoViewModel::setCurrentFrame(int frame, bool redraw) {
    if (current_frame_ == frame) {
        if (redraw)
            renderCurrentFrame();
        return;
    }

    current_frame_ = frame;
    updateCurrentFrameIsKeyframe();
    emit currentFrameChanged();

    if (redraw)
        renderCurrentFrame();
}

QVariantList VideoViewModel::keyframeTimesMs() const {
    QVariantList list;
    list.reserve(int(keyframe_times_ms_.size()));
    for (int ms : keyframe_times_ms_)
        list.append(ms);
    return list;
}

QVariantList VideoViewModel::keyframeFrames() const {
    QVariantList list;
    list.reserve(int(keyframe_frames_.size()));
    for (int frame : keyframe_frames_)
        list.append(frame);
    return list;
}

int VideoViewModel::keyframeCount() const {
    return int(keyframe_times_ms_.size());
}

bool VideoViewModel::currentFrameIsKeyframe() const { return current_frame_is_keyframe_; }

std::vector<int> const &VideoViewModel::keyframeTimesMsVector() const {
    return keyframe_times_ms_;
}

void VideoViewModel::rebuildKeyframes() { rebuildKeyframeData(); }

void VideoViewModel::rebuildKeyframeData() {
    keyframe_frames_.clear();
    keyframe_times_ms_.clear();

    if (hasVideo()) {
        keyframe_frames_ = bridge_->GetEffectiveKeyframeFrames();
        keyframe_times_ms_ = bridge_->GetKeyframeTimesMs();
    } else if (has_external_keyframes_) {
        // No provider to clamp against; keep the file's frames sorted/unique.
        keyframe_frames_ = external_keyframes_;
        std::sort(keyframe_frames_.begin(), keyframe_frames_.end());
        keyframe_frames_.erase(std::unique(keyframe_frames_.begin(), keyframe_frames_.end()),
                               keyframe_frames_.end());
        if (has_external_timecodes_ && external_timecodes_.IsLoaded()) {
            for (int frame : keyframe_frames_) {
                const int ms = std::max(0, external_timecodes_.TimeAtFrame(frame, agi::vfr::START));
                if (!keyframe_times_ms_.empty() && ms <= keyframe_times_ms_.back())
                    continue;
                keyframe_times_ms_.push_back(ms);
            }
        }
    }

    emit keyframeTimesChanged();
    emit videoDetailsChanged();
    updateCurrentFrameIsKeyframe();
}

void VideoViewModel::updateCurrentFrameIsKeyframe() {
    bool is_keyframe = false;
    if (hasVideo() && current_frame_ >= 0 && !keyframe_frames_.empty()) {
        // Query the raw 0-based frame list: the millisecond projection is not
        // injective (VFR can map two frames to the same ms) and clamps the
        // first frame's negative START time to 0.
        is_keyframe = std::binary_search(keyframe_frames_.begin(), keyframe_frames_.end(),
                                         current_frame_);
    }

    if (is_keyframe == current_frame_is_keyframe_)
        return;
    current_frame_is_keyframe_ = is_keyframe;
    emit currentFrameIsKeyframeChanged();
}

void VideoViewModel::renderCurrentFrame() {
    if (!hasVideo() || current_frame_ < 0)
        return;

    std::string error;
    if (!bridge_->DecodeFrame(current_frame_, currentTimeMs(), &error)) {
        setError(QString::fromStdString(error));
        return;
    }

    QImage image = imageFromBridge(true);
    if (image.isNull()) {
        setError(QStringLiteral("The decoded frame has an unexpected size"));
        return;
    }

    current_image_ = std::move(image);
    emit frameReady(current_image_);
}

void VideoViewModel::setError(const QString &message) {
    if (last_error_ == message)
        return;
    last_error_ = message;
    LOG_E("qt/video") << message.toStdString();
    emit lastErrorChanged();
}

void VideoViewModel::resetError() {
    if (last_error_.isEmpty())
        return;
    last_error_.clear();
    emit lastErrorChanged();
}

void VideoViewModel::stopPlayback() {
    if (!playing_)
        return;

    playing_ = false;
    playback_end_ms_ = -1;
    playback_timer_.stop();
    // A synced audio playback belongs to this transport: stop it as well so the
    // sound never keeps going while the picture is paused/stopped.
    if (audio_sync_ && audio_vm_)
        audio_vm_->stop();
    audio_sync_ = false;
    emit isPlayingChanged();
}

void VideoViewModel::onPlaybackTick() {
    if (!playing_ || !hasVideo())
        return;

    const int last = frameCount() - 1;
    int target_ms = 0;

    if (audio_sync_ && audio_vm_) {
        // The audio player is the master clock. If it stopped on its own (end of
        // the stream, Play Line, Close Audio) the video stops where it is.
        target_ms = audio_vm_->playbackTimeMs();
        if (!audio_vm_->isPlaying() && (playback_end_ms_ < 0 || target_ms < playback_end_ms_)) {
            if (playback_end_ms_ < 0 || target_ms < audio_vm_->durationMs()) {
                stopPlayback();
                return;
            }
            // A shorter audio track exhausted its samples before the line ended.
            audio_sync_ = false;
            playback_start_ms_ = target_ms;
            playback_elapsed_.restart();
        }
    } else {
        // Wall-clock driven: a late timer tick skips a frame instead of slowing
        // the video down.
        target_ms = playback_start_ms_ + int(playback_elapsed_.elapsed());
    }

    if (playback_end_ms_ >= 0 && target_ms >= playback_end_ms_) {
        setCurrentFrame(std::clamp(bridge_->FrameAtTimeEnd(playback_end_ms_), 0, last), true);
        stopPlayback();
        return;
    }
    const int frame = bridge_->FrameAtTime(target_ms);

    if (frame > last || (frame == last && playback_end_ms_ < 0)) {
        setCurrentFrame(last, true);
        stopPlayback();
        return;
    }

    if (playback_end_ms_ < 0 || frame > current_frame_)
        setCurrentFrame(frame, true);
}

void VideoViewModel::onAudioAvailabilityChanged() {
    // Close Audio while a synced playback is running: there is no clock left to
    // follow, so stop cleanly instead of switching clocks mid-playback.
    if (playing_ && audio_sync_ && (!audio_vm_ || !audio_vm_->hasAudio()))
        stopPlayback();
}

void VideoViewModel::onAudioLinePlaybackStarted() {
    // Play Line takes over the audio device: pause the video transport instead
    // of letting the two fight over it.
    if (playing_)
        stopPlayback();
}

void VideoViewModel::onAudioPlaybackTimeChanged() {
    if (!hasVideo() || playing_ || !audio_vm_ || !audio_vm_->isPlaying() ||
        !audio_vm_->syncsVideoOnPlayback())
        return;

    const int last = frameCount() - 1;
    if (last < 0)
        return;

    const int target_ms = audio_vm_->playbackTimeMs();
    const int start_ms = audio_vm_->playbackStartMs();
    const int end_ms = audio_vm_->playbackEndMs();
    int frame = 0;
    if (audio_vm_->isPlayingSelection() && end_ms > start_ms && target_ms >= end_ms) {
        frame = std::clamp(bridge_->FrameAtTimeEnd(end_ms), 0, last);
    } else if (audio_vm_->isPlayingSelection() && target_ms <= start_ms) {
        frame = std::clamp(bridge_->FrameAtTimeStart(start_ms), 0, last);
    } else {
        frame = std::clamp(bridge_->FrameAtTime(target_ms), 0, last);
        if (audio_vm_->isPlayingSelection() && end_ms > start_ms) {
            const int min_frame = std::clamp(bridge_->FrameAtTimeStart(start_ms), 0, last);
            const int max_frame = std::clamp(bridge_->FrameAtTimeEnd(end_ms), 0, last);
            if (min_frame <= max_frame)
                frame = std::clamp(frame, min_frame, max_frame);
        }
    }

    if (frame != current_frame_)
        setCurrentFrame(frame, true);
}

void VideoViewModel::onAudioPlayingChanged() {
    if (!hasVideo() || playing_ || !audio_vm_ || !audio_vm_->syncsVideoOnPlayback())
        return;

    const int last = frameCount() - 1;
    if (last < 0)
        return;

    if (audio_vm_->isPlaying()) {
        const int start_ms = audio_vm_->playbackStartMs();
        const int frame = audio_vm_->isPlayingSelection()
            ? std::clamp(bridge_->FrameAtTimeStart(start_ms), 0, last)
            : std::clamp(bridge_->FrameAtTime(start_ms), 0, last);
        if (frame != current_frame_)
            setCurrentFrame(frame, true);
        return;
    }

    const int end_ms = audio_vm_->playbackEndMs();
    const int target_ms = audio_vm_->playbackTimeMs();
    const int frame = (audio_vm_->isPlayingSelection() && audio_vm_->playbackFinishedNaturally() && end_ms > 0)
        ? std::clamp(bridge_->FrameAtTimeEnd(end_ms), 0, last)
        : std::clamp(bridge_->FrameAtTime(target_ms), 0, last);
    if (frame != current_frame_)
        setCurrentFrame(frame, true);
}

void VideoViewModel::onAudioPlayheadSeeked(int ms) {
    if (!hasVideo() || frameCount() <= 0)
        return;
    if (playing_)
        stopPlayback();
    const int target = std::clamp(bridge_->FrameAtTime(ms), 0, frameCount() - 1);
    if (target != current_frame_)
        setCurrentFrame(target, true);
}

void VideoViewModel::onAudioActiveLinePrimed() {
    if (!hasVideo() || !auto_seek_ || playing_)
        return;
    seekToActiveLine();
}

int VideoViewModel::activeLineStartMs() const {
    if (!grid_model_)
        return -1;

    const AssDialogue *line = grid_model_->getActiveDialogue();
    if (!line)
        return -1;

    const int start = static_cast<int>(line->Start);
    const int end = static_cast<int>(line->End);
    if (start > 0 || end > 0)
        return start;

    if (audio_vm_ && audio_vm_->hasPendingTimingFor(line))
        return audio_vm_->activeStartMs();

    return -1;
}

void VideoViewModel::onFileCommitted(int, const AssDialogue *) {
    if (!hasVideo())
        return;
    scheduleSubtitleReload();
}

void VideoViewModel::onRestored() {
    if (!hasVideo())
        return;

    // Undo/redo swaps the whole AssFile and other listeners rebuild their
    // indices after us; defer one event loop iteration before touching it.
    QTimer::singleShot(0, this, [this] {
        if (hasVideo())
            reloadSubtitlesAndRedraw();
    });
}

void VideoViewModel::onActiveRowChanged() {
    if (!hasVideo() || !auto_seek_ || playing_)
        return;
    seekToActiveLine();
}

void VideoViewModel::scheduleSubtitleReload() {
    // EditBox commits once per typed character; do not delay pending visual edits.
    if (!visual_reload_pending_)
        subtitle_reload_timer_.start(100);
}

void VideoViewModel::scheduleVisualSubtitleRefresh() {
    if (!hasVideo() || visual_reload_pending_)
        return;
    visual_reload_pending_ = true;
    subtitle_reload_timer_.start(16);
}

void VideoViewModel::flushVisualSubtitleRefresh() {
    if (visual_reload_pending_)
        reloadSubtitlesAndRedraw();
}

QSize VideoViewModel::scriptResolution() const {
    const int x = file_ ? file_->GetScriptInfoAsInt("PlayResX") : 0;
    const int y = file_ ? file_->GetScriptInfoAsInt("PlayResY") : 0;
    return {x > 0 ? x : (videoWidth() > 0 ? videoWidth() : 384),
            y > 0 ? y : (videoHeight() > 0 ? videoHeight() : 288)};
}

void VideoViewModel::loadSubtitleTrack() {
    if (!file_)
        return;
    const bool missing_x = file_->GetScriptInfoAsInt("PlayResX") <= 0;
    const bool missing_y = file_->GetScriptInfoAsInt("PlayResY") <= 0;
    if (!missing_x && !missing_y) {
        bridge_->LoadSubtitles(file_);
        return;
    }
    // Keep the libass preview and overlay in the same script space without
    // writing missing headers into the editable document or its undo history.
    const auto res = scriptResolution();
    AssFile preview(*file_);
    if (missing_x)
        preview.SetScriptInfo("PlayResX", std::to_string(res.width()));
    if (missing_y)
        preview.SetScriptInfo("PlayResY", std::to_string(res.height()));
    bridge_->LoadSubtitles(&preview);
}

void VideoViewModel::reloadSubtitlesAndRedraw() {
    subtitle_reload_timer_.stop();
    visual_reload_pending_ = false;
    if (!hasVideo() || !file_)
        return;
    loadSubtitleTrack();
    renderCurrentFrame();
}
