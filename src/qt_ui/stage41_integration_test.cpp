#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../options.h"
#include <libaegisub/ass/time.h>

#include "asr/asr_audio_exporter.h"
#include "asr/asr_secret_store.h"
#include "asr/asr_service.h"
#include "asr/asr_types.h"
#include "asr/asr_vm.h"
#include "stage17a_attachments_test.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/theme_vm.h"
#include "viewmodels/translation_service.h"
#include "viewmodels/undo_manager.h"

#include <QColor>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSet>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace {
using namespace stage17a_attachments_test;

#define CHECK(condition, message) do { if (!(condition)) { \
    qCritical() << "Stage 41:" << __LINE__ << message; return 1; \
} } while (false)

void settle(int ms = 50) {
    QCoreApplication::processEvents();
    QTest::qWait(ms);
    QCoreApplication::processEvents();
}

double luminance(const QColor &color) {
    const auto linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

double contrastRatio(const QColor &a, const QColor &b) {
    const double first = luminance(a), second = luminance(b);
    return (qMax(first, second) + 0.05) / (qMin(first, second) + 0.05);
}

QString itemOrChildText(QQuickItem *item) {
    if (!item)
        return {};
    const QVariant v = item->property("text");
    if (v.isValid() && !v.toString().isEmpty())
        return v.toString();
    QList<QQuickItem *> queue = item->childItems();
    while (!queue.isEmpty()) {
        QQuickItem *child = queue.takeFirst();
        if (!child->isVisible())
            continue;
        const QVariant cv = child->property("text");
        if (cv.isValid() && !cv.toString().isEmpty())
            return cv.toString();
        queue.append(child->childItems());
    }
    return {};
}

bool checkSharedOptionsViewport(QQuickItem *root, const QString &context) {
    auto *rangeFullRadio = visualItem(root, QStringLiteral("asrRangeFullRadio"));
    auto *languageCombo = visualItem(root, QStringLiteral("asrLanguageCombo"));
    auto *writeModeCombo = visualItem(root, QStringLiteral("asrWriteModeCombo"));
    auto *targetStyleCombo = visualItem(root, QStringLiteral("asrTargetStyleCombo"));
    if (!rangeFullRadio || !languageCombo || !writeModeCombo || !targetStyleCombo) {
        qCritical() << "Stage 41: missing shared option controls in" << context;
        return false;
    }

    QQuickItem *flickable = nullptr;
    for (QQuickItem *p = rangeFullRadio->parentItem(); p; p = p->parentItem()) {
        if (p->inherits("QQuickFlickable")) {
            flickable = p;
            break;
        }
    }
    if (!flickable || !flickable->isVisible() || flickable->width() <= 0 || flickable->height() <= 0) {
        qCritical() << "Stage 41: missing or invisible ScrollView Flickable in" << context;
        return false;
    }

    const double contentHeight = flickable->property("contentHeight").toDouble();
    const double flickableHeight = flickable->height();
    const double contentY = flickable->property("contentY").toDouble();
    if (contentHeight <= 0.0 || contentHeight > flickableHeight + 0.5 || std::abs(contentY) > 0.5) {
        qCritical() << "Stage 41: ScrollView vertical overflow/scroll in" << context
                    << "contentHeight:" << contentHeight << "flickableHeight:" << flickableHeight
                    << "contentY:" << contentY;
        return false;
    }

    const QList<QQuickItem *> sharedControls{
        rangeFullRadio, languageCombo, writeModeCombo, targetStyleCombo
    };
    for (QQuickItem *ctrl : sharedControls) {
        if (!ctrl->isVisible() || ctrl->width() <= 0 || ctrl->height() <= 0) {
            qCritical() << "Stage 41: invisible or zero-sized shared control in" << context
                        << ctrl->objectName() << ctrl->isVisible() << ctrl->size();
            return false;
        }
        if (ctrl->property("truncated").toBool()) {
            qCritical() << "Stage 41: truncated shared control in" << context << ctrl->objectName();
            return false;
        }
        const QPointF tlFlick = ctrl->mapToItem(flickable, QPointF(0, 0));
        const QPointF brFlick = ctrl->mapToItem(flickable, QPointF(ctrl->width(), ctrl->height()));
        if (tlFlick.x() < -1.0 || tlFlick.y() < -1.0
            || brFlick.x() > flickable->width() + 1.0
            || brFlick.y() > flickableHeight + 1.0) {
            qCritical() << "Stage 41: shared control clipped by ScrollView viewport in" << context
                        << ctrl->objectName() << tlFlick << brFlick
                        << "viewport:" << flickable->size();
            return false;
        }
        const QPointF tlRoot = ctrl->mapToItem(root, QPointF(0, 0));
        const QPointF brRoot = ctrl->mapToItem(root, QPointF(ctrl->width(), ctrl->height()));
        if (tlRoot.x() < -1.0 || tlRoot.y() < -1.0
            || brRoot.x() > root->width() + 1.0
            || brRoot.y() > root->height() + 1.0) {
            qCritical() << "Stage 41: shared control outside dialog root in" << context
                        << ctrl->objectName() << tlRoot << brRoot << "root:" << root->size();
            return false;
        }
    }
    return true;
}

bool checkNoOverflowOrTruncation(QQuickItem *root, const QString &context) {
    if (!root)
        return false;
    QList<QQuickItem *> stack{root};
    while (!stack.isEmpty()) {
        QQuickItem *item = stack.takeLast();
        if (!item->isVisible())
            continue;
        if (item->property("truncated").toBool()) {
            qCritical() << "Stage 41: truncated text in" << context << item->objectName()
                        << item->property("text").toString();
            return false;
        }
        if (item != root && item->width() > 0 && item->height() > 0) {
            const QPointF tl = item->mapToItem(root, QPointF(0, 0));
            if (tl.x() < -2.0 || tl.y() < -2.0
                || tl.x() + item->width() > root->width() + 2.0
                || tl.y() + item->height() > root->height() + 2.0) {
                qCritical() << "Stage 41: item overflow in" << context << item->objectName()
                            << tl << item->size() << "root:" << root->size();
                return false;
            }
        }
        // Do not descend into scrollable Flickable or TextInput/TextEdit content children,
        // whose internal content dimensions intentionally exceed their clipped viewport.
        if (item->inherits("QQuickFlickable")
            || item->inherits("QQuickTextInput")
            || item->inherits("QQuickTextEdit")) {
            continue;
        }
        for (auto *child : item->childItems())
            stack.append(child);
    }
    if (visualItem(root, QStringLiteral("asrRangeFullRadio"))) {
        if (!checkSharedOptionsViewport(root, context))
            return false;
    }
    return true;
}

bool writeToneWav(const QString &path, int sampleRate, int durationMs, double freqHz = 440.0) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;

    const quint32 totalSamples = quint32((qint64(sampleRate) * durationMs) / 1000);
    const quint32 byteRate = quint32(sampleRate) * 2;
    const quint32 dataBytes = totalSamples * 2;

    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataBytes);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(sampleRate)
        << byteRate << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << dataBytes;

    constexpr double kPi = 3.14159265358979323846;
    std::vector<qint16> buf(4096);
    quint32 written = 0;
    while (written < totalSamples) {
        const quint32 n = qMin<quint32>(quint32(buf.size()), totalSamples - written);
        for (quint32 i = 0; i < n; ++i) {
            const double t = double(written + i) / double(sampleRate);
            buf[i] = static_cast<qint16>(12000.0 * std::sin(2.0 * kPi * freqHz * t));
        }
        if (out.writeRawData(reinterpret_cast<const char *>(buf.data()), int(n * 2)) != int(n * 2))
            return false;
        written += n;
    }
    return file.flush() && out.status() == QDataStream::Ok;
}

struct WavInfo {
    bool valid = false;
    quint16 audioFormat = 0;
    quint16 channels = 0;
    quint32 sampleRate = 0;
    quint32 byteRate = 0;
    quint16 blockAlign = 0;
    quint16 bitsPerSample = 0;
    quint32 dataBytes = 0;
    qint16 maxAbsSample = 0;
    qint64 durationMs = 0;
};

WavInfo inspectWavFile(const QString &path) {
    WavInfo info;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return info;
    const QByteArray raw = file.readAll();
    if (raw.size() < 44)
        return info;
    if (raw.mid(0, 4) != "RIFF" || raw.mid(8, 4) != "WAVE"
        || raw.mid(12, 4) != "fmt " || raw.mid(36, 4) != "data") {
        return info;
    }

    const auto u16 = [&](int offset) {
        return qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(raw.constData() + offset));
    };
    const auto u32 = [&](int offset) {
        return qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(raw.constData() + offset));
    };

    const quint32 riffSize = u32(4);
    const quint32 fmtSize = u32(16);
    info.audioFormat = u16(20);
    info.channels = u16(22);
    info.sampleRate = u32(24);
    info.byteRate = u32(28);
    info.blockAlign = u16(32);
    info.bitsPerSample = u16(34);
    info.dataBytes = u32(40);

    if (fmtSize != 16 || riffSize != 36 + info.dataBytes || quint32(raw.size()) != 44 + info.dataBytes)
        return info;

    const int sampleCount = int(info.dataBytes / 2);
    qint16 peak = 0;
    for (int i = 0; i < sampleCount; ++i) {
        const qint16 s = qFromLittleEndian<qint16>(
            reinterpret_cast<const uchar *>(raw.constData() + 44 + i * 2));
        const qint16 absVal = (s == std::numeric_limits<qint16>::min()) ? qint16(32767) : qint16(std::abs(int(s)));
        if (absVal > peak)
            peak = absVal;
    }
    info.maxAbsSample = peak;
    if (info.byteRate > 0)
        info.durationMs = (qint64(info.dataBytes) * 1000) / qint64(info.byteRate);
    info.valid = true;
    return info;
}

