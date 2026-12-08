#include "../ass_dialogue.h"
#include "../options.h"

#include "stage17a_attachments_test.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/translation_service.h"
#include "viewmodels/undo_manager.h"
#include "viewmodels/video_vm.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest/QTest>

namespace {
using namespace stage17a_attachments_test;

#define CHECK(condition, message) do { if (!(condition)) { \
    qCritical() << "Stage 40:" << __LINE__ << message; return 1; \
} } while (false)

void settle(int ms = 50) {
    QCoreApplication::processEvents();
    QTest::qWait(ms);
    QCoreApplication::processEvents();
}

bool writeSilenceWav(const QString &path, int durationSeconds) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    const quint32 rate = 8000;
    const quint32 byteRate = rate * 2;
    const quint32 dataBytes = rate * 2 * quint32(std::max(1, durationSeconds));
    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataBytes);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << rate << byteRate << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << dataBytes;
    const QByteArray chunk(16000, '\0');
    quint32 remaining = dataBytes;
    while (remaining > 0) {
        const qint64 n = qMin<qint64>(chunk.size(), remaining);
        if (out.writeRawData(chunk.constData(), int(n)) != int(n))
            return false;
        remaining -= quint32(n);
    }
    return out.status() == QDataStream::Ok;
}

QObject *menuItemAt(QObject *menu, int index) {
    QQmlExpression expr(qmlContext(menu), menu, QStringLiteral("itemAt(%1)").arg(index));
    return object(expr.evaluate());
}

QObject *menuAt(QObject *menuBar, int index) {
    QQmlExpression expr(qmlContext(menuBar), menuBar, QStringLiteral("menuAt(%1)").arg(index));
    return object(expr.evaluate());
}

void collectMenuLabels(QObject *menu, QStringList &out) {
    if (!menu)
        return;
    const QString objName = menu->objectName();
    // RecentMenu lists dynamic file paths, and Automation macro items are user scripts.
    if (objName.startsWith(QLatin1String("recent")))
        return;
    const int count = menu->property("count").toInt();
    const int limit = objName == QLatin1String("automationMenu") ? std::min(count, 2) : count;
    for (int i = 0; i < limit; ++i) {
        QObject *item = menuItemAt(menu, i);
        if (!item)
            continue;
        if (item->property("text").isValid()) {
            const QString text = item->property("text").toString();
            if (!text.isEmpty())
                out.append(text);
        }
        if (QObject *sub = object(item->property("subMenu")))
            collectMenuLabels(sub, out);
    }
}

bool hasChineseCharacters(const QString &text) {
    static const QRegularExpression re(QStringLiteral("[\\x{4e00}-\\x{9fff}]"));
    return re.match(text).hasMatch();
}

} // namespace

