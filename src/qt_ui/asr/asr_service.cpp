#include "asr_service.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QHttpPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace {

QByteArray stripUtf8Bom(const QByteArray &data) {
    if (data.startsWith("\xEF\xBB\xBF"))
        return data.mid(3);
    return data;
}

bool parseTimestampMs(const QString &ts, qint64 &msOut) {
    static const QRegularExpression re(
        QStringLiteral(R"(^\s*(?:(\d{1,3}):)?(\d{1,2}):(\d{2})(?:[,.](\d+))?\s*$)"));
    const auto match = re.match(ts);
    if (!match.hasMatch())
        return false;

    const qint64 hours = match.captured(1).isEmpty() ? 0 : match.captured(1).toLongLong();
    const qint64 minutes = match.captured(2).toLongLong();
    const qint64 seconds = match.captured(3).toLongLong();
    QString fracStr = match.captured(4);
    qint64 millis = 0;
    if (!fracStr.isEmpty()) {
        if (fracStr.size() > 3)
            fracStr = fracStr.left(3);
        while (fracStr.size() < 3)
            fracStr.append(QLatin1Char('0'));
        millis = fracStr.toLongLong();
    }

    msOut = ((hours * 3600) + (minutes * 60) + seconds) * 1000 + millis;
    return true;
}

QString decodeProcessChunk(const QByteArray &bytes) {
    if (bytes.isEmpty())
        return QString();
    QString utf8 = QString::fromUtf8(bytes);
    if (utf8.contains(QChar::ReplacementCharacter) && !bytes.contains("\xEF\xBF\xBD")) {
        const QString local = QString::fromLocal8Bit(bytes);
        if (!local.isEmpty())
            return local;
    }
    return utf8;
}

QString extractServerErrorMessage(const QByteArray &body) {
    const QByteArray clean = stripUtf8Bom(body).trimmed();
    if (clean.isEmpty())
        return QString();

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(clean, &err);
    if (err.error == QJsonParseError::NoError && doc.isObject()) {
        const QJsonObject obj = doc.object();
        const QJsonValue errVal = obj.value(QStringLiteral("error"));
        if (errVal.isObject()) {
            const QString msg = errVal.toObject().value(QStringLiteral("message")).toString().trimmed();
            if (!msg.isEmpty())
                return msg;
        } else if (errVal.isString()) {
            const QString msg = errVal.toString().trimmed();
            if (!msg.isEmpty())
                return msg;
        }
        const QString msg = obj.value(QStringLiteral("message")).toString().trimmed();
        if (!msg.isEmpty())
            return msg;
    }

    QString text = QString::fromUtf8(clean).simplified();
    if (text.size() > 240)
        text = text.left(240) + QStringLiteral("...");
    return text;
}

QString resolveExecutable(const QString &exePath) {
    const QString trimmed = exePath.trimmed();
    if (trimmed.isEmpty())
        return QString();
    const QFileInfo info(trimmed);
    if (info.exists() && info.isFile())
        return info.absoluteFilePath();
    return QStandardPaths::findExecutable(trimmed);
}

QString replacePlaceholders(QString token,
                            const QString &audioPath,
                            const QString &modelPath,
                            const QString &lang,
                            const QString &outJson,
                            const QString &outSrt,
                            const QString &outDir) {
    token.replace(QStringLiteral("{audio}"), audioPath);
    token.replace(QStringLiteral("{model}"), modelPath);
    token.replace(QStringLiteral("{lang}"), lang);
    token.replace(QStringLiteral("{out_json}"), outJson);
    token.replace(QStringLiteral("{out_srt}"), outSrt);
    token.replace(QStringLiteral("{out_dir}"), outDir);
    return token;
}

} // namespace

