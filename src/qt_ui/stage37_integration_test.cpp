#include "../ass_dialogue.h"
#include "../options.h"

#include "stage17a_attachments_test.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/edit_box_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/kanji_timer_vm.h"
#include "viewmodels/karaoke_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/theme_vm.h"
#include "viewmodels/translation_service.h"
#include "viewmodels/undo_manager.h"
#include "viewmodels/video_vm.h"

#include <QColor>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest/QTest>

#include <algorithm>
#include <cmath>

namespace {
using namespace stage17a_attachments_test;

#define CHECK(condition, message) do { if (!(condition)) { \
    qCritical() << "Stage 37:" << __LINE__ << message; return 1; \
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

QVariant configValue(const PreferencesViewModel &prefs, const char *key) {
    QFile file(prefs.configFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QJsonValue value(QJsonDocument::fromJson(file.readAll()).object());
    for (const auto &part : QString::fromLatin1(key).split('/'))
        value = value.toObject().value(part);
    return value.toVariant();
}

void collectItemsByPrefix(QQuickItem *root, const QString &prefix, QList<QQuickItem *> &out) {
    if (!root)
        return;
    if (root->objectName().startsWith(prefix))
        out.append(root);
    for (auto *child : root->childItems())
        collectItemsByPrefix(child, prefix, out);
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
            qCritical() << "Stage 37: truncated text in" << context << item->objectName()
                        << item->property("text").toString();
            return false;
        }
        const QPointF tl = item->mapToItem(root, QPointF(0, 0));
        if (item != root && (tl.x() < -2.0 || tl.y() < -2.0
                             || tl.x() + item->width() > root->width() + 2.0
                             || tl.y() + item->height() > root->height() + 2.0)) {
            qCritical() << "Stage 37: item overflow in" << context << item->objectName()
                        << tl << item->size() << "root:" << root->size();
            return false;
        }
        for (auto *child : item->childItems())
            stack.append(child);
    }
    return true;
}

QPoint waveformPoint(QQuickItem *waveform, int ms, AudioViewModel *audio) {
    const double zoom = std::max(1.0, audio->zoomPxPerSec());
    const double x = (ms - audio->viewStartMs()) * zoom / 1000.0;
    return waveform->mapToScene(QPointF(x, waveform->height() * 0.65)).toPoint();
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

} // namespace

