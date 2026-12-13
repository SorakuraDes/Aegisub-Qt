#pragma once

// agi::signal (pulled in by ass_file.h) has a member named `slots`, which Qt's
// `#define slots` would mangle; parse libaegisub before any Qt header. See
// undo_manager.h.
#include <libaegisub/signal.h>

#include "audio_bridge.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <cstdint>
#include <vector>

class AssDialogue;
class AssFile;
class SubtitleGridModel;
class UndoManager;

/// View model for the M2b audio waveform panel.
///
/// Owns an aegisub_qt::AudioBridge (ffms2 audio decode + XAudio2 playback) and
/// exposes the waveform viewport state plus the timing-commit operation to QML.
/// The waveform is painted by AudioWaveformItem, which asks this class for
/// min/max peaks and maps x coordinates to milliseconds.
class AudioViewModel final : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool spectrumMode READ spectrumMode WRITE setSpectrumMode NOTIFY spectrumModeChanged)
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY audioChanged)
    Q_PROPERTY(QString audioName READ audioName NOTIFY audioChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY audioChanged)
    Q_PROPERTY(bool isAudioFromVideo READ isAudioFromVideo NOTIFY audioChanged)
    Q_PROPERTY(int durationMs READ durationMs NOTIFY audioChanged)
    Q_PROPERTY(int sampleRate READ sampleRate NOTIFY audioChanged)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY playingChanged)
    Q_PROPERTY(int playbackTimeMs READ playbackTimeMs NOTIFY playbackTimeChanged)
    /// Range of the current playback in milliseconds (start inclusive, end
    /// exclusive), exposed for the numpad audition commands and tests.
    Q_PROPERTY(int playbackStartMs READ playbackStartMs NOTIFY playingChanged)
    Q_PROPERTY(int playbackEndMs READ playbackEndMs NOTIFY playingChanged)
    Q_PROPERTY(bool followPlayhead READ followPlayhead WRITE setFollowPlayhead
                   NOTIFY followPlayheadChanged)
    Q_PROPERTY(bool autoCommit READ autoCommit WRITE setAutoCommit
                   NOTIFY autoCommitChanged)
    Q_PROPERTY(bool nextLineOnCommit READ nextLineOnCommit WRITE setNextLineOnCommit
                   NOTIFY nextLineOnCommitChanged)
    Q_PROPERTY(double zoomPxPerSec READ zoomPxPerSec NOTIFY viewChanged)
    Q_PROPERTY(int viewStartMs READ viewStartMs NOTIFY viewChanged)
    Q_PROPERTY(int activeStartMs READ activeStartMs NOTIFY activeTimesChanged)
    Q_PROPERTY(int activeEndMs READ activeEndMs NOTIFY activeTimesChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(int volumePercent READ volumePercent WRITE setVolumePercent NOTIFY volumeChanged)
    Q_PROPERTY(int verticalZoom READ verticalZoom WRITE setVerticalZoom NOTIFY verticalZoomChanged)
    Q_PROPERTY(double amplitudeScale READ amplitudeScale NOTIFY verticalZoomChanged)
    Q_PROPERTY(bool linkVerticalZoom READ linkVerticalZoom WRITE setLinkVerticalZoom
                   NOTIFY linkVerticalZoomChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    /// "XAudio2" or the reason the wall-clock silent fallback is active.
    Q_PROPERTY(QString playerStatus READ playerStatus NOTIFY playerStatusChanged)
    /// Display-ready description of the selected track ("Track 2 — pcm_s16le");
    /// empty for single-track files and the synthetic dummy audio.
    Q_PROPERTY(QString trackLabel READ trackLabel NOTIFY audioChanged)
    /// Snap waveform Start/End edits to the nearest video keyframe.
    Q_PROPERTY(bool snapToKeyframes READ snapToKeyframes WRITE setSnapToKeyframes
                   NOTIFY snapToKeyframesChanged)
    /// Number of keyframe times received from the video view model.
    Q_PROPERTY(int keyframeCount READ keyframeCount NOTIFY keyframeTimesChanged)
    /// Waveform rendering options (Stage 31B / 31C-1).
    Q_PROPERTY(int lineThickness READ lineThickness NOTIFY renderOptionsChanged)
    Q_PROPERTY(int dragSensitivityPx READ dragSensitivityPx NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool dragMovesEnd READ dragMovesEnd NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool showDialogueKeyframes READ showDialogueKeyframes NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool showKaraokeKeyframes READ showKaraokeKeyframes NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool drawCursorTime READ drawCursorTime NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool drawVideoPosition READ drawVideoPosition NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool drawSeconds READ drawSeconds NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool autoFocus READ autoFocus NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool playsWhenSteppingVideo READ playsWhenSteppingVideo NOTIFY renderOptionsChanged)
    Q_PROPERTY(int inactiveLinesMode READ inactiveLinesMode NOTIFY renderOptionsChanged)
    Q_PROPERTY(bool drawInactiveComments READ drawInactiveComments NOTIFY renderOptionsChanged)
    Q_PROPERTY(int waveformStyle READ waveformStyle NOTIFY renderOptionsChanged)
    Q_PROPERTY(int videoTimeMs READ videoTimeMs WRITE setVideoTimeMs NOTIFY videoTimeChanged)

public:
    AudioViewModel(AssFile *file, SubtitleGridModel *gridModel, UndoManager *undoManager,
                   QObject *parent = nullptr);
    ~AudioViewModel() override;

    bool spectrumMode() const { return spectrum_mode_; }
    void setSpectrumMode(bool enabled);
    int64_t decodedSamples() const { return bridge_.DecodedSamples(); }
    const aegisub_qt::AudioBridge &bridge() const { return bridge_; }
    void computeSpectrum(int64_t start, int64_t end, int width, std::vector<float> &levels) const;
    bool hasAudio() const;
    QString audioName() const;
    QString filePath() const { return source_path_; }
    bool isAudioFromVideo() const { return source_from_video_; }
    int durationMs() const;
    int sampleRate() const;
    bool isPlaying() const;
    int playbackTimeMs() const;
    int playbackStartMs() const { return playback_start_ms_; }
    int playbackEndMs() const { return playback_end_ms_; }
    bool followPlayhead() const { return follow_playhead_; }
    void setFollowPlayhead(bool enabled);
    bool autoCommit() const { return auto_commit_; }
    void setAutoCommit(bool enabled);
    bool nextLineOnCommit() const { return next_line_on_commit_; }
    void setNextLineOnCommit(bool enabled);
    double zoomPxPerSec() const;
    int viewStartMs() const;
    double viewStartMsF() const { return view_start_ms_f_; }
    int activeStartMs() const;
    int activeEndMs() const;
    double volume() const;
    void setVolume(double volume);
    int volumePercent() const { return volume_percent_; }
    void setVolumePercent(int value);
    int verticalZoom() const { return vertical_zoom_; }
    void setVerticalZoom(int value);
    double amplitudeScale() const;
    bool linkVerticalZoom() const { return link_vertical_zoom_; }
    void setLinkVerticalZoom(bool linked);
    bool isPlayingSelection() const { return playing_selection_; }
    bool syncsVideoOnPlayback() const { return sync_video_playback_; }
    bool playbackFinishedNaturally() const { return playback_finished_naturally_; }
    QString lastError() const;
    QString playerStatus() const;
    QString trackLabel() const;
    bool snapToKeyframes() const;
    void setSnapToKeyframes(bool enabled);
    int snapDistancePx() const;
    bool wheelDefaultsToZoom() const;
    int keyframeCount() const;
    int lineThickness() const { return line_thickness_; }
    int dragSensitivityPx() const { return drag_sensitivity_px_; }
    bool dragMovesEnd() const { return drag_moves_end_; }
    bool showDialogueKeyframes() const { return show_dialogue_keyframes_; }
    bool showKaraokeKeyframes() const { return show_karaoke_keyframes_; }
    bool drawCursorTime() const { return draw_cursor_time_; }
    bool drawVideoPosition() const { return draw_video_position_; }
    bool drawSeconds() const { return draw_seconds_; }
    bool autoFocus() const { return auto_focus_; }
    bool playsWhenSteppingVideo() const { return plays_when_stepping_video_; }
    int inactiveLinesMode() const { return inactive_lines_mode_; }
    bool drawInactiveComments() const { return draw_inactive_comments_; }
    int waveformStyle() const { return waveform_style_; }
    int videoTimeMs() const { return video_time_ms_; }
    void setVideoTimeMs(int ms);

    struct InactiveLineRange {
        int start_ms = 0;
        int end_ms = 0;
    };
    /// Inactive subtitle line ranges visible in [view_start_ms, view_end_ms]
    /// according to Audio/Inactive Lines Display Mode and Inactive Comments.
    std::vector<InactiveLineRange> inactiveLineRanges(int view_start_ms, int view_end_ms) const;

    /// Keyframe start times (ms, ascending) from the open video.
    void setKeyframeTimesMs(const std::vector<int> &times);
    std::vector<int> const &keyframeTimesMs() const;
    /// Nearest keyframe within `toleranceMs` of `targetMs` (binary search), or
    /// -1 when there is none in range.
    int nearestKeyframeMs(int targetMs, int toleranceMs) const;

    Q_INVOKABLE bool openAudio(const QUrl &url);
    Q_INVOKABLE bool saveSelectionClip(const QUrl &url);
    Q_INVOKABLE bool openLocalPath(const QString &path);
    /// Follow a newly opened video without replacing explicitly opened audio.
    /// An empty path clears stale automatic audio without trying to load any.
    void updateAudioFromVideo(const QString &path, bool autoLoad);
    /// Open a specific ffms2 audio track id (from the Qt track picker).
    Q_INVOKABLE bool openLocalPathWithTrack(const QString &path, int trackId);
    /// Re-open the current file through the track picker ("Select Audio Track").
    /// Single-track files are re-opened directly without any dialog.
    Q_INVOKABLE bool openAudioTrackPicker();
    /// The user cancelled the track picker: drop the pending request.
    Q_INVOKABLE void cancelPendingTrackSelection();
    Q_INVOKABLE bool openDummyAudio();
    Q_INVOKABLE void closeAudio();

    Q_INVOKABLE void playSelection();
    /// Numpad audition commands from default_hotkey.json: 500 ms before/after
    /// the selection, the first/last 500 ms of it, and from its start to EOF.
    Q_INVOKABLE void playSelectionBefore();
    Q_INVOKABLE void playSelectionAfter();
    Q_INVOKABLE void playSelectionBegin();
    Q_INVOKABLE void playSelectionEnd();
    Q_INVOKABLE void playToEndOfSelection();
    /// audio/commit: commit any pending timing and, when Audio/Next Line on
    /// Commit is enabled, advance to the next line.
    Q_INVOKABLE void commitTiming();
    /// audio/commit/next: commit any pending timing and always advance.
    Q_INVOKABLE void commitAndNext();
    /// audio/commit/stay: commit any pending timing and stay on the line.
    Q_INVOKABLE void commitAndStay();
    /// audio/commit/default: commit and move to the next line, resetting that
    /// line to the previous line's End plus Timing/Default Duration.
    Q_INVOKABLE void commitDefaultAndNext();
    /// Step the active line's start (target 0) or length/end (target 1) by
    /// `delta_ms` (the original timing controller steps 10 ms per command) in
    /// one COMMIT_DIAG_TIME undo step.
    Q_INVOKABLE void adjustActiveTiming(int target, int delta_ms, bool shift_following = false);
    /// Play exactly [start_ms, end_ms). Used by karaoke syllable audition and
    /// video/audio sync: the range is clamped to the audio and an empty range
    /// leaves the player stopped instead of starting a bogus one-millisecond
    /// selection.
    Q_INVOKABLE bool playRangeMs(int start_ms, int end_ms, bool sync_video = false);
    /// Play from `start_ms` to the end of the audio stream. Used by the video
    /// transport so the audio clock drives the video frames. Returns false (and
    /// leaves the player stopped) when playback could not be started.
    Q_INVOKABLE bool playFrom(int start_ms, bool sync_video = false);
    /// Move the persistent playhead to `ms` (clamped to audio duration) without
    /// altering active line timing. Stops active audio playback cleanly and
    /// notifies VideoViewModel to jump to the corresponding frame.
    Q_INVOKABLE void seekPlayhead(int ms);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void zoomBy(double factor);
    Q_INVOKABLE void zoomByAt(double factor, double anchor_x_px);
    /// Set zoom directly while keeping `anchor_ms` pinned at `anchor_x_px`.
    void setZoomAtAnchor(double new_zoom_px_per_sec, double anchor_x_px, double anchor_ms);
    Q_INVOKABLE void scrollByMs(int delta_ms);
    Q_INVOKABLE void centerOnActiveLine();
    /// Clamp the range, write Start/End of the active line and push one
    /// COMMIT_DIAG_TIME commit (single undo step; grid/edit box/video react
    /// through the normal AssFile::Commit bus).
    Q_INVOKABLE void commitLineTiming(int new_start_ms, int new_end_ms);
    /// Live-commit timing during a drag when Audio/Auto/Commit is enabled,
    /// coalescing all updates in the gesture into a single undo step until
    /// `finalize` resets the amend id.
    Q_INVOKABLE void autoCommitLineTiming(int new_start_ms, int new_end_ms, bool finalize = false);
    Q_INVOKABLE void resetAutoCommit();
    Q_INVOKABLE void addLeadIn();
    Q_INVOKABLE void addLeadOut();
    Q_INVOKABLE QString formatTime(int ms) const;

    /// The waveform widget reports its width so the view model can clamp and
    /// centre the view without knowing the QML layout.
    Q_INVOKABLE void setViewportWidthPx(double width);
    Q_INVOKABLE double viewportWidthPx() const;
    int visibleMs() const;

    /// Peak extraction for AudioWaveformItem (not exposed to QML).
    void computePeaks(int64_t start_sample, int64_t end_sample, int width,
                      std::vector<float> &out_min, std::vector<float> &out_max,
                      std::vector<float> *out_rms = nullptr) const;
    int64_t msToSample(int ms) const;
    int sampleToMs(int64_t sample) const;

    /// True when `line` is the untimed line just primed by advanceToNextLine().
    bool hasPendingTimingFor(const AssDialogue *line) const;

    /// New/Open replaced the document: refresh the active line.
    Q_INVOKABLE void handleDocumentReload();

signals:
    void spectrumModeChanged();
    void audioChanged();
    void fileOpened(const QString &path);
    /// "Play Line" (selection playback) started. The video view model listens to
    /// this so an independent line playback always wins over a video playback
    /// instead of the two transports fighting over the audio device.
    void linePlaybackStarted();
    void playingChanged();
    void playbackTimeChanged();
    /// User clicked/dragged the top time ruler to move the playhead.
    void playheadSeeked(int ms);
    void followPlayheadChanged();
    void autoCommitChanged();
    void nextLineOnCommitChanged();
    void viewChanged();
    void activeTimesChanged();
    /// advanceToNextLine() primed or reset the active line's timing after the
    /// grid's activeRowChanged fired while the line was still untimed (0 -> 0).
    void activeLineTimingPrimed();
    void volumeChanged();
    void verticalZoomChanged();
    void linkVerticalZoomChanged();
    void lastErrorChanged();
    void playerStatusChanged();
    void snapToKeyframesChanged();
    void keyframeTimesChanged();
    void renderOptionsChanged();
    void videoTimeChanged();
    /// Multi-track file: ask QML to show the track picker. `tracks` is a list of
    /// {id:int, description:string, label:string} maps (label is display-ready).
    void trackSelectionRequired(const QString &path, const QString &mediaKind,
                                const QVariantList &tracks);

private:
    bool openLocalPathImpl(const QString &path, int trackId, bool interactive, bool quiet,
                           bool fromVideo = false);
    void refreshActiveTimes();
    void commitPendingTiming();
    void advanceToNextLine(bool resetDefault);
    void syncViewportAndPlayheadToActiveLine();
    void applyLead(bool lead_in);
    void refreshRenderOptions();
    void setError(const QString &message);
    void resetError();
    void applyVolumePercent(int value);
    void scheduleOptionFlush();
    void setViewStartMsF(double ms);
    void stopPlayback(bool capture_position = true, bool suppress_video_sync = false);
    void onPlaybackTick();
    void onFileCommitted(int type, const AssDialogue *single_line);
    void onRestored();
    void onActiveRowChanged();
    void clampView();
    bool advanceViewForPlayhead();

    AssFile *file_;
    SubtitleGridModel *grid_model_;
    UndoManager *undo_manager_;
    aegisub_qt::AudioBridge bridge_;

    QString audio_name_;
    QString last_error_;
    QString source_path_;
    QString track_label_;
    QString pending_track_path_;
    bool source_from_video_ = false;
    bool pending_track_from_video_ = false;
    int source_track_count_ = 0;
    std::vector<int> keyframe_times_ms_;
    bool spectrum_mode_ = false;
    bool snap_to_keyframes_ = true;
    int active_start_ms_ = 0;
    int active_end_ms_ = 0;
    int view_start_ms_ = 0;
    double view_start_ms_f_ = 0.0;
    double zoom_px_per_sec_ = 100.0;
    double viewport_width_px_ = 0.0;
    int playback_time_ms_ = 0;
    int playback_start_ms_ = 0;
    int playback_end_ms_ = 0;
    bool follow_playhead_ = true;
    bool auto_commit_ = false;
    bool next_line_on_commit_ = true;
    int auto_commit_id_ = -1;
    AssDialogue *pending_line_ = nullptr;
    bool playing_ = false;
    /// True while playSelection() or playRangeMs() runs, false for playFrom().
    bool playing_selection_ = false;
    /// True while audio playback should drive VideoViewModel's displayed frame.
    bool sync_video_playback_ = false;
    /// True when playback reached playback_end_ms_ naturally (not manual stop).
    bool playback_finished_naturally_ = false;
    /// Re-entrancy guard while seekPlayhead() notifies VideoViewModel.
    bool seeking_playhead_ = false;
    double volume_ = 1.0;
    int volume_percent_ = 50;
    int vertical_zoom_ = 50;
    bool link_vertical_zoom_ = true;
    int line_thickness_ = 2;
    int drag_sensitivity_px_ = 8;
    bool drag_moves_end_ = true;
    bool show_dialogue_keyframes_ = true;
    bool show_karaoke_keyframes_ = true;
    bool draw_cursor_time_ = true;
    bool draw_video_position_ = true;
    bool draw_seconds_ = true;
    bool auto_focus_ = false;
    bool plays_when_stepping_video_ = false;
    int inactive_lines_mode_ = 3;
    bool draw_inactive_comments_ = false;
    int waveform_style_ = 0;
    int video_time_ms_ = -1;
    std::vector<agi::signal::Connection> render_option_connections_;

    QTimer playback_timer_;
    QTimer option_flush_timer_;
    agi::signal::Connection commit_connection_;
    agi::signal::Connection follow_option_;
    agi::signal::Connection auto_commit_option_;
    agi::signal::Connection next_line_on_commit_option_;
    agi::signal::Connection snap_option_;
    agi::signal::Connection vertical_zoom_option_;
    agi::signal::Connection volume_option_;
    agi::signal::Connection link_option_;
};