QSet<QString> listAsrTempDirs() {
    const QStringList entries = QDir(QDir::tempPath()).entryList(
        {QStringLiteral("aegisub-asr-*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    return QSet<QString>(entries.begin(), entries.end());
}

QString findRealPythonExe() {
    QStringList candidates;
    const QString pathEnv = qEnvironmentVariable("PATH");
    for (const QString &dirStr : pathEnv.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        if (dirStr.contains(QStringLiteral("WindowsApps"), Qt::CaseInsensitive))
            continue;
        const QDir dir(dirStr.trimmed());
        for (const char *name : {"python.exe", "python3.exe"}) {
            const QString cand = dir.filePath(QString::fromLatin1(name));
            if (QFileInfo::exists(cand) && QFileInfo(cand).isFile())
                candidates.append(QFileInfo(cand).absoluteFilePath());
        }
    }
    for (const char *name : {"python", "python3"}) {
        const QString found = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (!found.isEmpty() && !found.contains(QStringLiteral("WindowsApps"), Qt::CaseInsensitive))
            candidates.append(QFileInfo(found).absoluteFilePath());
    }
    candidates.removeDuplicates();

    for (const QString &exe : candidates) {
        QProcess proc;
        proc.start(exe, {QStringLiteral("-c"), QStringLiteral("import sys; sys.stdout.write(sys.executable)")});
        if (proc.waitForFinished(3000) && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0)
            return exe;
    }
    return {};
}

class MockHttpServer final : public QObject {
public:
    enum class Mode {
        Success,
        HttpError,
        HoldOpen,
    };

    struct RecordedRequest {
        QByteArray requestLine;
        QMap<QByteArray, QByteArray> headers;
        QByteArray body;
    };

    explicit MockHttpServer(QObject *parent = nullptr)
        : QObject(parent)
        , server_(new QTcpServer(this)) {
        connect(server_, &QTcpServer::newConnection, this, &MockHttpServer::onNewConnection);
    }

    ~MockHttpServer() override {
        closeHeld();
        server_->close();
    }

    bool listen() {
        return server_->listen(QHostAddress::LocalHost, 0);
    }

    quint16 port() const {
        return server_->serverPort();
    }

    void setMode(Mode mode) { mode_ = mode; }
    void setResponseJson(const QByteArray &json) { responseJson_ = json; }
    void setErrorResponse(int statusCode, const QByteArray &reason, const QByteArray &body) {
        errorStatus_ = statusCode;
        errorReason_ = reason;
        errorBody_ = body;
    }

    int requestCount() const { return requests_.size(); }
    const RecordedRequest &lastRequest() const { return requests_.last(); }
    void resetRequests() { requests_.clear(); }

    void closeHeld() {
        for (const QPointer<QTcpSocket> &sock : std::as_const(heldSockets_)) {
            if (sock) {
                sock->disconnectFromHost();
                sock->close();
                sock->deleteLater();
            }
        }
        heldSockets_.clear();
    }

private:
    struct ConnState {
        QByteArray buffer;
        bool headersParsed = false;
        int headerEnd = -1;
        qint64 contentLength = 0;
        QByteArray requestLine;
        QMap<QByteArray, QByteArray> headers;
        bool handled = false;
    };

    void onNewConnection() {
        while (QTcpSocket *sock = server_->nextPendingConnection()) {
            auto state = std::make_shared<ConnState>();
            connect(sock, &QTcpSocket::readyRead, this, [this, sock, state]() {
                state->buffer.append(sock->readAll());
                if (!state->headersParsed) {
                    const int idx = state->buffer.indexOf("\r\n\r\n");
                    if (idx < 0)
                        return;
                    state->headersParsed = true;
                    state->headerEnd = idx;
                    const QByteArray headerBlock = state->buffer.left(idx);
                    const QList<QByteArray> lines = headerBlock.split('\n');
                    if (!lines.isEmpty())
                        state->requestLine = lines.first().trimmed();
                    for (int i = 1; i < lines.size(); ++i) {
                        const QByteArray line = lines.at(i).trimmed();
                        const int colon = line.indexOf(':');
                        if (colon > 0) {
                            const QByteArray key = line.left(colon).trimmed().toLower();
                            const QByteArray val = line.mid(colon + 1).trimmed();
                            state->headers.insert(key, val);
                        }
                    }
                    state->contentLength = state->headers.value("content-length").toLongLong();
                    if (state->headers.value("expect").compare("100-continue", Qt::CaseInsensitive) == 0) {
                        sock->write("HTTP/1.1 100 Continue\r\n\r\n");
                        sock->flush();
                    }
                }

                if (state->headersParsed && !state->handled
                    && state->buffer.size() >= state->headerEnd + 4 + state->contentLength) {
                    state->handled = true;
                    RecordedRequest req;
                    req.requestLine = state->requestLine;
                    req.headers = state->headers;
                    req.body = state->buffer.mid(state->headerEnd + 4, state->contentLength);
                    requests_.append(req);

                    if (mode_ == Mode::HoldOpen) {
                        heldSockets_.append(sock);
                        return;
                    }

                    if (mode_ == Mode::HttpError) {
                        const QByteArray resp =
                            "HTTP/1.1 " + QByteArray::number(errorStatus_) + " " + errorReason_ + "\r\n"
                            "Content-Type: application/json\r\n"
                            "Content-Length: " + QByteArray::number(errorBody_.size()) + "\r\n"
                            "Connection: close\r\n\r\n" + errorBody_;
                        sock->write(resp);
                    } else {
                        const QByteArray resp =
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Type: application/json\r\n"
                            "Content-Length: " + QByteArray::number(responseJson_.size()) + "\r\n"
                            "Connection: close\r\n\r\n" + responseJson_;
                        sock->write(resp);
                    }
                    sock->flush();
                    sock->disconnectFromHost();
                }
            });
            connect(sock, &QTcpSocket::disconnected, this, [this, sock]() {
                heldSockets_.removeAll(sock);
                sock->deleteLater();
            });
        }
    }

    QTcpServer *server_ = nullptr;
    Mode mode_ = Mode::Success;
    QByteArray responseJson_ = R"({"text":"ok"})";
    int errorStatus_ = 401;
    QByteArray errorReason_ = "Unauthorized";
    QByteArray errorBody_ = R"({"error":{"message":"Invalid key"}})";
    QList<RecordedRequest> requests_;
    QList<QPointer<QTcpSocket>> heldSockets_;
};

} // namespace

int runStage41IntegrationTest(QQmlApplicationEngine &engine) {
    auto *ctx = engine.rootContext();
    const auto vm = [&](const char *name) { return object(ctx->contextProperty(QLatin1String(name))); };
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    auto *prefs = qobject_cast<PreferencesViewModel *>(vm("preferencesVM"));
    auto *hotkeys = qobject_cast<HotkeyViewModel *>(vm("hotkeyVM"));
    auto *i18n = qobject_cast<TranslationService *>(vm("i18n"));
    auto *theme = qobject_cast<ThemeViewModel *>(vm("themeVM"));
    auto *document = qobject_cast<DocumentViewModel *>(vm("documentVM"));
    auto *grid = qobject_cast<SubtitleGridModel *>(vm("gridModel"));
    auto *undo = qobject_cast<UndoManager *>(vm("undoVM"));
    auto *audio = qobject_cast<AudioViewModel *>(vm("audioVM"));
    auto *asrVM = qobject_cast<AsrViewModel *>(vm("asrVM"));
    CHECK(window && prefs && hotkeys && i18n && theme && document && grid && undo && audio && asrVM,
          "missing VMs or main window");
    CHECK(prefs->setOption(QStringLiteral("App/Auto/Load Linked Files"), 0), "cannot disable linked-file prompt");

    window->resize(1060, 720);
    window->show();
    window->requestActivate();
    settle(80);

    // -------------------------------------------------------------------------
    // 1. No-Audio Disabled State & Menu / Dialog Entry
    // -------------------------------------------------------------------------
    audio->closeAudio();
    settle();
    CHECK(!audio->hasAudio() && !asrVM->hasAudio() && !asrVM->canStart() && !asrVM->selectionAvailable(),
          "expected no-audio disabled state on AsrViewModel");

    auto *menuItem = window->findChild<QObject *>(QStringLiteral("aiAutoTimingMenuItem"));
    auto *asrDialog = window->findChild<QQuickWindow *>(QStringLiteral("aiAutoTimingDialog"));
    CHECK(menuItem && asrDialog, "missing aiAutoTimingMenuItem or aiAutoTimingDialog");
    CHECK(menuItem->property("commandId").toString() == QStringLiteral("qt/time/ai_auto_timing"),
          "unexpected commandId on aiAutoTimingMenuItem:" << menuItem->property("commandId").toString());

    CHECK(QMetaObject::invokeMethod(menuItem, "triggered"), "failed to trigger aiAutoTimingMenuItem");
    CHECK(QTest::qWaitFor([&] { return asrDialog->isVisible(); }, 3000),
          "aiAutoTimingDialog did not open from Timing menu item");
    settle(60);

    auto *noAudioBanner = visualItem(asrDialog->contentItem(), QStringLiteral("asrNoAudioBanner"));
    auto *startBtn = visualItem(asrDialog->contentItem(), QStringLiteral("asrStartButton"));
    auto *cancelBtn = visualItem(asrDialog->contentItem(), QStringLiteral("asrCancelButton"));
    auto *closeBtn = visualItem(asrDialog->contentItem(), QStringLiteral("asrCloseButton"));
    auto *expBadge = visualItem(asrDialog->contentItem(), QStringLiteral("asrExperimentalBadge"));
    auto *apiTab = visualItem(asrDialog->contentItem(), QStringLiteral("asrBackendApiTab"));
    auto *cliTab = visualItem(asrDialog->contentItem(), QStringLiteral("asrBackendCliTab"));
    CHECK(noAudioBanner && startBtn && cancelBtn && closeBtn && expBadge && apiTab && cliTab,
          "missing key controls in AiAutoTimingDialog");
    CHECK(noAudioBanner->isVisible(), "asrNoAudioBanner should be visible when no audio is loaded");
    CHECK(!startBtn->isEnabled(), "asrStartButton should be disabled when no audio is loaded");
    CHECK(itemOrChildText(expBadge) == QStringLiteral("Experimental"),
          "unexpected Experimental badge text:" << itemOrChildText(expBadge));

    asrDialog->close();
    settle();
    CHECK(!asrDialog->isVisible(), "aiAutoTimingDialog did not close");

    // -------------------------------------------------------------------------
    // 2. Audio Export (16 kHz mono 16-bit WAV) & Selection offsetMs
    // -------------------------------------------------------------------------
    {
        const AsrAudioExportResult closedExp = AsrAudioExporter::exportWav(audio->bridge(), 0, -1);
        CHECK(!closedExp.ok && !closedExp.errorKey.isEmpty(),
              "exportWav should fail when no audio is open");
    }

    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "cannot create temp dir");

    // 2a. 8000 Hz upsampling and 96000 Hz 6:1 downsampling to 16 kHz mono WAV
    for (const int srcRate : {8000, 96000}) {
        const QString rateWavPath = tempDir.filePath(QStringLiteral("stage41-%1hz.wav").arg(srcRate));
        CHECK(writeToneWav(rateWavPath, srcRate, 2000, 440.0),
              "failed to write synthetic WAV at sample rate:" << srcRate);
        CHECK(audio->openLocalPath(rateWavPath), "cannot open synthetic WAV at rate:" << srcRate);
        CHECK(QTest::qWaitFor([&] {
            return audio->hasAudio() && audio->bridge().SampleCount() > 0
                   && audio->bridge().DecodedSamples() >= audio->bridge().SampleCount();
        }, 10000), "audio decoding timed out for sample rate:" << srcRate);
        settle();
        CHECK(audio->sampleRate() >= srcRate && (srcRate != 96000 || audio->sampleRate() == 96000)
                  && std::abs(audio->durationMs() - 2000) <= 20,
              "unexpected metadata for sample rate:" << srcRate << audio->sampleRate() << audio->durationMs());

        QString rateExportDir;
        {
            const AsrAudioExportResult exp = AsrAudioExporter::exportWav(audio->bridge(), 0, -1);
            CHECK(exp.ok && exp.tempDir && exp.tempDir->isValid(),
                  "exportWav failed for sample rate:" << srcRate << exp.errorMessage);
            rateExportDir = exp.tempDir->path();
            CHECK(exp.offsetMs == 0 && std::abs(exp.durationMs - audio->durationMs()) <= 20,
                  "exportWav offset/duration mismatch for sample rate:" << srcRate << exp.durationMs);
            const WavInfo wav = inspectWavFile(exp.wavPath);
            CHECK(wav.valid && wav.audioFormat == 1 && wav.channels == 1 && wav.sampleRate == 16000
                      && wav.byteRate == 32000 && wav.blockAlign == 2 && wav.bitsPerSample == 16,
                  "exportWav output WAV format mismatch for sample rate:" << srcRate);
            CHECK(std::abs(wav.durationMs - exp.durationMs) <= 20 && wav.maxAbsSample > 1000,
                  "exportWav PCM content/duration mismatch for sample rate:" << srcRate
                                                                             << wav.durationMs << wav.maxAbsSample);
        }
        CHECK(!QDir(rateExportDir).exists(),
              "RAII QTemporaryDir was not removed after sample-rate export:" << srcRate);
    }

    const QString synthWavPath = tempDir.filePath(QStringLiteral("stage41-44k-8s.wav"));
    CHECK(writeToneWav(synthWavPath, 44100, 8000, 440.0), "failed to write synthetic 44.1 kHz WAV");

    const QString assPath = tempDir.filePath(QStringLiteral("stage41.ass"));
    const QByteArray assContent =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n"
        "Style: AltStyle,Arial,26,&H0000FFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,Line 0\n"
        "Dialogue: 0,0:00:02.50,0:00:06.25,Default,,0,0,0,,Line 1\n"
        "Dialogue: 0,0:00:07.00,0:00:08.00,Default,,0,0,0,,Line 2\n";
    CHECK(writeBytes(assPath, assContent), "cannot write stage41.ass");
    CHECK(document->openLocalPath(assPath), "cannot open stage41.ass");
    CHECK(audio->openLocalPath(synthWavPath), "cannot open stage41-44k-8s.wav");
    CHECK(QTest::qWaitFor([&] {
        return audio->hasAudio() && audio->bridge().SampleCount() > 0
               && audio->bridge().DecodedSamples() >= audio->bridge().SampleCount();
    }, 10000), "audio decoding did not complete within timeout");
    settle();

    CHECK(audio->sampleRate() == 44100 && std::abs(audio->durationMs() - 8000) <= 20,
          "unexpected audio metadata:" << audio->sampleRate() << audio->durationMs());

    std::vector<int16_t> edgeBuf;
    CHECK(!audio->bridge().ReadInt16Mono(0, -1, edgeBuf) && audio->bridge().ReadInt16Mono(0, 0, edgeBuf),
          "ReadInt16Mono edge case contract failed");

    {
        const AsrAudioExportResult emptyRange = AsrAudioExporter::exportWav(audio->bridge(), 3000, 3000);
        CHECK(!emptyRange.ok, "exportWav should fail on empty [3000, 3000) range");
        const AsrAudioExportResult invertedRange = AsrAudioExporter::exportWav(audio->bridge(), 5000, 2000);
        CHECK(!invertedRange.ok, "exportWav should fail on inverted [5000, 2000) range");
        const AsrAudioExportResult pastEndRange = AsrAudioExporter::exportWav(
            audio->bridge(), audio->durationMs() + 1000, audio->durationMs() + 2000);
        CHECK(!pastEndRange.ok && !pastEndRange.errorKey.isEmpty() && !pastEndRange.tempDir,
              "exportWav should fail cleanly when startMs > durationMs");
        const AsrAudioExportResult pastEndOpen = AsrAudioExporter::exportWav(
            audio->bridge(), audio->durationMs() + 1000, -1);
        CHECK(!pastEndOpen.ok && !pastEndOpen.errorKey.isEmpty() && !pastEndOpen.tempDir,
              "exportWav should fail cleanly when startMs > durationMs and endMs == -1");
    }

    QString shortExportDir;
    {
        const AsrAudioExportResult shortExp = AsrAudioExporter::exportWav(audio->bridge(), 1000, 1001);
        CHECK(shortExp.ok && shortExp.tempDir && shortExp.tempDir->isValid(),
              "1 ms short selection export failed:" << shortExp.errorMessage);
        shortExportDir = shortExp.tempDir->path();
        CHECK(shortExp.offsetMs == 1000 && shortExp.durationMs == 1,
              "1 ms short selection offset/duration mismatch:" << shortExp.offsetMs << shortExp.durationMs);
        const WavInfo wav = inspectWavFile(shortExp.wavPath);
        CHECK(wav.valid && wav.audioFormat == 1 && wav.channels == 1 && wav.sampleRate == 16000
                  && wav.byteRate == 32000 && wav.blockAlign == 2 && wav.bitsPerSample == 16
                  && wav.dataBytes >= 2 && wav.durationMs >= 1 && wav.durationMs <= 20,
              "1 ms short selection WAV format/size mismatch:" << wav.dataBytes << wav.durationMs);
    }
    CHECK(!QDir(shortExportDir).exists(), "RAII QTemporaryDir was not removed after 1 ms export destruction");

    QString fullExportDir;
    {
        const AsrAudioExportResult fullExp = AsrAudioExporter::exportWav(audio->bridge(), 0, -1);
        CHECK(fullExp.ok && fullExp.tempDir && fullExp.tempDir->isValid(),
              "full audio export failed:" << fullExp.errorMessage);
        fullExportDir = fullExp.tempDir->path();
        CHECK(fullExp.offsetMs == 0 && std::abs(fullExp.durationMs - audio->durationMs()) <= 20,
              "full export offset/duration mismatch:" << fullExp.offsetMs << fullExp.durationMs);
        const WavInfo wav = inspectWavFile(fullExp.wavPath);
        CHECK(wav.valid && wav.audioFormat == 1 && wav.channels == 1 && wav.sampleRate == 16000
                  && wav.byteRate == 32000 && wav.blockAlign == 2 && wav.bitsPerSample == 16,
              "full export WAV format mismatch");
        CHECK(std::abs(wav.durationMs - fullExp.durationMs) <= 20 && wav.maxAbsSample > 1000,
              "full export PCM content/duration mismatch:" << wav.durationMs << wav.maxAbsSample);
    }
    CHECK(!QDir(fullExportDir).exists(), "RAII QTemporaryDir was not removed after full export destruction");

    QString selExportDir;
    {
        const AsrAudioExportResult selExp = AsrAudioExporter::exportWav(audio->bridge(), 2500, 6250);
        CHECK(selExp.ok && selExp.tempDir && selExp.tempDir->isValid(),
              "selection export failed:" << selExp.errorMessage);
        selExportDir = selExp.tempDir->path();
        CHECK(selExp.offsetMs == 2500 && selExp.durationMs == 3750,
              "selection export offset/duration mismatch:" << selExp.offsetMs << selExp.durationMs);
        const WavInfo wav = inspectWavFile(selExp.wavPath);
        CHECK(wav.valid && wav.audioFormat == 1 && wav.channels == 1 && wav.sampleRate == 16000
                  && wav.bitsPerSample == 16,
              "selection export WAV format mismatch");
        CHECK(std::abs(wav.durationMs - 3750) <= 20 && wav.maxAbsSample > 1000,
              "selection export PCM content/duration mismatch:" << wav.durationMs << wav.maxAbsSample);
    }
    CHECK(!QDir(selExportDir).exists(), "RAII QTemporaryDir was not removed after selection export destruction");

    // -------------------------------------------------------------------------
    // 3. Win32 DPAPI Secret Store Persistence & Scrubbing
    // -------------------------------------------------------------------------
    {
        bool dpapiOk = false;
        const QString secret = QStringLiteral("sk-stage41-dpapi-test-key-\u5bc6\u94a5");
        const QString encrypted = AsrSecretStore::protectSecret(secret, &dpapiOk);
        CHECK(dpapiOk && encrypted.startsWith(QStringLiteral("dpapi:v1:")) && !encrypted.contains(secret),
              "DPAPI protectSecret failed or leaked plaintext");

        bool decOk = false;
        const QString decrypted = AsrSecretStore::unprotectSecret(encrypted, &decOk);
        CHECK(decOk && decrypted == secret, "DPAPI unprotectSecret round-trip mismatch");

        bool badOk = true;
        CHECK(AsrSecretStore::unprotectSecret(QStringLiteral("plaintext"), &badOk).isEmpty() && !badOk,
              "unprotectSecret accepted missing prefix");
        badOk = true;
        CHECK(AsrSecretStore::unprotectSecret(QStringLiteral("dpapi:v1:not!valid!b64!"), &badOk).isEmpty() && !badOk,
              "unprotectSecret accepted invalid base64");
        badOk = true;
        CHECK(AsrSecretStore::unprotectSecret(QStringLiteral("dpapi:v1:AAAA"), &badOk).isEmpty() && !badOk,
              "unprotectSecret accepted corrupt cipher");
    }

    const QString asrSettingsPath = AsrSecretStore::settingsFilePath();
    CHECK(!asrSettingsPath.isEmpty(), "AsrSecretStore::settingsFilePath() is empty");

    asrVM->setBaseUrl(QStringLiteral("http://127.0.0.1:1234/v1"));
    asrVM->setModel(QStringLiteral("whisper-1"));
    asrVM->setSaveApiKey(false);
    asrVM->setApiKey(QStringLiteral("sk-session-only-secret"));

    {
        QFile f(asrSettingsPath);
        CHECK(f.open(QIODevice::ReadOnly), "cannot read qt-asr.json");
        const QByteArray raw = f.readAll();
        CHECK(!raw.contains("sk-session-only-secret"), "plaintext secret leaked when saveApiKey=false");
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        CHECK(!obj.contains(QStringLiteral("apiKey")) && !obj.contains(QStringLiteral("apiKeyEncrypted"))
                  && !obj.value(QStringLiteral("saveApiKey")).toBool(),
              "unexpected secret keys in qt-asr.json when saveApiKey=false");
    }

    asrVM->setSaveApiKey(true);
    {
        QFile f(asrSettingsPath);
        CHECK(f.open(QIODevice::ReadOnly), "cannot read qt-asr.json after saveApiKey=true");
        const QByteArray raw = f.readAll();
        CHECK(!raw.contains("sk-session-only-secret"), "plaintext secret leaked when saveApiKey=true");
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        CHECK(!obj.contains(QStringLiteral("apiKey"))
                  && obj.value(QStringLiteral("apiKeyEncrypted")).toString().startsWith(QStringLiteral("dpapi:v1:"))
                  && obj.value(QStringLiteral("saveApiKey")).toBool(),
              "missing dpapi:v1 encrypted key in qt-asr.json");

        AsrPersistedSettings reloaded;
        CHECK(AsrSecretStore::load(reloaded) && reloaded.saveApiKey
                  && reloaded.apiKey == QStringLiteral("sk-session-only-secret")
                  && reloaded.baseUrl == QStringLiteral("http://127.0.0.1:1234/v1")
                  && reloaded.model == QStringLiteral("whisper-1"),
              "AsrSecretStore::load did not restore DPAPI key + settings");
    }

    asrVM->setSaveApiKey(false);
    {
        QFile f(asrSettingsPath);
        CHECK(f.open(QIODevice::ReadOnly), "cannot read qt-asr.json after toggling saveApiKey=false");
        const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        CHECK(!obj.contains(QStringLiteral("apiKey")) && !obj.contains(QStringLiteral("apiKeyEncrypted")),
              "toggling saveApiKey=false did not scrub apiKeyEncrypted from qt-asr.json");
    }

    {
        QJsonObject corruptObj;
        corruptObj.insert(QStringLiteral("baseUrl"), QStringLiteral("https://preserved.example/v1"));
        corruptObj.insert(QStringLiteral("model"), QStringLiteral("whisper-large-v3"));
        corruptObj.insert(QStringLiteral("apiKeyEncrypted"), QStringLiteral("dpapi:v1:corrupted-payload"));
        CHECK(writeBytes(asrSettingsPath, QJsonDocument(corruptObj).toJson()),
              "failed to write corrupt qt-asr.json test fixture");

        AsrPersistedSettings loaded;
        CHECK(AsrSecretStore::load(loaded), "AsrSecretStore::load failed on corrupt apiKeyEncrypted");
        CHECK(loaded.apiKey.isEmpty() && !loaded.saveApiKey
                  && loaded.baseUrl == QStringLiteral("https://preserved.example/v1")
                  && loaded.model == QStringLiteral("whisper-large-v3"),
              "corrupt apiKeyEncrypted discarded non-secret settings or kept bad secret");
    }

    // -------------------------------------------------------------------------
    // 4. Backend A: Cloud OpenAI-compatible HTTP API via Loopback QTcpServer
    // -------------------------------------------------------------------------
    {
        QVector<AsrSegment> segs;
        QString parseErr;
        const QByteArray plainJson = "\xEF\xBB\xBF" R"({"text": "Plain text fallback"})";
        CHECK(AsrService::parseOpenAiResponse(plainJson, QStringLiteral("application/json"), 3450, segs, &parseErr)
                  && segs.size() == 1 && segs[0].startMs == 0 && segs[0].endMs == 3450
                  && segs[0].text == QStringLiteral("Plain text fallback"),
              "parseOpenAiResponse plain text fallback failed:" << parseErr);

        const QByteArray srtBody =
            "\xEF\xBB\xBF"
            "1\r\n00:00:01,250 --> 00:00:02,500 X1:10 Y1:20\r\nLine A\r\n\r\n"
            "2\r\n00:00:03.000 --> 00:00:04.100\r\n   \r\n\r\n"
            "3\r\n00:00:05,000 --> 00:00:06,200\r\nLine B\r\n";
        CHECK(AsrService::parseOpenAiResponse(srtBody, QStringLiteral("text/plain"), 8000, segs, &parseErr)
                  && segs.size() == 2
                  && segs[0].startMs == 1250 && segs[0].endMs == 2500 && segs[0].text == QStringLiteral("Line A")
                  && segs[1].startMs == 5000 && segs[1].endMs == 6200 && segs[1].text == QStringLiteral("Line B"),
              "parseOpenAiResponse SRT fallback failed:" << parseErr);

        const QByteArray over100hSrt =
            "1\r\n105:01:02,345 --> 105:01:04,500\r\nOver hundred hours\r\n";
        CHECK(AsrService::parseSrtText(over100hSrt, segs, &parseErr)
                  && segs.size() == 1
                  && segs[0].startMs == 378062345LL
                  && segs[0].endMs == 378064500LL
                  && segs[0].text == QStringLiteral("Over hundred hours"),
              "parseSrtText >100h timestamp failed:" << parseErr);

        const QByteArray clampedSrt =
            "1\r\n00:00:05,000 --> 00:00:02,000\r\nClamped cue\r\n";
        CHECK(AsrService::parseSrtText(clampedSrt, segs, &parseErr)
                  && segs.size() == 1
                  && segs[0].startMs == 5000
                  && segs[0].endMs == 5000
                  && segs[0].endMs >= segs[0].startMs
                  && segs[0].text == QStringLiteral("Clamped cue"),
              "parseSrtText end < start clamping failed:" << parseErr);

        const QByteArray html404 =
            "<!DOCTYPE html><html><head><title>404 Not Found</title></head>"
            "<body><h1>404 Not Found</h1></body></html>";
        parseErr.clear();
        CHECK(!AsrService::parseSrtText(html404, segs, &parseErr)
                  && segs.isEmpty() && !parseErr.isEmpty(),
              "parseSrtText should reject HTML 404 body cleanly");
        parseErr.clear();
        CHECK(!AsrService::parseOpenAiResponse(html404, QStringLiteral("text/html"), 3000, segs, &parseErr)
                  && segs.isEmpty() && !parseErr.isEmpty(),
              "parseOpenAiResponse should reject HTML 404 body cleanly");

        const QStringList split = AsrService::splitCommandArgs(
            QStringLiteral(R"(C:\tools\whisper-cli.exe --model "C:\my models\ggml base.bin" -l 'zh')"));
        CHECK(split == QStringList({
                  QStringLiteral("C:\\tools\\whisper-cli.exe"),
                  QStringLiteral("--model"),
                  QStringLiteral("C:\\my models\\ggml base.bin"),
                  QStringLiteral("-l"),
                  QStringLiteral("zh"),
              }),
              "splitCommandArgs corrupted Windows backslashes or quotes:" << split);
    }

    MockHttpServer server;
    CHECK(server.listen(), "failed to bind loopback QTcpServer");
    const QString serverBaseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(server.port());

    const QSet<QString> baselineTempDirs = listAsrTempDirs();

    // 4a. Cloud API Success path
    server.setMode(MockHttpServer::Mode::Success);
    server.setResponseJson(
        R"({"text":"Hello\nWorld Second","segments":[{"start":0.5,"end":1.75,"text":"Hello\nWorld"},{"start":2.0,"end":3.5,"text":"Second"}]})");

    asrVM->setBackendMode(AsrViewModel::CloudApi);
    asrVM->setBaseUrl(serverBaseUrl);
    asrVM->setApiKey(QStringLiteral("test-secret-key"));
    asrVM->setSaveApiKey(false);
    asrVM->setModel(QStringLiteral("whisper-1"));
    asrVM->setLanguage(QStringLiteral("zh"));
    asrVM->setPrompt(QStringLiteral("Anime glossary"));
    asrVM->setAudioRange(AsrViewModel::FullAudio);
    asrVM->setWriteMode(AsrViewModel::Append);
    asrVM->setTargetStyle(QStringLiteral("Default"));

    CHECK(asrVM->start() && asrVM->running(), "asrVM->start() failed for CloudApi success test");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000),
          "CloudApi success run timed out");

    CHECK(server.requestCount() == 1, "expected 1 HTTP request, got:" << server.requestCount());
    {
        const auto &req = server.lastRequest();
        CHECK(req.requestLine.startsWith("POST /v1/audio/transcriptions "),
              "unexpected HTTP request line:" << req.requestLine);
        CHECK(req.headers.value("authorization") == "Bearer test-secret-key",
              "missing or wrong Authorization header:" << req.headers.value("authorization"));
        CHECK(req.headers.value("content-type").contains("multipart/form-data"),
              "expected multipart/form-data Content-Type:" << req.headers.value("content-type"));
        CHECK(req.body.contains("name=\"file\"") && req.body.contains("RIFF") && req.body.contains("WAVE"),
              "multipart body missing WAV file part");
        CHECK(req.body.contains("name=\"model\"") && req.body.contains("whisper-1"),
              "multipart body missing model part");
        CHECK(req.body.contains("name=\"response_format\"") && req.body.contains("verbose_json"),
              "multipart body missing response_format=verbose_json");
        CHECK(req.body.contains("name=\"timestamp_granularities[]\"") && req.body.contains("segment"),
              "multipart body missing timestamp_granularities[]=segment");
        CHECK(req.body.contains("name=\"language\"") && req.body.contains("zh"),
              "multipart body missing language=zh");
        CHECK(req.body.contains("name=\"prompt\"") && req.body.contains("Anime glossary"),
              "multipart body missing prompt");
    }
    CHECK(asrVM->errorText().isEmpty() && asrVM->hasResultSummary() && asrVM->recognizedCount() == 2
              && qFuzzyCompare(asrVM->progress(), 1.0),
          "CloudApi success state mismatch:" << asrVM->errorText() << asrVM->recognizedCount());
    CHECK(grid->lineCount() == 5
              && QString::fromStdString(grid->dialogueAt(3)->Text.get()) == QStringLiteral("Hello\\NWorld")
              && QString::fromStdString(grid->dialogueAt(4)->Text.get()) == QStringLiteral("Second"),
          "CloudApi result lines mismatch");
    CHECK(listAsrTempDirs() == baselineTempDirs, "CloudApi success leaked temp WAV dir");

    undo->undo();
    settle();
    CHECK(grid->lineCount() == 3 && !document->dirty(), "undo did not revert CloudApi result");

    // 4b. Cloud API HTTP Error paths (401 & 500)
    server.resetRequests();
    server.setMode(MockHttpServer::Mode::HttpError);
    server.setErrorResponse(401, "Unauthorized", R"({"error":{"message":"Invalid key"}})");
    CHECK(asrVM->start(), "asrVM->start() failed for HTTP 401 test");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000), "HTTP 401 run timed out");
    CHECK(!asrVM->errorText().isEmpty()
              && asrVM->errorText().contains(QStringLiteral("401"))
              && asrVM->errorText().contains(QStringLiteral("Invalid key")),
          "HTTP 401 errorText mismatch:" << asrVM->errorText());
    CHECK(grid->lineCount() == 3 && !document->dirty(), "HTTP 401 mutated document");

    server.setErrorResponse(500, "Internal Server Error", R"({"error":{"message":"Backend exploded"}})");
    CHECK(asrVM->start(), "asrVM->start() failed for HTTP 500 test");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000), "HTTP 500 run timed out");
    CHECK(!asrVM->errorText().isEmpty()
              && asrVM->errorText().contains(QStringLiteral("500"))
              && asrVM->errorText().contains(QStringLiteral("Backend exploded")),
          "HTTP 500 errorText mismatch:" << asrVM->errorText());
    CHECK(grid->lineCount() == 3 && !document->dirty(), "HTTP 500 mutated document");

    // 4c. Cloud API Cancellation path
    server.resetRequests();
    server.setMode(MockHttpServer::Mode::HoldOpen);
    CHECK(asrVM->start() && asrVM->running(), "asrVM->start() failed for CloudApi cancel test");
    CHECK(QTest::qWaitFor([&] { return server.requestCount() == 1; }, 5000),
          "CloudApi request did not reach HoldOpen server");
    asrVM->cancel();
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 5000),
          "CloudApi cancel did not finish promptly");
    server.closeHeld();
    CHECK(asrVM->errorText().isEmpty()
              && asrVM->statusText() == QStringLiteral("Cancelled.")
              && grid->lineCount() == 3 && !document->dirty(),
          "CloudApi cancel state mismatch:" << asrVM->statusText() << asrVM->errorText());
    CHECK(listAsrTempDirs() == baselineTempDirs, "CloudApi cancel leaked temp WAV dir");

    // -------------------------------------------------------------------------
    // 5. Backend B: Local CLI Process via Local Python Mock Script (QProcess)
    // -------------------------------------------------------------------------
    const QString pythonExe = findRealPythonExe();
    CHECK(!pythonExe.isEmpty(), "could not find a working non-WindowsApps python executable");

    const QString mockPyPath = tempDir.filePath(QStringLiteral("mock_asr.py"));
    const QByteArray mockPySource = R"PY(import os
