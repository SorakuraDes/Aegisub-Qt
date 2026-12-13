#pragma once

// agi::signal (pulled in by ass_file.h) has a member named `slots`, which Qt's
// `#define slots` would mangle. See undo_manager.h for the same pattern.
#include <libaegisub/signal.h>
#include <libaegisub/vfr.h>

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#include <vector>

class AssDialogue;
class AssFile;
class AudioViewModel;
class ResampleViewModel;
class SubtitleGridModel;
class UndoManager;
struct VideoFrame;

namespace aegisub_qt {
class VideoBridge;
}

/// View model for the M2a video preview.
///
/// Wraps aegisub_qt::VideoBridge (av_qt_core): opening a real video goes through
/// ffms2 + the original FFmpegSourceVideoProvider, the dummy video uses the
/// original DummyVideoProvider, and libass renders the current AssFile on top of
/// every frame. Edits, style changes and undo/redo reload the libass track and
/// repaint the current frame immediately, so the preview is always WYSIWYG.
class VideoViewModel final : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY hasVideoChanged)
    Q_PROPERTY(bool detached READ detached NOTIFY detachedChanged)
    Q_PROPERTY(QImage currentImage READ currentImage NOTIFY frameReady)
    Q_PROPERTY(QString videoName READ videoName NOTIFY videoNameChanged)
    /// Absolute path of the real video file (empty for the dummy video).
    Q_PROPERTY(QString filePath READ filePath NOTIFY videoNameChanged)
    Q_PROPERTY(int frameCount READ frameCount NOTIFY videoInfoChanged)
    Q_PROPERTY(int currentFrame READ currentFrame NOTIFY currentFrameChanged)
    Q_PROPERTY(int currentTimeMs READ currentTimeMs NOTIFY currentFrameChanged)
    /// "H:MM:SS.CC" like the ASS time fields.
    Q_PROPERTY(QString currentTimeText READ currentTimeText NOTIFY currentFrameChanged)
    Q_PROPERTY(double fps READ fps NOTIFY videoInfoChanged)
    Q_PROPERTY(int videoWidth READ videoWidth NOTIFY videoInfoChanged)
    Q_PROPERTY(int videoHeight READ videoHeight NOTIFY videoInfoChanged)
    // 0 = fit; the other values scale native video pixels.
    Q_PROPERTY(int zoomPercent READ zoomPercent WRITE setZoomPercent NOTIFY zoomPercentChanged)
    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY isPlayingChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    /// Seek the video to the start of the active subtitle line when the grid
    /// selection changes.
    Q_PROPERTY(bool autoSeekToActiveLine READ autoSeekToActiveLine WRITE
                   setAutoSeekToActiveLine NOTIFY autoSeekToActiveLineChanged)
    /// Keyframe start times in milliseconds, as a QML-friendly list.
    Q_PROPERTY(QVariantList keyframeTimesMs READ keyframeTimesMs NOTIFY keyframeTimesChanged)
    Q_PROPERTY(int keyframeCount READ keyframeCount NOTIFY keyframeTimesChanged)
    /// True when the current frame is a keyframe (drives the KF badge).
    Q_PROPERTY(bool currentFrameIsKeyframe READ currentFrameIsKeyframe
                   NOTIFY currentFrameIsKeyframeChanged)
    /// 0-based keyframe frame numbers of the effective (external or provider)
    /// list, for the video slider ticks.
    Q_PROPERTY(QVariantList keyframeFrames READ keyframeFrames NOTIFY keyframeTimesChanged)
    /// External VFR timecodes file currently overriding the video timecodes.
    Q_PROPERTY(QString timecodesFilePath READ timecodesFilePath NOTIFY timecodesChanged)
    Q_PROPERTY(bool hasExternalTimecodes READ hasExternalTimecodes NOTIFY timecodesChanged)
    /// External keyframe list currently overriding the video provider's.
    Q_PROPERTY(QString keyframesFilePath READ keyframesFilePath NOTIFY keyframesChanged)
    Q_PROPERTY(bool hasExternalKeyframes READ hasExternalKeyframes NOTIFY keyframesChanged)
    /// Override AR mode: 0 Default, 1 Fullscreen (4:3), 2 Widescreen (16:9),
    /// 3 Cinematic (2.35), 4 Custom.
    Q_PROPERTY(int aspectRatioMode READ aspectRatioMode NOTIFY aspectRatioChanged)
    Q_PROPERTY(double aspectRatioValue READ aspectRatioValue NOTIFY aspectRatioChanged)
    /// Aspect ratio the preview is drawn with (0 when no video is open).
    Q_PROPERTY(double displayAspectRatio READ displayAspectRatio NOTIFY aspectRatioChanged)
    Q_PROPERTY(bool overscanMask READ overscanMask WRITE setOverscanMask
                   NOTIFY overscanMaskChanged)
    /// Video/Slider/Show Keyframes.
    Q_PROPERTY(bool showSliderKeyframes READ showSliderKeyframes WRITE setShowSliderKeyframes
                   NOTIFY showSliderKeyframesChanged)
    /// Video pan offset in viewport pixels (middle mouse drag).
    Q_PROPERTY(qreal panX READ panX NOTIFY panChanged)
    Q_PROPERTY(qreal panY READ panY NOTIFY panChanged)
    /// Path written by the most recent frame snapshot.
    Q_PROPERTY(QString lastSnapshotPath READ lastSnapshotPath NOTIFY snapshotChanged)
    /// True when the current provider is the synthetic Dummy video.
    Q_PROPERTY(bool isDummyVideo READ isDummyVideo NOTIFY videoInfoChanged)
    /// Parameters of the currently open Dummy video (empty for real videos).
    Q_PROPERTY(QString dummyFpsString READ dummyFpsString NOTIFY videoInfoChanged)
    Q_PROPERTY(QString dummyColor READ dummyColor NOTIFY videoInfoChanged)
    Q_PROPERTY(bool dummyPattern READ dummyPattern NOTIFY videoInfoChanged)
    /// Video Details fields (all read-only).
    Q_PROPERTY(QString providerName READ providerName NOTIFY videoDetailsChanged)
    Q_PROPERTY(QString colorSpace READ colorSpace NOTIFY videoDetailsChanged)
    Q_PROPERTY(QString realColorSpace READ realColorSpace NOTIFY videoDetailsChanged)
    Q_PROPERTY(QString videoDurationText READ videoDurationText NOTIFY videoDetailsChanged)
    Q_PROPERTY(QString frameRateText READ frameRateText NOTIFY videoDetailsChanged)
    Q_PROPERTY(QString aspectRatioText READ aspectRatioText NOTIFY videoDetailsChanged)
    Q_PROPERTY(int displayWidth READ displayWidth NOTIFY videoDetailsChanged)
    Q_PROPERTY(int displayHeight READ displayHeight NOTIFY videoDetailsChanged)
    Q_PROPERTY(QString keyframeSourceText READ keyframeSourceText NOTIFY videoDetailsChanged)
    Q_PROPERTY(QString videoDetailsText READ videoDetailsText NOTIFY videoDetailsChanged)