int runStage40IntegrationTest(QQmlApplicationEngine &engine) {
    auto *ctx = engine.rootContext();
    const auto vm = [&](const char *name) { return object(ctx->contextProperty(QLatin1String(name))); };
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    auto *prefs = qobject_cast<PreferencesViewModel *>(vm("preferencesVM"));
    auto *hotkeys = qobject_cast<HotkeyViewModel *>(vm("hotkeyVM"));
    auto *i18n = qobject_cast<TranslationService *>(vm("i18n"));
    auto *document = qobject_cast<DocumentViewModel *>(vm("documentVM"));
    auto *grid = qobject_cast<SubtitleGridModel *>(vm("gridModel"));
    auto *undo = qobject_cast<UndoManager *>(vm("undoVM"));
    auto *video = qobject_cast<VideoViewModel *>(vm("videoVM"));
    auto *audio = qobject_cast<AudioViewModel *>(vm("audioVM"));
    CHECK(window && prefs && hotkeys && i18n && document && grid && undo && video && audio,
          "missing VMs or main window");
    CHECK(prefs->setOption(QStringLiteral("App/Auto/Load Linked Files"), 0), "cannot disable linked-file prompt");

    window->resize(1060, 720);
    window->show();
    window->requestActivate();
    settle(80);

    // -------------------------------------------------------------------------
    // 1. Video sync after pressing G (audio/commit) & selecting untimed 0 -> 0 lines
    // -------------------------------------------------------------------------
    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "cannot create temp dir");
    const QString assPath = tempDir.filePath(QStringLiteral("stage40.ass"));
    const QString wavPath = tempDir.filePath(QStringLiteral("stage40-25s.wav"));
    const QByteArray assContent =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:10.00,0:00:13.00,Default,,0,0,0,,Line 0 timed 10..13\n"
        "Dialogue: 0,0:00:00.00,0:00:00.00,Default,,0,0,0,,Line 1 untimed\n"
        "Dialogue: 0,0:00:15.00,0:00:18.00,Default,,0,0,0,,Line 2 timed 15..18\n"
        "Dialogue: 0,0:00:00.00,0:00:00.00,Default,,0,0,0,,Line 3 untimed\n"
        "Dialogue: 0,0:00:00.00,0:00:03.00,Default,,0,0,0,,Line 4 timed from 0\n";
    CHECK(writeBytes(assPath, assContent) && writeSilenceWav(wavPath, 25),
          "cannot write stage40 fixtures");
    CHECK(document->openLocalPath(assPath), "cannot open stage40.ass");
    CHECK(video->openDummyVideo(640, 360, 24.0, 600),
          "cannot open 25s dummy video");
    CHECK(audio->openLocalPath(wavPath), "cannot open 25s wav");
    settle(80);

    const bool origAutoSeek = video->autoSeekToActiveLine();
    const bool origAutoNext = audio->nextLineOnCommit();
    video->setAutoSeekToActiveLine(true);
    audio->setNextLineOnCommit(true);
    settle();

    auto *waveform = visualItem(window->contentItem(), QStringLiteral("audioWaveform"));
    CHECK(waveform, "missing audioWaveform");

    const int defaultDuration = prefs->option(QStringLiteral("Timing/Default Duration")).toInt();
    const int frame10s = video->frameAtTimeMs(10000, false);
    const int frame13s = video->frameAtTimeMs(13000, false);
    const int frame15s = video->frameAtTimeMs(15000, false);
    CHECK(frame10s > 0 && frame13s > frame10s && frame15s > frame13s,
          "invalid test frame positions:" << frame10s << frame13s << frame15s);

    // 1a. Start on timed row 0 (10.00 -> 13.00); press G -> advances onto untimed row 1 (0 -> 0),
    //     priming audio [13.00, 13.00 + defaultDuration] and seeking video to 13.00s (NOT frame 0!).
    grid->selectSingle(0);
    settle();
    CHECK(video->currentFrame() == frame10s,
          "selecting row 0 did not seek to 10.00s:" << video->currentFrame() << frame10s);

    waveform->forceActiveFocus();
    settle();
    QTest::keyClick(window, Qt::Key_G);
    settle(60);
    CHECK(grid->activeRow() == 1, "G did not advance to row 1:" << grid->activeRow());
    CHECK(!document->dirty() && int(grid->dialogueAt(1)->Start) == 0 && int(grid->dialogueAt(1)->End) == 0,
          "advancing onto untimed row 1 unexpectedly dirtied document");
    CHECK(audio->activeStartMs() == 13000 && audio->activeEndMs() == 13000 + defaultDuration,
          "row 1 audio selection not primed to [13000, 13000+dur]:" << audio->activeStartMs() << audio->activeEndMs());
    CHECK(video->currentFrame() == frame13s && video->currentFrame() != 0,
          "G onto untimed row 1 jumped video away from 13.00s (e.g. frame 0):"
              << video->currentFrame() << "expected:" << frame13s);

    // 1b. Press G on primed row 1 -> commits row 1 ("Set line timing") and advances onto
    //     already-timed row 2 (15.00 -> 18.00); video must seek accurately to 15.00s!
    waveform->forceActiveFocus();
    settle();
    QTest::keyClick(window, Qt::Key_G);
    settle(60);
    CHECK(grid->activeRow() == 2, "second G did not advance to row 2:" << grid->activeRow());
    CHECK(int(grid->dialogueAt(1)->Start) == 13000 && int(grid->dialogueAt(1)->End) == 13000 + defaultDuration,
          "row 1 primed timing was not committed");
    CHECK(undo->canUndo() && undo->undoDescription() == QStringLiteral("Set line timing"),
          "expected Set line timing undo entry, got:" << undo->undoDescription());
    CHECK(video->currentFrame() == frame15s,
          "G onto timed row 2 did not jump video to 15.00s:" << video->currentFrame() << frame15s);

    // 1c. Manually selecting untimed row 3 (0 -> 0) must NOT pull video back to frame 0!
    grid->selectSingle(3);
    settle();
    CHECK(video->currentFrame() == frame15s,
          "manual selection of 0 -> 0 untimed row 3 pulled video to frame:" << video->currentFrame());
    video->seekToActiveLine();
    settle();
    CHECK(video->currentFrame() == frame15s,
          "seekToActiveLine on 0 -> 0 untimed row 3 pulled video to frame:" << video->currentFrame());

    // 1d. Manually selecting genuine timed row 4 (0:00:00.00 -> 0:00:03.00) MUST still seek to frame 0.
    grid->selectSingle(4);
    settle();
    CHECK(video->currentFrame() == 0,
          "genuine 0:00:00.00 -> 0:00:03.00 timed line did not seek to frame 0:" << video->currentFrame());

    // 1e. Also verify audio/commit/default onto 0 -> 0 untimed row 3 seeks video to prev.End (18.00s).
    grid->selectSingle(2);
    settle();
    CHECK(video->currentFrame() == frame15s, "row 2 did not seek to 15.00s");
    CHECK(hotkeys->dispatch(QStringLiteral("audio/commit/default")), "audio/commit/default dispatch failed");
    settle();
    CHECK(grid->activeRow() == 3, "audio/commit/default did not advance to row 3");
    CHECK(video->currentFrame() == video->frameAtTimeMs(18000, false),
          "audio/commit/default onto untimed row 3 did not seek video to 18.00s:" << video->currentFrame());
    undo->undo(); // revert row 3 default timing so row 1's "Set line timing" is on top of undo, and row 3 is in redo!
    settle();
    // Commit once more on row 2 so both Undo and Redo have "Set line timing" when we test the Edit menu.
    grid->selectSingle(2);
    settle();
    audio->commitLineTiming(15000, 18500);
    settle();
    CHECK(undo->undoDescription() == QStringLiteral("Set line timing"),
          "expected Set line timing on undo stack:" << undo->undoDescription());
    // Perform a second edit and undo it so Redo is also populated with "Set line timing".
    audio->commitLineTiming(15000, 18600);
    settle();
    undo->undo();
    settle();
    CHECK(undo->canUndo() && undo->undoDescription() == QStringLiteral("Set line timing")
              && undo->canRedo() && undo->redoDescription() == QStringLiteral("Set line timing"),
          "expected both Undo and Redo populated with Set line timing");

    // -------------------------------------------------------------------------
    // 2. Verify zh_TW & zh_CN menu localizations and dynamic Undo/Redo labels
    // -------------------------------------------------------------------------
    auto *menuBar = window->findChild<QObject *>(QStringLiteral("mainMenuBar"));
    auto *undoMenuItem = window->findChild<QObject *>(QStringLiteral("undoMenuItem"));
    auto *redoMenuItem = window->findChild<QObject *>(QStringLiteral("redoMenuItem"));
    auto *saveWithCharsetItem = window->findChild<QObject *>(QStringLiteral("saveWithCharsetMenuItem"));
    auto *resetPanItem = window->findChild<QObject *>(QStringLiteral("resetVideoPanItem"));
    CHECK(menuBar && undoMenuItem && redoMenuItem && saveWithCharsetItem && resetPanItem,
          "missing mainMenuBar or named menu items");

    CHECK(i18n->setLanguage(QStringLiteral("zh_TW")), "cannot switch to zh_TW:" << i18n->error());
    settle();

    // Dynamic Undo/Redo labels in Edit menu: "復原 設定行時間" & "重做 設定行時間".
    CHECK(undoMenuItem->property("text").toString() == QStringLiteral("復原 設定行時間"),
          "unexpected zh_TW dynamic Undo label:" << undoMenuItem->property("text").toString());
    CHECK(redoMenuItem->property("text").toString() == QStringLiteral("重做 設定行時間"),
          "unexpected zh_TW dynamic Redo label:" << redoMenuItem->property("text").toString());

    // Collect every menu and submenu item text from Main.qml in zh_TW.
    QStringList twAllMenuTexts;
    const int topCount = menuBar->property("count").toInt();
    CHECK(topCount == 9, "expected 9 top-level menus, got:" << topCount);
    for (int i = 0; i < topCount; ++i) {
        QObject *topMenu = menuAt(menuBar, i);
        CHECK(topMenu, "missing top menu at index" << i);
        const QString title = topMenu->property("title").toString();
        CHECK(hasChineseCharacters(title), "top menu title not localized in zh_TW:" << title);
        collectMenuLabels(topMenu, twAllMenuTexts);
    }

    // Verify all 12 user-reported zh_TW items + Log Window / Stripped Text / Fit are localized.
    const QStringList requiredTwItems{
        QStringLiteral("儲存字幕並指定編碼…"),
        QStringLiteral("復原 設定行時間"),
        QStringLiteral("重做 設定行時間"),
        QStringLiteral("展開所有摺疊"),
        QStringLiteral("收起所有摺疊"),
        QStringLiteral("清除所有摺疊"),
        QStringLiteral("重設視訊平移"),
        QStringLiteral("選擇音軌…"),
        QStringLiteral("使用虛擬音訊"),
        QStringLiteral("播放目前字幕行"),
        QStringLiteral("跟隨播放位置"),
        QStringLiteral("深色模式"),
        QStringLiteral("去除標籤的文字"),
        QStringLiteral("符合視窗"),
        QStringLiteral("日誌視窗"),
    };
    for (const QString &expected : requiredTwItems) {
        CHECK(twAllMenuTexts.contains(expected),
              "missing expected zh_TW menu text:" << expected << "in" << twAllMenuTexts);
    }

    // Verify every single menu label (except percentage literals like "50%"/"100%"/"200%")
    // contains Chinese characters in both zh_TW and zh_CN (zero English fallbacks!).
    const auto checkAllMenuItemsLocalized = [&](const QString &langCode, const QStringList &labels) {
        for (const QString &label : labels) {
            if (label == QLatin1String("50%") || label == QLatin1String("100%") || label == QLatin1String("200%"))
                continue;
            if (!hasChineseCharacters(label)) {
                qCritical() << "Stage 40: untranslated menu label in" << langCode << ":" << label;
                return false;
            }
        }
        return true;
    };
    CHECK(checkAllMenuItemsLocalized(QStringLiteral("zh_TW"), twAllMenuTexts),
          "untranslated menu labels remain in zh_TW");

    // Also verify base Undo/Redo without description in zh_TW and zh_CN.
    undo->resetToClean();
    settle();
    CHECK(undoMenuItem->property("text").toString() == QStringLiteral("復原"),
          "unexpected zh_TW base Undo label:" << undoMenuItem->property("text").toString());
    CHECK(redoMenuItem->property("text").toString() == QStringLiteral("重做"),
          "unexpected zh_TW base Redo label:" << redoMenuItem->property("text").toString());

    CHECK(i18n->setLanguage(QStringLiteral("zh_CN")), "cannot switch to zh_CN:" << i18n->error());
    settle();
    QStringList cnAllMenuTexts;
    for (int i = 0; i < topCount; ++i)
        collectMenuLabels(menuAt(menuBar, i), cnAllMenuTexts);
    CHECK(cnAllMenuTexts.contains(QStringLiteral("保存字幕并指定编码…"))
              && cnAllMenuTexts.contains(QStringLiteral("撤销"))
              && cnAllMenuTexts.contains(QStringLiteral("重做")),
          "missing expected zh_CN menu items");
    CHECK(checkAllMenuItemsLocalized(QStringLiteral("zh_CN"), cnAllMenuTexts),
          "untranslated menu labels remain in zh_CN");

    CHECK(i18n->setLanguage(QStringLiteral("en_US")), "cannot restore en_US");
    video->setAutoSeekToActiveLine(origAutoSeek);
    audio->setNextLineOnCommit(origAutoNext);
    video->closeVideo();
    audio->closeAudio();
    settle();

    qInfo() << "Stage 40 integration test passed";
    return 0;
}