import sys
import time

def main():
    args = sys.argv[1:]
    mode = None
    i = 0
    vals = {}
    flags = set()
    while i < len(args):
        a = args[i]
        if a in ("--mode", "-m", "-f", "-of", "-l", "--prompt", "--threads", "--audio", "--model", "--lang", "--out-srt", "--ready-file"):
            if i + 1 < len(args):
                vals[a] = args[i + 1]
                i += 2
                continue
        flags.add(a)
        i += 1

    mode = vals.get("--mode", "")
    if mode == "whisper":
        wav_path = vals.get("-f", "")
        out_base = vals.get("-of", "")
        if not wav_path or not os.path.isfile(wav_path):
            sys.stderr.write("missing wav\n")
            sys.exit(3)
        with open(wav_path, "rb") as wf:
            if wf.read(4) != b"RIFF":
                sys.stderr.write("bad wav header\n")
                sys.exit(4)
        if "-oj" not in flags or not out_base:
            sys.stderr.write("missing -oj or -of\n")
            sys.exit(5)
        if vals.get("-l") != "en" or vals.get("--prompt") != "Mock prompt" or vals.get("--threads") != "2":
            sys.stderr.write("unexpected whisper flags: " + repr(args) + "\n")
            sys.exit(6)
        sys.stderr.write("whisper_print_progress: progress = 50%\n")
        sys.stderr.flush()
        payload = (
            '\ufeff{\n'
            '  "transcription": [\n'
            '    {"offsets": {"from": 100, "to": 1200}, "timestamps": {"from": "00:00:00,100", "to": "00:00:01,200"}, "text": " Whisper line one"},\n'
            '    {"timestamps": {"from": "00:00:01,500", "to": "00:00:02,800"}, "text": " Whisper line two"},\n'
            '    {"offsets": {"from": 2900, "to": 3100}, "text": "   "}\n'
            '  ]\n'
            '}\n'
        )
        with open(out_base + ".json", "wb") as jf:
            jf.write(payload.encode("utf-8"))
        sys.exit(0)

    if mode == "srt":
        wav_path = vals.get("--audio", "")
        out_srt = vals.get("--out-srt", "")
        if not wav_path or not os.path.isfile(wav_path) or not out_srt:
            sys.stderr.write("missing srt args\n")
            sys.exit(3)
        sys.stdout.write("custom-cli stdout line\n")
        sys.stdout.flush()
        sys.stderr.write("progress: 75%\n")
        sys.stderr.flush()
        srt_text = (
            "\ufeff1\r\n"
            "00:00:00,200 --> 00:00:01,400 X1:10 Y1:20\r\n"
            "Custom SRT one\r\n\r\n"
            "2\r\n"
            "00:00:01.600 --> 00:00:02.900\r\n"
            "   \r\n\r\n"
            "3\r\n"
            "00:00:03.000 --> 00:00:04.250\r\n"
            "Custom SRT two\r\n"
        )
        with open(out_srt, "wb") as sf:
            sf.write(srt_text.encode("utf-8"))
        sys.exit(0)

    if mode == "crash":
        sys.stderr.write("fatal mock crash\n")
        sys.stderr.flush()
        sys.exit(2)

    if mode == "hang":
        ready = vals.get("--ready-file", "")
        if ready:
            with open(ready, "wb") as rf:
                rf.write(b"ready")
        sys.stdout.write("mock hanging...\n")
        sys.stdout.flush()
        time.sleep(30)
        sys.exit(0)

    sys.stderr.write("unknown mode\n")
    sys.exit(9)