public:
    VideoViewModel(AssFile *file, SubtitleGridModel *gridModel, UndoManager *undoManager,
                   QObject *parent = nullptr);
    ~VideoViewModel() override;

    bool hasVideo() const;
    QString videoName() const;
    QString filePath() const;
    int frameCount() const;
    int currentFrame() const;
    int currentTimeMs() const;
    QString currentTimeText() const;
    double fps() const;
    agi::vfr::Framerate framerateSnapshot() const;
    agi::vfr::Framerate providerFramerateSnapshot() const;
    agi::vfr::Framerate effectiveFramerateSnapshot() const;
    bool decodeRawFrame(int frame, VideoFrame &output) const;
    bool decodeFrame(int frame, bool withSubtitles, VideoFrame &output) const;
    int videoWidth() const;
    int videoHeight() const;
    double sourceDisplayAspectRatio() const;
    std::vector<int> sourceKeyframes() const;
    bool isPlaying() const;
    QString lastError() const;
    int zoomPercent() const { return zoom_percent_; }
    void setZoomPercent(int percent);
    bool autoSeekToActiveLine() const;
    void setAutoSeekToActiveLine(bool enabled);

    QVariantList keyframeTimesMs() const;
    int keyframeCount() const;
    bool currentFrameIsKeyframe() const;
    QVariantList keyframeFrames() const;
    /// Raw keyframe list for main.cpp (wired into AudioViewModel).
    std::vector<int> const &keyframeTimesMsVector() const;

    QString timecodesFilePath() const { return timecodes_file_; }
    bool hasExternalTimecodes() const { return has_external_timecodes_; }
    QString keyframesFilePath() const { return keyframes_file_; }
    bool hasExternalKeyframes() const { return has_external_keyframes_; }

    int aspectRatioMode() const { return aspect_ratio_mode_; }
    double aspectRatioValue() const { return aspect_ratio_value_; }
    double displayAspectRatio() const;
    bool overscanMask() const { return overscan_mask_; }
    void setOverscanMask(bool enabled);
    bool showSliderKeyframes() const { return show_slider_keyframes_; }
    void setShowSliderKeyframes(bool enabled);
    qreal panX() const { return pan_x_; }
    qreal panY() const { return pan_y_; }
    QString lastSnapshotPath() const { return last_snapshot_path_; }

    bool isDummyVideo() const { return dummy_video_; }
    QString dummyFpsString() const { return dummy_fps_string_; }
    QString dummyColor() const { return dummy_color_; }
    bool dummyPattern() const { return dummy_pattern_; }

    QString providerName() const;
    QString colorSpace() const;
    QString realColorSpace() const;
    QString videoDurationText() const;
    QString frameRateText() const;
    QString aspectRatioText() const;
    int displayWidth() const;
    int displayHeight() const;
    QString keyframeSourceText() const;
    /// Plain-text block used by the Video Details Copy button and the tests.
    QString videoDetailsText() const;
    /// Persisted Dummy video defaults ({fpsString,width,height,length,color,pattern}).
    Q_INVOKABLE QVariantMap dummyVideoDefaults() const;
    /// Duration of `frames` frames at `fps` in H:MM:SS.CC, or "-" if invalid.
    Q_INVOKABLE QString dummyDurationText(const QString &fps, int frames) const;
    /// Copy videoDetailsText() to the system clipboard.
    Q_INVOKABLE bool copyVideoDetails();
    /// Middle-button drag from VideoViewportItem.
    Q_INVOKABLE void panBy(qreal dx, qreal dy);
    Q_INVOKABLE void resetPan();
    /// Step the zoom by 12.5% (video/zoom/in and video/zoom/out).
    Q_INVOKABLE void zoomStep(int direction);
    /// Seek to the next (direction > 0) or previous effective keyframe.
    Q_INVOKABLE void stepToKeyframe(int direction);
    /// Seek to the next/previous subtitle start or end boundary, moving the
    /// active line when the current line has no boundary left in that direction.
    Q_INVOKABLE void stepToBoundary(int direction);
    /// Save the current frame as PNG ("composite", "raw" or "subs"). The
    /// default name is <video stem>_<nnn>_<frame>.png in the video directory.
    Q_INVOKABLE bool saveFrameSnapshot(const QString &kind);
    /// Same as saveFrameSnapshot() but to an explicit path (used by tests and
    /// by callers that already know where the file should go).
    Q_INVOKABLE bool saveFrameSnapshotToPath(const QString &kind, const QString &path);
    /// Copy the current frame (composite/raw/subs) to the system clipboard.
    Q_INVOKABLE bool copyFrameSnapshot(const QString &kind);
    /// Copy script coordinates in the original Vector2D::Str() format.
    Q_INVOKABLE bool copyCoordinates(qreal x, qreal y);
    /// Default path for a snapshot of the current frame (unique on disk).
    Q_INVOKABLE QString defaultSnapshotPath(const QString &kind) const;

    /// Load/save/close an external VFR timecodes file (v1 or v2 input, v2
    /// output). Loading never changes the video path; saving only adds an MRU
    /// entry and leaves the current association alone.
    Q_INVOKABLE bool loadTimecodesFile(const QString &path);
    Q_INVOKABLE bool saveTimecodesFile(const QString &path);
    Q_INVOKABLE void closeTimecodesFile();
    /// Load/save/close an external keyframe file (Aegisub v1 / XviD / DivX /
    /// x264 / WWXD input, Aegisub v1 output).
    Q_INVOKABLE bool loadKeyframesFile(const QString &path);
    Q_INVOKABLE bool saveKeyframesFile(const QString &path);
    Q_INVOKABLE void closeKeyframesFile();

    /// Restore the project's [Aegisub Project Garbage] aspect ratio after the
    /// linked video was re-opened from a subtitle file.
    Q_INVOKABLE void applyDocumentAspectRatio();
    Q_INVOKABLE void setAspectRatio(int mode);
    /// Accepts a decimal ("2.35") or a ratio/resolution ("16:9", "853x480").
    /// Returns false when the value is malformed or outside 0.5-5.0.
    Q_INVOKABLE bool setCustomAspectRatio(const QString &text);
    /// Snap every selected line to the scene around the current frame, using
    /// the keyframes as boundaries (Timing -> Snap to Scene).
    Q_INVOKABLE void snapToScene();

    /// Connect the audio view model for A/V-synchronised playback.
    ///
    /// Deliberately not a Q_INVOKABLE: main.cpp owns both view models and calls
    /// this once after constructing them.
    void setAudioViewModel(AudioViewModel *audio);
    void setResampleViewModel(ResampleViewModel *resample);
    Q_INVOKABLE bool setScriptResolutionToVideo();
    Q_INVOKABLE bool setLayoutResolutionToVideo();
    Q_INVOKABLE bool setLayoutResolutionToScript();
    Q_INVOKABLE bool resampleScriptToVideo(int arMode = 0);
    Q_INVOKABLE int lastResolutionMismatchChoice() const;
    Q_INVOKABLE void setLastResolutionMismatchChoice(int choice);

    /// Frame/time mapping used by the Shift Times frame mode. `end` selects the
    /// agi::vfr::END semantics (last frame on which a line ending at that time
    /// is visible / a time inside that frame) instead of the START semantics.
    Q_INVOKABLE int frameAtTimeMs(int ms, bool end) const;
    Q_INVOKABLE int timeAtFrameMs(int frame, bool end) const;

    /// Open a video file picked by QML's FileDialog.
    ///
    /// When the file has more than one video track this does not open it: a
    /// `trackSelectionRequired` signal asks QML to show the Qt track picker, and
    /// the chosen track comes back through openLocalPathWithTrack().
    Q_INVOKABLE bool openVideo(const QUrl &url);
    /// Interactive path opener (Recent Videos / confirmed linked media): allows
    /// multi-track selection and resolution/LayoutRes mismatch prompts.
    Q_INVOKABLE bool openVideoPath(const QString &path);
    /// Open a video file by local path (ffms2 formats), auto-selecting the
    /// first video track (command line / tests; never shows a picker).
    Q_INVOKABLE bool openLocalPath(const QString &path);
    /// Open a specific ffms2 video track id (from the track picker).
    Q_INVOKABLE bool openLocalPathWithTrack(const QString &path, int trackId);
    /// The user cancelled the track picker: drop the pending request.
    Q_INVOKABLE void cancelPendingTrackSelection();
    /// Open the placeholder/checkerboard video. Parameters <= 0 mean "use the
    /// script's PlayResX/PlayResY, then the 1280x720 / 23.976 fps / 36000 frame
    /// defaults".
    Q_INVOKABLE bool openDummyVideo(int width = 1280, int height = 720,
                                    double fps = 23.976, int length = 36000);
    /// Open the Dummy video with the values collected by DummyVideoDialog and
    /// persist them under the original Video/Dummy/* and Colour/... keys.
    Q_INVOKABLE bool openDummyVideoOptions(int width, int height, const QString &fps,
                                           int length, const QString &color,
                                           bool pattern);
    Q_INVOKABLE void closeVideo();
    bool detached() const { return detached_; }
    QImage currentImage() const { return current_image_; }
    Q_INVOKABLE bool preferDetached() const;
    Q_INVOKABLE void setDetached(bool detached, bool remember);
    Q_INVOKABLE bool restoreDetachedGeometry(QObject *window, QObject *owner, int panelWidth, int panelHeight);
    Q_INVOKABLE void rememberDetachedGeometry(QObject *window);
    Q_INVOKABLE bool detachedWheelZoom(int delta);
    Q_INVOKABLE bool wheelZoom(int delta, bool controlDown, bool detachedWindow);

    Q_INVOKABLE void seekFrame(int frame);
    Q_INVOKABLE void stepFrame(int delta);
    Q_INVOKABLE void stepFrameLarge(int direction);
    Q_INVOKABLE void seekToTimeMs(int ms);
    Q_INVOKABLE bool jumpTo(const QString &value);
    Q_INVOKABLE void seekToActiveLine();
    Q_INVOKABLE void seekToActiveLineEnd();
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void playActiveLine();
    Q_INVOKABLE void stopPlayback();

    /// New/Open replaced the document: refresh the libass track.
    Q_INVOKABLE void handleDocumentReload();

    QSize scriptResolution() const;
    void scheduleVisualSubtitleRefresh();
    void flushVisualSubtitleRefresh();