AsrService::AsrService(QObject *parent)
    : QObject(parent)
    , networkManager_(new QNetworkAccessManager(this)) {
    killTimer_.setSingleShot(true);
    connect(&killTimer_, &QTimer::timeout, this, [this]() {
        if (activeProcess_ && activeProcess_->state() != QProcess::NotRunning)
            activeProcess_->kill();
    });
}

AsrService::~AsrService() {
    completionEmitted_ = true;
    running_ = false;
    killTimer_.stop();
    disconnect(&killTimer_, nullptr, this, nullptr);

    if (activeReply_) {
        disconnect(activeReply_, nullptr, this, nullptr);
        activeReply_->abort();
        activeReply_->deleteLater();
        activeReply_.clear();
    }

    if (activeUploadFile_) {
        activeUploadFile_->close();
        activeUploadFile_.clear();
    }

    if (activeProcess_) {
        disconnect(activeProcess_, nullptr, this, nullptr);
        if (activeProcess_->state() != QProcess::NotRunning) {
            activeProcess_->kill();
            activeProcess_->waitForFinished(1000);
        }
        activeProcess_->deleteLater();
        activeProcess_.clear();
    }

    ownedTempDir_.reset();
}

bool AsrService::isRunning() const {
    return running_;
}

void AsrService::setCancelKillTimeoutMs(int ms) {
    cancelKillTimeoutMs_ = std::max(10, ms);
}

void AsrService::start(const AsrRequestConfig &config,
                       std::unique_ptr<QTemporaryDir> ownedTempDir) {
    if (running_)
        return;

    activeUploadFile_.clear();
    activeConfig_ = config;
    ownedTempDir_ = std::move(ownedTempDir);
    expectedWhisperJsonPath_.clear();
    customJsonPath_.clear();
    customSrtPath_.clear();
    stdoutBuffer_.clear();
    logBuffer_.clear();
    running_ = true;
    cancelling_ = false;
    completionEmitted_ = false;
    elapsedTimer_.restart();

    const QFileInfo wavInfo(config.wavPath);
    if (config.wavPath.trimmed().isEmpty() || !wavInfo.exists() || !wavInfo.isFile()) {
        failWithKey(QStringLiteral("Input WAV file does not exist or cannot be read."));
        return;
    }

    if (config.backend == AsrBackendMode::CloudApi) {
        startCloudApi(config);
    } else {
        startLocalCli(config);
    }
}

void AsrService::cancel() {
    if (!running_ || cancelling_)
        return;

    cancelling_ = true;
    emit progressChanged(-1.0, QStringLiteral("Cancelling..."), QString());

    if (activeReply_) {
        activeReply_->abort();
    }
    if (activeProcess_) {
        if (activeProcess_->state() != QProcess::NotRunning) {
            activeProcess_->terminate();
            killTimer_.start(cancelKillTimeoutMs_);
        }
    }
}