int runStage37IntegrationTest(QQmlApplicationEngine &engine) {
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
    auto *karaoke = qobject_cast<KaraokeViewModel *>(vm("karaokeVM"));
    auto *kanjiTimer = qobject_cast<KanjiTimerViewModel *>(vm("kanjiTimerVM"));
    CHECK(window && prefs && hotkeys && i18n && theme && document && grid && undo && audio && karaoke && kanjiTimer,
          "missing VMs or main window");
    CHECK(prefs->setOption(QStringLiteral("App/Auto/Load Linked Files"), 0), "cannot disable linked-file prompt");

    window->resize(1060, 720);
    window->show();
    window->requestActivate();
    settle(80);

    // -------------------------------------------------------------------------
    // 1. Verify Main Toolbar 28/28 buttons + zero broken SVGs + menu entries
    // -------------------------------------------------------------------------
    auto *toolbar = visualItem(window->contentItem(), QStringLiteral("mainToolbar"));
    CHECK(toolbar && toolbar->isVisible(), "mainToolbar missing");
    QList<QQuickItem *> toolbarButtons;
    collectItemsByPrefix(toolbar, QStringLiteral("toolbarButton/"), toolbarButtons);
    CHECK(toolbarButtons.size() == 28, "expected 28 toolbar buttons, got:" << toolbarButtons.size());
    auto *kanjiBtn = visualItem(toolbar, QStringLiteral("toolbarButton/tool/time/kanji"));
    CHECK(kanjiBtn && kanjiBtn->isVisible() && kanjiBtn->isEnabled(), "Kanji Timer toolbar button missing");
    QFile lyricsSvg(QStringLiteral(":/icons/lyrics.svg"));
    CHECK(lyricsSvg.open(QIODevice::ReadOnly) && lyricsSvg.readAll().contains("<svg"),
          "missing qrc:/icons/lyrics.svg");
    QFile autoCommitSvg(QStringLiteral(":/icons/autorenew.svg"));
    CHECK(autoCommitSvg.open(QIODevice::ReadOnly) && autoCommitSvg.readAll().contains("<svg"),
          "missing qrc:/icons/autorenew.svg");

    auto *splitMenu = window->findChild<QObject *>(QStringLiteral("splitByKaraokeMenuItem"));
    auto *kanjiMenu = window->findChild<QObject *>(QStringLiteral("kanjiTimerMenuItem"));
    CHECK(splitMenu && kanjiMenu, "missing splitByKaraokeMenuItem or kanjiTimerMenuItem");
    CHECK(splitMenu->property("commandId").toString() == QStringLiteral("edit/line/split/by_karaoke")
              && kanjiMenu->property("commandId").toString() == QStringLiteral("tool/time/kanji"),
          "unexpected commandId on new menu items");

    // -------------------------------------------------------------------------
    // 2. Test edit/line/split/by_karaoke
    // -------------------------------------------------------------------------
    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "cannot create temp dir");
    const QString assPath = tempDir.filePath(QStringLiteral("stage37.ass"));
    const QByteArray assContent =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n"
        "Style: Romaji,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n"
        "Style: Kanji,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:01.00,0:00:02.50,Default,,0,0,0,,{\\b1\\k20}Hel{\\kf50\\c&H00FF00&}lo {\\ko80}World\n"
        "Dialogue: 0,0:00:02.50,0:00:04.00,Default,,0,0,0,,Plain line without karaoke\n"
        "Dialogue: 0,0:00:04.00,0:00:04.90,Romaji,,0,0,0,,{\\k20}a{\\k20}i{\\k30}shi{\\k20}te\n"
        "Dialogue: 0,0:00:04.00,0:00:04.90,Kanji,,0,0,0,,愛して\n"
        "Dialogue: 0,0:00:05.00,0:00:05.40,Romaji,,0,0,0,,{\\k15}mu{\\k25}da\n"
        "Dialogue: 0,0:00:05.50,0:00:06.10,Romaji,,0,0,0,,{\\kf25}ka{\\kf35}ze\n"
        "Dialogue: 0,0:00:05.50,0:00:06.10,Kanji,,0,0,0,,スキップ\n"
        "Dialogue: 0,0:00:05.50,0:00:06.10,Kanji,,0,0,0,,風\n"
        "Dialogue: 0,0:00:06.20,0:00:06.60,Romaji,,0,0,0,,{\\ko15}to{\\ko25}ki\n"
        "Dialogue: 0,0:00:06.20,0:00:06.60,Kanji,,0,0,0,,時\n";
    CHECK(writeBytes(assPath, assContent), "cannot write stage37.ass");
    CHECK(document->openLocalPath(assPath), "cannot open stage37.ass");
    settle();
    CHECK(grid->lineCount() == 10, "expected 10 lines, got:" << grid->lineCount());

    // Selecting a line without >=2 karaoke syllables must be a no-op.
    grid->selectSingle(1);
    settle();
    CHECK(hotkeys->dispatch(QStringLiteral("edit/line/split/by_karaoke")), "split by karaoke dispatch failed");
    settle();
    CHECK(grid->lineCount() == 10 && !document->dirty(), "non-karaoke line should not split");

    // Multi-select line 0 (3 syllables) + line 1 (non-karaoke) and trigger via menu item.
    grid->setAutomationSelection({0, 1}, 0);
    settle();
    CHECK(QMetaObject::invokeMethod(splitMenu, "triggered"), "failed to trigger splitByKaraokeMenuItem");
    settle();
    CHECK(grid->lineCount() == 12, "expected 12 lines after splitting 3 syllables, got:" << grid->lineCount());
    CHECK(grid->sortedSelectedRows() == QList<int>({0, 1, 2}),
          "expected new split lines selected:" << grid->sortedSelectedRows());
    CHECK(grid->activeRow() == 0, "expected first split line active:" << grid->activeRow());

    auto *s0 = grid->dialogueAt(0);
    auto *s1 = grid->dialogueAt(1);
    auto *s2 = grid->dialogueAt(2);
    CHECK(s0 && s1 && s2, "missing split dialogue lines");
    CHECK(int(s0->Start) == 1000 && int(s0->End) == 1200 && QString::fromStdString(s0->Text.get()) == QStringLiteral("{\\b1}Hel"),
          "split line 0 mismatch:" << int(s0->Start) << int(s0->End) << QString::fromStdString(s0->Text.get()));
    CHECK(int(s1->Start) == 1200 && int(s1->End) == 1700 && QString::fromStdString(s1->Text.get()) == QStringLiteral("{\\c&H00FF00&}lo "),
          "split line 1 mismatch:" << int(s1->Start) << int(s1->End) << QString::fromStdString(s1->Text.get()));
    CHECK(int(s2->Start) == 1700 && int(s2->End) == 2500 && QString::fromStdString(s2->Text.get()) == QStringLiteral("World"),
          "split line 2 mismatch:" << int(s2->Start) << int(s2->End) << QString::fromStdString(s2->Text.get()));
    CHECK(QString::fromStdString(grid->dialogueAt(3)->Text.get()) == QStringLiteral("Plain line without karaoke"),
          "non-karaoke line was unexpectedly altered");

    // Single-step Undo restores all 3 split lines back to the original 1 line.
    CHECK(undo->canUndo(), "split did not push an undo step");
    undo->undo();
    settle();
    CHECK(grid->lineCount() == 10 && !document->dirty(), "one undo did not restore karaoke split");
    CHECK(QString::fromStdString(grid->dialogueAt(0)->Text.get())
              == QStringLiteral("{\\b1\\k20}Hel{\\kf50\\c&H00FF00&}lo {\\ko80}World"),
          "undo did not restore original line text");

    // -------------------------------------------------------------------------
    // 3. Test Audio/Auto/Commit (dialogue boundary drag & karaoke boundary drag)
    // -------------------------------------------------------------------------
    CHECK(audio->openDummyAudio(), "cannot open dummy audio");
    settle();
    auto *waveform = visualItem(window->contentItem(), QStringLiteral("audioWaveform"));
    auto *autoCommitToggle = visualItem(window->contentItem(), QStringLiteral("audioAutoCommitToggle"));
    CHECK(waveform && autoCommitToggle, "missing audioWaveform or audioAutoCommitToggle");
    CHECK(!audio->autoCommit() && !autoCommitToggle->property("checked").toBool(),
          "Audio/Auto/Commit should default to false");

    // 3a. Manual mode (Auto/Commit = false): dragging dialogue boundary only previews until release.
    grid->selectSingle(1);
    audio->setSnapToKeyframes(false);
    audio->centerOnActiveLine();
    settle();
    const int origStart1 = int(grid->dialogueAt(1)->Start);
    const QPoint pStart1 = waveformPoint(waveform, origStart1, audio);
    const QPoint pMove1 = waveformPoint(waveform, origStart1 + 200, audio);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, pStart1);
    QTest::mouseMove(window, pMove1, 20);
    settle(20);
    CHECK(int(grid->dialogueAt(1)->Start) == origStart1 && !document->dirty(),
          "dialogue drag committed before mouseRelease when Auto/Commit=false");
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, pMove1);
    settle();
    CHECK(int(grid->dialogueAt(1)->Start) == origStart1 + 200 && document->dirty(),
          "dialogue drag did not commit on mouseRelease when Auto/Commit=false");
    undo->undo();
    settle();
    CHECK(int(grid->dialogueAt(1)->Start) == origStart1 && !document->dirty(), "undo failed");

    // 3b. Enable Auto/Commit via hotkey & verify toggle sync + config.json persistence.
    CHECK(hotkeys->dispatch(QStringLiteral("audio/opt/autocommit")), "audio/opt/autocommit dispatch failed");
    settle();
    CHECK(audio->autoCommit() && autoCommitToggle->property("checked").toBool(),
          "audioAutoCommitToggle did not sync with audio/opt/autocommit");
    CHECK(configValue(*prefs, "Audio/Auto/Commit").toBool(),
          "Audio/Auto/Commit=true did not persist to config.json");

    // Dialogue boundary drag with Auto/Commit = true: commits LIVE before mouseRelease!
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, pStart1);
    QTest::mouseMove(window, waveformPoint(waveform, origStart1 + 150, audio), 20);
    QTest::mouseMove(window, pMove1, 20);
    settle(20);
    CHECK(int(grid->dialogueAt(1)->Start) == origStart1 + 200 && document->dirty(),
          "dialogue drag did not auto-commit in real-time before mouseRelease");
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, pMove1);
    settle();
    CHECK(int(grid->dialogueAt(1)->Start) == origStart1 + 200, "unexpected final start after release");
    undo->undo();
    settle();
    CHECK(int(grid->dialogueAt(1)->Start) == origStart1 && !document->dirty(),
          "auto-commit dialogue drag did not coalesce into a single undo step");

    // 3c. Karaoke syllable boundary drag: Auto/Commit = true commits live, false stays pending until release.
    grid->selectSingle(0);
    settle();
    karaoke->setKaraokeMode(true);
    audio->centerOnActiveLine();
    settle();
    const QString origKaraText = QString::fromStdString(grid->dialogueAt(0)->Text.get());
    const QPoint kBoundary = waveformPoint(waveform, 1200, audio);
    const QPoint kMid = waveformPoint(waveform, 1280, audio);
    const QPoint kEnd = waveformPoint(waveform, 1350, audio);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, kBoundary);
    QTest::mouseMove(window, kMid, 20);
    QTest::mouseMove(window, kEnd, 20);
    settle(20);
    CHECK(document->dirty() && !karaoke->hasPendingTiming()
              && QString::fromStdString(grid->dialogueAt(0)->Text.get()).contains(QStringLiteral("\\k35")),
          "karaoke drag did not auto-commit in real-time:" << QString::fromStdString(grid->dialogueAt(0)->Text.get()));
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, kEnd);
    settle();
    undo->undo();
    settle();
    CHECK(QString::fromStdString(grid->dialogueAt(0)->Text.get()) == origKaraText && !document->dirty(),
          "auto-commit karaoke drag did not coalesce into a single undo step");

    // Toggle Auto/Commit OFF via UI toggle button and verify manual pending semantics return.
    const QPoint togglePt = autoCommitToggle->mapToScene(
        QPointF(autoCommitToggle->width() * 0.5, autoCommitToggle->height() * 0.5)).toPoint();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, togglePt);
    settle();
    CHECK(!audio->autoCommit() && !configValue(*prefs, "Audio/Auto/Commit").toBool(),
          "clicking audioAutoCommitToggle did not turn off Audio/Auto/Commit");

    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, kBoundary);
    QTest::mouseMove(window, kEnd, 20);
    settle(20);
    CHECK(!document->dirty() && karaoke->hasPendingTiming()
              && QString::fromStdString(grid->dialogueAt(0)->Text.get()) == origKaraText,
          "karaoke drag committed early after turning Auto/Commit off");
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, kEnd);
    settle();
    CHECK(document->dirty() && QString::fromStdString(grid->dialogueAt(0)->Text.get()).contains(QStringLiteral("\\k35")),
          "karaoke drag did not commit on release");
    undo->undo();
    settle();
    karaoke->setKaraokeMode(false);
    audio->closeAudio();
    settle();

    // -------------------------------------------------------------------------
    // 4. Test Kanji Timer (tool/time/kanji) full workflow + Undo + Screenshots
    // -------------------------------------------------------------------------
    const QPoint kanjiBtnPt = kanjiBtn->mapToScene(QPointF(kanjiBtn->width() * 0.5, kanjiBtn->height() * 0.5)).toPoint();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, kanjiBtnPt);
    settle(80);

    auto *kanjiDialog = window->findChild<QQuickWindow *>(QStringLiteral("kanjiTimerDialog"));
    CHECK(kanjiDialog && kanjiDialog->isVisible(), "KanjiTimerDialog did not open from toolbar button");
    auto *matchDisplay = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerMatchDisplay"));
    auto *startBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerStartButton"));
    auto *linkBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerLinkButton"));
    auto *unlinkBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerUnlinkButton"));
    auto *skipSrcBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerSkipSourceButton"));
    auto *skipDstBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerSkipDestButton"));
    auto *goBackBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerGoBackButton"));
    auto *acceptBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerAcceptButton"));
    auto *okBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerOkButton"));
    auto *cancelBtn = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerCancelButton"));
    auto *interpCheck = visualItem(kanjiDialog->contentItem(), QStringLiteral("kanjiTimerInterpolateCheck"));
    CHECK(matchDisplay && startBtn && linkBtn && unlinkBtn && skipSrcBtn && skipDstBtn
              && goBackBtn && acceptBtn && okBtn && cancelBtn && interpCheck,
          "missing KanjiTimerDialog controls");

    // Style validation checks.
    CHECK(!kanjiTimer->start() && kanjiTimer->statusMessage().contains(QStringLiteral("Select source")),
          "expected empty style validation error");
    kanjiTimer->setSourceStyle(QStringLiteral("Romaji"));
    kanjiTimer->setDestStyle(QStringLiteral("Romaji"));
    CHECK(!kanjiTimer->start() && kanjiTimer->statusMessage().contains(QStringLiteral("must be different")),
          "expected identical style validation error");

    // Toggle Interpolate off and back on, verifying config persistence.
    kanjiTimer->setInterpolate(false);
    CHECK(!configValue(*prefs, "Tool/Kanji Timer/Interpolation").toBool(), "Interpolation=false not persisted");
    kanjiTimer->setInterpolate(true);
    CHECK(configValue(*prefs, "Tool/Kanji Timer/Interpolation").toBool(), "Interpolation=true not persisted");

    // Start pairing Romaji -> Kanji with Interpolate=true and verify auto-matching!
    kanjiTimer->setDestStyle(QStringLiteral("Kanji"));
    CHECK(kanjiTimer->start() && kanjiTimer->activePair(), "KanjiTimer start failed");
    CHECK(kanjiTimer->currentSourceRow() == 2 && kanjiTimer->currentDestRow() == 3,
          "unexpected initial pair rows:" << kanjiTimer->currentSourceRow() << kanjiTimer->currentDestRow());
    CHECK(kanjiTimer->sourceSelLength() == 2 && kanjiTimer->selectedDestText() == QStringLiteral("愛"),
          "Interpolate=true did not auto-match ai -> 愛:"
              << kanjiTimer->sourceSelLength() << kanjiTimer->selectedDestText());
    settle();

    // Disable interpolation for deterministic manual grouping test on Pair 1:
    // Source: a(20) i(20) shi(30) te(20), Dest: 愛して
    kanjiTimer->setInterpolate(false);
    kanjiTimer->start();
    settle();
    kanjiDialog->requestActivate();
    matchDisplay->forceActiveFocus();
    settle();
    CHECK(kanjiTimer->sourceSelLength() == 1 && kanjiTimer->selectedDestText() == QStringLiteral("愛"),
          "unexpected initial manual selection:" << kanjiTimer->sourceSelLength() << kanjiTimer->selectedDestText());

    // Keyboard: Up increases source selection (a + i = 2 syllables), Right/Left adjusts dest.
    QTest::keyClick(kanjiDialog, Qt::Key_Up);
    QTest::keyClick(kanjiDialog, Qt::Key_Right);
    CHECK(kanjiTimer->sourceSelLength() == 2 && kanjiTimer->selectedDestText() == QStringLiteral("愛し"),
          "Up/Right failed:" << kanjiTimer->sourceSelLength() << kanjiTimer->selectedDestText());
    QTest::keyClick(kanjiDialog, Qt::Key_Left);
    CHECK(kanjiTimer->selectedDestText() == QStringLiteral("愛"), "Left failed");

    // Enter links (ai -> 愛), then Backspace unlinks back to (ai -> 愛).
    QTest::keyClick(kanjiDialog, Qt::Key_Return);
    CHECK(kanjiTimer->matchedGroups().size() == 1 && kanjiTimer->remainingSourceCount() == 2,
          "Enter link failed");
    // Premature Accept must be blocked with message.
    CHECK(!kanjiTimer->acceptLine() && kanjiTimer->statusMessage().contains(QStringLiteral("Group all")),
          "expected incomplete source validation");
    QTest::keyClick(kanjiDialog, Qt::Key_Backspace);
    CHECK(kanjiTimer->matchedGroups().isEmpty() && kanjiTimer->sourceSelLength() == 2
              && kanjiTimer->selectedDestText() == QStringLiteral("愛"),
          "Backspace unlink failed");

    // Complete Pair 1: (ai -> 愛), (shi -> し), (te -> て), then Enter accepts!
    QTest::keyClick(kanjiDialog, Qt::Key_Return);
    QTest::keyClick(kanjiDialog, Qt::Key_Return);
    QTest::keyClick(kanjiDialog, Qt::Key_Return);
    CHECK(kanjiTimer->remainingSourceCount() == 0 && kanjiTimer->remainingDestCount() == 0,
          "all syllables/chars should be matched");
    QTest::keyClick(kanjiDialog, Qt::Key_Return);
    CHECK(kanjiTimer->queuedLineCount() == 1, "Enter at end of pair did not accept line");

    // Go Back restores Pair 1 and pops queued line, then re-accept.
    CHECK(kanjiTimer->goBack() && kanjiTimer->queuedLineCount() == 0 && kanjiTimer->currentSourceRow() == 2,
          "goBack failed");
    kanjiTimer->increaseSourceMatch();
    kanjiTimer->link();
    kanjiTimer->link();
    kanjiTimer->link();
    CHECK(kanjiTimer->acceptLine() && kanjiTimer->queuedLineCount() == 1, "re-accept Pair 1 failed");

    // Now on (row 4: mu/da) vs (row 6: スキップ). Skip Source -> (row 5: ka/ze), Skip Dest -> (row 7: 風).
    CHECK(kanjiTimer->currentSourceRow() == 4 && kanjiTimer->currentDestRow() == 6,
          "unexpected rows after Pair 1:" << kanjiTimer->currentSourceRow() << kanjiTimer->currentDestRow());
    kanjiTimer->skipSource();
    kanjiTimer->skipDest();
    CHECK(kanjiTimer->currentSourceRow() == 5 && kanjiTimer->currentDestRow() == 7,
          "skipSource/skipDest failed:" << kanjiTimer->currentSourceRow() << kanjiTimer->currentDestRow());

    // Group ka + ze (\kf25 + \kf35 = \kf60) -> 風.
    kanjiTimer->increaseSourceMatch();
    kanjiTimer->link();
    CHECK(kanjiTimer->acceptLine() && kanjiTimer->queuedLineCount() == 2, "Pair 2 accept failed");

    // Now on (row 8: \ko15 to + \ko25 ki) vs (row 9: 時). Group partially for screenshots first!
    kanjiTimer->setInterpolate(true);
    kanjiTimer->increaseSourceMatch();
    settle();

    // Capture 4 screenshots of KanjiTimerDialog (EN/zh_CN x Light/Dark) & audit layout/contrast.
    const QString shotDir = qEnvironmentVariable("AEGISUB_STAGE37_SCREENSHOTS");
    if (!shotDir.isEmpty())
        CHECK(QDir().mkpath(shotDir), "cannot create stage37 screenshot dir");

    // Set up Pair 1 with matched [ai -> 愛], active [shi -> し], remaining [te -> て] for visual inspection.
    kanjiTimer->setInterpolate(false);
    CHECK(kanjiTimer->start(), "restart for screenshots failed");
    kanjiTimer->increaseSourceMatch();
    kanjiTimer->link();
    settle(60);

    for (const QString &lang : {QStringLiteral("en_US"), QStringLiteral("zh_CN")}) {
        CHECK(i18n->setLanguage(lang), "cannot set language:" << lang);
        for (bool dark : {false, true}) {
            theme->setDarkMode(dark);
            settle(120);
            CHECK(checkNoOverflowOrTruncation(kanjiDialog->contentItem(), lang + (dark ? "-dark" : "-light")),
                  "layout overflow or text truncation in KanjiTimerDialog");
            const double textContrast = contrastRatio(theme->onSurface(), theme->surface());
            const double hiContrast = contrastRatio(theme->onPrimaryContainer(), theme->primaryContainer());
            CHECK(textContrast >= 4.5 && hiContrast >= 4.5,
                  "insufficient contrast in KanjiTimerDialog:" << textContrast << hiContrast);
            if (!shotDir.isEmpty()) {
                const QString fname = QStringLiteral("kanji-timer-%1-%2.png")
                    .arg(lang, dark ? QStringLiteral("dark") : QStringLiteral("light"));
                CHECK(kanjiDialog->grabWindow().save(QDir(shotDir).filePath(fname)),
                      "failed saving screenshot:" << fname);
            }
        }
    }
    CHECK(i18n->setLanguage(QStringLiteral("en_US")), "cannot reset language");

    // Verify Cancel discards without modifying document.
    const QPoint cancelPt = cancelBtn->mapToScene(QPointF(cancelBtn->width() * 0.5, cancelBtn->height() * 0.5)).toPoint();
    QTest::mouseClick(kanjiDialog, Qt::LeftButton, Qt::NoModifier, cancelPt);
    settle();
    CHECK(!kanjiDialog->isVisible() && !document->dirty(), "Cancel modified document or kept dialog open");

    // Re-open, run full 3-pair alignment (\k, \kf, \ko), click OK -> single batch commit + single Undo!
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, kanjiBtnPt);
    settle(80);
    CHECK(kanjiDialog->isVisible(), "KanjiTimerDialog did not reopen");
    kanjiTimer->setInterpolate(false);
    kanjiTimer->setSourceStyle(QStringLiteral("Romaji"));
    kanjiTimer->setDestStyle(QStringLiteral("Kanji"));
    CHECK(kanjiTimer->start(), "restart failed");
    // Pair 1 (\k)
    kanjiTimer->increaseSourceMatch();
    kanjiTimer->link();
    kanjiTimer->link();
    kanjiTimer->link();
    CHECK(kanjiTimer->acceptLine(), "batch Pair 1 failed");
    // Skip row 4 and row 6 -> Pair 2 (\kf)
    kanjiTimer->skipSource();
    kanjiTimer->skipDest();
    kanjiTimer->increaseSourceMatch();
    kanjiTimer->link();
    CHECK(kanjiTimer->acceptLine(), "batch Pair 2 failed");
    // Pair 3 (\ko)
    kanjiTimer->increaseSourceMatch();
    kanjiTimer->link();
    CHECK(kanjiTimer->acceptLine() && kanjiTimer->queuedLineCount() == 3, "batch Pair 3 failed");

    const QPoint okPt = okBtn->mapToScene(QPointF(okBtn->width() * 0.5, okBtn->height() * 0.5)).toPoint();
    QTest::mouseClick(kanjiDialog, Qt::LeftButton, Qt::NoModifier, okPt);
    settle();
    CHECK(!kanjiDialog->isVisible() && document->dirty() && undo->canUndo(),
          "OK did not close and commit KanjiTimer batch");
    CHECK(QString::fromStdString(grid->dialogueAt(3)->Text.get()) == QStringLiteral("{\\k40}愛{\\k30}し{\\k20}て")
              && QString::fromStdString(grid->dialogueAt(3)->Style.get()) == QStringLiteral("Kanji"),
          "Pair 1 output mismatch:" << QString::fromStdString(grid->dialogueAt(3)->Text.get()));
    CHECK(QString::fromStdString(grid->dialogueAt(7)->Text.get()) == QStringLiteral("{\\kf60}風")
              && QString::fromStdString(grid->dialogueAt(7)->Style.get()) == QStringLiteral("Kanji"),
          "Pair 2 \\kf output mismatch:" << QString::fromStdString(grid->dialogueAt(7)->Text.get()));
    CHECK(QString::fromStdString(grid->dialogueAt(9)->Text.get()) == QStringLiteral("{\\ko40}時")
              && QString::fromStdString(grid->dialogueAt(9)->Style.get()) == QStringLiteral("Kanji"),
          "Pair 3 \\ko output mismatch:" << QString::fromStdString(grid->dialogueAt(9)->Text.get()));

    // Single Undo reverts ALL 3 lines at once!
    undo->undo();
    settle();
    CHECK(!document->dirty()
              && QString::fromStdString(grid->dialogueAt(3)->Text.get()) == QStringLiteral("愛して")
              && QString::fromStdString(grid->dialogueAt(7)->Text.get()) == QStringLiteral("風")
              && QString::fromStdString(grid->dialogueAt(9)->Text.get()) == QStringLiteral("時"),
          "single undo did not revert all KanjiTimer lines");

    // -------------------------------------------------------------------------
    // 5. Test Audio/Next Line on Commit (audio/commit, /next, /stay, /autonext)
    // -------------------------------------------------------------------------
    auto *editBox = qobject_cast<EditBoxViewModel *>(vm("editBoxVM"));
    auto *video = qobject_cast<VideoViewModel *>(vm("videoVM"));
    CHECK(editBox && video, "missing editBoxVM or videoVM");

    QFile skipNextSvg(QStringLiteral(":/icons/skip_next.svg"));
    CHECK(skipNextSvg.open(QIODevice::ReadOnly) && skipNextSvg.readAll().contains("<svg"),
          "missing qrc:/icons/skip_next.svg");

    const QString commitAssPath = tempDir.filePath(QStringLiteral("stage37-commit.ass"));
    const QByteArray commitAssContent =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,First line\n"
        "Dialogue: 0,0:00:03.00,0:00:04.50,Default,,0,0,0,,Second line\n"
        "Dialogue: 0,0:00:00.00,0:00:00.00,Default,,0,0,0,,Untimed third line\n";
    CHECK(writeBytes(commitAssPath, commitAssContent), "cannot write stage37-commit.ass");
    CHECK(document->openLocalPath(commitAssPath), "cannot open stage37-commit.ass");
    CHECK(audio->openDummyAudio(), "cannot open dummy audio for commit/next test");
    CHECK(video->openDummyVideo(320, 180, 25, 300), "cannot open dummy video for commit/next test");
    CHECK(prefs->setOption(QStringLiteral("Video/Subtitle Sync"), true)
              && prefs->setOption(QStringLiteral("Audio/Medusa Timing Hotkeys"), true),
          "cannot enable subtitle sync / medusa hotkeys");
    settle(80);

    auto *autoNextToggle = visualItem(window->contentItem(), QStringLiteral("audioAutoNextToggle"));
    auto *transportStrip = visualItem(window->contentItem(), QStringLiteral("audioTransportStrip"));
    waveform = visualItem(window->contentItem(), QStringLiteral("audioWaveform"));
    CHECK(autoNextToggle && transportStrip && waveform,
          "missing audioAutoNextToggle, audioTransportStrip, or audioWaveform");
    CHECK(audio->nextLineOnCommit() && autoNextToggle->property("checked").toBool(),
          "Audio/Next Line on Commit should default to true");
    CHECK(checkNoOverflowOrTruncation(transportStrip, QStringLiteral("audioTransportStrip")),
          "audioTransportStrip overflow or truncation with audioAutoNextToggle");

    // 5a. Default Next Line on Commit = true: drag waveform to edit row 0, press G -> commits & jumps to row 1.
    const int defaultDuration = prefs->option(QStringLiteral("Timing/Default Duration")).toInt();
    grid->selectSingle(0);
    audio->setSnapToKeyframes(false);
    audio->centerOnActiveLine();
    settle();
    const QPoint cPress0 = waveformPoint(waveform, 1000, audio);
    const QPoint cMove0 = waveformPoint(waveform, 1200, audio);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, cPress0);
    QTest::mouseMove(window, cMove0, 20);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, cMove0);
    settle();
    CHECK(int(grid->dialogueAt(0)->Start) == 1200 && int(grid->dialogueAt(0)->End) == 2000,
          "row 0 drag timing mismatch:" << int(grid->dialogueAt(0)->Start) << int(grid->dialogueAt(0)->End));

    window->requestActivate();
    waveform->forceActiveFocus();
    settle();
    QTest::keyClick(window, Qt::Key_G);
    settle(60);
    CHECK(grid->activeRow() == 1, "G (audio/commit) did not advance to row 1:" << grid->activeRow());
    CHECK(editBox->text() == QStringLiteral("Second line")
              && editBox->startTime() == QStringLiteral("0:00:03.00")
              && editBox->endTime() == QStringLiteral("0:00:04.50"),
          "EditBox did not refresh to row 1:" << editBox->text() << editBox->startTime() << editBox->endTime());
    CHECK(audio->activeStartMs() == 3000 && audio->activeEndMs() == 4500 && audio->playbackTimeMs() == 3000,
          "Audio selection/playhead did not sync to row 1:" << audio->activeStartMs() << audio->activeEndMs());
    CHECK(video->currentFrame() == video->frameAtTimeMs(3000, false),
          "Video frame did not sync to row 1:" << video->currentFrame() << video->frameAtTimeMs(3000, false));
    undo->undo();
    settle();
    CHECK(int(grid->dialogueAt(0)->Start) == 1000 && !document->dirty(),
          "audio/commit produced extra undo steps or failed single-step undo");

    // 5b. KP_Enter (Always context) from EditBox advances onto untimed row 2 (End == 0),
    //     priming selection without dirtying AssFile; second G commits row 2 and creates row 3 at EOF!
    grid->selectSingle(1);
    settle();
    auto *editBody = visualItem(window->contentItem(), QStringLiteral("editBoxTextArea"));
    CHECK(editBody, "missing editBoxTextArea");
    editBody->forceActiveFocus();
    settle();
    QTest::keyClick(window, Qt::Key_Enter, Qt::KeypadModifier);
    settle(60);
    CHECK(grid->activeRow() == 2, "KP_Enter did not advance to untimed row 2:" << grid->activeRow());
    CHECK(editBox->text() == QStringLiteral("Untimed third line"),
          "EditBox did not refresh to row 2:" << editBox->text());
    CHECK(int(grid->dialogueAt(2)->End) == 0 && !document->dirty(),
          "advancing onto untimed row 2 unexpectedly dirtied AssFile");
    CHECK(audio->activeStartMs() == 4500 && audio->activeEndMs() == 4500 + defaultDuration,
          "untimed row 2 audio selection not primed:" << audio->activeStartMs() << audio->activeEndMs());

    // Now on last row (row 2), commit with G -> writes row 2 times and creates row 3!
    waveform->forceActiveFocus();
    settle();
    QTest::keyClick(window, Qt::Key_G);
    settle(60);
    CHECK(int(grid->dialogueAt(2)->Start) == 4500
              && int(grid->dialogueAt(2)->End) == 4500 + defaultDuration,
          "row 2 primed timing was not committed on G:"
              << int(grid->dialogueAt(2)->Start) << int(grid->dialogueAt(2)->End));
    CHECK(grid->lineCount() == 4 && grid->activeRow() == 3,
          "audio/commit on last line did not create & select row 3:" << grid->lineCount() << grid->activeRow());
    CHECK(int(grid->dialogueAt(3)->Start) == 4500 + defaultDuration
              && int(grid->dialogueAt(3)->End) == 4500 + defaultDuration * 2
              && QString::fromStdString(grid->dialogueAt(3)->Text.get()).isEmpty(),
          "newly created row 3 timing/text mismatch:"
              << int(grid->dialogueAt(3)->Start) << int(grid->dialogueAt(3)->End));
    CHECK(editBox->text().isEmpty()
              && audio->activeStartMs() == 4500 + defaultDuration
              && audio->activeEndMs() == 4500 + defaultDuration * 2
              && video->currentFrame() == video->frameAtTimeMs(4500 + defaultDuration, false),
          "Grid/EditBox/Audio/Video did not sync to new last line");
    undo->undo();
    settle();
    CHECK(grid->lineCount() == 3, "first undo did not revert last-line insertion");
    undo->undo();
    settle();
    CHECK(int(grid->dialogueAt(2)->End) == 0 && !document->dirty(),
          "second undo did not revert row 2 timing commit cleanly");

    // 5c. audio/commit/stay stays on current line even when Next Line on Commit = true.
    grid->selectSingle(0);
    settle();
    CHECK(hotkeys->dispatch(QStringLiteral("audio/commit/stay")), "audio/commit/stay dispatch failed");
    settle();
    CHECK(grid->activeRow() == 0, "audio/commit/stay unexpectedly moved activeRow:" << grid->activeRow());

    // 5d. Toggle Audio/Next Line on Commit OFF via UI button -> persists to config.json; G stays on row 0.
    const QPoint autoNextPt = autoNextToggle->mapToScene(
        QPointF(autoNextToggle->width() * 0.5, autoNextToggle->height() * 0.5)).toPoint();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, autoNextPt);
    settle();
    CHECK(!audio->nextLineOnCommit() && !autoNextToggle->property("checked").toBool()
              && !configValue(*prefs, "Audio/Next Line on Commit").toBool(),
          "clicking audioAutoNextToggle did not persist Audio/Next Line on Commit = false");

    grid->selectSingle(0);
    audio->centerOnActiveLine();
    settle();
    const QPoint cPress1 = waveformPoint(waveform, 1000, audio);
    const QPoint cMove1 = waveformPoint(waveform, 1300, audio);
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, cPress1);
    QTest::mouseMove(window, cMove1, 20);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, cMove1);
    settle();
    waveform->forceActiveFocus();
    settle();
    QTest::keyClick(window, Qt::Key_G);
    settle(60);
    CHECK(int(grid->dialogueAt(0)->Start) == 1300 && grid->activeRow() == 0,
          "audio/commit did not stay on row 0 when Audio/Next Line on Commit = false");
    undo->undo();
    settle();

    // audio/commit/next still advances even when Audio/Next Line on Commit = false.
    CHECK(hotkeys->dispatch(QStringLiteral("audio/commit/next")), "audio/commit/next dispatch failed");
    settle();
    CHECK(grid->activeRow() == 1, "audio/commit/next did not advance while auto-next was off");

    // Re-enable via audio/opt/autonext hotkey and verify config.json persistence.
    CHECK(hotkeys->dispatch(QStringLiteral("audio/opt/autonext")), "audio/opt/autonext dispatch failed");
    settle();
    CHECK(audio->nextLineOnCommit() && autoNextToggle->property("checked").toBool()
              && configValue(*prefs, "Audio/Next Line on Commit").toBool(),
          "audio/opt/autonext did not restore Audio/Next Line on Commit = true");

    CHECK(prefs->setOption(QStringLiteral("Audio/Medusa Timing Hotkeys"), false),
          "cannot restore Audio/Medusa Timing Hotkeys");
    video->closeVideo();
    audio->closeAudio();
    settle();

    // -------------------------------------------------------------------------
    // 6. Stage 39B: Selecting an untimed line (Start=0, End=0) must NOT jump
    //    the audio viewport or reset playhead back to 0:00, while timed lines
    //    still auto-scroll into view as before.
    // -------------------------------------------------------------------------
    const QString scrollWavPath = tempDir.filePath(QStringLiteral("stage37-65s.wav"));
    const QString scrollAssPath = tempDir.filePath(QStringLiteral("stage37-untimed-scroll.ass"));
    const QByteArray scrollAssContent =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:05.00,0:00:07.00,Default,,0,0,0,,Timed early line\n"
        "Dialogue: 0,0:00:00.00,0:00:00.00,Default,,0,0,0,,Untimed line\n"
        "Dialogue: 0,0:00:50.00,0:00:52.00,Default,,0,0,0,,Timed 50s line\n"
        "Dialogue: 0,0:00:00.00,0:00:00.00,Default,,0,0,0,,Second untimed line\n";
    CHECK(writeSilenceWav(scrollWavPath, 65) && writeBytes(scrollAssPath, scrollAssContent),
          "cannot write Stage 39B scroll fixtures");
    CHECK(document->openLocalPath(scrollAssPath), "cannot open stage37-untimed-scroll.ass");
    CHECK(audio->openLocalPath(scrollWavPath), "cannot open 65s wav:" << audio->lastError());
    settle(80);
    CHECK(audio->durationMs() >= 60000, "unexpected wav duration:" << audio->durationMs());

    // Scroll timeline to 30s with followPlayhead enabled, then select untimed row 1.
    const bool origFollowPlayhead = audio->followPlayhead();
    audio->setFollowPlayhead(true);
    settle();
    CHECK(audio->followPlayhead(), "expected followPlayhead true after enabling");
    audio->scrollByMs(30000 - audio->viewStartMs());
    settle();
    const int midViewStart = audio->viewStartMs();
    const int playheadBeforeUntimed = audio->playbackTimeMs();
    CHECK(midViewStart >= 25000 && midViewStart <= 35000,
          "failed to scroll audio viewport to ~30s:" << midViewStart);

    grid->selectSingle(1);
    settle();
    CHECK(audio->activeStartMs() == 0 && audio->activeEndMs() == 0,
          "expected untimed row 1 active range 0..0:" << audio->activeStartMs() << audio->activeEndMs());
    CHECK(audio->viewStartMs() == midViewStart,
          "selecting untimed line jumped audio viewport from" << midViewStart << "to" << audio->viewStartMs());
    CHECK(audio->playbackTimeMs() == playheadBeforeUntimed,
          "selecting untimed line unexpectedly reset playhead:" << audio->playbackTimeMs());

    // Selecting a timed line at 50s must auto-scroll the viewport into view.
    grid->selectSingle(2);
    settle();
    const int lateViewStart = audio->viewStartMs();
    CHECK(lateViewStart != midViewStart
              && 50000 >= lateViewStart
              && 52000 <= lateViewStart + audio->visibleMs(),
          "timed 50s line did not auto-scroll into view:" << lateViewStart << audio->visibleMs());
    CHECK(audio->playbackTimeMs() == 50000,
          "timed 50s line did not park playhead at 50000:" << audio->playbackTimeMs());

    // Selecting another untimed line from ~50s (with followPlayhead disabled) must keep the viewport around 50s.
    audio->setFollowPlayhead(false);
    settle();
    grid->selectSingle(3);
    settle();
    CHECK(audio->viewStartMs() == lateViewStart,
          "selecting second untimed line jumped viewport from" << lateViewStart << "to" << audio->viewStartMs());

    // Selecting timed row 0 (5s..7s) still auto-scrolls back to that range.
    grid->selectSingle(0);
    settle();
    CHECK(5000 >= audio->viewStartMs() && 7000 <= audio->viewStartMs() + audio->visibleMs(),
          "timed 5s line did not auto-scroll into view:" << audio->viewStartMs() << audio->visibleMs());

    audio->setFollowPlayhead(origFollowPlayhead);
    audio->closeAudio();
    settle();

    qInfo() << "Stage 37 integration test passed";
    return 0;
}
