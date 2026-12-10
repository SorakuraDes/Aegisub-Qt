#pragma once

#include <libaegisub/signal.h>

#include <QObject>
#include <QSize>
#include <QTimer>
#include <QString>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class AssFile;
class SubtitleGridModel;
class UndoManager;

/// Owns the open document: current file path, dirty state, and the actual
/// AssFile I/O through the original subtitle format readers/writers: ASS
/// (AssSubtitleFormat) by default, SubRip (SRTSubtitleFormat) for `.srt` paths.
///
/// The dirty flag is not tracked here any more: it is simply
/// UndoManager::isModified (current undo position != position at last save), so
/// undoing back to the saved state clears it automatically.
class DocumentViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString filePath READ filePath NOTIFY filePathChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayNameChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    /// Encoding of the current document ("UTF-8" for new/just-saved files).
    Q_PROPERTY(QString encoding READ encoding NOTIFY encodingChanged)
    Q_PROPERTY(QStringList availableCharsets READ availableCharsets CONSTANT)

public:
    DocumentViewModel(AssFile *file, SubtitleGridModel *gridModel, UndoManager *undoManager,
                      QObject *parent = nullptr);

    QString filePath() const;
    QString displayName() const;
    bool dirty() const;
    QString lastError() const;
    QString encoding() const;
    QStringList availableCharsets() const;

    Q_INVOKABLE bool newDocument();
    Q_INVOKABLE bool openFile(const QUrl &url);
    Q_INVOKABLE bool openFileWithCharset(const QUrl &url, const QString &charset);
    Q_INVOKABLE bool openLocalPath(const QString &path);
    Q_INVOKABLE bool openLocalPathWithCharset(const QString &path, const QString &charset);
    Q_INVOKABLE bool saveFile();
    Q_INVOKABLE bool saveFileAs(const QUrl &url);
    Q_INVOKABLE bool saveFileAsWithCharset(const QUrl &url, const QString &charset);
    Q_INVOKABLE bool saveLocalPath(const QString &path);
    Q_INVOKABLE bool saveLocalPathWithCharset(const QString &path, const QString &charset);
    Q_INVOKABLE bool canSaveAsSrt() const;
    Q_INVOKABLE bool hasMkvSubtitles(const QString &path) const;
    Q_INVOKABLE bool openSubtitlesFromVideo(const QString &videoPath);
    Q_INVOKABLE bool openLocalPathWithSubtitleTrack(const QString &path, int trackId);
    Q_INVOKABLE void cancelPendingTrackSelection();
    Q_INVOKABLE bool hasLocalFileUrls(const QList<QUrl> &urls) const;
    Q_INVOKABLE QVariantMap classifyDroppedUrls(const QList<QUrl> &urls) const;
    static QVariantMap classifyLocalPaths(const QStringList &paths);
    static QVariantMap parseCommandLineFiles(const QStringList &args);
    Q_INVOKABLE void clearError();
    void setLinkedVideoPath(const QString &path);
    void setLinkedAudioPath(const QString &path);
    void setLinkedTimecodesPath(const QString &path);
    void setLinkedKeyframesPath(const QString &path);
    void setVideoUiState(double zoom, int frame);
    void setVideoResolutionProvider(std::function<QSize()> provider);
    void setVideoDisplayResolutionProvider(std::function<QSize()> provider);
    void setLayoutResExplicitlyCleared(bool cleared);
    Q_INVOKABLE void setGridScrollPosition(int row);
    Q_INVOKABLE int gridScrollPosition() const { return grid_scroll_position_; }

    Q_INVOKABLE QVariantList autosaveFiles() const;
    Q_INVOKABLE QVariantList autosaveGroups() const;
    /// Open an autosave as a recovered, unnamed document: the autosave file is
    /// never the save target, so the original cannot be overwritten by Ctrl+S.
    Q_INVOKABLE bool openAutosave(const QString &path);
    Q_INVOKABLE bool selectAutosave(const QString &path);
    Q_INVOKABLE bool openSelectedAutosave();
    Q_INVOKABLE void clearSelectedAutosave();

signals:
    void fileOpened(const QString &path);
    void subtitleTrackSelectionRequired(const QString &path, const QVariantList &tracks);
    void linkedMediaRequested(const QString &videoPath, const QString &audioPath,
                              const QString &timecodesPath, const QString &keyframesPath,
                              bool ask, int zoomPercent, int frame);
    void filePathChanged();
    void displayNameChanged();
    void dirtyChanged();
    void lastErrorChanged();
    void encodingChanged();
    /// A new document was created or one was opened: every index that caches
    /// file contents (styles, ...) must rebuild itself.
    void documentAboutToReload();
    void documentReloaded();
    /// Save-time header synchronization updated [Script Info] (e.g. LayoutRes).
    void scriptInfoUpdated();

private:
    void populateDefaultResolutions(AssFile &file) const;
    bool ensureEffectiveLayoutResolution(AssFile &file) const;
    bool loadFromPath(const QString &path, const QString &recoveryName = {},
                      const QString &explicitCharset = {}, int mkvTrackId = -1);
    bool saveToPath(const QString &path, const QString &explicitCharset = {});
    void setFilePath(const QString &path);
    void setEncoding(const QString &encoding);
    void setError(const QString &message);
    void clearErrorIfNeeded();
    void updateAutosaveTimer();
    void writeAutosave();
    void backupOriginal(const QString &path);
    void requestLinkedMedia(const QString &path);
    void updateSaveProperties(AssFile &file, const QString &path);

    AssFile *file_;
    SubtitleGridModel *gridModel_;
    UndoManager *undoManager_;
    QString file_path_;
    QString last_error_;
    QString encoding_ = QStringLiteral("UTF-8");
    /// Display name of a document recovered from an autosave (no file path).
    QString recovered_name_;
    QString recovery_source_;
    QVariantMap selected_recovery_;
    QTimer autosave_timer_;
    QTimer save_change_timer_;
    bool autosave_pending_ = false;
    bool loading_document_ = false;
    bool layout_res_explicitly_cleared_ = false;
    QString linked_video_path_;
    QString linked_audio_path_;
    QString linked_timecodes_path_;
    QString linked_keyframes_path_;
    double video_zoom_ = 0.;
    int video_frame_ = 0;
    int grid_scroll_position_ = 0;
    std::function<QSize()> video_resolution_provider_;
    std::function<QSize()> video_display_resolution_provider_;
    agi::signal::Connection autosave_enabled_subscription_;
    agi::signal::Connection autosave_interval_subscription_;
};