void AsrService::startCloudApi(const AsrRequestConfig &config) {
    QUrl endpointUrl(config.baseUrl.trimmed());
    if (!endpointUrl.isValid() ||
        (endpointUrl.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) != 0 &&
         endpointUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0) ||
        endpointUrl.host().isEmpty()) {
        failWithKey(QStringLiteral("Invalid API Base URL. Please enter an http:// or https:// URL."));
        return;
    }

    const QString model = config.model.trimmed();
    if (model.isEmpty()) {
        failWithKey(QStringLiteral("Please enter a model name."));
        return;
    }

    QString path = endpointUrl.path();
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    if (!path.endsWith(QStringLiteral("/audio/transcriptions")))
        path += QStringLiteral("/audio/transcriptions");
    endpointUrl.setPath(path);

    auto *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);

    auto *wavFile = new QFile(config.wavPath, multiPart);
    if (!wavFile->open(QIODevice::ReadOnly)) {
        const QString errStr = wavFile->errorString();
        delete multiPart;
        failWithKey(QStringLiteral("Failed to read WAV file: %1"), errStr);
        return;
    }

    QHttpPart filePart;
    filePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QVariant(QStringLiteral("form-data; name=\"file\"; filename=\"audio.wav\"")));
    filePart.setHeader(QNetworkRequest::ContentTypeHeader,
                       QVariant(QStringLiteral("audio/wav")));
    filePart.setBodyDevice(wavFile);
    multiPart->append(filePart);

    auto appendTextPart = [multiPart](const QString &name, const QByteArray &value) {
        QHttpPart part;
        part.setHeader(QNetworkRequest::ContentDispositionHeader,
                       QVariant(QStringLiteral("form-data; name=\"%1\"").arg(name)));
        part.setBody(value);
        multiPart->append(part);
    };

    appendTextPart(QStringLiteral("model"), model.toUtf8());
    appendTextPart(QStringLiteral("response_format"), QByteArrayLiteral("verbose_json"));
    appendTextPart(QStringLiteral("timestamp_granularities[]"), QByteArrayLiteral("segment"));

    const QString lang = config.language.trimmed();
    if (!lang.isEmpty() && lang != QLatin1String("auto"))
        appendTextPart(QStringLiteral("language"), lang.toUtf8());

    const QString prompt = config.prompt.trimmed();
    if (!prompt.isEmpty())
        appendTextPart(QStringLiteral("prompt"), prompt.toUtf8());

    QNetworkRequest request(endpointUrl);
    if (!config.apiKey.isEmpty()) {
        request.setRawHeader("Authorization",
                             QByteArrayLiteral("Bearer ") + config.apiKey.toUtf8());
    }

    emit progressChanged(0.0, QStringLiteral("Uploading audio..."), QString());

    activeUploadFile_ = wavFile;
    QNetworkReply *reply = networkManager_->post(request, multiPart);
    multiPart->setParent(reply);
    activeReply_ = reply;

    connect(reply, &QNetworkReply::uploadProgress, this, [this](qint64 sent, qint64 total) {
        if (cancelling_ || completionEmitted_)
            return;
        if (total > 0) {
            if (sent < total) {
                const double progress = 0.5 * (double(sent) / double(total));
                emit progressChanged(progress, QStringLiteral("Uploading audio..."), QString());
            } else {
                emit progressChanged(-1.0, QStringLiteral("Waiting for transcription..."), QString());
            }
        }
    });

    const qint64 fallbackDurationMs = config.audioDurationMs;
    connect(reply, &QNetworkReply::finished, this, [this, reply, fallbackDurationMs]() {
        handleReplyFinished(reply, fallbackDurationMs);
    });
}

void AsrService::handleReplyFinished(QNetworkReply *reply, qint64 fallbackDurationMs) {
    if (!reply || completionEmitted_)
        return;

    AsrResult result;
    result.elapsedMs = elapsedTimer_.elapsed();

    if (cancelling_ || reply->error() == QNetworkReply::OperationCanceledError) {
        result.cancelled = true;
        result.success = false;
        completeRun(result);
        return;
    }

    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->readAll();
    const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();

    if (reply->error() != QNetworkReply::NoError || statusCode >= 400) {
        if (statusCode > 0) {
            const QString serverMsg = extractServerErrorMessage(body);
            result.errorKey = QStringLiteral("ASR HTTP error: %1");
            result.errorDetail = serverMsg.isEmpty()
                ? QStringLiteral("HTTP %1").arg(statusCode)
                : QStringLiteral("HTTP %1: %2").arg(statusCode).arg(serverMsg);
        } else {
            result.errorKey = QStringLiteral("ASR network error: %1");
            result.errorDetail = reply->errorString();
        }
        result.errorMessage = result.errorKey.arg(result.errorDetail);
        completeRun(result);
        return;
    }

    QString parseError;
    if (!parseOpenAiResponse(body, contentType, fallbackDurationMs, result.segments, &parseError)) {
        result.errorKey = QStringLiteral("Failed to parse ASR response: %1");
        result.errorDetail = parseError;
        result.errorMessage = result.errorKey.arg(parseError);
        completeRun(result);
        return;
    }

    result.success = true;
    completeRun(result);
}