signals:
    void hasVideoChanged();
    void detachedChanged();
    void videoNameChanged();
    void videoInfoChanged();
    void zoomPercentChanged();
    void fileOpened(const QString &path);
    void currentFrameChanged();
    void frameStepped(int startMs, int endMs);
    void isPlayingChanged();
    void lastErrorChanged();
    void autoSeekToActiveLineChanged();
    void keyframeTimesChanged();
    void currentFrameIsKeyframeChanged();
    void timecodesChanged();
    void keyframesChanged();
    /// A timecodes/keyframes file was rejected: the path must leave its MRU.
    void timecodesFileRejected(const QString &path);
    void keyframesFileRejected(const QString &path);
    /// A timecodes/keyframes file was successfully opened or saved (MRU add).
    void timecodesFileUsed(const QString &path);
    void keyframesFileUsed(const QString &path);
    void aspectRatioChanged();
    void overscanMaskChanged();
    void showSliderKeyframesChanged();
    void videoDetailsChanged();
    void panChanged();
    void snapshotChanged();
    void snapshotSaved(const QString &path);
    /// Multi-track file: ask QML to show the track picker. `tracks` is a list of
    /// {id:int, description:string, label:string} maps (label is display-ready,
    /// e.g. "Track 2 — pcm_s16le").
    void trackSelectionRequired(const QString &path, const QString &mediaKind,
                                const QVariantList &tracks);
    void resolutionMismatchDetected(int scriptWidth, int scriptHeight,
                                    int videoWidth, int videoHeight);
    /// Delivers the fully composited (video + subtitles) frame to the viewport.
    void frameReady(const QImage &frame);

