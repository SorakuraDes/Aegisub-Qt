#include "ass_dialogue.h"
#include "audio_waveform_item.h"
#include "qt_path.h"
#include "video_viewport_item.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/properties_vm.h"
#include "viewmodels/resample_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/theme_vm.h"
#include "viewmodels/undo_manager.h"
#include "viewmodels/video_vm.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {

#define CHECK(cond, ...)                                                              \
    do {                                                                              \
        if (!(cond)) {                                                                \
            qCritical() << "[stage42]" << __LINE__ << ":" << #cond << __VA_ARGS__;    \
            return 1;                                                                 \
        }                                                                             \
    } while (false)

template <class T>
T *contextObject(QQmlApplicationEngine &engine, const char *name) {
    return qobject_cast<T *>(engine.rootContext()->contextProperty(QString::fromLatin1(name)).value<QObject *>());
}

QQuickItem *visualChild(QQuickItem *item, const QString &name) {
    if (!item)
        return nullptr;
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems()) {
        if (auto *match = visualChild(child, name))
            return match;
    }
    return nullptr;
}

QQuickWindow *findWindowByName(QQuickWindow *root, const QString &name) {
    if (auto *child = root ? root->findChild<QQuickWindow *>(name) : nullptr)
        return child;
    for (auto *w : QGuiApplication::allWindows()) {
        if (w && w->objectName() == name)
            return qobject_cast<QQuickWindow *>(w);
    }
    return nullptr;
}

bool fitsInside(QQuickItem *child, QQuickItem *parent) {
    if (!child || !parent || !child->isVisible() || child->width() <= 0 || child->height() <= 0)
        return false;
    const QPointF tl = child->mapToItem(parent, QPointF(0, 0));
    return tl.x() >= -1.0 && tl.y() >= -1.0
        && tl.x() + child->width() <= parent->width() + 1.0
        && tl.y() + child->height() <= parent->height() + 1.0;
}

void settle(int ms = 60) {
    QTest::qWait(ms);
    QCoreApplication::processEvents();
}

bool writeBytes(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(data) == data.size();
}

QByteArray readBytes(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QByteArray extractScriptInfoSection(const QByteArray &assBytes) {
    const qsizetype start = assBytes.indexOf("[Script Info]");
    if (start < 0)
        return {};
    const qsizetype nextSection = assBytes.indexOf("\n[", start + 13);
    return nextSection < 0 ? assBytes.mid(start) : assBytes.mid(start, nextSection - start);
}

QString rawFileUrlFor(const QString &localPath) {
    const QString forward = QDir::fromNativeSeparators(QFileInfo(localPath).absoluteFilePath());
#ifdef _WIN32
    return QStringLiteral("file:///") + forward;
#else
    return QStringLiteral("file://") + forward;
#endif
}

/// Build an uncompressed YUV4MPEG2 video whose every frame has a distinct luma
/// level so decoded video images differ on every frame.
QByteArray buildDistinctLumaY4m(int width, int height, int fpsNum, int fpsDen, int frames) {
    QByteArray data = QStringLiteral("YUV4MPEG2 W%1 H%2 F%3:%4 Ip C420\n")
                          .arg(width).arg(height).arg(fpsNum).arg(fpsDen).toLatin1();
    const int yBytes = width * height;
    const int uvBytes = 2 * ((width / 2) * (height / 2));
    const QByteArray uvPlane(uvBytes, '\x80');
    for (int i = 0; i < frames; ++i) {
        data.append("FRAME\n");
        const char luma = char(32 + (i * 5) % 190);
        data.append(QByteArray(yBytes, luma));
        data.append(uvPlane);
    }
    return data;
}

QJsonValue readConfigKey(const QString &keyPath) {
    const QString configDir = qEnvironmentVariable("AEGISUB_QT_CONFIG_DIR");
    const QByteArray raw = readBytes(QDir(configDir).filePath(QStringLiteral("config.json")));
    QJsonValue current = QJsonDocument::fromJson(raw).object();
    for (const QString &part : keyPath.split(QLatin1Char('/')))
        current = current.toObject().value(part);
    return current;
}

QImage grabItemRegion(QQuickWindow *window, QQuickItem *item) {
    const QImage full = window->grabWindow();
    const QPointF origin = item->mapToScene(QPointF(0, 0));
    const qreal dpr = window->devicePixelRatio();
    const QRect rect(int(std::lround(origin.x() * dpr)),
                     int(std::lround(origin.y() * dpr)),
                     int(std::lround(item->width() * dpr)),
                     int(std::lround(item->height() * dpr)));
    return full.copy(rect.intersected(full.rect()));
}

double meanColorDistance(const QImage &a, const QImage &b, const QRect &region) {
    const QRect r = region.intersected(a.rect()).intersected(b.rect());
    if (r.isEmpty())
        return 0.0;
    double sum = 0.0;
    int count = 0;
    for (int y = r.top(); y <= r.bottom(); ++y) {
        for (int x = r.left(); x <= r.right(); ++x) {
            const QRgb pa = a.pixel(x, y);
            const QRgb pb = b.pixel(x, y);
            sum += std::abs(qRed(pa) - qRed(pb))
                 + std::abs(qGreen(pa) - qGreen(pb))
                 + std::abs(qBlue(pa) - qBlue(pb));
            ++count;
        }
    }
    return count > 0 ? sum / double(count) : 0.0;
}

double meanDistanceFromColor(const QImage &img, const QColor &bg, const QRect &region) {
    const QRect r = region.intersected(img.rect());
    if (r.isEmpty())
        return 0.0;
    double sum = 0.0;
    int count = 0;
    for (int y = r.top(); y <= r.bottom(); ++y) {
        for (int x = r.left(); x <= r.right(); ++x) {
            const QRgb p = img.pixel(x, y);
            sum += std::abs(qRed(p) - bg.red())
                 + std::abs(qGreen(p) - bg.green())
                 + std::abs(qBlue(p) - bg.blue());
            ++count;
        }
    }
    return count > 0 ? sum / double(count) : 0.0;
}

int countChangedPixels(const QImage &a, const QImage &b, const QRect &region, int threshold = 18) {
    const QRect r = region.intersected(a.rect()).intersected(b.rect());
    int changed = 0;
    for (int y = r.top(); y <= r.bottom(); ++y) {
        for (int x = r.left(); x <= r.right(); ++x) {
            const QRgb pa = a.pixel(x, y);
            const QRgb pb = b.pixel(x, y);
            const int diff = std::abs(qRed(pa) - qRed(pb))
                           + std::abs(qGreen(pa) - qGreen(pb))
                           + std::abs(qBlue(pa) - qBlue(pb));
            if (diff >= threshold)
                ++changed;
        }
    }
    return changed;
}

} // namespace

