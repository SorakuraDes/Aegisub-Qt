#pragma once

// agi::signal has members named `slots`, which Qt's macros would mangle;
// keep libaegisub headers before Qt headers.
#include <libaegisub/signal.h>

#include "asr_secret_store.h"
#include "asr_service.h"
#include "asr_types.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

class AssFile;
class AudioViewModel;
class SubtitleGridModel;
class TranslationService;
class UndoManager;

class AsrViewModel final : public QObject {
    Q_OBJECT

    // Audio / readiness
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY audioStateChanged)
    Q_PROPERTY(QString audioSummary READ audioSummary NOTIFY audioStateChanged)
    Q_PROPERTY(bool isConfigValid READ isConfigValid NOTIFY readinessChanged)
    Q_PROPERTY(bool canStart READ canStart NOTIFY readinessChanged)
    Q_PROPERTY(bool selectionAvailable READ selectionAvailable NOTIFY selectionStateChanged)
    Q_PROPERTY(QString selectionRangeText READ selectionRangeText NOTIFY selectionStateChanged)

    // Shared settings
    Q_PROPERTY(int backendMode READ backendMode WRITE setBackendMode NOTIFY settingsChanged)
    Q_PROPERTY(int audioRange READ audioRange WRITE setAudioRange NOTIFY settingsChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY settingsChanged)
    Q_PROPERTY(QString prompt READ prompt WRITE setPrompt NOTIFY settingsChanged)
    Q_PROPERTY(int writeMode READ writeMode WRITE setWriteMode NOTIFY settingsChanged)
    Q_PROPERTY(QString targetStyle READ targetStyle WRITE setTargetStyle NOTIFY targetStyleChanged)
    Q_PROPERTY(QStringList availableStyles READ availableStyles NOTIFY stylesChanged)

    // Backend A: Cloud / OpenAI-compatible HTTP API
    Q_PROPERTY(QString baseUrl READ baseUrl WRITE setBaseUrl NOTIFY settingsChanged)
    Q_PROPERTY(QString apiKey READ apiKey WRITE setApiKey NOTIFY apiKeyChanged)
    Q_PROPERTY(bool saveApiKey READ saveApiKey WRITE setSaveApiKey NOTIFY saveApiKeyChanged)
    Q_PROPERTY(QString model READ model WRITE setModel NOTIFY settingsChanged)

    // Backend B: Local CLI engine
    Q_PROPERTY(int cliPreset READ cliPreset WRITE setCliPreset NOTIFY settingsChanged)
    Q_PROPERTY(QString whisperExePath READ whisperExePath WRITE setWhisperExePath NOTIFY settingsChanged)
    Q_PROPERTY(QString whisperModelPath READ whisperModelPath WRITE setWhisperModelPath NOTIFY settingsChanged)
    Q_PROPERTY(QString whisperExtraArgs READ whisperExtraArgs WRITE setWhisperExtraArgs NOTIFY settingsChanged)
    Q_PROPERTY(QString customExePath READ customExePath WRITE setCustomExePath NOTIFY settingsChanged)
    Q_PROPERTY(QString customModelPath READ customModelPath WRITE setCustomModelPath NOTIFY settingsChanged)
    Q_PROPERTY(QString customArgsTemplate READ customArgsTemplate WRITE setCustomArgsTemplate NOTIFY settingsChanged)

    // Runtime state
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorChanged)
    Q_PROPERTY(QString logText READ logText NOTIFY logTextChanged)
    Q_PROPERTY(int recognizedCount READ recognizedCount NOTIFY resultSummaryChanged)
    Q_PROPERTY(qint64 elapsedMs READ elapsedMs NOTIFY resultSummaryChanged)
    Q_PROPERTY(bool hasResultSummary READ hasResultSummary NOTIFY resultSummaryChanged)