private:
    bool openLocalPathImpl(const QString &path, int trackId, bool allowTrackPicker, bool allowMismatchPrompt);
    /// Shared Dummy-video opener. `persist` writes the Video/Dummy/* options.
    bool openDummyParams(int width, int height, QString fps, int length,
                         int red, int green, int blue, bool pattern, bool persist);
    void onVideoOpened(const QString &name, bool allowMismatchPrompt = false);
    void syncScriptResolution(bool allowPrompt,
                              bool *emitMismatch, int *mismatchSx, int *mismatchSy);
    void rebuildKeyframes();
    void rebuildKeyframeData();
    void updateCurrentFrameIsKeyframe();
    void clearTimecodesOverride();
    void clearKeyframesOverride();
    void applyProviderAspectRatio();
    void storeAspectRatio();
    void setCurrentFrame(int frame, bool redraw);
    void renderCurrentFrame();
    QImage frameImage(const QString &kind, QString *error);
    QImage imageFromBridge(bool force_opaque);
    void setLastSnapshotPath(const QString &path);
    void setError(const QString &message);
    void resetError();

    void startPlayback(int startMs, int endMs = -1);
    void onPlaybackTick();
    void onFileCommitted(int type, const AssDialogue *single_line);
    void onRestored();
    void onActiveRowChanged();
    /// The audio file was closed/opened: a synced playback cannot continue.
    void onAudioAvailabilityChanged();
    /// "Play Line" started: pause the video instead of fighting for the device.
    void onAudioLinePlaybackStarted();
    /// Audio playhead advanced during Play Line / selection playback: keep video in sync.
    void onAudioPlaybackTimeChanged();
    /// Audio Play Line started or stopped: land on exact start / end / stop frame.
    void onAudioPlayingChanged();
    /// User clicked/scrubbed the audio time ruler: stop video playback if needed
    /// and jump directly to the frame at `ms`.
    void onAudioPlayheadSeeked(int ms);
    /// AudioViewModel primed/reset timing on an untimed line after advancing.
    void onAudioActiveLinePrimed();
    void scheduleSubtitleReload();
    void reloadSubtitlesAndRedraw();
    void loadSubtitleTrack();
    /// Start time of the grid's active line in milliseconds, or -1.
    int activeLineStartMs() const;

    AssFile *file_;
    SubtitleGridModel *grid_model_;
    UndoManager *undo_manager_;
    AudioViewModel *audio_vm_ = nullptr;
    ResampleViewModel *resample_vm_ = nullptr;
    std::unique_ptr<aegisub_qt::VideoBridge> bridge_;

    QString video_name_;
    QString file_path_;
    QString last_error_;
    QString pending_track_path_;
    int current_frame_ = -1;
    bool playing_ = false;
    bool auto_seek_ = true;
    bool detached_ = false;
    QImage current_image_;
    int zoom_percent_ = 0;
    /// Unrounded zoom used by the 12.5% step commands so in/out round-trip.
    qreal zoom_exact_percent_ = 0.0;
    agi::signal::Connection auto_seek_option_;
    agi::signal::Connection ffms_log_option_;
    bool current_frame_is_keyframe_ = false;
    std::vector<int> keyframe_times_ms_;
    std::vector<int> keyframe_frames_;
    QString timecodes_file_;
    QString keyframes_file_;
    agi::vfr::Framerate external_timecodes_;
    std::vector<int> external_keyframes_;
    bool has_external_timecodes_ = false;
    bool has_external_keyframes_ = false;
    int aspect_ratio_mode_ = 0;
    double aspect_ratio_value_ = 0.0;
    bool overscan_mask_ = false;
    bool show_slider_keyframes_ = true;
    qreal pan_x_ = 0.0;
    qreal pan_y_ = 0.0;
    QString last_snapshot_path_;
    bool dummy_video_ = false;
    QString dummy_fps_string_;
    QString dummy_color_ = QStringLiteral("#1F1F1F");
    bool dummy_pattern_ = true;
    agi::signal::Connection overscan_option_;
    agi::signal::Connection slider_keyframes_option_;
    /// True while playback is clocked by the audio player instead of the wall
    /// clock (audio track open and playFrom() succeeded).
    bool audio_sync_ = false;

    QTimer playback_timer_;
    QElapsedTimer playback_elapsed_;
    int playback_start_ms_ = 0;
    int playback_end_ms_ = -1;

    /// Debounces the libass reload while the user types (one commit per key).
    QTimer subtitle_reload_timer_;
    bool visual_reload_pending_ = false;

    agi::signal::Connection commit_connection_;
};