if __name__ == "__main__":
    main()
)PY";
    CHECK(writeBytes(mockPyPath, mockPySource), "failed to write mock_asr.py");

    const QString dummyModelPath = tempDir.filePath(QStringLiteral("ggml-tiny.bin"));
    CHECK(writeBytes(dummyModelPath, QByteArrayLiteral("mock-model")), "failed to write mock model");

    const QString mockWhisperCmd = tempDir.filePath(QStringLiteral("mock_whisper.cmd"));
    const QByteArray cmdBody =
        QStringLiteral("@echo off\r\n\"%1\" \"%2\" --mode whisper %*\r\n")
            .arg(QDir::toNativeSeparators(pythonExe), QDir::toNativeSeparators(mockPyPath))
            .toUtf8();
    CHECK(writeBytes(mockWhisperCmd, cmdBody), "failed to write mock_whisper.cmd");

    // 5a. whisper.cpp preset mode
    asrVM->setBackendMode(AsrViewModel::LocalCli);
    asrVM->setCliPreset(AsrViewModel::WhisperCpp);
    asrVM->setWhisperExePath(mockWhisperCmd);
    asrVM->setWhisperModelPath(dummyModelPath);
    asrVM->setWhisperExtraArgs(QStringLiteral("--threads 2"));
    asrVM->setLanguage(QStringLiteral("en"));
    asrVM->setPrompt(QStringLiteral("Mock prompt"));
    asrVM->setAudioRange(AsrViewModel::FullAudio);
    asrVM->setWriteMode(AsrViewModel::Append);
    asrVM->setTargetStyle(QStringLiteral("Default"));

    CHECK(asrVM->start() && asrVM->running(), "asrVM->start() failed for WhisperCpp mock");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000),
          "WhisperCpp mock timed out");
    CHECK(asrVM->errorText().isEmpty() && asrVM->recognizedCount() == 2
              && asrVM->logText().contains(QStringLiteral("whisper_print_progress")),
          "WhisperCpp mock failed:" << asrVM->errorText() << asrVM->logText());
    CHECK(grid->lineCount() == 5
              && int(grid->dialogueAt(3)->Start) == 100 && int(grid->dialogueAt(3)->End) == 1200
              && QString::fromStdString(grid->dialogueAt(3)->Text.get()) == QStringLiteral("Whisper line one")
              && int(grid->dialogueAt(4)->Start) == 1500 && int(grid->dialogueAt(4)->End) == 2800
              && QString::fromStdString(grid->dialogueAt(4)->Text.get()) == QStringLiteral("Whisper line two"),
          "WhisperCpp recognized segments mismatch");
    CHECK(listAsrTempDirs() == baselineTempDirs, "WhisperCpp leaked temp dir");

    undo->undo();
    settle();
    CHECK(grid->lineCount() == 3 && !document->dirty(), "undo did not revert WhisperCpp lines");

    // 5b. CustomCli preset mode (.srt + stdout/stderr log streaming)
    asrVM->setCliPreset(AsrViewModel::CustomCli);
    asrVM->setCustomExePath(pythonExe);
    asrVM->setCustomModelPath(dummyModelPath);
    asrVM->setCustomArgsTemplate(
        QStringLiteral("\"%1\" --mode srt --audio \"{audio}\" --model \"{model}\" --lang {lang} --out-srt \"{out_srt}\"")
            .arg(mockPyPath));

    CHECK(asrVM->start() && asrVM->running(), "asrVM->start() failed for CustomCli SRT mock");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000),
          "CustomCli SRT mock timed out");
    CHECK(asrVM->errorText().isEmpty() && asrVM->recognizedCount() == 2
              && asrVM->logText().contains(QStringLiteral("custom-cli stdout line"))
              && asrVM->logText().contains(QStringLiteral("progress: 75%")),
          "CustomCli SRT mock failed:" << asrVM->errorText() << asrVM->logText());
    CHECK(grid->lineCount() == 5
              && int(grid->dialogueAt(3)->Start) == 200 && int(grid->dialogueAt(3)->End) == 1400
              && QString::fromStdString(grid->dialogueAt(3)->Text.get()) == QStringLiteral("Custom SRT one")
              && int(grid->dialogueAt(4)->Start) == 3000 && int(grid->dialogueAt(4)->End) == 4250
              && QString::fromStdString(grid->dialogueAt(4)->Text.get()) == QStringLiteral("Custom SRT two"),
          "CustomCli SRT segments mismatch");
    CHECK(listAsrTempDirs() == baselineTempDirs, "CustomCli SRT leaked temp dir");

    undo->undo();
    settle();
    CHECK(grid->lineCount() == 3 && !document->dirty(), "undo did not revert CustomCli SRT lines");

    // 5c. Local CLI Crash mode (exit code 2)
    asrVM->setCustomArgsTemplate(QStringLiteral("\"%1\" --mode crash").arg(mockPyPath));
    CHECK(asrVM->start(), "asrVM->start() failed for CLI crash mock");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000),
          "CLI crash mock timed out");
    CHECK(!asrVM->errorText().isEmpty() && asrVM->errorText().contains(QStringLiteral("2"))
              && asrVM->logText().contains(QStringLiteral("fatal mock crash")),
          "CLI crash error/log mismatch:" << asrVM->errorText() << asrVM->logText());
    CHECK(grid->lineCount() == 3 && !document->dirty(), "CLI crash mutated document");
    CHECK(listAsrTempDirs() == baselineTempDirs, "CLI crash leaked temp dir");

    // 5d. Local CLI Hang mode + cancel terminate/kill
    const QString readyPath = tempDir.filePath(QStringLiteral("hang.ready"));
    asrVM->service()->setCancelKillTimeoutMs(250);
    asrVM->setCustomArgsTemplate(
        QStringLiteral("\"%1\" --mode hang --ready-file \"%2\"").arg(mockPyPath, readyPath));
    CHECK(asrVM->start() && asrVM->running(), "asrVM->start() failed for CLI hang mock");
    CHECK(QTest::qWaitFor([&] { return QFileInfo::exists(readyPath); }, 5000),
          "CLI hang mock did not signal ready file");
    asrVM->cancel();
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 5000),
          "CLI hang cancel did not terminate/kill child within timeout");
    asrVM->service()->setCancelKillTimeoutMs(1000);
    CHECK(asrVM->errorText().isEmpty() && asrVM->statusText() == QStringLiteral("Cancelled.")
              && grid->lineCount() == 3 && !document->dirty(),
          "CLI hang cancel state mismatch:" << asrVM->statusText() << asrVM->errorText());
    CHECK(listAsrTempDirs() == baselineTempDirs, "CLI hang cancel leaked temp dir");

    // -------------------------------------------------------------------------
    // 6. Subtitle Write-Back (Append / InsertAfterActive / ReplaceSelection),
    //    offsetMs, agi::Time Alignment, Custom Style & Single-Step Ctrl+Z Undo
    // -------------------------------------------------------------------------
    CHECK(asrVM->availableStyles().contains(QStringLiteral("Default"))
              && asrVM->availableStyles().contains(QStringLiteral("AltStyle")),
          "AsrViewModel::availableStyles missing Default or AltStyle:" << asrVM->availableStyles());

    server.resetRequests();
    server.setMode(MockHttpServer::Mode::Success);
    server.setResponseJson(
        R"({"segments":[{"start":0.123,"end":1.456,"text":"First\nLine"},{"start":2.0,"end":3.5,"text":"Second"}]})");

    asrVM->setBackendMode(AsrViewModel::CloudApi);
    asrVM->setBaseUrl(serverBaseUrl);
    asrVM->setApiKey(QStringLiteral("test-secret-key"));
    asrVM->setModel(QStringLiteral("whisper-1"));
    asrVM->setLanguage(QStringLiteral("auto"));
    asrVM->setPrompt(QString());
    asrVM->setTargetStyle(QStringLiteral("AltStyle"));
    asrVM->setAudioRange(AsrViewModel::Selection);

    // 6a. Append with Selection row 1 ([2500, 6250] -> offsetMs = 2500) + real Ctrl+Z
    grid->selectSingle(1);
    settle();
    CHECK(asrVM->selectionAvailable(), "selection should be available on row 1");
    asrVM->setWriteMode(AsrViewModel::Append);

    CHECK(asrVM->start() && asrVM->running(), "Append Selection run failed to start");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000), "Append Selection run timed out");
    CHECK(asrVM->errorText().isEmpty() && grid->lineCount() == 5,
          "Append Selection failed:" << asrVM->errorText() << grid->lineCount());
    CHECK(grid->sortedSelectedRows() == QList<int>({3, 4}),
          "Append Selection did not select inserted rows:" << grid->sortedSelectedRows());
    {
        const int expectedStart0 = static_cast<int>(agi::Time(2500 + 123));
        const int expectedEnd0 = static_cast<int>(agi::Time(2500 + 1456));
        auto *r3 = grid->dialogueAt(3);
        auto *r4 = grid->dialogueAt(4);
        CHECK(r3 && r4, "missing appended lines");
        CHECK(int(r3->Start) == expectedStart0 && int(r3->End) == expectedEnd0
                  && int(r3->Start) % 10 == 0 && int(r3->End) % 10 == 0
                  && QString::fromStdString(r3->Style.get()) == QStringLiteral("AltStyle")
                  && QString::fromStdString(r3->Text.get()) == QStringLiteral("First\\NLine"),
              "Append row 3 mismatch:" << int(r3->Start) << int(r3->End)
                                       << QString::fromStdString(r3->Style.get())
                                       << QString::fromStdString(r3->Text.get()));
        CHECK(int(r4->Start) == 4500 && int(r4->End) == 6000
                  && QString::fromStdString(r4->Style.get()) == QStringLiteral("AltStyle")
                  && QString::fromStdString(r4->Text.get()) == QStringLiteral("Second"),
              "Append row 4 mismatch");
    }
    CHECK(undo->canUndo() && undo->undoDescription() == QStringLiteral("AI Auto-Timing"),
          "unexpected undo description:" << undo->undoDescription());

    // Single-step Ctrl+Z shortcut on mainWindow undoes the entire batch, and Redo reapplies it.
    window->requestActivate();
    settle();
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
    CHECK(QTest::qWaitFor([&] { return grid->lineCount() == 3 && !document->dirty(); }, 3000),
          "single Ctrl+Z did not restore entire AI Auto-Timing batch");
    CHECK(undo->canRedo() && undo->redoDescription() == QStringLiteral("AI Auto-Timing"),
          "missing redo entry after Ctrl+Z");
    undo->redo();
    settle();
    CHECK(grid->lineCount() == 5, "redo did not reapply AI Auto-Timing batch");
    undo->undo();
    settle();
    CHECK(grid->lineCount() == 3 && !document->dirty(), "undo after redo failed");

    // 6b. InsertAfterActive on row 0 ([1000, 2000] -> offsetMs = 1000)
    grid->selectSingle(0);
    settle();
    asrVM->setWriteMode(AsrViewModel::InsertAfterActive);
    CHECK(asrVM->start() && asrVM->running(), "InsertAfterActive run failed to start");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000), "InsertAfterActive run timed out");
    CHECK(asrVM->errorText().isEmpty() && grid->lineCount() == 5,
          "InsertAfterActive failed:" << asrVM->errorText());
    CHECK(grid->sortedSelectedRows() == QList<int>({1, 2}),
          "InsertAfterActive selection mismatch:" << grid->sortedSelectedRows());
    CHECK(QString::fromStdString(grid->dialogueAt(0)->Text.get()) == QStringLiteral("Line 0")
              && int(grid->dialogueAt(1)->Start) == static_cast<int>(agi::Time(1123))
              && QString::fromStdString(grid->dialogueAt(1)->Text.get()) == QStringLiteral("First\\NLine")
              && QString::fromStdString(grid->dialogueAt(2)->Text.get()) == QStringLiteral("Second")
              && QString::fromStdString(grid->dialogueAt(3)->Text.get()) == QStringLiteral("Line 1")
              && QString::fromStdString(grid->dialogueAt(4)->Text.get()) == QStringLiteral("Line 2"),
          "InsertAfterActive row order mismatch");
    undo->undo();
    settle();
    CHECK(grid->lineCount() == 3 && !document->dirty(), "single undo failed for InsertAfterActive");

    // 6c. ReplaceSelection on multi-selected rows {0, 1} ([1000, 6250] -> offsetMs = 1000)
    grid->setAutomationSelection({0, 1}, 0);
    settle();
    asrVM->setWriteMode(AsrViewModel::ReplaceSelection);
    CHECK(asrVM->start() && asrVM->running(), "ReplaceSelection run failed to start");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000), "ReplaceSelection run timed out");
    CHECK(asrVM->errorText().isEmpty() && grid->lineCount() == 3,
          "ReplaceSelection failed:" << asrVM->errorText() << grid->lineCount());
    CHECK(grid->sortedSelectedRows() == QList<int>({0, 1}),
          "ReplaceSelection did not select replacement rows:" << grid->sortedSelectedRows());
    CHECK(int(grid->dialogueAt(0)->Start) == static_cast<int>(agi::Time(1123))
              && QString::fromStdString(grid->dialogueAt(0)->Style.get()) == QStringLiteral("AltStyle")
              && QString::fromStdString(grid->dialogueAt(0)->Text.get()) == QStringLiteral("First\\NLine")
              && int(grid->dialogueAt(1)->Start) == 3000
              && QString::fromStdString(grid->dialogueAt(1)->Text.get()) == QStringLiteral("Second")
              && QString::fromStdString(grid->dialogueAt(2)->Text.get()) == QStringLiteral("Line 2"),
          "ReplaceSelection output mismatch");
    undo->undo();
    settle();
    CHECK(grid->lineCount() == 3 && !document->dirty()
              && QString::fromStdString(grid->dialogueAt(0)->Text.get()) == QStringLiteral("Line 0")
              && QString::fromStdString(grid->dialogueAt(1)->Text.get()) == QStringLiteral("Line 1")
              && QString::fromStdString(grid->dialogueAt(2)->Text.get()) == QStringLiteral("Line 2"),
          "single undo failed for ReplaceSelection");

    // 6d. ReplaceSelection on a 1-row script + single undo
    const QString oneRowAssPath = tempDir.filePath(QStringLiteral("stage41-onerow.ass"));
    const QByteArray oneRowAssContent =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n"
        "Style: AltStyle,Arial,26,&H0000FFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:01.00,0:00:04.00,Default,,0,0,0,,Only row\n";
    CHECK(writeBytes(oneRowAssPath, oneRowAssContent), "cannot write stage41-onerow.ass");
    CHECK(document->openLocalPath(oneRowAssPath), "cannot open stage41-onerow.ass");
    settle();
    CHECK(grid->lineCount() == 1 && !document->dirty(), "1-row script baseline mismatch");
    grid->selectSingle(0);
    settle();
    asrVM->setAudioRange(AsrViewModel::Selection);
    asrVM->setWriteMode(AsrViewModel::ReplaceSelection);
    asrVM->setTargetStyle(QStringLiteral("AltStyle"));
    CHECK(asrVM->start() && asrVM->running(), "1-row ReplaceSelection failed to start");
    CHECK(QTest::qWaitFor([&] { return !asrVM->running(); }, 10000), "1-row ReplaceSelection timed out");
    CHECK(asrVM->errorText().isEmpty() && grid->lineCount() == 2
              && grid->sortedSelectedRows() == QList<int>({0, 1}),
          "1-row ReplaceSelection failed:" << asrVM->errorText() << grid->lineCount());
    CHECK(int(grid->dialogueAt(0)->Start) == static_cast<int>(agi::Time(1123))
              && QString::fromStdString(grid->dialogueAt(0)->Style.get()) == QStringLiteral("AltStyle")
              && QString::fromStdString(grid->dialogueAt(0)->Text.get()) == QStringLiteral("First\\NLine")
              && int(grid->dialogueAt(1)->Start) == 3000
              && QString::fromStdString(grid->dialogueAt(1)->Text.get()) == QStringLiteral("Second"),
          "1-row ReplaceSelection output mismatch");
    undo->undo();
    settle();
    CHECK(grid->lineCount() == 1 && !document->dirty()
              && QString::fromStdString(grid->dialogueAt(0)->Text.get()) == QStringLiteral("Only row"),
          "single undo failed for 1-row ReplaceSelection");
    CHECK(document->openLocalPath(assPath), "cannot reopen stage41.ass after 1-row ReplaceSelection test");
    settle();

    // 6e. InsertAfterActive on an empty (0-row) script + single undo
    {
        AssFile emptyFile;
        emptyFile.LoadDefault(false);
        UndoManager emptyUndo(&emptyFile);
        SubtitleGridModel emptyGrid(&emptyFile, &emptyUndo);
        AsrViewModel emptyAsrVM(&emptyFile, &emptyGrid, audio, &emptyUndo, i18n);
        CHECK(emptyGrid.lineCount() == 0 && emptyGrid.activeRow() == -1 && emptyFile.Events.empty(),
              "expected 0-row empty script");

        emptyAsrVM.setBackendMode(AsrViewModel::CloudApi);
        emptyAsrVM.setBaseUrl(serverBaseUrl);
        emptyAsrVM.setApiKey(QStringLiteral("test-secret-key"));
        emptyAsrVM.setSaveApiKey(false);
        emptyAsrVM.setModel(QStringLiteral("whisper-1"));
        emptyAsrVM.setLanguage(QStringLiteral("auto"));
        emptyAsrVM.setPrompt(QString());
        emptyAsrVM.setAudioRange(AsrViewModel::FullAudio);
        emptyAsrVM.setWriteMode(AsrViewModel::InsertAfterActive);
        emptyAsrVM.setTargetStyle(QStringLiteral("Default"));

        CHECK(emptyAsrVM.start() && emptyAsrVM.running(), "0-row InsertAfterActive failed to start");
        CHECK(QTest::qWaitFor([&] { return !emptyAsrVM.running(); }, 10000),
              "0-row InsertAfterActive timed out");
        CHECK(emptyAsrVM.errorText().isEmpty() && emptyGrid.lineCount() == 2
                  && emptyGrid.sortedSelectedRows() == QList<int>({0, 1}),
              "0-row InsertAfterActive failed:" << emptyAsrVM.errorText() << emptyGrid.lineCount());
        CHECK(int(emptyGrid.dialogueAt(0)->Start) == static_cast<int>(agi::Time(123))
                  && QString::fromStdString(emptyGrid.dialogueAt(0)->Text.get()) == QStringLiteral("First\\NLine")
                  && int(emptyGrid.dialogueAt(1)->Start) == 2000
                  && QString::fromStdString(emptyGrid.dialogueAt(1)->Text.get()) == QStringLiteral("Second"),
              "0-row InsertAfterActive output mismatch");

        emptyUndo.undo();
        settle();
        CHECK(emptyGrid.lineCount() == 0 && !emptyUndo.isModified() && emptyFile.Events.empty(),
              "single undo failed for 0-row InsertAfterActive");
    }

    // Keep one AI Auto-Timing commit on the undo stack to verify Undo menu localization below.
    grid->selectSingle(1);
    settle();
    asrVM->setAudioRange(AsrViewModel::Selection);
    asrVM->setTargetStyle(QStringLiteral("AltStyle"));
    asrVM->setWriteMode(AsrViewModel::Append);
    CHECK(asrVM->start() && QTest::qWaitFor([&] { return !asrVM->running(); }, 10000),
          "post-check Append run failed");
    CHECK(undo->canUndo() && undo->undoDescription() == QStringLiteral("AI Auto-Timing"),
          "expected AI Auto-Timing on undo stack");

    // -------------------------------------------------------------------------
    // 7. i18n (en_US / zh_CN / zh_TW) & 8-State Visual Self-Check / Screenshots
    // -------------------------------------------------------------------------
    auto *undoMenuItem = window->findChild<QObject *>(QStringLiteral("undoMenuItem"));
    CHECK(undoMenuItem, "missing undoMenuItem");

    CHECK(QMetaObject::invokeMethod(menuItem, "triggered"), "failed to open aiAutoTimingDialog for i18n check");
    CHECK(QTest::qWaitFor([&] { return asrDialog->isVisible(); }, 3000),
          "aiAutoTimingDialog did not open for i18n/visual checks");
    settle(60);

    CHECK(!noAudioBanner->isVisible() && startBtn->isEnabled(),
          "banner/start button state wrong with audio loaded");

    auto *cliPresetCombo = visualItem(asrDialog->contentItem(), QStringLiteral("asrCliPresetCombo"));
    auto *writeModeCombo = visualItem(asrDialog->contentItem(), QStringLiteral("asrWriteModeCombo"));
    auto *targetStyleCombo = visualItem(asrDialog->contentItem(), QStringLiteral("asrTargetStyleCombo"));
    auto *rangeFullRadio = visualItem(asrDialog->contentItem(), QStringLiteral("asrRangeFullRadio"));
    auto *rangeSelectionRadio = visualItem(asrDialog->contentItem(), QStringLiteral("asrRangeSelectionRadio"));
    auto *saveApiKeyCheck = visualItem(asrDialog->contentItem(), QStringLiteral("asrSaveApiKeyCheck"));
    CHECK(cliPresetCombo && writeModeCombo && targetStyleCombo
              && rangeFullRadio && rangeSelectionRadio && saveApiKeyCheck,
          "missing ComboBox or toggle controls in AiAutoTimingDialog");
    CHECK(asrDialog->width() >= 720 && asrDialog->height() >= 780,
          "unexpected default AiAutoTimingDialog size:" << asrDialog->width() << asrDialog->height());

    const int defaultStyleIdx = asrVM->availableStyles().indexOf(QStringLiteral("Default"));
    const int altStyleIdx = asrVM->availableStyles().indexOf(QStringLiteral("AltStyle"));
    CHECK(defaultStyleIdx >= 0 && altStyleIdx > defaultStyleIdx,
          "unexpected availableStyles indices:" << asrVM->availableStyles());

    struct LangExpectation {
        QString code;
        QString menuText;
        QString undoText;
        QString dialogTitleFragment;
        QString badgeText;
        QString apiTabText;
        QString cliTabText;
        QString startText;
        QString cancelText;
        QString closeText;
        QString whisperCliText;
        QString customCliText;
        QString appendWriteText;
        QString insertAfterText;
        QString replaceSelText;
        QString fullAudioText;
        QString selectionText;
    };
    const QList<LangExpectation> langChecks{
        {QStringLiteral("en_US"), QStringLiteral("AI Auto-Timing (Experimental)..."),
         QStringLiteral("Undo AI Auto-Timing"), QStringLiteral("AI Auto-Timing"),
         QStringLiteral("Experimental"), QStringLiteral("Cloud / Compatible API"),
         QStringLiteral("Local CLI Engine"), QStringLiteral("Start Recognition"),
         QStringLiteral("Cancel"), QStringLiteral("Close"),
         QStringLiteral("whisper.cpp (whisper-cli)"), QStringLiteral("Custom CLI"),
         QStringLiteral("Append to script"), QStringLiteral("Insert after active line"),
         QStringLiteral("Replace selection"), QStringLiteral("Full Audio"), QStringLiteral("Selection")},
        {QStringLiteral("zh_CN"), QStringLiteral("AI 自动打轴（实验性）..."),
         QStringLiteral("撤销 AI 自动打轴"), QStringLiteral("AI 自动打轴"),
         QStringLiteral("实验性"), QStringLiteral("云端 / 兼容 API"),
         QStringLiteral("本地 CLI 引擎"), QStringLiteral("开始识别"),
         QStringLiteral("取消"), QStringLiteral("关闭"),
         QStringLiteral("whisper.cpp (whisper-cli)"), QStringLiteral("自定义 CLI"),
         QStringLiteral("追加到脚本末尾"), QStringLiteral("插入到当前行之后"),
         QStringLiteral("替换选中行"), QStringLiteral("全部音频"), QStringLiteral("所选")},
        {QStringLiteral("zh_TW"), QStringLiteral("AI 自動打軸（實驗性）..."),
         QStringLiteral("復原 AI 自動打軸"), QStringLiteral("AI 自動打軸"),
         QStringLiteral("實驗性"), QStringLiteral("雲端 / 相容 API"),
         QStringLiteral("本機 CLI 引擎"), QStringLiteral("開始辨識"),
         QStringLiteral("取消"), QStringLiteral("關閉"),
         QStringLiteral("whisper.cpp (whisper-cli)"), QStringLiteral("自訂 CLI"),
         QStringLiteral("附加至腳本末尾"), QStringLiteral("插入至目前行之後"),
         QStringLiteral("取代選取行"), QStringLiteral("全部音訊"), QStringLiteral("所選")},
    };

    const auto expectedWriteModeText = [&](const LangExpectation &lc, int mode) {
        if (mode == AsrViewModel::InsertAfterActive)
            return lc.insertAfterText;
        if (mode == AsrViewModel::ReplaceSelection)
            return lc.replaceSelText;
        return lc.appendWriteText;
    };

    // Pass A: non-zero indices (cliPreset == 1 Custom CLI, writeMode == 1 InsertAfterActive,
    // targetStyle == AltStyle, audioRange == Selection) must survive i18n switches.
    asrVM->setBackendMode(AsrViewModel::LocalCli);
    asrVM->setCliPreset(AsrViewModel::CustomCli);
    asrVM->setWriteMode(AsrViewModel::InsertAfterActive);
    asrVM->setTargetStyle(QStringLiteral("AltStyle"));
    asrVM->setAudioRange(AsrViewModel::Selection);
    asrVM->setSaveApiKey(false);

    for (const auto &lc : langChecks) {
        CHECK(i18n->setLanguage(lc.code), "failed to switch language to" << lc.code);
        settle(60);
        CHECK(menuItem->property("text").toString() == lc.menuText,
              "menu text mismatch in" << lc.code << menuItem->property("text").toString());
        CHECK(undoMenuItem->property("text").toString() == lc.undoText,
              "undo menu text mismatch in" << lc.code << undoMenuItem->property("text").toString());
        CHECK(asrDialog->title().contains(lc.dialogTitleFragment),
              "dialog title mismatch in" << lc.code << asrDialog->title());
        CHECK(itemOrChildText(expBadge) == lc.badgeText,
              "experimental badge mismatch in" << lc.code << itemOrChildText(expBadge));
        CHECK(itemOrChildText(apiTab) == lc.apiTabText,
              "API tab mismatch in" << lc.code << itemOrChildText(apiTab));
        CHECK(itemOrChildText(cliTab) == lc.cliTabText,
              "CLI tab mismatch in" << lc.code << itemOrChildText(cliTab));
        CHECK(itemOrChildText(startBtn) == lc.startText,
              "Start button mismatch in" << lc.code << itemOrChildText(startBtn));
        CHECK(itemOrChildText(cancelBtn) == lc.cancelText,
              "Cancel button mismatch in" << lc.code << itemOrChildText(cancelBtn));
        CHECK(itemOrChildText(closeBtn) == lc.closeText,
              "Close button mismatch in" << lc.code << itemOrChildText(closeBtn));

        CHECK(cliPresetCombo->property("currentIndex").toInt() == 1
                  && cliPresetCombo->property("displayText").toString() == lc.customCliText,
              "asrCliPresetCombo desynced after language switch in" << lc.code
                                                                     << cliPresetCombo->property("currentIndex")
                                                                     << cliPresetCombo->property("displayText"));
        CHECK(writeModeCombo->property("currentIndex").toInt() == 1
                  && writeModeCombo->property("displayText").toString() == lc.insertAfterText,
              "asrWriteModeCombo desynced after language switch in" << lc.code
                                                                     << writeModeCombo->property("currentIndex")
                                                                     << writeModeCombo->property("displayText"));
        CHECK(targetStyleCombo->property("currentIndex").toInt() == altStyleIdx
                  && targetStyleCombo->property("displayText").toString() == QStringLiteral("AltStyle"),
              "asrTargetStyleCombo desynced after language switch in" << lc.code
                                                                       << targetStyleCombo->property("currentIndex")
                                                                       << targetStyleCombo->property("displayText"));
        CHECK(!rangeFullRadio->property("checked").toBool()
                  && rangeFullRadio->property("text").toString() == lc.fullAudioText
                  && rangeSelectionRadio->property("checked").toBool()
                  && rangeSelectionRadio->property("text").toString() == lc.selectionText
                  && !saveApiKeyCheck->property("checked").toBool(),
              "radio/checkbox toggle state desynced in" << lc.code);
        CHECK(checkNoOverflowOrTruncation(asrDialog->contentItem(),
                                          QStringLiteral("lang-%1-customcli").arg(lc.code)),
              "overflow/truncation/clipping in CustomCLI lang check:" << lc.code);
    }

    // Pass B: cliPreset == 0 (whisper.cpp), writeMode == 2 (ReplaceSelection),
    // targetStyle == Default, audioRange == FullAudio across all 3 languages.
    asrVM->setCliPreset(AsrViewModel::WhisperCpp);
    asrVM->setWriteMode(AsrViewModel::ReplaceSelection);
    asrVM->setTargetStyle(QStringLiteral("Default"));
    asrVM->setAudioRange(AsrViewModel::FullAudio);
    for (const auto &lc : langChecks) {
        CHECK(i18n->setLanguage(lc.code), "failed to switch language (pass B) to" << lc.code);
        settle(60);
        CHECK(cliPresetCombo->property("currentIndex").toInt() == 0
                  && cliPresetCombo->property("displayText").toString() == lc.whisperCliText,
              "asrCliPresetCombo (preset 0) desynced in" << lc.code
                                                          << cliPresetCombo->property("currentIndex")
                                                          << cliPresetCombo->property("displayText"));
        CHECK(writeModeCombo->property("currentIndex").toInt() == 2
                  && writeModeCombo->property("displayText").toString() == lc.replaceSelText,
              "asrWriteModeCombo (mode 2) desynced in" << lc.code
                                                         << writeModeCombo->property("currentIndex")
                                                         << writeModeCombo->property("displayText"));
        CHECK(targetStyleCombo->property("currentIndex").toInt() == defaultStyleIdx
                  && targetStyleCombo->property("displayText").toString() == QStringLiteral("Default"),
              "asrTargetStyleCombo (Default) desynced in" << lc.code
                                                           << targetStyleCombo->property("currentIndex")
                                                           << targetStyleCombo->property("displayText"));
        CHECK(rangeFullRadio->property("checked").toBool()
                  && !rangeSelectionRadio->property("checked").toBool(),
              "radio toggle desynced (pass B) in" << lc.code);
    }

    const QString shotDir = qEnvironmentVariable("AEGISUB_STAGE41_SCREENSHOTS");
    if (!shotDir.isEmpty())
        CHECK(QDir().mkpath(shotDir), "cannot create AEGISUB_STAGE41_SCREENSHOTS dir:" << shotDir);

    const bool origDark = theme->darkMode();
    for (int backend : {0, 1}) {
        asrVM->setBackendMode(backend);
        const QString backendSlug = (backend == 0) ? QStringLiteral("api") : QStringLiteral("cli");
        for (const QString &lang : {QStringLiteral("en_US"), QStringLiteral("zh_CN")}) {
            CHECK(i18n->setLanguage(lang), "cannot set language for visual check:" << lang);
            for (bool dark : {false, true}) {
                theme->setDarkMode(dark);
                settle(120);

                const auto &lc = (lang == QStringLiteral("zh_CN")) ? langChecks[1] : langChecks[0];
                const QString expectedPresetText = (asrVM->cliPreset() == AsrViewModel::CustomCli)
                    ? lc.customCliText : lc.whisperCliText;
                CHECK(cliPresetCombo->property("currentIndex").toInt() == asrVM->cliPreset()
                          && cliPresetCombo->property("displayText").toString() == expectedPresetText,
                      "visual loop cliPresetCombo desynced in" << lang);
                CHECK(writeModeCombo->property("currentIndex").toInt() == asrVM->writeMode()
                          && writeModeCombo->property("displayText").toString()
                                 == expectedWriteModeText(lc, asrVM->writeMode()),
                      "visual loop writeModeCombo desynced in" << lang);
                CHECK(targetStyleCombo->property("currentIndex").toInt()
                              == asrVM->availableStyles().indexOf(asrVM->targetStyle())
                          && targetStyleCombo->property("displayText").toString() == asrVM->targetStyle(),
                      "visual loop targetStyleCombo desynced in" << lang);

                const QString ctxLabel = QStringLiteral("%1-%2-%3")
                    .arg(backendSlug, lang, dark ? QStringLiteral("dark") : QStringLiteral("light"));
                CHECK(checkNoOverflowOrTruncation(asrDialog->contentItem(), ctxLabel),
                      "layout overflow or text truncation in AiAutoTimingDialog:" << ctxLabel);

                const double textContrast = contrastRatio(theme->onSurface(), theme->surface());
                const double containerContrast = contrastRatio(theme->onPrimaryContainer(), theme->primaryContainer());
                const double badgeContrast = contrastRatio(theme->onSecondaryContainer(), theme->secondaryContainer());
                CHECK(textContrast >= 4.5 && containerContrast >= 4.5 && badgeContrast >= 4.5,
                      "insufficient contrast in AiAutoTimingDialog:" << ctxLabel
                                                                      << textContrast << containerContrast << badgeContrast);

                if (!shotDir.isEmpty()) {
                    const QString fname = QStringLiteral("ai-auto-timing-%1-%2-%3.png")
                        .arg(backendSlug, lang, dark ? QStringLiteral("dark") : QStringLiteral("light"));
                    CHECK(asrDialog->grabWindow().save(QDir(shotDir).filePath(fname)),
                          "failed saving screenshot:" << fname);
                }
            }
        }
    }

    theme->setDarkMode(origDark);
    CHECK(i18n->setLanguage(QStringLiteral("en_US")), "cannot restore en_US");
    asrDialog->close();
    undo->undo();
    audio->closeAudio();
    settle();

    qInfo() << "Stage 41 integration test passed";
    return 0;
}