void AsrService::startLocalCli(const AsrRequestConfig &config) {
    if (!ownedTempDir_ || !ownedTempDir_->isValid()) {
        ownedTempDir_ = std::make_unique<QTemporaryDir>(
            QDir::tempPath() + QStringLiteral("/aegisub-asr-cli-XXXXXX"));
        ownedTempDir_->setAutoRemove(true);
        if (!ownedTempDir_->isValid()) {
            failWithKey(QStringLiteral("Failed to create temporary directory for ASR CLI output."));
            return;
        }
    }

    const QString exeInput = (config.cliPreset == AsrCliPreset::WhisperCpp)
        ? config.whisperExePath.trimmed()
        : config.customExePath.trimmed();
    const QString resolvedExe = resolveExecutable(exeInput);
    if (resolvedExe.isEmpty()) {
        failWithKey(QStringLiteral("ASR executable not found: %1"), exeInput);
        return;
    }

    const QString tempDirPath = ownedTempDir_->path();
    const QString lang = config.language.trimmed();
    QStringList args;

    if (config.cliPreset == AsrCliPreset::WhisperCpp) {
        const QString modelPath = config.whisperModelPath.trimmed();
        const QFileInfo modelInfo(modelPath);
        if (modelPath.isEmpty() || !modelInfo.exists() || !modelInfo.isFile()) {
            failWithKey(QStringLiteral("Whisper model file not found: %1"), modelPath);
            return;
        }

        const QString outBase = QDir(tempDirPath).filePath(QStringLiteral("asr_out"));
        expectedWhisperJsonPath_ = outBase + QStringLiteral(".json");

        args << QStringLiteral("-m") << modelPath
             << QStringLiteral("-f") << config.wavPath
             << QStringLiteral("-oj")
             << QStringLiteral("-of") << outBase;

        if (!lang.isEmpty() && lang != QLatin1String("auto"))
            args << QStringLiteral("-l") << lang;

        const QString prompt = config.prompt.trimmed();
        if (!prompt.isEmpty())
            args << QStringLiteral("--prompt") << prompt;

        if (!config.whisperExtraArgs.trimmed().isEmpty())
            args << splitCommandArgs(config.whisperExtraArgs);
    } else {
        customJsonPath_ = QDir(tempDirPath).filePath(QStringLiteral("custom_out.json"));
        customSrtPath_ = QDir(tempDirPath).filePath(QStringLiteral("custom_out.srt"));

        const QString langArg = lang.isEmpty() ? QStringLiteral("auto") : lang;
        const QString modelPath = config.customModelPath.trimmed();
        const QStringList rawTokens = splitCommandArgs(config.customArgsTemplate);
        for (const QString &token : rawTokens) {
            args << replacePlaceholders(token,
                                        config.wavPath,
                                        modelPath,
                                        langArg,
                                        customJsonPath_,
                                        customSrtPath_,
                                        tempDirPath);
        }
    }

    auto *process = new QProcess(this);
    activeProcess_ = process;

    connect(process, &QProcess::readyReadStandardOutput, this, [this]() {
        handleProcessOutput(false);
    });
    connect(process, &QProcess::readyReadStandardError, this, [this]() {
        handleProcessOutput(true);
    });
    connect(process, &QProcess::errorOccurred, this, &AsrService::handleProcessError);
    connect(process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this,
            &AsrService::handleProcessFinished);

    emit progressChanged(-1.0, QStringLiteral("Running local ASR engine..."), QString());
    process->start(resolvedExe, args);
}