public:
    enum AsrBackendMode {
        CloudApi = 0,
        LocalCli = 1,
    };
    Q_ENUM(AsrBackendMode)

    enum AsrAudioRange {
        FullAudio = 0,
        Selection = 1,
    };
    Q_ENUM(AsrAudioRange)

    enum AsrWriteMode {
        Append = 0,
        InsertAfterActive = 1,
        ReplaceSelection = 2,
    };
    Q_ENUM(AsrWriteMode)

    enum AsrCliPreset {
        WhisperCpp = 0,
        CustomCli = 1,
    };
    Q_ENUM(AsrCliPreset)

    AsrViewModel(AssFile *file,
                 SubtitleGridModel *gridModel,
                 AudioViewModel *audioVM,
                 UndoManager *undoManager,
                 TranslationService *i18n,
                 QObject *parent = nullptr);
    ~AsrViewModel() override;

    // Audio / readiness
    bool hasAudio() const;
    QString audioSummary() const;
    bool isConfigValid() const;
    bool canStart() const;
    bool selectionAvailable() const { return selection_available_; }
    QString selectionRangeText() const;

    // Shared settings
    int backendMode() const { return settings_.backendMode; }
    void setBackendMode(int mode);
    int audioRange() const { return settings_.audioRange; }
    void setAudioRange(int range);
    QString language() const { return settings_.language; }
    void setLanguage(const QString &language);
    QString prompt() const { return settings_.prompt; }
    void setPrompt(const QString &prompt);
    int writeMode() const { return settings_.writeMode; }
    void setWriteMode(int mode);
    QString targetStyle() const { return settings_.targetStyle; }
    void setTargetStyle(const QString &style);
    QStringList availableStyles() const { return available_styles_; }

    // Backend A
    QString baseUrl() const { return settings_.baseUrl; }
    void setBaseUrl(const QString &url);
    QString apiKey() const { return settings_.apiKey; }
    void setApiKey(const QString &key);
    bool saveApiKey() const { return settings_.saveApiKey; }
    void setSaveApiKey(bool save);
    QString model() const { return settings_.model; }
    void setModel(const QString &model);

    // Backend B
    int cliPreset() const { return settings_.cliPreset; }
    void setCliPreset(int preset);
    QString whisperExePath() const { return settings_.whisperExePath; }
    void setWhisperExePath(const QString &path);
    QString whisperModelPath() const { return settings_.whisperModelPath; }
    void setWhisperModelPath(const QString &path);
    QString whisperExtraArgs() const { return settings_.whisperExtraArgs; }
    void setWhisperExtraArgs(const QString &args);
    QString customExePath() const { return settings_.customExePath; }
    void setCustomExePath(const QString &path);
    QString customModelPath() const { return settings_.customModelPath; }
    void setCustomModelPath(const QString &path);
    QString customArgsTemplate() const { return settings_.customArgsTemplate; }
    void setCustomArgsTemplate(const QString &tmpl);

    // Runtime state
    bool running() const { return running_; }
    double progress() const { return progress_; }
    QString statusText() const;
    QString errorText() const;
    QString logText() const { return log_text_; }
    int recognizedCount() const { return recognized_count_; }
    qint64 elapsedMs() const { return elapsed_ms_; }
    bool hasResultSummary() const { return has_result_summary_; }

    // Invokables
    Q_INVOKABLE void open();
    Q_INVOKABLE void handleDocumentReload();
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearLog();

    Q_INVOKABLE void setWhisperExeUrl(const QUrl &url);
    Q_INVOKABLE void setWhisperModelUrl(const QUrl &url);
    Q_INVOKABLE void setCustomExeUrl(const QUrl &url);
    Q_INVOKABLE void setCustomModelUrl(const QUrl &url);

    Q_INVOKABLE AsrService *service() const { return service_; }

signals:
    void audioStateChanged();
    void selectionStateChanged();
    void readinessChanged();
    void settingsChanged();
    void targetStyleChanged();
    void stylesChanged();
    void apiKeyChanged();
    void saveApiKeyChanged();
    void runningChanged();
    void progressChanged();
    void statusChanged();
    void errorChanged();
    void logTextChanged();
    void resultSummaryChanged();

private:
    void loadSettings();
    void persistSettings();
    void refreshStyles();
    void updateSelectionState();
    void handleAudioChanged();
    void handleUndoRestored();
    void handleLanguageChanged();
    void invalidateActiveRun();

    void onServiceProgress(double progress, const QString &statusKey, const QString &statusDetail);
    void onServiceLogAppended(const QString &chunk);
    void onServiceFinished(const AsrResult &result);

    bool applySegments(const QVector<AsrSegment> &segments, qint64 offsetMs);

    void setStatus(const QString &key, const QString &detail = QString(), const QString &detail2 = QString());
    void setError(const QString &key, const QString &detail = QString(), const QString &fallback = QString());
    void clearError();
    QString translateTemplate(const QString &key,
                              const QString &arg1 = QString(),
                              const QString &arg2 = QString(),
                              const QString &fallback = QString()) const;
    QString formatTimeMs(qint64 ms) const;

    AssFile *file_ = nullptr;
    SubtitleGridModel *grid_model_ = nullptr;
    AudioViewModel *audio_vm_ = nullptr;
    UndoManager *undo_manager_ = nullptr;
    TranslationService *i18n_ = nullptr;
    AsrService *service_ = nullptr;

    AsrPersistedSettings settings_;
    QStringList available_styles_;

    bool selection_available_ = false;
    qint64 selection_start_ms_ = 0;
    qint64 selection_end_ms_ = 0;

    bool running_ = false;
    double progress_ = 0.0;
    QString status_key_;
    QString status_arg1_;
    QString status_arg2_;
    QString error_key_;
    QString error_detail_;
    QString error_fallback_;
    QString log_text_;
    int recognized_count_ = 0;
    qint64 elapsed_ms_ = 0;
    bool has_result_summary_ = false;

    quint64 request_epoch_ = 0;
    quint64 active_epoch_ = 0;
    qint64 pending_offset_ms_ = 0;

    agi::signal::Connection commit_connection_;
};
