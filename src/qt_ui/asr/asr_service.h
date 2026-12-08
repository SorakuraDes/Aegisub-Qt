#pragma once

#include "asr_types.h"

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QPointer>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

class AsrService final : public QObject {
    Q_OBJECT
public:
    explicit AsrService(QObject *parent = nullptr);
    ~AsrService() override;

    bool isRunning() const;
    void setCancelKillTimeoutMs(int ms); // Default 1000 ms; configurable for fast tests

    void start(const AsrRequestConfig &config,
               std::unique_ptr<QTemporaryDir> ownedTempDir = nullptr);
    void cancel();

    // Pure static parsers (tested directly & reused by backends):
    static bool parseOpenAiResponse(const QByteArray &body,
                                    const QString &contentType,
                                    qint64 fallbackDurationMs,
                                    QVector<AsrSegment> &outSegments,
                                    QString *error = nullptr);
    static bool parseWhisperCppJson(const QByteArray &body,
                                    QVector<AsrSegment> &outSegments,
                                    QString *error = nullptr);
    static bool parseSrtText(const QByteArray &body,
                             QVector<AsrSegment> &outSegments,
                             QString *error = nullptr);
    static QStringList splitCommandArgs(const QString &commandLine);

signals:
    void progressChanged(double progress, const QString &statusKey, const QString &statusDetail);
    void logAppended(const QString &chunk);
    void finished(const AsrResult &result);

private:
    void startCloudApi(const AsrRequestConfig &config);
    void startLocalCli(const AsrRequestConfig &config);
    void handleReplyFinished(QNetworkReply *reply, qint64 fallbackDurationMs);
    void handleProcessOutput(bool isStdErr);
    void handleProcessError(QProcess::ProcessError error);
    void handleProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void completeRun(const AsrResult &result);
    void failWithKey(const QString &errorKey, const QString &errorDetail = QString());

    QNetworkAccessManager *networkManager_ = nullptr;
    QPointer<QNetworkReply> activeReply_;
    QPointer<QFile> activeUploadFile_;
    QPointer<QProcess> activeProcess_;
    QTimer killTimer_;
    QElapsedTimer elapsedTimer_;
    std::unique_ptr<QTemporaryDir> ownedTempDir_;

    AsrRequestConfig activeConfig_;
    QString expectedWhisperJsonPath_;
    QString customJsonPath_;
    QString customSrtPath_;
    QByteArray stdoutBuffer_;
    QString logBuffer_;

    bool running_ = false;
    bool cancelling_ = false;
    bool completionEmitted_ = false;
    int cancelKillTimeoutMs_ = 1000;
};
