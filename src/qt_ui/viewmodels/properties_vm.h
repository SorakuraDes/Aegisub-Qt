#pragma once

// agi::signal has members named `slots`; keep this before any Qt header.
#include <libaegisub/signal.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class AssFile;
class TranslationService;
class UndoManager;
class VideoViewModel;

/// View model for the script properties dialog.
///
/// Edits the real in-memory AssFile ([Script Info] entries) that the wxWidgets
/// frontend would edit through dialog_properties.cpp. The dialog is batched:
/// QML reads scriptInfoValues(), the user edits local controls, and OK calls
/// applyScriptInfo() once so the whole form is a single COMMIT_SCRIPTINFO /
/// one Ctrl+Z step. The older per-field setters remain for callers that edit a
/// single property (and for the Stage 7/15 tests).
class PropertiesViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString scriptTitle READ scriptTitle WRITE setScriptTitle NOTIFY scriptTitleChanged)
    Q_PROPERTY(int playResX READ playResX WRITE setPlayResX NOTIFY playResXChanged)
    Q_PROPERTY(int playResY READ playResY WRITE setPlayResY NOTIFY playResYChanged)
    Q_PROPERTY(int layoutResX READ layoutResX WRITE setLayoutResX NOTIFY layoutResXChanged)
    Q_PROPERTY(int layoutResY READ layoutResY WRITE setLayoutResY NOTIFY layoutResYChanged)
    /// Every [Script Info] field the dialog edits, keyed by its ASS name.
    Q_PROPERTY(QVariantMap scriptInfo READ scriptInfoValues NOTIFY scriptInfoChanged)
    /// YCbCr Matrix choices, copied verbatim from the wx frontend's
    /// resolution_resampler.cpp MatrixNames().
    Q_PROPERTY(QStringList ycbcrMatrixOptions READ ycbcrMatrixOptions CONSTANT)
    Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY videoAvailabilityChanged)
    Q_PROPERTY(QString videoResolutionText READ videoResolutionText NOTIFY videoAvailabilityChanged)

public:
    PropertiesViewModel(AssFile *file, TranslationService *i18n, UndoManager *undoManager,
                        QObject *parent = nullptr);

    QString scriptTitle() const;
    void setScriptTitle(const QString &title);

    int playResX() const;
    void setPlayResX(int value);

    int playResY() const;
    void setPlayResY(int value);

    int layoutResX() const;
    void setLayoutResX(int value);

    int layoutResY() const;
    void setLayoutResY(int value);

    QVariantMap scriptInfoValues() const;
    QStringList ycbcrMatrixOptions() const;
    bool hasVideo() const;
    QString videoResolutionText() const;
    /// Display resolution of the open video as [width, height] (the original
    /// dialog's From Video / From video layout buttons). Empty without video.
    Q_INVOKABLE QVariantList videoResolution() const;
    /// Apply the whole form in one COMMIT_SCRIPTINFO. Only fields present in
    /// `values` are considered, and only actual differences are written, so
    /// unrelated [Script Info] entries are untouched.
    /// @return number of changed fields (0 = nothing committed)
    Q_INVOKABLE int applyScriptInfo(const QVariantMap &values);

    void setVideoViewModel(VideoViewModel *video);

    /// New/Open replaced the document: refresh all Script Info properties.
    Q_INVOKABLE void handleDocumentReload();

    /// Serialize the current AssFile to text and print it to the console.
    Q_INVOKABLE void dumpAss();

signals:
    void scriptTitleChanged();
    void playResXChanged();
    void playResYChanged();
    void layoutResXChanged();
    void layoutResYChanged();
    void scriptInfoChanged();
    void videoAvailabilityChanged();
    void layoutResExplicitlyClearedChanged(bool cleared);

private:
    void commitScriptInfo(const QString &description);
    /// AssFile commit slot: another view model (video open, resample, ...)
    /// updated [Script Info].
    void onFileCommitted(int type);
    /// UndoManager::restored slot: the [Script Info] section may have changed.
    void onRestored();
    void notifyScriptInfoChanged();

    AssFile *file_;
    TranslationService *i18n_;
    UndoManager *undo_manager_;
    VideoViewModel *video_ = nullptr;
    agi::signal::Connection commit_connection_;

    /// Coalesces consecutive keystrokes of the same field into one undo step.
    QTimer coalesce_timer_;
    int commit_id_ = -1;
};
