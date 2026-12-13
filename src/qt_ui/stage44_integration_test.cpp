#include "ass_dialogue.h"
#include "audio_waveform_item.h"
#include "video_viewport_item.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/karaoke_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/theme_vm.h"
#include "viewmodels/undo_manager.h"
#include "viewmodels/video_vm.h"

#include <QColor>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QHoverEvent>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace {

#define CHECK(cond, ...)                                                              \
    do {                                                                              \
        if (!(cond)) {                                                                \
            qCritical() << "[stage44]" << __LINE__ << ":" << #cond << __VA_ARGS__;    \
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

void settle(int ms = 50) {
    QCoreApplication::processEvents();
    QTest::qWait(ms);
    QCoreApplication::processEvents();
}

bool writeBytes(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(data) == data.size();
}

QByteArray buildDistinctLumaY4m(int width, int height, int fpsNum, int fpsDen, int frames) {
    QByteArray data = QStringLiteral("YUV4MPEG2 W%1 H%2 F%3:%4 Ip C420\n")
                          .arg(width).arg(height).arg(fpsNum).arg(fpsDen).toLatin1();
    const int yBytes = width * height;
    const int uvBytes = 2 * ((width / 2) * (height / 2));
    const QByteArray uvPlane(uvBytes, '\x80');
    for (int i = 0; i < frames; ++i) {
        data.append("FRAME\n");
        const char luma = char(30 + (i * 7) % 195);
        data.append(QByteArray(yBytes, luma));
        data.append(uvPlane);
    }
    return data;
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

int runStage44IntegrationTest(QQmlApplicationEngine &engine) {
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    auto *document = contextObject<DocumentViewModel>(engine, "documentVM");
    auto *grid = contextObject<SubtitleGridModel>(engine, "gridModel");
    auto *undo = contextObject<UndoManager>(engine, "undoVM");
    auto *video = contextObject<VideoViewModel>(engine, "videoVM");
    auto *audio = contextObject<AudioViewModel>(engine, "audioVM");
    auto *karaoke = contextObject<KaraokeViewModel>(engine, "karaokeVM");
    auto *prefs = contextObject<PreferencesViewModel>(engine, "preferencesVM");
    auto *theme = contextObject<ThemeViewModel>(engine, "themeVM");
    CHECK(window && document && grid && undo && video && audio && karaoke && prefs && theme,
          "missing required view models or main window");

    CHECK(prefs->setOption(QStringLiteral("App/Auto/Load Linked Files"), 0),
          "cannot disable linked-file prompt");
    CHECK(prefs->setOption(QStringLiteral("Video/Open Audio"), false),
          "cannot disable auto-audio for y4m fixture");
    CHECK(prefs->setOption(QStringLiteral("Audio/Drag Timing"), true),
          "cannot enable default Audio/Drag Timing");

    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "cannot create temp dir");

    const QString assPath = tempDir.filePath(QStringLiteral("stage44-playhead.ass"));
    const QByteArray assBytes =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 320\n"
        "PlayResY: 180\n"
        "LayoutResX: 320\n"
        "LayoutResY: 180\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,22,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:00.40,0:00:01.20,Default,,0,0,0,,{\\k40}First {\\k40}line\n"
        "Dialogue: 0,0:00:01.50,0:00:02.70,Default,,0,0,0,,{\\k60}Active {\\k60}line\n"
        "Dialogue: 0,0:00:03.20,0:00:04.40,Default,,0,0,0,,Third line\n";
    const QString videoPath = tempDir.filePath(QStringLiteral("stage44-25fps.y4m"));
    CHECK(writeBytes(assPath, assBytes), "cannot write stage44-playhead.ass");
    // 25 fps, 250 frames = 10.00 s matching 10 s dummy audio.
    CHECK(writeBytes(videoPath, buildDistinctLumaY4m(320, 180, 25, 1, 250)),
          "cannot write stage44-25fps.y4m");

    CHECK(document->openLocalPath(assPath), "cannot open stage44-playhead.ass");
    CHECK(video->openLocalPath(videoPath), "cannot open y4m video:" << video->lastError());
    CHECK(audio->openDummyAudio(), "cannot open dummy audio");

    window->setProperty("workspaceLayout", 3); // Full View
    window->resize(1280, 800);
    window->show();
    window->requestActivate();
    settle(120);

    auto *audioPanel = visualChild(window->contentItem(), QStringLiteral("audioPanelLoader"));
    auto *waveform = qobject_cast<AudioWaveformItem *>(
        visualChild(window->contentItem(), QStringLiteral("audioWaveform")));
    auto *viewport = qobject_cast<VideoViewportItem *>(
        visualChild(window->contentItem(), QStringLiteral("videoViewport")));
    CHECK(audioPanel && waveform && viewport, "missing audioPanel / audioWaveform / videoViewport");
    CHECK(QTest::qWaitFor([&] {
        return window->isActive() && waveform->isVisible()
            && waveform->width() >= 500.0 && waveform->height() >= 80.0;
    }, 3000), "audioWaveform not laid out");

    const int rulerH = waveform->rulerHeight();
    CHECK(rulerH == AudioWaveformItem::kRulerHeight && rulerH == 20,
          "unexpected rulerHeight:" << rulerH);

    // Select active row 1 (Start=1500ms, End=2700ms) and ensure 0..5500ms fits cleanly.
    grid->selectSingle(1);
    audio->setSnapToKeyframes(false);
    while (audio->visibleMs() < 5500)
        audio->zoomBy(0.8);
    audio->scrollByMs(-audio->viewStartMs());
    settle(80);
    CHECK(audio->activeStartMs() == 1500 && audio->activeEndMs() == 2700,
          "unexpected active line range:" << audio->activeStartMs() << audio->activeEndMs());
    CHECK(audio->playbackTimeMs() == 1500,
          "expected playhead parked at active line start 1500, got" << audio->playbackTimeMs());
    CHECK(!undo->canUndo(), "expected clean undo stack before interaction");

    const auto xForMs = [&](int ms) -> double {
        const double zoom = std::max(1.0, audio->zoomPxPerSec());
        return (double(ms) - audio->viewStartMsF()) * zoom / 1000.0;
    };
    const auto scenePoint = [&](int ms, double localY) -> QPoint {
        return waveform->mapToScene(QPointF(xForMs(ms), localY)).toPoint();
    };

    // =========================================================================
    // 1. Hover cursor distinction: top ruler (y < rulerH) vs waveform body (y >= rulerH)
    // =========================================================================
    {
        const QPointF rulerLocal(xForMs(3600), rulerH * 0.5);
        QHoverEvent rulerHover(QEvent::HoverMove, rulerLocal,
                               waveform->mapToScene(rulerLocal), QPointF());
        QCoreApplication::sendEvent(waveform, &rulerHover);
        CHECK(waveform->cursor().shape() == Qt::PointingHandCursor,
              "hovering top time ruler did not set PointingHandCursor, got"
                  << waveform->cursor().shape());

        const QPointF bodyLocal(xForMs(3600), rulerH + 32.0);
        QHoverEvent bodyHover(QEvent::HoverMove, bodyLocal,
                              waveform->mapToScene(bodyLocal), QPointF());
        QCoreApplication::sendEvent(waveform, &bodyHover);
        CHECK(waveform->cursor().shape() != Qt::PointingHandCursor,
              "hovering waveform body unexpectedly kept PointingHandCursor");
    }

    // =========================================================================
    // 2. Top time ruler left-click & drag scrub (y < rulerH):
    //    moves playhead + syncs video frame, NEVER modifies Start/End or Undo.
    // =========================================================================
    const int origStart = int(grid->dialogueAt(1)->Start);
    const int origEnd = int(grid->dialogueAt(1)->End);
    CHECK(origStart == 1500 && origEnd == 2700, "unexpected initial dialogue timing");

    {
        QSignalSpy viewportSpy(viewport, &VideoViewportItem::frameChanged);
        const QPoint clickPt = scenePoint(3600, rulerH * 0.5);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, clickPt);
        settle(60);

        CHECK(std::abs(audio->playbackTimeMs() - 3600) <= 15,
              "top ruler click did not move playhead to ~3600ms, got" << audio->playbackTimeMs());
        const int expectedFrame = video->frameAtTimeMs(audio->playbackTimeMs(), false);
        CHECK(std::abs(video->currentFrame() - expectedFrame) <= 1
                  && std::abs(video->currentTimeMs() - audio->playbackTimeMs()) <= 45,
              "top ruler click did not sync video frame: frame=" << video->currentFrame()
                  << "videoMs=" << video->currentTimeMs() << "playheadMs=" << audio->playbackTimeMs());
        CHECK(viewportSpy.count() >= 1, "videoViewport did not update frame on top ruler click");
        CHECK(int(grid->dialogueAt(1)->Start) == origStart && int(grid->dialogueAt(1)->End) == origEnd
                  && audio->activeStartMs() == origStart && audio->activeEndMs() == origEnd,
              "top ruler click unexpectedly modified active line Start/End:"
                  << int(grid->dialogueAt(1)->Start) << int(grid->dialogueAt(1)->End));
        CHECK(!undo->canUndo(), "top ruler click unexpectedly pushed an undo step");
    }

    // Continuous drag scrub starting on ruler (even if pointer drifts vertically below rulerH).
    {
        QSignalSpy viewportSpy(viewport, &VideoViewportItem::frameChanged);
        const QPoint pStart = scenePoint(3600, rulerH * 0.5);
        const QPoint pMid = scenePoint(4200, rulerH + 28.0);
        const QPoint pEnd = scenePoint(4800, rulerH * 0.5);

        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, pStart);
        settle(30);
        QTest::mouseMove(window, pMid, 20);
        settle(40);
        const int midPlayhead = audio->playbackTimeMs();
        const int midFrame = video->currentFrame();
        CHECK(std::abs(midPlayhead - 4200) <= 15,
              "ruler drag midpoint did not move playhead to ~4200ms, got" << midPlayhead);
        CHECK(std::abs(video->currentTimeMs() - midPlayhead) <= 45,
              "ruler drag midpoint did not sync video:" << video->currentTimeMs() << "vs" << midPlayhead);

        QTest::mouseMove(window, pEnd, 20);
        settle(40);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, pEnd);
        settle(50);

        CHECK(std::abs(audio->playbackTimeMs() - 4800) <= 15,
              "ruler drag release did not move playhead to ~4800ms, got" << audio->playbackTimeMs());
        CHECK(video->currentFrame() > midFrame
                  && std::abs(video->currentTimeMs() - audio->playbackTimeMs()) <= 45,
              "ruler drag release did not advance video frame:" << midFrame << "->" << video->currentFrame());
        CHECK(viewportSpy.count() >= 2,
              "videoViewport did not continuously update during ruler scrub:" << viewportSpy.count());
        CHECK(int(grid->dialogueAt(1)->Start) == origStart && int(grid->dialogueAt(1)->End) == origEnd
                  && audio->activeStartMs() == origStart && audio->activeEndMs() == origEnd,
              "ruler drag unexpectedly modified active line Start/End:"
                  << int(grid->dialogueAt(1)->Start) << int(grid->dialogueAt(1)->End));
        CHECK(!undo->canUndo(), "ruler drag unexpectedly pushed an undo step");
    }

    // Right-click in top ruler must ALSO never alter End time.
    {
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, scenePoint(4100, rulerH * 0.5));
        settle(40);
        CHECK(int(grid->dialogueAt(1)->Start) == origStart && int(grid->dialogueAt(1)->End) == origEnd
                  && !undo->canUndo(),
              "right-click in top ruler unexpectedly modified active line timing");
    }

    // Clicking top ruler while audio is actively playing stops playback cleanly and jumps video.
    {
        audio->playSelection();
        CHECK(audio->isPlaying(), "playSelection did not start audio playback");
        settle(40);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, scenePoint(3900, rulerH * 0.5));
        settle(60);
        CHECK(!audio->isPlaying(), "clicking top ruler while playing did not stop audio cleanly");
        CHECK(std::abs(audio->playbackTimeMs() - 3900) <= 15,
              "clicking top ruler while playing did not seek playhead to ~3900ms, got"
                  << audio->playbackTimeMs());
        CHECK(std::abs(video->currentTimeMs() - audio->playbackTimeMs()) <= 45,
              "clicking top ruler while playing did not sync video frame:"
                  << video->currentTimeMs() << "vs" << audio->playbackTimeMs());
        CHECK(int(grid->dialogueAt(1)->Start) == origStart && int(grid->dialogueAt(1)->End) == origEnd,
              "clicking top ruler while playing altered active line timing");
    }

    // Clicking top ruler in Karaoke mode also moves playhead without editing syllables/timing.
    {
        karaoke->setKaraokeMode(true);
        settle(40);
        CHECK(karaoke->karaokeMode(), "failed to enter karaoke mode");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, scenePoint(2100, rulerH * 0.5));
        settle(50);
        CHECK(std::abs(audio->playbackTimeMs() - 2100) <= 15,
              "ruler click in karaoke mode did not move playhead to ~2100ms, got"
                  << audio->playbackTimeMs());
        CHECK(int(grid->dialogueAt(1)->Start) == origStart && int(grid->dialogueAt(1)->End) == origEnd
                  && !undo->canUndo(),
              "ruler click in karaoke mode unexpectedly modified timing");
        karaoke->setKaraokeMode(false);
        settle(40);
    }

    // =========================================================================
    // 3. Video frame stepping & playback -> persistent playhead sync (no jump to 0)
    // =========================================================================
    {
        video->seekFrame(100); // 4000 ms @ 25fps
        settle(50);
        CHECK(video->currentFrame() == 100 && video->currentTimeMs() == 4000,
              "video seekFrame(100) unexpected:" << video->currentFrame() << video->currentTimeMs());
        CHECK(audio->playbackTimeMs() == 4000,
              "playhead did not follow video seekFrame(100), got" << audio->playbackTimeMs());

        video->stepFrame(5); // frame 105 = 4200 ms
        settle(50);
        CHECK(video->currentFrame() == 105 && audio->playbackTimeMs() == 4200,
              "playhead did not follow video stepFrame(5):" << video->currentFrame() << audio->playbackTimeMs());

        video->togglePlay();
        CHECK(video->isPlaying(), "video togglePlay did not start");
        CHECK(QTest::qWaitFor([&] { return video->currentFrame() >= 112; }, 2000),
              "video did not advance during playback:" << video->currentFrame());
        video->stopPlayback();
        settle(50);
        CHECK(!video->isPlaying() && !audio->isPlaying(), "video/audio did not stop cleanly");
        CHECK(audio->playbackTimeMs() >= 4400
                  && std::abs(audio->playbackTimeMs() - video->currentTimeMs()) <= 80,
              "playhead did not remain synced after video stop (or jumped back to 0):"
                  << audio->playbackTimeMs() << "videoMs=" << video->currentTimeMs());
    }

    // =========================================================================
    // 4. Pixel verification + screenshots across Light/Dark x Waveform/Spectrum
    // =========================================================================
    {
        // Y4M marks every frame as an I-frame; load realistic sparse keyframes so
        // visual screenshots cleanly show the waveform/spectrum and playhead.
        const QString sparseKfPath = tempDir.filePath(QStringLiteral("stage44-sparse.kf.txt"));
        CHECK(writeBytes(sparseKfPath, "# keyframe format v1\nfps 0\n0\n50\n100\n150\n200\n")
                  && video->loadKeyframesFile(sparseKfPath),
              "cannot load sparse keyframes fixture");
        audio->setVerticalZoom(68);
        const int dpr = std::max(1, int(std::lround(window->devicePixelRatio())));
        const int rulerPx = int(std::lround(rulerH * window->devicePixelRatio()));
        const int bodyHeightPx = std::max(20, int(std::lround((waveform->height() - rulerH) * window->devicePixelRatio())));
        const int xAt3500Px = int(std::lround(xForMs(3500) * window->devicePixelRatio()));

        const QString shotDir = qEnvironmentVariable("AEGISUB_STAGE44_SCREENSHOTS");
        if (!shotDir.isEmpty())
            CHECK(QDir().mkpath(shotDir), "cannot create screenshot dir" << shotDir);

        for (const bool dark : {true, false}) {
            theme->setDarkMode(dark);
            for (const bool spectrum : {false, true}) {
                audio->setSpectrumMode(spectrum);
                audio->seekPlayhead(1800);
                settle(120);
                const QImage imgAt1800 = grabItemRegion(window, waveform);

                audio->seekPlayhead(3500);
                settle(120);
                const QImage imgAt3500 = grabItemRegion(window, waveform);
                CHECK(!imgAt1800.isNull() && imgAt1800.size() == imgAt3500.size(),
                      "waveform grab failed");

                // Cap inside top ruler [2..rulerPx] around xAt3500Px
                const QRect capRect(xAt3500Px - 7 * dpr, 1 * dpr, 15 * dpr, rulerPx - 1 * dpr);
                // Vertical playhead line across waveform/spectrum body
                const QRect lineRect(xAt3500Px - 3 * dpr, rulerPx + 4 * dpr,
                                     7 * dpr, bodyHeightPx - 8 * dpr);
                const int capChanged = countChangedPixels(imgAt1800, imgAt3500, capRect, 20);
                const int lineChanged = countChangedPixels(imgAt1800, imgAt3500, lineRect, 20);
                CHECK(capChanged >= 25 && lineChanged >= 30,
                      "persistent playhead cap or vertical line not clearly visible in"
                          << (dark ? "dark" : "light")
                          << (spectrum ? "spectrum" : "waveform")
                          << "mode: capChanged=" << capChanged << "lineChanged=" << lineChanged);

                if (!shotDir.isEmpty()) {
                    const QString name = QStringLiteral("audio-playhead-%1-%2.png")
                        .arg(spectrum ? QStringLiteral("spectrum") : QStringLiteral("waveform"),
                             dark ? QStringLiteral("dark") : QStringLiteral("light"));
                    const QImage panelShot = grabItemRegion(window, audioPanel);
                    CHECK(!panelShot.isNull() && panelShot.save(QDir(shotDir).filePath(name)),
                          "failed to save screenshot" << name);
                }
            }
        }
        theme->setDarkMode(true);
        audio->setSpectrumMode(false);
        settle(80);
    }

    // =========================================================================
    // 5. Waveform body zone (y >= rulerH): preserve existing Aegisub timing UX
    // =========================================================================
    {
        // Left-click in waveform body updates Start time and preserves End time.
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, scenePoint(1800, rulerH + 40.0));
        settle(50);
        CHECK(std::abs(audio->activeStartMs() - 1800) <= 10 && audio->activeEndMs() == origEnd,
              "left-click in waveform body did not update active Start:"
                  << audio->activeStartMs() << audio->activeEndMs());
        CHECK(std::abs(int(grid->dialogueAt(1)->Start) - 1800) <= 10
                  && int(grid->dialogueAt(1)->End) == origEnd,
              "left-click in waveform body did not commit dialogue Start");
        CHECK(undo->canUndo(), "left-click in waveform body did not create undo step");
        undo->undo();
        settle(40);
        CHECK(audio->activeStartMs() == origStart && audio->activeEndMs() == origEnd,
              "undo did not restore left-click timing");

        // Right-click in waveform body updates End time.
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, scenePoint(2900, rulerH + 40.0));
        settle(50);
        CHECK(audio->activeStartMs() == origStart && std::abs(audio->activeEndMs() - 2900) <= 10,
              "right-click in waveform body did not update active End:"
                  << audio->activeStartMs() << audio->activeEndMs());
        undo->undo();
        settle(40);
        CHECK(audio->activeStartMs() == origStart && audio->activeEndMs() == origEnd,
              "undo did not restore right-click timing");

        // Left-drag in waveform body updates [Start, End] range.
        const QPoint dStart = scenePoint(1600, rulerH + 40.0);
        const QPoint dEnd = scenePoint(2400, rulerH + 40.0);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, dStart);
        QTest::mouseMove(window, dEnd, 20);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, dEnd);
        settle(50);
        CHECK(std::abs(audio->activeStartMs() - 1600) <= 10
                  && std::abs(audio->activeEndMs() - 2400) <= 10,
              "left-drag in waveform body did not update [Start, End]:"
                  << audio->activeStartMs() << audio->activeEndMs());
        undo->undo();
        settle(40);
        CHECK(audio->activeStartMs() == origStart && audio->activeEndMs() == origEnd,
              "undo did not restore left-drag timing");
    }

    audio->closeAudio();
    video->closeVideo();
    qInfo() << "Stage 44 integration test passed (persistent playhead, top ruler click/drag scrub, video sync, waveform timing regression)";
    return 0;
}