void AsrService::handleProcessOutput(bool isStdErr) {
    if (!activeProcess_ || completionEmitted_)
        return;

    const QByteArray raw = isStdErr
        ? activeProcess_->readAllStandardError()
        : activeProcess_->readAllStandardOutput();
    if (raw.isEmpty())
        return;

    if (!isStdErr)
        stdoutBuffer_.append(raw);

    const QString chunk = decodeProcessChunk(raw);
    if (!chunk.isEmpty()) {
        logBuffer_.append(chunk);
        emit logAppended(chunk);
    }

    if (!cancelling_) {
        static const QRegularExpression progressRe(
            QStringLiteral(R"((?:whisper_print_progress|progress)[^\d]{0,20}(\d{1,3})\s*%)"),
            QRegularExpression::CaseInsensitiveOption);
        const auto match = progressRe.match(chunk);
        if (match.hasMatch()) {
            const int pct = std::clamp(match.captured(1).toInt(), 0, 100);
            emit progressChanged(double(pct) / 100.0,
                                 QStringLiteral("Recognizing speech..."),
                                 QString());
        } else {
            emit progressChanged(-1.0, QStringLiteral("Recognizing speech..."), QString());
        }
    }
}

void AsrService::handleProcessError(QProcess::ProcessError error) {
    if (completionEmitted_ || !activeProcess_)
        return;

    if (error != QProcess::FailedToStart && error != QProcess::Crashed)
        return;

    AsrResult result;
    result.elapsedMs = elapsedTimer_.elapsed();
    result.logOutput = logBuffer_;

    if (cancelling_) {
        result.cancelled = true;
        result.success = false;
        completeRun(result);
        return;
    }

    if (error == QProcess::FailedToStart) {
        result.errorKey = QStringLiteral("Failed to start ASR process: %1");
        result.errorDetail = activeProcess_->errorString();
    } else {
        result.errorKey = QStringLiteral("ASR process crashed or exited abnormally (%1)");
        result.errorDetail = activeProcess_->errorString();
    }
    result.errorMessage = result.errorKey.arg(result.errorDetail);
    completeRun(result);
}