int runStage42IntegrationTest(QQmlApplicationEngine &engine) {
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    auto *document = contextObject<DocumentViewModel>(engine, "documentVM");
    auto *grid = contextObject<SubtitleGridModel>(engine, "gridModel");
    auto *undo = contextObject<UndoManager>(engine, "undoVM");
    auto *props = contextObject<PropertiesViewModel>(engine, "propertiesVM");
    auto *video = contextObject<VideoViewModel>(engine, "videoVM");
    auto *audio = contextObject<AudioViewModel>(engine, "audioVM");
    auto *resample = contextObject<ResampleViewModel>(engine, "resampleVM");
    auto *prefs = contextObject<PreferencesViewModel>(engine, "preferencesVM");
    auto *hotkeys = contextObject<HotkeyViewModel>(engine, "hotkeyVM");
    auto *theme = contextObject<ThemeViewModel>(engine, "themeVM");
    CHECK(window && document && grid && undo && props && video && audio && resample && prefs && hotkeys && theme,
          "missing core view models");

    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "failed to create temp dir");
    CHECK(prefs->setOption(QStringLiteral("App/Auto/Load Linked Files"), 0),
          "cannot disable linked media prompt for fixture loads");

    const QString videoPath = tempDir.filePath(QStringLiteral("stage42-320x180.y4m"));
    CHECK(writeBytes(videoPath, buildDistinctLumaY4m(320, 180, 24, 1, 72)), "cannot write y4m video");
    CHECK(prefs->setOption(QStringLiteral("Video/Open Audio"), false), "cannot disable auto-audio for y4m");

    // =========================================================================
    // 1. LayoutResX / LayoutResY parity across Paths A / B / C / D + disk check.
    // =========================================================================

    // Path A: startup default document (do NOT call newDocument() first) ->
    // open video -> save .ass -> disk [Script Info] contains PlayRes & LayoutRes.
    CHECK(!document->dirty() && document->filePath().isEmpty(),
          "startup default document should start clean and unnamed");
    CHECK(video->openVideo(QUrl::fromLocalFile(videoPath)),
          "Path A: cannot open video on startup default document:" << video->lastError());
    CHECK(props->playResX() == 320 && props->playResY() == 180 &&
          props->layoutResX() == 320 && props->layoutResY() == 180,
          "Path A: startup default document missing LayoutRes after video open:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());
    const QString pathASaved = tempDir.filePath(QStringLiteral("path-a-startup.ass"));
    CHECK(document->saveFileAs(QUrl::fromLocalFile(pathASaved)), "Path A: saveFileAs failed");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathASaved));
        CHECK(scriptInfo.contains("PlayResX: 320") && scriptInfo.contains("PlayResY: 180") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "Path A: saved [Script Info] missing PlayRes/LayoutRes:" << scriptInfo);
    }
    video->closeVideo();

    // Path A (dummy video variant): unset fresh script + dummy video -> LayoutRes populated.
    CHECK(document->newDocument(), "cannot reset for dummy Path A");
    CHECK(video->openDummyVideo(640, 360, 24.0, 120), "cannot open dummy video on unset script");
    CHECK(props->playResX() == 640 && props->playResY() == 360 &&
          props->layoutResX() == 640 && props->layoutResY() == 360,
          "dummy video on unset script did not populate LayoutRes:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());
    const QString pathADummySaved = tempDir.filePath(QStringLiteral("path-a-dummy.ass"));
    CHECK(document->saveLocalPath(pathADummySaved), "cannot save path-a-dummy.ass");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathADummySaved));
        CHECK(scriptInfo.contains("PlayResX: 640") && scriptInfo.contains("PlayResY: 360") &&
              scriptInfo.contains("LayoutResX: 640") && scriptInfo.contains("LayoutResY: 360"),
              "Path A dummy: saved [Script Info] missing PlayRes/LayoutRes:" << scriptInfo);
    }
    video->closeVideo();

    // Path B: File -> New (fixed default Auto=false, Auto=true + video after,
    // and Auto=true + video already open) -> save .ass -> disk [Script Info].
    CHECK(prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Auto"), false) &&
          prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Width"), 1280) &&
          prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Height"), 720),
          "cannot set fixed default resolution options");
    CHECK(document->newDocument(), "newDocument (fixed default) failed");
    CHECK(props->playResX() == 1280 && props->playResY() == 720 &&
          props->layoutResX() == 1280 && props->layoutResY() == 720,
          "new document with Auto=false missing LayoutRes:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());
    const QString fixedSaved = tempDir.filePath(QStringLiteral("new-fixed.ass"));
    CHECK(document->saveLocalPath(fixedSaved), "cannot save new-fixed.ass");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(fixedSaved));
        CHECK(scriptInfo.contains("PlayResX: 1280") && scriptInfo.contains("PlayResY: 720") &&
              scriptInfo.contains("LayoutResX: 1280") && scriptInfo.contains("LayoutResY: 720"),
              "new-fixed.ass [Script Info] missing LayoutResX/LayoutResY:" << scriptInfo);
    }

    CHECK(prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Auto"), true),
          "cannot set Auto=true");
    CHECK(document->newDocument(), "newDocument (Auto=true, no video) failed");
    CHECK(props->playResX() == 0 && props->playResY() == 0 &&
          props->layoutResX() == 0 && props->layoutResY() == 0,
          "Auto=true without video should leave PlayRes/LayoutRes unset");
    CHECK(video->openLocalPath(videoPath), "cannot open y4m video:" << video->lastError());
    CHECK(props->playResX() == 320 && props->playResY() == 180 &&
          props->layoutResX() == 320 && props->layoutResY() == 180,
          "opening video on unset script did not set LayoutRes:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());
    const QString autoSaved = tempDir.filePath(QStringLiteral("auto-video.ass"));
    CHECK(document->saveLocalPath(autoSaved), "cannot save auto-video.ass");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(autoSaved));
        CHECK(scriptInfo.contains("PlayResX: 320") && scriptInfo.contains("PlayResY: 180") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "auto-video.ass [Script Info] missing LayoutResX/LayoutResY:" << scriptInfo);
    }

    // Creating a brand new document while video is already open inherits video
    // PlayRes + LayoutRes cleanly and serializes them on save.
    CHECK(document->newDocument(), "newDocument with video open failed");
    CHECK(props->playResX() == 320 && props->playResY() == 180 &&
          props->layoutResX() == 320 && props->layoutResY() == 180 && !document->dirty(),
          "newDocument with open video did not inherit clean PlayRes/LayoutRes");
    const QString newWithVideoSaved = tempDir.filePath(QStringLiteral("path-b-new-with-video.ass"));
    CHECK(document->saveLocalPath(newWithVideoSaved), "cannot save path-b-new-with-video.ass");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(newWithVideoSaved));
        CHECK(scriptInfo.contains("PlayResX: 320") && scriptInfo.contains("PlayResY: 180") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "path-b-new-with-video.ass [Script Info] missing LayoutRes:" << scriptInfo);
    }

    // Resolution mismatch: mode 2 (Always set) writes PlayRes + LayoutRes.
    const QString mismatchAss = tempDir.filePath(QStringLiteral("mismatch.ass"));
    CHECK(writeBytes(mismatchAss,
                     "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 480\n\n"
                     "[V4+ Styles]\n"
                     "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
                     "Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n\n"
                     "[Events]\n"
                     "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                     "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,Hello\n"),
          "cannot write mismatch.ass");
    video->closeVideo();
    CHECK(prefs->setOption(QStringLiteral("Video/Script Resolution Mismatch"), 2), "cannot set mismatch mode 2");
    CHECK(document->openLocalPath(mismatchAss), "cannot open mismatch.ass");
    CHECK(video->openLocalPath(videoPath), "cannot open video with mismatch mode 2");
    CHECK(props->playResX() == 320 && props->playResY() == 180 &&
          props->layoutResX() == 320 && props->layoutResY() == 180,
          "mismatch mode 2 did not update LayoutRes:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());

    // ResampleResolution updates LayoutResX/Y in the exact same single undo commit.
    CHECK(resample->applyFull(320, 180, 1920, 1080, 0, 0, 0, 0, 0, 0, 0), "resample applyFull failed");
    CHECK(props->playResX() == 1920 && props->playResY() == 1080 &&
          props->layoutResX() == 1920 && props->layoutResY() == 1080,
          "resample did not update LayoutRes:" << props->layoutResX() << props->layoutResY());
    CHECK(undo->canUndo(), "resample should push one undo step");
    undo->undo();
    CHECK(props->playResX() == 320 && props->playResY() == 180 &&
          props->layoutResX() == 320 && props->layoutResY() == 180,
          "single undo did not restore both PlayRes and LayoutRes:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());

    // setScriptResolutionToVideo updates LayoutResX/Y when script differs.
    props->setPlayResX(800);
    props->setPlayResY(600);
    props->setLayoutResX(800);
    props->setLayoutResY(600);
    CHECK(video->setScriptResolutionToVideo(), "setScriptResolutionToVideo failed");
    CHECK(props->playResX() == 320 && props->playResY() == 180 &&
          props->layoutResX() == 320 && props->layoutResY() == 180,
          "setScriptResolutionToVideo did not align LayoutRes:"
          << props->layoutResX() << props->layoutResY());

    // PropertiesWindow exposes and saves LayoutResX/Y cleanly.
    CHECK(hotkeys->dispatch(QStringLiteral("subtitle/properties")), "cannot open PropertiesWindow");
    QQuickWindow *propsWin = nullptr;
    CHECK(QTest::qWaitFor([&] {
        propsWin = findWindowByName(window, QStringLiteral("propertiesWindow"));
        return propsWin && propsWin->isVisible();
    }, 1000), "PropertiesWindow did not become visible");
    settle();
    auto *layoutXField = visualChild(propsWin->contentItem(), QStringLiteral("propertyLayoutResX"));
    auto *layoutYField = visualChild(propsWin->contentItem(), QStringLiteral("propertyLayoutResY"));
    CHECK(layoutXField && layoutYField &&
          layoutXField->property("text").toString() == QStringLiteral("320") &&
          layoutYField->property("text").toString() == QStringLiteral("180"),
          "PropertiesWindow did not display synced LayoutRes:"
          << (layoutXField ? layoutXField->property("text") : QVariant())
          << (layoutYField ? layoutYField->property("text") : QVariant()));
    propsWin->close();
    settle();

    // Path C: Existing legacy .ass with PlayResX/Y (exact match AND integer
    // multiple) but missing LayoutResX/Y -> open video -> save .ass -> disk
    // [Script Info] always includes accurate LayoutResX/Y without dirtying
    // read-only opens in Mode 1.
    const QString legacyExactAss = tempDir.filePath(QStringLiteral("legacy-exact-320x180.ass"));
    CHECK(writeBytes(legacyExactAss,
                     "[Script Info]\nScriptType: v4.00+\nPlayResX: 320\nPlayResY: 180\n\n"
                     "[Events]\n"
                     "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                     "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,Legacy exact\n"),
          "cannot write legacy-exact-320x180.ass");
    const QString matchingAss = tempDir.filePath(QStringLiteral("matching.ass"));
    CHECK(writeBytes(matchingAss,
                     "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n"
                     "[Events]\n"
                     "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                     "Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,Legacy 2x multiple\n"),
          "cannot write matching.ass");

    // Path C1: Mode 1 (Ask, default) + exact PlayRes match via openVideo stays clean
    // and non-blocking on open, then persists LayoutResX/Y on save.
    video->closeVideo();
    CHECK(prefs->setOption(QStringLiteral("Video/Script Resolution Mismatch"), 1), "cannot set mismatch mode 1");
    CHECK(document->openLocalPath(legacyExactAss) && !document->dirty(), "cannot open legacy exact ass");
    CHECK(video->openVideo(QUrl::fromLocalFile(videoPath)) && !document->dirty() && !undo->canUndo(),
          "Path C1: opening matching video should stay clean and non-blocking");
    const QString pathC1Saved = tempDir.filePath(QStringLiteral("path-c1-exact.ass"));
    CHECK(document->saveLocalPath(pathC1Saved) && !document->dirty(), "Path C1: save failed");
    CHECK(props->layoutResX() == 320 && props->layoutResY() == 180,
          "Path C1: PropertiesVM not synced after save:" << props->layoutResX() << props->layoutResY());
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathC1Saved));
        CHECK(scriptInfo.contains("PlayResX: 320") && scriptInfo.contains("PlayResY: 180") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "Path C1: saved [Script Info] missing LayoutRes:" << scriptInfo);
    }

    // Path C2: Mode 1 (Ask) + 2x integer multiple PlayRes (640x360 vs 320x180)
    // stays clean on open, then writes effective LayoutRes (video 320x180) on save.
    video->closeVideo();
    CHECK(document->openLocalPath(matchingAss) && !document->dirty(), "cannot open matching.ass for Path C2");
    CHECK(video->openVideo(QUrl::fromLocalFile(videoPath)) && !document->dirty(),
          "Path C2: opening 2x matching video should stay clean");
    const QString pathC2Saved = tempDir.filePath(QStringLiteral("path-c2-mult.ass"));
    CHECK(document->saveLocalPath(pathC2Saved) && !document->dirty(), "Path C2: save failed");
    CHECK(props->layoutResX() == 320 && props->layoutResY() == 180,
          "Path C2: LayoutRes not synced from video:" << props->layoutResX() << props->layoutResY());
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathC2Saved));
        CHECK(scriptInfo.contains("PlayResX: 640") && scriptInfo.contains("PlayResY: 360") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "Path C2: saved [Script Info] missing LayoutRes 320x180:" << scriptInfo);
    }

    // Path C3: Mode 2 (Always set) + integer multiple via openLocalPath writes LayoutRes immediately on open.
    video->closeVideo();
    CHECK(prefs->setOption(QStringLiteral("Video/Script Resolution Mismatch"), 2), "cannot set mode 2 for Path C3");
    CHECK(document->openLocalPath(matchingAss) && !document->dirty(), "cannot open matching.ass for Path C3");
    CHECK(video->openLocalPath(videoPath), "cannot openLocalPath for Path C3");
    CHECK(props->playResX() == 640 && props->playResY() == 360 &&
          props->layoutResX() == 320 && props->layoutResY() == 180,
          "Path C3: mode 2 did not auto-set LayoutRes:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());
    const QString pathC3Saved = tempDir.filePath(QStringLiteral("path-c3-mode2.ass"));
    CHECK(document->saveLocalPath(pathC3Saved), "Path C3: save failed");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathC3Saved));
        CHECK(scriptInfo.contains("PlayResX: 640") && scriptInfo.contains("PlayResY: 360") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "Path C3: saved [Script Info] missing LayoutRes 320x180:" << scriptInfo);
    }

    // Path C4: Video already open -> open legacy .ass -> save .ass -> disk [Script Info] has LayoutRes.
    CHECK(prefs->setOption(QStringLiteral("Video/Script Resolution Mismatch"), 1), "cannot restore mode 1");
    CHECK(document->openFile(QUrl::fromLocalFile(legacyExactAss)), "Path C4: openFile failed");
    const QString pathC4Saved = tempDir.filePath(QStringLiteral("path-c4-video-first.ass"));
    CHECK(document->saveLocalPath(pathC4Saved), "Path C4: save failed");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathC4Saved));
        CHECK(scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "Path C4: saved [Script Info] missing LayoutRes:" << scriptInfo);
    }

    // Mode 1 (Ask) + non-interactive openLocalPath on existing integer-multiple script keeps it clean.
    video->closeVideo();
    CHECK(document->openLocalPath(matchingAss) && !document->dirty(), "cannot open matching.ass");
    CHECK(video->openLocalPath(videoPath) && !document->dirty(),
          "non-interactive openLocalPath in mode 1 should not dirty matching script");
    video->closeVideo();

    // Path D: Open .srt -> open video (after, already-open, and Auto=false) -> save as .ass.
    const QString sampleSrt = tempDir.filePath(QStringLiteral("path-d-sample.srt"));
    CHECK(writeBytes(sampleSrt,
                     "1\n00:00:00,500 --> 00:00:02,000\nHello from SRT\n\n"
                     "2\n00:00:02,500 --> 00:00:04,000\nSecond SRT line\n"),
          "cannot write path-d-sample.srt");

    // Path D1: Auto=true, open .srt -> open video -> save .ass.
    CHECK(prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Auto"), true), "Path D1: cannot set Auto=true");
    CHECK(document->openLocalPath(sampleSrt), "Path D1: cannot open .srt");
    CHECK(video->openVideo(QUrl::fromLocalFile(videoPath)), "Path D1: cannot open video after .srt");
    const QString pathD1Saved = tempDir.filePath(QStringLiteral("path-d1-srt-video-after.ass"));
    CHECK(document->saveLocalPath(pathD1Saved), "Path D1: save .ass failed");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathD1Saved));
        CHECK(scriptInfo.contains("PlayResX: 320") && scriptInfo.contains("PlayResY: 180") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "Path D1: saved [Script Info] missing PlayRes/LayoutRes:" << scriptInfo);
    }

    // Path D2: Auto=true, video already open -> open .srt -> save .ass.
    CHECK(document->openLocalPath(sampleSrt), "Path D2: cannot open .srt with video open");
    CHECK(props->playResX() == 320 && props->playResY() == 180 &&
          props->layoutResX() == 320 && props->layoutResY() == 180,
          "Path D2: opening .srt while video is open did not inherit PlayRes/LayoutRes:"
          << props->playResX() << props->playResY() << props->layoutResX() << props->layoutResY());
    const QString pathD2Saved = tempDir.filePath(QStringLiteral("path-d2-srt-video-first.ass"));
    CHECK(document->saveLocalPath(pathD2Saved), "Path D2: save .ass failed");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathD2Saved));
        CHECK(scriptInfo.contains("PlayResX: 320") && scriptInfo.contains("PlayResY: 180") &&
              scriptInfo.contains("LayoutResX: 320") && scriptInfo.contains("LayoutResY: 180"),
              "Path D2: saved [Script Info] missing PlayRes/LayoutRes:" << scriptInfo);
    }

    // Path D3: Auto=false (1280x720), open .srt -> save .ass.
    video->closeVideo();
    CHECK(prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Auto"), false) &&
          prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Width"), 1280) &&
          prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Height"), 720),
          "Path D3: cannot set Auto=false");
    CHECK(document->openLocalPath(sampleSrt), "Path D3: cannot open .srt with Auto=false");
    const QString pathD3Saved = tempDir.filePath(QStringLiteral("path-d3-srt-fixed.ass"));
    CHECK(document->saveLocalPath(pathD3Saved), "Path D3: save .ass failed");
    {
        const QByteArray scriptInfo = extractScriptInfoSection(readBytes(pathD3Saved));
        CHECK(scriptInfo.contains("PlayResX: 1280") && scriptInfo.contains("PlayResY: 720") &&
              scriptInfo.contains("LayoutResX: 1280") && scriptInfo.contains("LayoutResY: 720"),
              "Path D3: saved [Script Info] missing PlayRes/LayoutRes:" << scriptInfo);
    }
    CHECK(prefs->setOption(QStringLiteral("Subtitle/Default Resolution/Auto"), true),
          "cannot restore Auto=true after Path D");

    // =========================================================================
    // 1B. file:/// URL normalization for Keyframes / Timecodes / Media / Subtitles
    //     with spaces, square brackets ([SubsPlease], [F89CC7E7]), CJK, and '#'.
    // =========================================================================
    {
        const QString specialDirPath = tempDir.filePath(QStringLiteral("[SubsPlease] 番剧测试 [F89CC7E7]"));
        CHECK(QDir().mkpath(specialDirPath), "cannot create special character fixture dir");
        const QDir specialDir(specialDirPath);
        const QString kfPath = specialDir.filePath(QStringLiteral("[SubsPlease] test [F89CC7E7].mkv.kf.txt"));
        const QString kfHashPath = specialDir.filePath(QStringLiteral("[SubsPlease] Ep #01 [F89CC7E7].mkv.kf.txt"));
        const QString tcPath = specialDir.filePath(QStringLiteral("[SubsPlease] test [F89CC7E7].timecodes.txt"));
        const QString kfSavedPath = specialDir.filePath(QStringLiteral("[SubsPlease] saved [F89CC7E7].kf.txt"));
        const QString tcSavedPath = specialDir.filePath(QStringLiteral("[SubsPlease] saved [F89CC7E7].tc.txt"));
        const QString specialVideoPath = specialDir.filePath(QStringLiteral("[SubsPlease] clip [F89CC7E7].y4m"));
        const QString specialAssPath = specialDir.filePath(QStringLiteral("[SubsPlease] script [F89CC7E7].ass"));

        const QByteArray kfData = "# keyframe format v1\nfps 0\n0\n12\n36\n60\n";
        QByteArray tcData = "# timecode format v2\n";
        for (int f = 0; f < 72; ++f)
            tcData += QByteArray::number(f * 42) + "\n";

        CHECK(writeBytes(kfPath, kfData) && writeBytes(kfHashPath, kfData) &&
              writeBytes(tcPath, tcData) &&
              writeBytes(specialVideoPath, buildDistinctLumaY4m(320, 180, 24, 1, 72)),
              "cannot write special-character URL test fixtures");

        // Open video via raw file:/// URL containing spaces, CJK, and brackets.
        CHECK(video->openLocalPath(rawFileUrlFor(specialVideoPath)),
              "video openLocalPath failed with file:/// URL:" << video->lastError());
        CHECK(!video->filePath().startsWith(QStringLiteral("file:"), Qt::CaseInsensitive),
              "video filePath stored raw file:// URL:" << video->filePath());

        // Load keyframes via: (a) raw file:/// string with spaces & brackets,
        // (b) fully percent-encoded file:/// URL, (c) QUrl::toString() PrettyDecoded,
        // (d) FileDialog callback simulation, (e) '#' filename URL, (f) plain local path.
        const QStringList kfInputs = {
            rawFileUrlFor(kfPath),
            QUrl::fromLocalFile(kfPath).toString(QUrl::FullyEncoded),
            QUrl::fromLocalFile(kfPath).toString(),
            QUrl::fromLocalFile(kfHashPath).toString(),
            rawFileUrlFor(kfHashPath),
            kfPath,
        };
        for (const QString &input : kfInputs) {
            video->closeKeyframesFile();
            CHECK(video->loadKeyframesFile(input),
                  "loadKeyframesFile failed for input:" << input << "err:" << video->lastError());
            CHECK(video->hasExternalKeyframes() && video->keyframeCount() == 4 &&
                  video->lastError().isEmpty() &&
                  !video->keyframesFilePath().startsWith(QStringLiteral("file:"), Qt::CaseInsensitive),
                  "keyframes state invalid for input:" << input << video->keyframesFilePath());
        }

        // Exercise the actual QML keyframeOpenDialog onAccepted -> videoVM.loadKeyframesFile(selectedFile).
        auto *kfOpenDialog = window->findChild<QObject *>(QStringLiteral("keyframeOpenDialog"));
        CHECK(kfOpenDialog, "keyframeOpenDialog missing in Main.qml");
        video->closeKeyframesFile();
        kfOpenDialog->setProperty("selectedFile", QUrl::fromLocalFile(kfPath));
        CHECK(QMetaObject::invokeMethod(kfOpenDialog, "accepted"), "cannot invoke keyframeOpenDialog.accepted");
        QCoreApplication::processEvents();
        CHECK(video->hasExternalKeyframes() && video->keyframeCount() == 4 && video->lastError().isEmpty(),
              "keyframeOpenDialog FileDialog callback failed:" << video->lastError());

        // Save keyframes & load/save timecodes via file:/// URLs with spaces & brackets.
        CHECK(video->saveKeyframesFile(QUrl::fromLocalFile(kfSavedPath).toString()) &&
              readBytes(kfSavedPath).contains("# keyframe format v1"),
              "saveKeyframesFile failed with file:/// URL:" << video->lastError());
        CHECK(video->loadTimecodesFile(rawFileUrlFor(tcPath)) &&
              video->hasExternalTimecodes() &&
              !video->timecodesFilePath().startsWith(QStringLiteral("file:"), Qt::CaseInsensitive),
              "loadTimecodesFile failed with file:/// URL:" << video->lastError());
        CHECK(video->saveTimecodesFile(QUrl::fromLocalFile(tcSavedPath).toString(QUrl::FullyEncoded)) &&
              readBytes(tcSavedPath).contains("# timecode format v2"),
              "saveTimecodesFile failed with file:/// URL:" << video->lastError());

        // Save & reopen .ass via file:/// URLs containing spaces, brackets, and CJK.
        CHECK(document->saveLocalPath(rawFileUrlFor(specialAssPath)) &&
              QFile::exists(specialAssPath) &&
              document->openLocalPath(QUrl::fromLocalFile(specialAssPath).toString(QUrl::FullyEncoded)) &&
              !document->filePath().startsWith(QStringLiteral("file:"), Qt::CaseInsensitive),
              "DocumentViewModel file:/// URL save/open failed:" << document->lastError());

        video->closeTimecodesFile();
        video->closeKeyframesFile();
        video->closeVideo();
    }

    // =========================================================================
    // 2. Audio vertical zoom / spectrum intensity slider + Audio/Link + persistence.
    // =========================================================================
    const QString timingAss = tempDir.filePath(QStringLiteral("stage42-timing.ass"));
    CHECK(writeBytes(timingAss,
                     "[Script Info]\nScriptType: v4.00+\nPlayResX: 320\nPlayResY: 180\nLayoutResX: 320\nLayoutResY: 180\n\n"
                     "[V4+ Styles]\n"
                     "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
                     "Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n\n"
                     "[Events]\n"
                     "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                     "Dialogue: 0,0:00:00.30,0:00:01.20,Default,,0,0,0,,Previous line\n"
                     "Dialogue: 0,0:00:01.40,0:00:02.60,Default,,0,0,0,,Active line\n"
                     "Dialogue: 0,0:00:02.80,0:00:03.90,Default,,0,0,0,,Next line\n"
                     "Dialogue: 0,0:00:04.10,0:00:05.00,Default,,0,0,0,,Later line\n"),
          "cannot write stage42-timing.ass");
    CHECK(document->openLocalPath(timingAss), "cannot open stage42-timing.ass");
    CHECK(video->openDummyVideo(320, 180, 24.0, 240) && audio->openDummyAudio(),
          "cannot open dummy video + dummy audio");

    window->setProperty("workspaceLayout", 3); // Full View
    window->resize(1280, 800);
    window->show();
    settle(150);

    auto *audioPanel = visualChild(window->contentItem(), QStringLiteral("audioPanelLoader"));
    auto *waveform = qobject_cast<AudioWaveformItem *>(visualChild(window->contentItem(), QStringLiteral("audioWaveform")));
    auto *vStrip = visualChild(window->contentItem(), QStringLiteral("audioVerticalControlsStrip"));
    auto *vZoomSlider = visualChild(window->contentItem(), QStringLiteral("audioVerticalZoomSlider"));
    auto *volSlider = visualChild(window->contentItem(), QStringLiteral("audioVolumeSlider"));
    auto *linkToggle = visualChild(window->contentItem(), QStringLiteral("audioVerticalLinkToggle"));
    CHECK(audioPanel && waveform && vStrip && vZoomSlider && volSlider && linkToggle,
          "missing Stage 42 audio vertical controls");
    CHECK(fitsInside(vStrip, audioPanel) && fitsInside(vZoomSlider, audioPanel) &&
          fitsInside(volSlider, audioPanel) && fitsInside(linkToggle, audioPanel),
          "audio vertical controls do not fit inside audioPanel");

    // Verify default config values.
    CHECK(audio->verticalZoom() == 50 && qAbs(audio->amplitudeScale() - 1.0) < 1e-6 &&
          audio->linkVerticalZoom() && audio->volumePercent() == 50 && !volSlider->isEnabled(),
          "unexpected vertical zoom / link defaults:"
          << audio->verticalZoom() << audio->amplitudeScale() << audio->linkVerticalZoom()
          << audio->volumePercent() << volSlider->isEnabled());

    // Linked: vertical zoom updates volume and persists both keys.
    audio->setVerticalZoom(80);
    settle();
    const double expectedScale80 = std::pow(80.0 / 50.0, 3.0);
    CHECK(audio->verticalZoom() == 80 && audio->volumePercent() == 80 &&
          qAbs(audio->amplitudeScale() - expectedScale80) < 1e-4 &&
          qAbs(audio->volume() - expectedScale80) < 1e-4,
          "linked vertical zoom did not scale amplitude & volume:"
          << audio->verticalZoom() << audio->volumePercent() << audio->amplitudeScale() << audio->volume());
    CHECK(readConfigKey(QStringLiteral("Audio/Zoom/Vertical")).toInt() == 80 &&
          readConfigKey(QStringLiteral("Audio/Volume")).toInt() == 80 &&
          readConfigKey(QStringLiteral("Audio/Link")).toBool() == true,
          "linked vertical zoom/volume did not persist to config.json");

    // Unlink via hotkey audio/opt/vertical_link: sliders become independent.
    CHECK(hotkeys->dispatch(QStringLiteral("audio/opt/vertical_link")), "audio/opt/vertical_link dispatch failed");
    settle();
    CHECK(!audio->linkVerticalZoom() && volSlider->isEnabled(),
          "unlinking Audio/Link did not enable volume slider");
    audio->setVolumePercent(30);
    audio->setVerticalZoom(95);
    settle();
    CHECK(audio->verticalZoom() == 95 && audio->volumePercent() == 30,
          "unlinked sliders unexpectedly coupled:" << audio->verticalZoom() << audio->volumePercent());
    CHECK(readConfigKey(QStringLiteral("Audio/Zoom/Vertical")).toInt() == 95 &&
          readConfigKey(QStringLiteral("Audio/Volume")).toInt() == 30 &&
          readConfigKey(QStringLiteral("Audio/Link")).toBool() == false,
          "unlinked values did not persist to config.json");

    // Re-link: volume snaps back to verticalZoom.
    audio->setLinkVerticalZoom(true);
    settle();
    CHECK(audio->linkVerticalZoom() && audio->volumePercent() == 95 && !volSlider->isEnabled(),
          "re-linking Audio/Link did not sync volume to verticalZoom");

    // Shift + Wheel adjusts verticalZoom by +/- 3 (matching src/audio_box.cpp).
    {
        const int before = audio->verticalZoom();
        const QPointF center(waveform->width() * 0.5, waveform->height() * 0.5);
        const QPointF globalPos = window->mapToGlobal(waveform->mapToScene(center));
        QWheelEvent wheelDown(center, globalPos, QPoint(0, 0), QPoint(0, -120),
                              Qt::NoButton, Qt::ShiftModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(waveform, &wheelDown);
        CHECK(audio->verticalZoom() == before - 3,
              "Shift+Wheel did not adjust verticalZoom by -3:" << before << "->" << audio->verticalZoom());
    }

    // Visual pixel verification: spectrum intensity responds to verticalZoom.
    grid->selectSingle(1); // Active line: 1400..2600
    audio->setSpectrumMode(true);
    CHECK(prefs->setOption(QStringLiteral("Audio/Inactive Lines Display Mode"), 0), "cannot disable inactive lines for intensity test");
    theme->setDarkMode(true);
    audio->setVerticalZoom(15);
    settle(120);
    const QImage specLow = grabItemRegion(window, waveform);
    audio->setVerticalZoom(95);
    settle(120);
    const QImage specHigh = grabItemRegion(window, waveform);
    CHECK(!specLow.isNull() && specLow.size() == specHigh.size(), "spectrum grab failed");
    const QRect waveBody(8, int(24 * window->devicePixelRatio()),
                         specLow.width() - 16, specLow.height() - int(32 * window->devicePixelRatio()));
    const double specLowDist = meanDistanceFromColor(specLow, theme->surface(), waveBody);
    const double specHighDist = meanDistanceFromColor(specHigh, theme->surface(), waveBody);
    CHECK(specHighDist > specLowDist * 1.4 && meanColorDistance(specLow, specHigh, waveBody) > 8.0,
          "spectrum intensity did not visibly increase with verticalZoom:"
          << specLowDist << "->" << specHighDist
          << "diff=" << meanColorDistance(specLow, specHigh, waveBody));

    // Visual pixel verification: waveform amplitude responds to verticalZoom.
    audio->setSpectrumMode(false);
    audio->setVerticalZoom(15);
    settle(100);
    const QImage waveLow = grabItemRegion(window, waveform);
    audio->setVerticalZoom(95);
    settle(100);
    const QImage waveHigh = grabItemRegion(window, waveform);
    // Upper amplitude band (between 20% and 38% of waveform height): small gain
    // stays near center, large gain expands into this band.
    const int rulerPx = int(20 * window->devicePixelRatio());
    const int bodyH = waveLow.height() - rulerPx;
    const QRect upperBand(8, rulerPx + int(bodyH * 0.15), waveLow.width() - 16, int(bodyH * 0.25));
    const double waveLowBand = meanDistanceFromColor(waveLow, theme->surface(), upperBand);
    const double waveHighBand = meanDistanceFromColor(waveHigh, theme->surface(), upperBand);
    CHECK(waveHighBand > waveLowBand * 1.5,
          "waveform amplitude did not visibly expand with verticalZoom:"
          << waveLowBand << "->" << waveHighBand);

    // =========================================================================
    // 3. Inactive lines display mode default + visible boundary lines & feet.
    // =========================================================================
    // Restore default Inactive Lines Display Mode and verify 0/1/2/3.
    CHECK(prefs->setOption(QStringLiteral("Audio/Inactive Lines Display Mode"), 3),
          "cannot restore mode 3");
    CHECK(audio->inactiveLinesMode() == 3 && audio->inactiveLineRanges(0, 6000).size() == 3,
          "mode 3 should expose 3 inactive lines");
    CHECK(prefs->setOption(QStringLiteral("Audio/Inactive Lines Display Mode"), 1) &&
          audio->inactiveLineRanges(0, 6000).size() == 1 &&
          audio->inactiveLineRanges(0, 6000)[0].start_ms == 300,
          "mode 1 should expose only previous line");
    CHECK(prefs->setOption(QStringLiteral("Audio/Inactive Lines Display Mode"), 2) &&
          audio->inactiveLineRanges(0, 6000).size() == 2 &&
          audio->inactiveLineRanges(0, 6000)[0].start_ms == 300 &&
          audio->inactiveLineRanges(0, 6000)[1].start_ms == 2800,
          "mode 2 should expose previous + next lines");
    CHECK(prefs->setOption(QStringLiteral("Audio/Inactive Lines Display Mode"), 3),
          "cannot set mode 3 back");

    // Ensure lines 0..3 are comfortably inside the waveform viewport.
    audio->setVerticalZoom(65);
    audio->centerOnActiveLine();
    while (audio->visibleMs() < 5500)
        audio->zoomBy(0.8);
    audio->scrollByMs(-audio->viewStartMs()); // Start at 0 ms so 300..5000 ms all visible.
    settle(120);

    const auto xForMsPx = [&](int ms) {
        const double x = (double(ms) - double(audio->viewStartMs())) * audio->zoomPxPerSec() / 1000.0;
        return int(std::lround(x * window->devicePixelRatio()));
    };

    // Check rendered inactive start/end lines AND top corner feet in BOTH Spectrum & Waveform.
    for (const bool spectrum : {true, false}) {
        audio->setSpectrumMode(spectrum);
        CHECK(prefs->setOption(QStringLiteral("Audio/Inactive Lines Display Mode"), 0), "mode 0 failed");
        settle(100);
        const QImage imgMode0 = grabItemRegion(window, waveform);
        CHECK(prefs->setOption(QStringLiteral("Audio/Inactive Lines Display Mode"), 3), "mode 3 failed");
        settle(100);
        const QImage imgMode3 = grabItemRegion(window, waveform);

        const int startX = xForMsPx(300);   // Line 0 start (foot points right: +x)
        const int endX = xForMsPx(1200);    // Line 0 end (foot points left: -x)
        const int nextStartX = xForMsPx(2800); // Line 2 start
        const int nextEndX = xForMsPx(3900);   // Line 2 end
        const int dpr = std::max(1, int(std::lround(window->devicePixelRatio())));
        const int midY = rulerPx + bodyH / 2;

        // Vertical boundary strips for inactive start & end lines.
        const int startLineChanged = countChangedPixels(
            imgMode0, imgMode3, QRect(startX - 2 * dpr, midY - 12 * dpr, 5 * dpr, 24 * dpr));
        const int endLineChanged = countChangedPixels(
            imgMode0, imgMode3, QRect(endX - 2 * dpr, midY - 12 * dpr, 5 * dpr, 24 * dpr));
        const int nextStartChanged = countChangedPixels(
            imgMode0, imgMode3, QRect(nextStartX - 2 * dpr, midY - 12 * dpr, 5 * dpr, 24 * dpr));
        const int nextEndChanged = countChangedPixels(
            imgMode0, imgMode3, QRect(nextEndX - 2 * dpr, midY - 12 * dpr, 5 * dpr, 24 * dpr));
        // Directional top corner feet: right of startX (+2..+7px), left of endX (-7..-2px).
        const int startFootChanged = countChangedPixels(
            imgMode0, imgMode3, QRect(startX + 2 * dpr, rulerPx, 6 * dpr, 7 * dpr));
        const int endFootChanged = countChangedPixels(
            imgMode0, imgMode3, QRect(endX - 7 * dpr, rulerPx, 6 * dpr, 7 * dpr));

        CHECK(startLineChanged > 10 && endLineChanged > 10 &&
              nextStartChanged > 10 && nextEndChanged > 10 &&
              startFootChanged > 4 && endFootChanged > 4,
              "inactive boundaries/feet not clearly rendered in"
              << (spectrum ? "spectrum" : "waveform") << "mode:"
              << startLineChanged << endLineChanged << nextStartChanged << nextEndChanged
              << "feet:" << startFootChanged << endFootChanged);
    }

    // Optional screenshot export for visual self-check (light + dark, spectrum + waveform).
    const QString shotDir = qEnvironmentVariable("AEGISUB_STAGE42_SCREENSHOTS");
    if (!shotDir.isEmpty()) {
        QDir().mkpath(shotDir);
        audio->setVerticalZoom(68);
        for (const bool dark : {true, false}) {
            theme->setDarkMode(dark);
            for (const bool spectrum : {true, false}) {
                audio->setSpectrumMode(spectrum);
                settle(160);
                const QString name = QStringLiteral("audio-panel-%1-%2.png")
                    .arg(spectrum ? QStringLiteral("spectrum") : QStringLiteral("waveform"),
                         dark ? QStringLiteral("dark") : QStringLiteral("light"));
                const QImage shot = grabItemRegion(window, audioPanel);
                CHECK(!shot.isNull() && shot.save(QDir(shotDir).filePath(name)),
                      "failed to save screenshot" << name);
            }
        }
        theme->setDarkMode(true);
        settle(80);
    }

    // =========================================================================
    // 4. Play Line video frame synchronization (embedded + detached + video/play/line).
    // =========================================================================
    const QString syncAss = tempDir.filePath(QStringLiteral("stage42-sync.ass"));
    CHECK(writeBytes(syncAss,
                     "[Script Info]\nScriptType: v4.00+\nPlayResX: 320\nPlayResY: 180\nLayoutResX: 320\nLayoutResY: 180\n\n"
                     "[V4+ Styles]\n"
                     "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
                     "Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n\n"
                     "[Events]\n"
                     "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                     "Dialogue: 0,0:00:00.50,0:00:01.70,Default,,0,0,0,,Sync test line\n"),
          "cannot write stage42-sync.ass");
    CHECK(document->openLocalPath(syncAss), "cannot open stage42-sync.ass");
    CHECK(video->openLocalPath(videoPath) && audio->openDummyAudio(),
          "cannot open video + dummy audio for Play Line sync test");
    grid->selectSingle(0);
    settle(80);

    const int expectedStartFrame = video->frameAtTimeMs(500, false);
    const int expectedEndFrame = video->frameAtTimeMs(1700, true);
    CHECK(expectedEndFrame - expectedStartFrame >= 20,
          "expected line to span >= 20 frames:" << expectedStartFrame << "->" << expectedEndFrame);

    // 4a. Embedded VideoPanel: AudioPanel Play Line button drives video frames in real time.
    {
        auto *embeddedViewport = qobject_cast<VideoViewportItem *>(
            visualChild(window->contentItem(), QStringLiteral("videoViewport")));
        auto *playLineBtn = visualChild(window->contentItem(), QStringLiteral("audioPlayLineButton"));
        CHECK(embeddedViewport && playLineBtn, "missing embedded videoViewport or audioPlayLineButton");

        video->seekFrame(0);
        settle(60);
        CHECK(video->currentFrame() == 0, "failed to seek to frame 0");

        QSet<int> observedFrames;
        QSignalSpy viewportSpy(embeddedViewport, &VideoViewportItem::frameChanged);
        auto conn = QObject::connect(video, &VideoViewModel::currentFrameChanged, [&] {
            observedFrames.insert(video->currentFrame());
        });

        CHECK(QMetaObject::invokeMethod(playLineBtn, "clicked"), "failed to click audioPlayLineButton");
        CHECK(audio->isPlaying(), "Play Line did not start audio playback");
        CHECK(QTest::qWaitFor([&] { return !audio->isPlaying(); }, 4000),
              "Play Line did not finish within timeout");
        QObject::disconnect(conn);
        settle(40);

        CHECK(observedFrames.size() >= 5,
              "embedded VideoPanel did not advance through multiple frames during Play Line:"
              << observedFrames.size() << observedFrames);
        CHECK(viewportSpy.count() >= 5,
              "embedded VideoViewport did not repaint frames during Play Line:" << viewportSpy.count());
        CHECK(video->currentFrame() == expectedEndFrame,
              "embedded Play Line did not stop at exact line end frame:"
              << video->currentFrame() << "expected" << expectedEndFrame);
    }

    // 4b. Audio context audio/play/selection + mid-line Stop stops cleanly at mid-line frame.
    {
        video->seekFrame(0);
        settle(40);
        CHECK(hotkeys->dispatch(QStringLiteral("audio/play/selection")), "audio/play/selection dispatch failed");
        CHECK(audio->isPlaying(), "audio/play/selection did not start playback");
        CHECK(QTest::qWaitFor([&] { return video->currentFrame() >= expectedStartFrame + 3; }, 1500),
              "video did not advance past start frame during audio/play/selection:"
              << video->currentFrame());
        audio->stop();
        settle(40);
        CHECK(!audio->isPlaying(), "audio did not stop");
        CHECK(video->currentFrame() >= expectedStartFrame + 3 && video->currentFrame() <= expectedEndFrame,
              "mid-line stop landed on unexpected frame:" << video->currentFrame());
    }

    // 4c. DetachedVideoWindow: audio/play/line drives detached video frames in real time.
    {
        CHECK(hotkeys->dispatch(QStringLiteral("video/detach")), "video/detach dispatch failed");
        QQuickWindow *detachedWin = nullptr;
        CHECK(QTest::qWaitFor([&] {
            detachedWin = findWindowByName(window, QStringLiteral("detachedVideoWindow"));
            return detachedWin && detachedWin->isVisible() && video->detached();
        }, 1000), "DetachedVideoWindow did not open");
        settle(120);
        auto *detachedViewport = qobject_cast<VideoViewportItem *>(
            visualChild(detachedWin->contentItem(), QStringLiteral("videoViewport")));
        CHECK(detachedViewport, "detached VideoViewport missing");

        video->seekFrame(0);
        settle(60);
        QSet<int> detachedFrames;
        QSignalSpy detachedViewportSpy(detachedViewport, &VideoViewportItem::frameChanged);
        auto conn = QObject::connect(video, &VideoViewModel::currentFrameChanged, [&] {
            detachedFrames.insert(video->currentFrame());
        });

        CHECK(hotkeys->dispatch(QStringLiteral("audio/play/line")), "audio/play/line dispatch failed (detached)");
        CHECK(audio->isPlaying(), "audio/play/line did not start in detached mode");
        CHECK(QTest::qWaitFor([&] { return !audio->isPlaying(); }, 4000),
              "detached Play Line did not finish within timeout");
        QObject::disconnect(conn);
        settle(40);

        CHECK(detachedFrames.size() >= 5 && detachedViewportSpy.count() >= 5,
              "detached VideoViewport did not follow Play Line:"
              << detachedFrames.size() << detachedViewportSpy.count());
        CHECK(video->currentFrame() == expectedEndFrame,
              "detached Play Line did not stop at exact line end frame:"
              << video->currentFrame() << "expected" << expectedEndFrame);

        CHECK(hotkeys->dispatch(QStringLiteral("video/detach")), "video/detach re-attach failed");
        CHECK(QTest::qWaitFor([&] { return !video->detached(); }, 1000),
              "DetachedVideoWindow did not re-attach");
        settle(80);
    }

    // 4d. video/play/line command drives both video and audio to exact end frame.
    {
        video->seekFrame(0);
        settle(40);
        QSet<int> videoPlayLineFrames;
        auto conn = QObject::connect(video, &VideoViewModel::currentFrameChanged, [&] {
            videoPlayLineFrames.insert(video->currentFrame());
        });
        CHECK(hotkeys->dispatch(QStringLiteral("video/play/line")), "video/play/line dispatch failed");
        CHECK(video->isPlaying() && audio->isPlaying(), "video/play/line did not start A/V playback");
        CHECK(QTest::qWaitFor([&] { return !video->isPlaying() && !audio->isPlaying(); }, 4000),
              "video/play/line did not finish within timeout");
        QObject::disconnect(conn);
        CHECK(videoPlayLineFrames.size() >= 5 && video->currentFrame() == expectedEndFrame,
              "video/play/line did not advance and land on end frame:"
              << videoPlayLineFrames.size() << video->currentFrame() << "expected" << expectedEndFrame);
    }

    audio->closeAudio();
    video->closeVideo();
    qInfo() << "Stage 42 parity checks passed (LayoutRes, vertical zoom/spectrum intensity, inactive markers, Play Line video sync)";
    return 0;
}
