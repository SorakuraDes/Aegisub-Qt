// ass_file.h first: agi::signal has members named `slots`, which Qt's macros
// would mangle if a Qt header were parsed first.
#include "../../ass_file.h"
#include "../../ass_dialogue.h"
#include <libaegisub/ass/time.h>

#include "asr_vm.h"
#include "asr_audio_exporter.h"
#include "../commit_bridge.h"
#include "../qt_path.h"
#include "../viewmodels/audio_vm.h"
#include "../viewmodels/subtitle_grid_model.h"
#include "../viewmodels/translation_service.h"
#include "../viewmodels/undo_manager.h"

#include <QFileInfo>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

std::string toUtf8StdString(const QString &value) {
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), size_t(bytes.size()));
}

QString normalizeAssDialogueText(QString text) {
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text.replace(QLatin1Char('\n'), QStringLiteral("\\N"));
    return text.trimmed();
}

} // namespace

AsrViewModel::AsrViewModel(AssFile *file,
                           SubtitleGridModel *gridModel,
                           AudioViewModel *audioVM,
                           UndoManager *undoManager,
                           TranslationService *i18n,
                           QObject *parent)
    : QObject(parent)
    , file_(file)
    , grid_model_(gridModel)
    , audio_vm_(audioVM)
    , undo_manager_(undoManager)
    , i18n_(i18n)
    , service_(new AsrService(this)) {
    loadSettings();
    refreshStyles();
    updateSelectionState();

    if (file_) {
        commit_connection_ = file_->AddCommitListener([this](int type, const AssDialogue *) {
            if (type & AssFile::COMMIT_STYLES)
                refreshStyles();
            if (type & (AssFile::COMMIT_DIAG_TIME | AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_META))
                updateSelectionState();
        });
    }

    if (audio_vm_) {
        connect(audio_vm_, &AudioViewModel::audioChanged, this, &AsrViewModel::handleAudioChanged);
        connect(audio_vm_, &AudioViewModel::activeTimesChanged, this, &AsrViewModel::updateSelectionState);
    }

    if (grid_model_) {
        connect(grid_model_, &SubtitleGridModel::selectionCountChanged, this, &AsrViewModel::updateSelectionState);
        connect(grid_model_, &SubtitleGridModel::activeRowChanged, this, &AsrViewModel::updateSelectionState);
        connect(grid_model_, &SubtitleGridModel::modelReset, this, &AsrViewModel::updateSelectionState);
        connect(grid_model_, &SubtitleGridModel::gridStructureUpdated, this, &AsrViewModel::updateSelectionState);
    }

    if (undo_manager_) {
        connect(undo_manager_, &UndoManager::restored, this, &AsrViewModel::handleUndoRestored);
    }

    if (i18n_) {
        connect(i18n_, &TranslationService::languageChanged, this, &AsrViewModel::handleLanguageChanged);
    }

    connect(service_, &AsrService::progressChanged, this, &AsrViewModel::onServiceProgress);
    connect(service_, &AsrService::logAppended, this, &AsrViewModel::onServiceLogAppended);
    connect(service_, &AsrService::finished, this, &AsrViewModel::onServiceFinished);
}

AsrViewModel::~AsrViewModel() {
    commit_connection_.Disconnect();
    ++request_epoch_;
    if (service_ && service_->isRunning()) {
        service_->cancel();
    }
}

bool AsrViewModel::hasAudio() const {
    return audio_vm_ && audio_vm_->hasAudio();
}

QString AsrViewModel::audioSummary() const {
    if (!hasAudio())
        return translateTemplate(QStringLiteral("No audio loaded"));

    QString name = audio_vm_->audioName().trimmed();
    if (name.isEmpty())
        name = QFileInfo(audio_vm_->filePath()).fileName();
    if (name.isEmpty())
        name = translateTemplate(QStringLiteral("Audio"));

    return QStringLiteral("%1 (%2 Hz, %3)")
        .arg(name)
        .arg(audio_vm_->sampleRate())
        .arg(formatTimeMs(audio_vm_->durationMs()));
}