void AsrService::handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    if (completionEmitted_)
        return;

    if (activeProcess_) {
        handleProcessOutput(false);
        handleProcessOutput(true);
    }

    AsrResult result;
    result.elapsedMs = elapsedTimer_.elapsed();
    result.logOutput = logBuffer_;

    if (cancelling_) {
        result.cancelled = true;
        result.success = false;
        completeRun(result);
        return;
    }

    if (exitStatus == QProcess::CrashExit) {
        result.errorKey = QStringLiteral("ASR process crashed or exited abnormally (%1)");
        result.errorDetail = QStringLiteral("exit code %1").arg(exitCode);
        result.errorMessage = result.errorKey.arg(result.errorDetail);
        completeRun(result);
        return;
    }

    if (exitCode != 0) {
        result.errorKey = QStringLiteral("ASR process exited with code %1");
        result.errorDetail = QString::number(exitCode);
        result.errorMessage = result.errorKey.arg(result.errorDetail);
        completeRun(result);
        return;
    }

    QString parseError;
    bool parsed = false;

    if (activeConfig_.cliPreset == AsrCliPreset::WhisperCpp) {
        QFile jsonFile(expectedWhisperJsonPath_);
        if (!jsonFile.exists() || !jsonFile.open(QIODevice::ReadOnly)) {
            result.errorKey = QStringLiteral("Failed to parse ASR CLI output: %1");
            result.errorDetail = jsonFile.exists()
                ? jsonFile.errorString()
                : QStringLiteral("Expected output JSON not found: %1").arg(expectedWhisperJsonPath_);
            result.errorMessage = result.errorKey.arg(result.errorDetail);
            completeRun(result);
            return;
        }
        const QByteArray bytes = jsonFile.readAll();
        parsed = parseWhisperCppJson(bytes, result.segments, &parseError);
        if (!parsed) {
            QString fallbackErr;
            if (parseOpenAiResponse(bytes,
                                    QStringLiteral("application/json"),
                                    activeConfig_.audioDurationMs,
                                    result.segments,
                                    &fallbackErr)) {
                parsed = true;
            }
        }
    } else {
        if (!customJsonPath_.isEmpty() && QFileInfo::exists(customJsonPath_)) {
            QFile jsonFile(customJsonPath_);
            if (jsonFile.open(QIODevice::ReadOnly)) {
                const QByteArray bytes = jsonFile.readAll();
                parsed = parseOpenAiResponse(bytes,
                                             QStringLiteral("application/json"),
                                             activeConfig_.audioDurationMs,
                                             result.segments,
                                             &parseError);
                if (!parsed) {
                    parsed = parseWhisperCppJson(bytes, result.segments, &parseError);
                }
            } else {
                parseError = jsonFile.errorString();
            }
        } else if (!customSrtPath_.isEmpty() && QFileInfo::exists(customSrtPath_)) {
            QFile srtFile(customSrtPath_);
            if (srtFile.open(QIODevice::ReadOnly)) {
                parsed = parseSrtText(srtFile.readAll(), result.segments, &parseError);
            } else {
                parseError = srtFile.errorString();
            }
        } else if (!stdoutBuffer_.trimmed().isEmpty()) {
            parsed = parseOpenAiResponse(stdoutBuffer_,
                                         QStringLiteral("application/json"),
                                         activeConfig_.audioDurationMs,
                                         result.segments,
                                         &parseError);
            if (!parsed)
                parsed = parseWhisperCppJson(stdoutBuffer_, result.segments, &parseError);
            if (!parsed)
                parsed = parseSrtText(stdoutBuffer_, result.segments, &parseError);
        } else {
            parseError = QStringLiteral("No JSON, SRT, or stdout output was produced.");
        }
    }

    if (!parsed) {
        result.errorKey = QStringLiteral("Failed to parse ASR CLI output: %1");
        result.errorDetail = parseError;
        result.errorMessage = result.errorKey.arg(parseError);
        completeRun(result);
        return;
    }

    result.success = true;
    completeRun(result);
}

void AsrService::completeRun(const AsrResult &result) {
    if (completionEmitted_)
        return;

    completionEmitted_ = true;
    running_ = false;
    killTimer_.stop();

    if (activeReply_) {
        disconnect(activeReply_, nullptr, this, nullptr);
        activeReply_->deleteLater();
        activeReply_.clear();
    }

    if (activeUploadFile_) {
        activeUploadFile_->close();
        activeUploadFile_.clear();
    }

    if (activeProcess_) {
        disconnect(activeProcess_, nullptr, this, nullptr);
        activeProcess_->deleteLater();
        activeProcess_.clear();
    }

    ownedTempDir_.reset();

    emit finished(result);
}

void AsrService::failWithKey(const QString &errorKey, const QString &errorDetail) {
    AsrResult result;
    result.success = false;
    result.cancelled = false;
    result.elapsedMs = elapsedTimer_.elapsed();
    result.errorKey = errorKey;
    result.errorDetail = errorDetail;
    result.errorMessage = errorDetail.isEmpty() ? errorKey : errorKey.arg(errorDetail);
    result.logOutput = logBuffer_;
    completeRun(result);
}

bool AsrService::parseOpenAiResponse(const QByteArray &body,
                                     const QString &contentType,
                                     qint64 fallbackDurationMs,
                                     QVector<AsrSegment> &outSegments,
                                     QString *error) {
    outSegments.clear();
    const QByteArray clean = stripUtf8Bom(body).trimmed();
    if (clean.isEmpty()) {
        if (error)
            *error = QStringLiteral("Empty ASR response body.");
        return false;
    }

    QJsonParseError jsonErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(clean, &jsonErr);
    if (jsonErr.error == QJsonParseError::NoError && doc.isObject()) {
        const QJsonObject obj = doc.object();

        if (obj.contains(QStringLiteral("segments")) && obj.value(QStringLiteral("segments")).isArray()) {
            const QJsonArray arr = obj.value(QStringLiteral("segments")).toArray();
            for (const QJsonValue &val : arr) {
                if (!val.isObject())
                    continue;
                const QJsonObject segObj = val.toObject();
                const QString text = segObj.value(QStringLiteral("text")).toString().trimmed();
                if (text.isEmpty())
                    continue;

                const double startSec = segObj.value(QStringLiteral("start")).toDouble(0.0);
                const double endSec = segObj.value(QStringLiteral("end")).toDouble(startSec);
                const qint64 startMs = std::max<qint64>(0, qint64(std::llround(startSec * 1000.0)));
                const qint64 endMs = std::max<qint64>(startMs, qint64(std::llround(endSec * 1000.0)));
                outSegments.append(AsrSegment{startMs, endMs, text});
            }
            return true;
        }

        if (obj.contains(QStringLiteral("transcription")) && obj.value(QStringLiteral("transcription")).isArray()) {
            return parseWhisperCppJson(clean, outSegments, error);
        }

        if (obj.contains(QStringLiteral("text")) && obj.value(QStringLiteral("text")).isString()) {
            const QString text = obj.value(QStringLiteral("text")).toString().trimmed();
            if (!text.isEmpty()) {
                outSegments.append(AsrSegment{0, std::max<qint64>(0, fallbackDurationMs), text});
            }
            return true;
        }

        if (error)
            *error = QStringLiteral("JSON response contains neither 'segments' nor 'text'.");
        return false;
    }

    QString srtError;
    if (parseSrtText(clean, outSegments, &srtError))
        return true;

    Q_UNUSED(contentType);
    if (error) {
        *error = (jsonErr.error != QJsonParseError::NoError)
            ? jsonErr.errorString()
            : srtError;
    }
    return false;
}

bool AsrService::parseWhisperCppJson(const QByteArray &body,
                                     QVector<AsrSegment> &outSegments,
                                     QString *error) {
    outSegments.clear();
    const QByteArray clean = stripUtf8Bom(body).trimmed();
    if (clean.isEmpty()) {
        if (error)
            *error = QStringLiteral("Empty whisper.cpp JSON output.");
        return false;
    }

    QJsonParseError jsonErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(clean, &jsonErr);
    if (jsonErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) {
            *error = (jsonErr.error != QJsonParseError::NoError)
                ? jsonErr.errorString()
                : QStringLiteral("Invalid whisper.cpp JSON root object.");
        }
        return false;
    }

    const QJsonObject obj = doc.object();
    if (!obj.contains(QStringLiteral("transcription")) ||
        !obj.value(QStringLiteral("transcription")).isArray()) {
        if (error)
            *error = QStringLiteral("Missing 'transcription' array in whisper.cpp JSON.");
        return false;
    }

    const QJsonArray arr = obj.value(QStringLiteral("transcription")).toArray();
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject item = val.toObject();
        const QString text = item.value(QStringLiteral("text")).toString().trimmed();
        if (text.isEmpty())
            continue;

        qint64 startMs = 0;
        qint64 endMs = 0;
        bool hasTimes = false;

        if (item.contains(QStringLiteral("offsets")) && item.value(QStringLiteral("offsets")).isObject()) {
            const QJsonObject offsets = item.value(QStringLiteral("offsets")).toObject();
            if (offsets.contains(QStringLiteral("from")) && offsets.contains(QStringLiteral("to"))) {
                startMs = std::max<qint64>(0, qint64(std::llround(offsets.value(QStringLiteral("from")).toDouble())));
                endMs = std::max<qint64>(startMs, qint64(std::llround(offsets.value(QStringLiteral("to")).toDouble())));
                hasTimes = true;
            }
        }

        if (!hasTimes && item.contains(QStringLiteral("timestamps")) && item.value(QStringLiteral("timestamps")).isObject()) {
            const QJsonObject ts = item.value(QStringLiteral("timestamps")).toObject();
            if (parseTimestampMs(ts.value(QStringLiteral("from")).toString(), startMs) &&
                parseTimestampMs(ts.value(QStringLiteral("to")).toString(), endMs)) {
                startMs = std::max<qint64>(0, startMs);
                endMs = std::max<qint64>(startMs, endMs);
                hasTimes = true;
            }
        }

        if (!hasTimes)
            continue;

        outSegments.append(AsrSegment{startMs, endMs, text});
    }

    return true;
}