bool AsrViewModel::isConfigValid() const {
    if (settings_.backendMode == CloudApi) {
        const QUrl url(settings_.baseUrl.trimmed());
        const bool validScheme =
            url.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0 ||
            url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0;
        return url.isValid() && validScheme && !url.host().isEmpty() && !settings_.model.trimmed().isEmpty();
    }

    if (settings_.cliPreset == WhisperCpp) {
        return !settings_.whisperExePath.trimmed().isEmpty() &&
               !settings_.whisperModelPath.trimmed().isEmpty();
    }
    return !settings_.customExePath.trimmed().isEmpty();
}

bool AsrViewModel::canStart() const {
    return hasAudio() &&
           !running_ &&
           isConfigValid() &&
           (settings_.audioRange != Selection || selection_available_);
}

QString AsrViewModel::selectionRangeText() const {
    if (!selection_available_)
        return translateTemplate(QStringLiteral("No valid selection"));
    return QStringLiteral("%1 - %2")
        .arg(formatTimeMs(selection_start_ms_), formatTimeMs(selection_end_ms_));
}

void AsrViewModel::setBackendMode(int mode) {
    const int clamped = (mode == LocalCli) ? LocalCli : CloudApi;
    if (settings_.backendMode == clamped)
        return;
    settings_.backendMode = clamped;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setAudioRange(int range) {
    const int clamped = (range == Selection) ? Selection : FullAudio;
    if (settings_.audioRange == clamped)
        return;
    settings_.audioRange = clamped;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setLanguage(const QString &language) {
    const QString normalized = language.trimmed();
    const QString effective = normalized.isEmpty() ? QStringLiteral("auto") : normalized;
    if (settings_.language == effective)
        return;
    settings_.language = effective;
    persistSettings();
    emit settingsChanged();
}

void AsrViewModel::setPrompt(const QString &prompt) {
    if (settings_.prompt == prompt)
        return;
    settings_.prompt = prompt;
    persistSettings();
    emit settingsChanged();
}

void AsrViewModel::setWriteMode(int mode) {
    int clamped = Append;
    if (mode == InsertAfterActive)
        clamped = InsertAfterActive;
    else if (mode == ReplaceSelection)
        clamped = ReplaceSelection;

    if (settings_.writeMode == clamped)
        return;
    settings_.writeMode = clamped;
    persistSettings();
    emit settingsChanged();
}

void AsrViewModel::setTargetStyle(const QString &style) {
    if (settings_.targetStyle == style)
        return;
    settings_.targetStyle = style;
    persistSettings();
    emit targetStyleChanged();
}

void AsrViewModel::setBaseUrl(const QString &url) {
    if (settings_.baseUrl == url)
        return;
    settings_.baseUrl = url;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setApiKey(const QString &key) {
    if (settings_.apiKey == key)
        return;
    settings_.apiKey = key;
    if (settings_.saveApiKey)
        persistSettings();
    emit apiKeyChanged();
}

void AsrViewModel::setSaveApiKey(bool save) {
    if (settings_.saveApiKey == save)
        return;
    settings_.saveApiKey = save;
    // Always persist immediately so toggling off scrubs any stored apiKeyEncrypted on disk.
    persistSettings();
    emit saveApiKeyChanged();
}

void AsrViewModel::setModel(const QString &model) {
    if (settings_.model == model)
        return;
    settings_.model = model;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setCliPreset(int preset) {
    const int clamped = (preset == CustomCli) ? CustomCli : WhisperCpp;
    if (settings_.cliPreset == clamped)
        return;
    settings_.cliPreset = clamped;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setWhisperExePath(const QString &path) {
    const QString normalized = aegisub_qt::normalizeLocalFilePath(path);
    if (settings_.whisperExePath == normalized)
        return;
    settings_.whisperExePath = normalized;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setWhisperModelPath(const QString &path) {
    const QString normalized = aegisub_qt::normalizeLocalFilePath(path);
    if (settings_.whisperModelPath == normalized)
        return;
    settings_.whisperModelPath = normalized;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setWhisperExtraArgs(const QString &args) {
    if (settings_.whisperExtraArgs == args)
        return;
    settings_.whisperExtraArgs = args;
    persistSettings();
    emit settingsChanged();
}

void AsrViewModel::setCustomExePath(const QString &path) {
    const QString normalized = aegisub_qt::normalizeLocalFilePath(path);
    if (settings_.customExePath == normalized)
        return;
    settings_.customExePath = normalized;
    persistSettings();
    emit settingsChanged();
    emit readinessChanged();
}

void AsrViewModel::setCustomModelPath(const QString &path) {
    const QString normalized = aegisub_qt::normalizeLocalFilePath(path);
    if (settings_.customModelPath == normalized)
        return;
    settings_.customModelPath = normalized;
    persistSettings();
    emit settingsChanged();
}

void AsrViewModel::setCustomArgsTemplate(const QString &tmpl) {
    if (settings_.customArgsTemplate == tmpl)
        return;
    settings_.customArgsTemplate = tmpl;
    persistSettings();
    emit settingsChanged();
}

QString AsrViewModel::statusText() const {
    if (status_key_.isEmpty())
        return QString();
    return translateTemplate(status_key_, status_arg1_, status_arg2_);
}

QString AsrViewModel::errorText() const {
    if (error_key_.isEmpty() && error_fallback_.isEmpty())
        return QString();
    return translateTemplate(error_key_, error_detail_, QString(), error_fallback_);
}

void AsrViewModel::open() {
    refreshStyles();
    updateSelectionState();
    emit audioStateChanged();
    emit readinessChanged();
    if (!running_) {
        clearError();
        if (!has_result_summary_)
            setStatus(QString());
    }
}

void AsrViewModel::handleDocumentReload() {
    invalidateActiveRun();
    refreshStyles();
    updateSelectionState();
    if (!running_) {
        clearError();
        setStatus(QString());
        if (has_result_summary_ || recognized_count_ != 0 || elapsed_ms_ != 0) {
            has_result_summary_ = false;
            recognized_count_ = 0;
            elapsed_ms_ = 0;
            emit resultSummaryChanged();
        }
    }
}

bool AsrViewModel::start() {
    if (!canStart())
        return false;

    updateSelectionState();
    clearError();
    if (has_result_summary_ || recognized_count_ != 0 || elapsed_ms_ != 0) {
        has_result_summary_ = false;
        recognized_count_ = 0;
        elapsed_ms_ = 0;
        emit resultSummaryChanged();
    }
    if (!log_text_.isEmpty()) {
        log_text_.clear();
        emit logTextChanged();
    }

    qint64 startMs = 0;
    qint64 endMs = -1;
    if (settings_.audioRange == Selection) {
        if (!selection_available_ || selection_end_ms_ <= selection_start_ms_) {
            setError(QStringLiteral("Selected audio range is empty."));
            return false;
        }
        startMs = selection_start_ms_;
        endMs = selection_end_ms_;
    }

    progress_ = -1.0;
    setStatus(QStringLiteral("Exporting audio..."));
    emit progressChanged();

    AsrAudioExportResult exp = AsrAudioExporter::exportWav(audio_vm_->bridge(), startMs, endMs);
    if (!exp.ok) {
        progress_ = 0.0;
        setStatus(QString());
        setError(exp.errorKey, exp.errorDetail, exp.errorMessage);
        emit progressChanged();
        return false;
    }

    pending_offset_ms_ = exp.offsetMs;

    AsrRequestConfig config;
    config.backend = (settings_.backendMode == LocalCli)
        ? ::AsrBackendMode::LocalCli
        : ::AsrBackendMode::CloudApi;
    config.wavPath = exp.wavPath;
    config.language = settings_.language;
    config.prompt = settings_.prompt;
    config.audioDurationMs = exp.durationMs;
    config.baseUrl = settings_.baseUrl;
    config.apiKey = settings_.apiKey;
    config.model = settings_.model;
    config.cliPreset = (settings_.cliPreset == CustomCli)
        ? ::AsrCliPreset::CustomCli
        : ::AsrCliPreset::WhisperCpp;
    config.whisperExePath = settings_.whisperExePath;
    config.whisperModelPath = settings_.whisperModelPath;
    config.whisperExtraArgs = settings_.whisperExtraArgs;
    config.customExePath = settings_.customExePath;
    config.customModelPath = settings_.customModelPath;
    config.customArgsTemplate = settings_.customArgsTemplate;

    active_epoch_ = ++request_epoch_;
    running_ = true;
    progress_ = -1.0;
    setStatus(QStringLiteral("Starting recognition..."));
    emit runningChanged();
    emit readinessChanged();
    emit progressChanged();

    service_->start(config, std::move(exp.tempDir));
    return running_ || error_key_.isEmpty();
}

void AsrViewModel::cancel() {
    if (!running_)
        return;
    setStatus(QStringLiteral("Cancelling..."));
    service_->cancel();
}

void AsrViewModel::clearLog() {
    if (log_text_.isEmpty())
        return;
    log_text_.clear();
    emit logTextChanged();
}

void AsrViewModel::setWhisperExeUrl(const QUrl &url) {
    const QString local = aegisub_qt::normalizeLocalFilePath(url);
    if (!local.isEmpty())
        setWhisperExePath(local);
}

void AsrViewModel::setWhisperModelUrl(const QUrl &url) {
    const QString local = aegisub_qt::normalizeLocalFilePath(url);
    if (!local.isEmpty())
        setWhisperModelPath(local);
}

void AsrViewModel::setCustomExeUrl(const QUrl &url) {
    const QString local = aegisub_qt::normalizeLocalFilePath(url);
    if (!local.isEmpty())
        setCustomExePath(local);
}

void AsrViewModel::setCustomModelUrl(const QUrl &url) {
    const QString local = aegisub_qt::normalizeLocalFilePath(url);
    if (!local.isEmpty())
        setCustomModelPath(local);
}

void AsrViewModel::loadSettings() {
    AsrPersistedSettings loaded;
    if (AsrSecretStore::load(loaded)) {
        settings_ = std::move(loaded);
    }
    settings_.backendMode = (settings_.backendMode == LocalCli) ? LocalCli : CloudApi;
    settings_.audioRange = (settings_.audioRange == Selection) ? Selection : FullAudio;
    if (settings_.writeMode != InsertAfterActive && settings_.writeMode != ReplaceSelection)
        settings_.writeMode = Append;
    settings_.cliPreset = (settings_.cliPreset == CustomCli) ? CustomCli : WhisperCpp;
    if (settings_.language.trimmed().isEmpty())
        settings_.language = QStringLiteral("auto");
    if (settings_.targetStyle.trimmed().isEmpty())
        settings_.targetStyle = QStringLiteral("Default");
}

void AsrViewModel::persistSettings() {
    QString err;
    AsrSecretStore::save(settings_, &err);
}

void AsrViewModel::refreshStyles() {
    QStringList next;
    if (file_) {
        for (const auto &style : file_->GetStyles())
            next.append(QString::fromStdString(style));
    }
    if (next != available_styles_) {
        available_styles_ = next;
        emit stylesChanged();
    }

    if (!available_styles_.isEmpty() && !available_styles_.contains(settings_.targetStyle)) {
        const QString fallback = available_styles_.contains(QStringLiteral("Default"))
            ? QStringLiteral("Default")
            : available_styles_.first();
        if (settings_.targetStyle != fallback) {
            settings_.targetStyle = fallback;
            emit targetStyleChanged();
        }
    }
}

void AsrViewModel::updateSelectionState() {
    bool nextAvailable = false;
    qint64 nextStart = 0;
    qint64 nextEnd = 0;

    if (hasAudio()) {
        const qint64 totalDurationMs = std::max<qint64>(0, audio_vm_->durationMs());
        qint64 rawStart = 0;
        qint64 rawEnd = 0;

        const QList<int> selectedRows = grid_model_ ? grid_model_->sortedSelectedRows() : QList<int>{};
        if (selectedRows.size() > 1) {
            qint64 minStart = std::numeric_limits<qint64>::max();
            qint64 maxEnd = 0;
            bool found = false;
            for (const int row : selectedRows) {
                if (const auto *line = grid_model_->dialogueAt(row)) {
                    minStart = std::min<qint64>(minStart, int(line->Start));
                    maxEnd = std::max<qint64>(maxEnd, int(line->End));
                    found = true;
                }
            }
            if (found) {
                rawStart = minStart;
                rawEnd = maxEnd;
            }
        } else {
            rawStart = audio_vm_->activeStartMs();
            rawEnd = audio_vm_->activeEndMs();
            if (rawEnd <= rawStart && grid_model_) {
                if (const auto *active = grid_model_->getActiveDialogue()) {
                    if (int(active->End) > int(active->Start)) {
                        rawStart = int(active->Start);
                        rawEnd = int(active->End);
                    }
                }
            }
        }

        nextStart = std::clamp<qint64>(rawStart, 0, totalDurationMs);
        nextEnd = std::clamp<qint64>(rawEnd, nextStart, totalDurationMs);
        nextAvailable = (nextEnd > nextStart);
    }

    const bool changed = (selection_available_ != nextAvailable) ||
                         (selection_start_ms_ != nextStart) ||
                         (selection_end_ms_ != nextEnd);
    selection_available_ = nextAvailable;
    selection_start_ms_ = nextStart;
    selection_end_ms_ = nextEnd;

    if (changed) {
        emit selectionStateChanged();
        emit readinessChanged();
    }
}

void AsrViewModel::handleAudioChanged() {
    if (running_)
        invalidateActiveRun();
    updateSelectionState();
    emit audioStateChanged();
    emit readinessChanged();
}

void AsrViewModel::handleUndoRestored() {
    invalidateActiveRun();
    refreshStyles();
    updateSelectionState();
}

void AsrViewModel::handleLanguageChanged() {
    emit audioStateChanged();
    emit selectionStateChanged();
    emit statusChanged();
    emit errorChanged();
}

void AsrViewModel::invalidateActiveRun() {
    ++request_epoch_;
    if (running_) {
        setStatus(QStringLiteral("Cancelling..."));
        service_->cancel();
    }
}

void AsrViewModel::onServiceProgress(double progress, const QString &statusKey, const QString &statusDetail) {
    if (active_epoch_ != request_epoch_)
        return;

    if (progress_ != progress) {
        progress_ = progress;
        emit progressChanged();
    }
    setStatus(statusKey, statusDetail);
}

void AsrViewModel::onServiceLogAppended(const QString &chunk) {
    if (active_epoch_ != request_epoch_ || chunk.isEmpty())
        return;
    log_text_.append(chunk);
    emit logTextChanged();
}

void AsrViewModel::onServiceFinished(const AsrResult &result) {
    const bool stale = (active_epoch_ != request_epoch_);

    running_ = false;
    emit runningChanged();
    emit readinessChanged();

    if (stale) {
        progress_ = 0.0;
        emit progressChanged();
        setStatus(QString());
        return;
    }

    if (result.cancelled) {
        progress_ = 0.0;
        emit progressChanged();
        setStatus(QStringLiteral("Cancelled."));
        clearError();
        return;
    }

    if (!result.success) {
        progress_ = 0.0;
        emit progressChanged();
        setStatus(QString());
        setError(result.errorKey, result.errorDetail, result.errorMessage);
        return;
    }

    if (result.segments.isEmpty()) {
        progress_ = 0.0;
        emit progressChanged();
        setStatus(QString());
        setError(QStringLiteral("No speech segments were recognized."));
        return;
    }

    if (!applySegments(result.segments, pending_offset_ms_)) {
        progress_ = 0.0;
        emit progressChanged();
        setStatus(QString());
        setError(QStringLiteral("Failed to write recognized lines to subtitle script."));
        return;
    }

    progress_ = 1.0;
    emit progressChanged();

    recognized_count_ = int(result.segments.size());
    elapsed_ms_ = result.elapsedMs;
    has_result_summary_ = true;
    emit resultSummaryChanged();

    const QString secStr = QString::number(double(std::max<qint64>(0, result.elapsedMs)) / 1000.0, 'f', 2);
    setStatus(QStringLiteral("Recognized %1 line(s) in %2 s."), QString::number(recognized_count_), secStr);
    clearError();
}

bool AsrViewModel::applySegments(const QVector<AsrSegment> &segments, qint64 offsetMs) {
    if (!file_ || segments.isEmpty())
        return false;

    QString effectiveStyle = settings_.targetStyle.trimmed();
    if (effectiveStyle.isEmpty())
        effectiveStyle = available_styles_.value(0, QStringLiteral("Default"));
    const std::string styleUtf8 = toUtf8StdString(effectiveStyle);

    EntryList<AssDialogue>::iterator insertIt = file_->Events.end();
    std::vector<AssDialogue *> toRemove;

    if (settings_.writeMode == InsertAfterActive) {
        if (grid_model_) {
            if (AssDialogue *active = grid_model_->getActiveDialogue()) {
                insertIt = file_->Events.iterator_to(*active);
                ++insertIt;
            }
        }
    } else if (settings_.writeMode == ReplaceSelection) {
        QList<int> selectedRows = grid_model_ ? grid_model_->sortedSelectedRows() : QList<int>{};
        if (selectedRows.isEmpty() && grid_model_ && grid_model_->activeRow() >= 0)
            selectedRows << grid_model_->activeRow();

        if (grid_model_) {
            for (const int row : selectedRows) {
                if (AssDialogue *target = grid_model_->dialogueAt(row))
                    toRemove.push_back(target);
            }
        }
        if (!toRemove.empty())
            insertIt = file_->Events.iterator_to(*toRemove.front());
    }

    std::vector<AssDialogue *> created;
    created.reserve(size_t(segments.size()));
    for (const AsrSegment &seg : segments) {
        auto *line = new AssDialogue;
        const int start = static_cast<int>(agi::Time(
            int(std::clamp<qint64>(seg.startMs + offsetMs, 0, std::numeric_limits<int>::max()))));
        const int end = static_cast<int>(agi::Time(
            int(std::clamp<qint64>(seg.endMs + offsetMs, start, std::numeric_limits<int>::max()))));
        line->Start = start;
        line->End = end;
        line->Style = styleUtf8;
        line->Text = toUtf8StdString(normalizeAssDialogueText(seg.text));
        file_->Events.insert(insertIt, *line);
        created.push_back(line);
    }

    // Keep removed lines alive until after commit() so commit listeners never see dangling pointers.
    std::vector<std::unique_ptr<AssDialogue>> removed;
    removed.reserve(toRemove.size());
    for (AssDialogue *target : toRemove) {
        file_->Events.erase(file_->Events.iterator_to(*target));
        removed.emplace_back(target);
    }

    aegisub_qt::commit(file_, "AI Auto-Timing", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL);

    if (grid_model_) {
        QSet<const AssDialogue *> createdSet;
        createdSet.reserve(int(created.size()));
        for (const AssDialogue *ptr : created)
            createdSet.insert(ptr);

        QList<int> newRows;
        const int total = grid_model_->lineCount();
        for (int row = 0; row < total; ++row) {
            if (createdSet.contains(grid_model_->dialogueAt(row)))
                newRows.append(row);
        }
        if (!newRows.isEmpty())
            grid_model_->setAutomationSelection(newRows, newRows.first());
    }

    return true;
}

void AsrViewModel::setStatus(const QString &key, const QString &detail, const QString &detail2) {
    if (status_key_ == key && status_arg1_ == detail && status_arg2_ == detail2)
        return;
    status_key_ = key;
    status_arg1_ = detail;
    status_arg2_ = detail2;
    emit statusChanged();
}

void AsrViewModel::setError(const QString &key, const QString &detail, const QString &fallback) {
    if (error_key_ == key && error_detail_ == detail && error_fallback_ == fallback)
        return;
    error_key_ = key;
    error_detail_ = detail;
    error_fallback_ = fallback;
    emit errorChanged();
}

void AsrViewModel::clearError() {
    if (error_key_.isEmpty() && error_detail_.isEmpty() && error_fallback_.isEmpty())
        return;
    error_key_.clear();
    error_detail_.clear();
    error_fallback_.clear();
    emit errorChanged();
}

QString AsrViewModel::translateTemplate(const QString &key,
                                        const QString &arg1,
                                        const QString &arg2,
                                        const QString &fallback) const {
    if (key.isEmpty())
        return fallback;
    QString text = i18n_ ? i18n_->t(key) : key;
    if (!arg1.isEmpty() && text.contains(QStringLiteral("%1")))
        text = text.arg(arg1);
    if (!arg2.isEmpty() && text.contains(QStringLiteral("%2")))
        text = text.arg(arg2);
    return text;
}

QString AsrViewModel::formatTimeMs(qint64 ms) const {
    const int clamped = int(std::clamp<qint64>(ms, 0, std::numeric_limits<int>::max()));
    return QString::fromStdString(agi::Time(clamped).GetAssFormatted());
}