bool AsrService::parseSrtText(const QByteArray &body,
                              QVector<AsrSegment> &outSegments,
                              QString *error) {
    outSegments.clear();
    const QByteArray cleanBytes = stripUtf8Bom(body);
    QString text = QString::fromUtf8(cleanBytes);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    if (text.trimmed().isEmpty())
        return true;

    static const QRegularExpression timingRe(
        QStringLiteral(R"(^\s*((?:\d{1,3}:)?\d{1,2}:\d{2}[,.]\d+)\s*-->\s*((?:\d{1,3}:)?\d{1,2}:\d{2}[,.]\d+)(?:\s+.*)?$)"));

    const QStringList lines = text.split(QLatin1Char('\n'));
    QStringList block;
    int validCueCount = 0;

    auto flushBlock = [&]() {
        if (block.isEmpty())
            return;

        int timingIdx = -1;
        qint64 startMs = 0;
        qint64 endMs = 0;

        for (int i = 0; i < std::min<int>(2, int(block.size())); ++i) {
            const auto match = timingRe.match(block.at(i));
            if (match.hasMatch()) {
                if (parseTimestampMs(match.captured(1), startMs) &&
                    parseTimestampMs(match.captured(2), endMs)) {
                    timingIdx = i;
                    break;
                }
            }
        }

        if (timingIdx >= 0) {
            ++validCueCount;
            QStringList cueLines;
            for (int i = timingIdx + 1; i < int(block.size()); ++i)
                cueLines.append(block.at(i));
            const QString cueText = cueLines.join(QLatin1Char('\n')).trimmed();
            if (!cueText.isEmpty()) {
                startMs = std::max<qint64>(0, startMs);
                endMs = std::max<qint64>(startMs, endMs);
                outSegments.append(AsrSegment{startMs, endMs, cueText});
            }
        }

        block.clear();
    };

    for (const QString &line : lines) {
        if (line.trimmed().isEmpty()) {
            flushBlock();
        } else {
            block.append(line);
        }
    }
    flushBlock();

    if (validCueCount == 0) {
        if (error)
            *error = QStringLiteral("No valid SRT cues found.");
        return false;
    }

    return true;
}

QStringList AsrService::splitCommandArgs(const QString &commandLine) {
    QStringList args;
    QString current;
    bool inToken = false;
    QChar quoteChar;

    const auto isAsciiWhitespace = [](QChar ch) {
        return ch == QLatin1Char(' ') || ch == QLatin1Char('\t') ||
               ch == QLatin1Char('\r') || ch == QLatin1Char('\n') ||
               ch == QLatin1Char('\v') || ch == QLatin1Char('\f');
    };

    for (int i = 0; i < commandLine.size(); ++i) {
        const QChar ch = commandLine.at(i);
        if (!quoteChar.isNull()) {
            if (ch == quoteChar) {
                quoteChar = QChar();
            } else {
                current.append(ch);
            }
        } else if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
            quoteChar = ch;
            inToken = true;
        } else if (isAsciiWhitespace(ch)) {
            if (inToken) {
                args.append(current);
                current.clear();
                inToken = false;
            }
        } else {
            current.append(ch);
            inToken = true;
        }
    }

    if (inToken)
        args.append(current);

    return args;
}
