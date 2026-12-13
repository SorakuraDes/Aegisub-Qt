#include "ass_dialogue.h"
#include "audio_waveform_item.h"
#include "automation/automation_vm.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/paste_over_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/shift_times_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/undo_manager.h"
#include "viewmodels/video_vm.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMetaObject>
#include <QNativeGestureEvent>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QWheelEvent>

#include <cmath>

namespace {

#define CHECK(cond, ...)                                                              \
    do {                                                                              \
        if (!(cond)) {                                                                \
            qCritical() << "[stage43]" << __LINE__ << ":" << #cond << __VA_ARGS__;    \
            return 1;                                                                 \
        }                                                                             \
    } while (false)

template <class T>
T *contextObject(QQmlApplicationEngine &engine, const char *name) {
    return qobject_cast<T *>(engine.rootContext()->contextProperty(QString::fromLatin1(name)).value<QObject *>());
}

bool writeTextFile(const QString &path, const QByteArray &content) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(content) == content.size();
}

QStringList snapshotEntries(SubtitleGridModel *grid) {
    QStringList out;
    for (int i = 0; i < grid->lineCount(); ++i) {
        if (const auto *d = grid->dialogueAt(i))
            out.append(QString::fromStdString(d->GetEntryData()));
    }
    return out;
}

int findMacroId(const QVariantList &menu, const QString &name) {
    for (const auto &item : menu) {
        const auto map = item.toMap();
        if (map.value(QStringLiteral("title")).toString() == name && map.value(QStringLiteral("id")).toInt() > 0)
            return map.value(QStringLiteral("id")).toInt();
        if (map.contains(QStringLiteral("children"))) {
            const int nested = findMacroId(map.value(QStringLiteral("children")).toList(), name);
            if (nested >= 0)
                return nested;
        }
    }
    return -1;
}

QQuickItem *visualChild(QQuickItem *item, const QString &name) {
    if (!item)
        return nullptr;
    if (item->objectName() == name)
        return item;
    for (auto *child : item->childItems()) {
        if (auto *found = visualChild(child, name))
            return found;
    }
    return nullptr;
}

QQuickItem *firstVisibleChildWithPrefix(QQuickItem *item, const QString &prefix, QQuickItem *viewport) {
    if (!item || !item->isVisible())
        return nullptr;
    if (item->objectName().startsWith(prefix) && item->width() > 0 && item->height() > 0) {
        const QPointF p = item->mapToItem(viewport, QPointF(0, 0));
        if (p.y() >= 0 && p.y() + item->height() <= viewport->height())
            return item;
    }
    for (auto *child : item->childItems()) {
        if (auto *found = firstVisibleChildWithPrefix(child, prefix, viewport))
            return found;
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

void sendWheelToWindow(QQuickWindow *window, QQuickItem *item, QPoint pixelDelta, QPoint angleDelta,
                       Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    const QPointF center(item->width() * 0.5, item->height() * 0.5);
    const QPointF scenePos = item->mapToScene(center);
    const QPointF globalPos = window->mapToGlobal(scenePos.toPoint());
    QWheelEvent ev(scenePos, globalPos, pixelDelta, angleDelta, Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(window, &ev);
    QCoreApplication::processEvents();
}

void sendWheelDirect(QQuickWindow *window, QQuickItem *item, QPoint pixelDelta, QPoint angleDelta,
                     Qt::KeyboardModifiers modifiers = Qt::NoModifier,
                     QPointF localPos = QPointF(-1.0, -1.0)) {
    const QPointF pos = (localPos.x() >= 0.0 && localPos.y() >= 0.0)
        ? localPos : QPointF(item->width() * 0.5, item->height() * 0.5);
    const QPointF globalPos = window->mapToGlobal(item->mapToScene(pos).toPoint());
    QWheelEvent ev(pos, globalPos, pixelDelta, angleDelta, Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(item, &ev);
    QCoreApplication::processEvents();
}

void sendNativeZoom(QQuickWindow *window, QQuickItem *item, Qt::NativeGestureType type,
                    QPointF localPos, double value) {
    const QPointF scenePos = item->mapToScene(localPos);
    const QPointF globalPos = window->mapToGlobal(scenePos.toPoint());
    QNativeGestureEvent ev(type, QPointingDevice::primaryPointingDevice(), 2,
                           localPos, scenePos, globalPos, value, QPointF());
    QCoreApplication::sendEvent(item, &ev);
    QCoreApplication::processEvents();
}

} // namespace

int runStage43IntegrationTest(QQmlApplicationEngine &engine) {
    auto *document = contextObject<DocumentViewModel>(engine, "documentVM");
    auto *grid = contextObject<SubtitleGridModel>(engine, "gridModel");
    auto *undo = contextObject<UndoManager>(engine, "undoVM");
    auto *pasteOver = contextObject<PasteOverViewModel>(engine, "pasteOverVM");
    auto *video = contextObject<VideoViewModel>(engine, "videoVM");
    auto *audio = contextObject<AudioViewModel>(engine, "audioVM");
    auto *hotkeys = contextObject<HotkeyViewModel>(engine, "hotkeyVM");
    auto *prefs = contextObject<PreferencesViewModel>(engine, "preferencesVM");
    auto *automation = contextObject<aegisub_qt::automation::AutomationViewModel>(engine, "automationVM");
    auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    CHECK(document && grid && undo && pasteOver && video && audio && hotkeys && prefs && automation && mainWindow,
          "missing required VMs or mainWindow");
    CHECK(prefs->setOption(QStringLiteral("App/Auto/Load Linked Files"), 0), "cannot disable linked-file prompt");

    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "cannot create temp dir");

    // -------------------------------------------------------------------------
    // Task 1: Paste Over with multi-selection containing the copied source row(s)
    // -------------------------------------------------------------------------
    const QString pasteAssPath = tempDir.filePath(QStringLiteral("paste_over.ass"));
    const QByteArray pasteAss =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 1280\n"
        "PlayResY: 720\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:01.00,0:00:02.00,StyleA,Actor1,10,10,10,EffA,LineOne\n"
        "Dialogue: 1,0:00:03.00,0:00:04.00,StyleB,Actor2,20,20,20,EffB,LineTwo\n"
        "Comment: 2,0:00:05.00,0:00:06.00,StyleC,Actor3,30,30,30,EffC,LineThree\n"
        "Dialogue: 3,0:00:07.00,0:00:08.00,StyleD,Actor4,40,40,40,EffD,LineFour\n";
    CHECK(writeTextFile(pasteAssPath, pasteAss), "cannot write paste_over.ass");
    CHECK(document->openFile(QUrl::fromLocalFile(pasteAssPath)), "cannot open paste_over.ass");
    CHECK(grid->lineCount() == 4, "expected 4 lines, got" << grid->lineCount());
    const QStringList baseline = snapshotEntries(grid);

    // Case 1A: Copy row 1 (line 2), select rows {0, 1, 2}, Paste Over partial fields
    // (Start Time=2, Style=4, Effect=9, Text=10).
    grid->selectSingle(1);
    grid->copySelectedRows();
    grid->selectSingle(0);
    grid->toggleSelect(1);
    grid->toggleSelect(2);
    CHECK(pasteOver->prepare(), "pasteOver prepare failed for 1-to-3 selection");
    pasteOver->selectNone();
    pasteOver->setField(2, true);  // Start Time
    pasteOver->setField(4, true);  // Style
    pasteOver->setField(9, true);  // Effect
    pasteOver->setField(10, true); // Text
    CHECK(pasteOver->accept(), "pasteOver accept failed for 1-to-3 selection");

    for (int row : {0, 1, 2}) {
        const auto *d = grid->dialogueAt(row);
        CHECK(d != nullptr, "null dialogue at row" << row);
        CHECK(static_cast<int>(d->Start) == 3000, "row" << row << "Start mismatch:" << static_cast<int>(d->Start));
        CHECK(d->Style == "StyleB", "row" << row << "Style mismatch:" << QString::fromStdString(d->Style));
        CHECK(d->Effect == "EffB", "row" << row << "Effect mismatch:" << QString::fromStdString(d->Effect));
        CHECK(d->Text == "LineTwo", "row" << row << "Text mismatch:" << QString::fromStdString(d->Text));
    }
    // Unchecked fields & unselected row 3 must remain intact.
    CHECK(!grid->dialogueAt(0)->Comment && static_cast<int>(grid->dialogueAt(0)->End) == 2000 && grid->dialogueAt(0)->Actor == "Actor1",
          "row 0 unchecked fields altered");
    CHECK(grid->dialogueAt(2)->Comment && static_cast<int>(grid->dialogueAt(2)->End) == 6000 && grid->dialogueAt(2)->Actor == "Actor3",
          "row 2 unchecked fields altered");
    CHECK(QString::fromStdString(grid->dialogueAt(3)->GetEntryData()) == baseline[3],
          "unselected row 3 altered");

    // Single-step undo must restore exact baseline.
    CHECK(undo->canUndo(), "undo not available after 1-to-3 paste over");
    undo->undo();
    CHECK(snapshotEntries(grid) == baseline && !undo->canUndo(), "single-step undo did not restore 1-to-3 paste over");

    // Case 1B: Copy rows 0 & 1 (lines 1 & 2), select rows {0, 1, 2, 3}, Paste Over Effect & Text.
    grid->selectSingle(0);
    grid->toggleSelect(1);
    grid->copySelectedRows();
    grid->selectSingle(0);
    grid->toggleSelect(1);
    grid->toggleSelect(2);
    grid->toggleSelect(3);
    CHECK(pasteOver->prepare(), "pasteOver prepare failed for 2-to-4 selection");
    pasteOver->selectNone();
    pasteOver->setField(9, true);  // Effect
    pasteOver->setField(10, true); // Text
    CHECK(pasteOver->accept(), "pasteOver accept failed for 2-to-4 selection");

    CHECK(grid->dialogueAt(0)->Effect == "EffA" && grid->dialogueAt(0)->Text == "LineOne", "row 0 2-to-4 paste mismatch");
    CHECK(grid->dialogueAt(1)->Effect == "EffB" && grid->dialogueAt(1)->Text == "LineTwo", "row 1 2-to-4 paste mismatch");
    CHECK(grid->dialogueAt(2)->Effect == "EffA" && grid->dialogueAt(2)->Text == "LineOne", "row 2 2-to-4 paste mismatch");
    CHECK(grid->dialogueAt(3)->Effect == "EffB" && grid->dialogueAt(3)->Text == "LineTwo", "row 3 2-to-4 paste mismatch");
    // Unchecked fields remain intact.
    CHECK(grid->dialogueAt(2)->Comment && static_cast<int>(grid->dialogueAt(2)->Start) == 5000, "row 2 unchecked fields altered");
    CHECK(!grid->dialogueAt(3)->Comment && static_cast<int>(grid->dialogueAt(3)->Start) == 7000, "row 3 unchecked fields altered");

    CHECK(undo->canUndo(), "undo not available after 2-to-4 paste over");
    undo->undo();
    CHECK(snapshotEntries(grid) == baseline && !undo->canUndo(), "single-step undo did not restore 2-to-4 paste over");

    // -------------------------------------------------------------------------
    // Task 2: Snap to Keyframes Automation 4 Lua plugin
    // -------------------------------------------------------------------------
    automation->reloadAutoload();
    const int snapMacroId = findMacroId(automation->menu(), QStringLiteral("Snap to Keyframes"));
    CHECK(snapMacroId >= 0, "Snap to Keyframes macro was not autoloaded");

    const QString snapAssPath = tempDir.filePath(QStringLiteral("snap_kf.ass"));
    const QByteArray snapAss =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 1280\n"
        "PlayResY: 720\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
        "Dialogue: 0,0:00:00.85,0:00:02.13,Default,,0,0,0,,WithinBothSelected\n"
        "Dialogue: 0,0:00:00.88,0:00:02.10,Default,,0,0,0,,WithinBothUnselected\n"
        "Dialogue: 0,0:00:00.78,0:00:02.14,Default,,0,0,0,,BoundaryStartOutsideEnd\n"
        "Dialogue: 0,0:00:02.50,0:00:03.50,Default,,0,0,0,,OutsideBoth\n"
        "Comment: 0,0:00:03.90,0:00:06.10,Default,,0,0,0,,CommentWithin\n"
        "Dialogue: 0,0:00:03.90,0:00:04.03,Default,,0,0,0,,ShortStraddleProtection\n";
    CHECK(writeTextFile(snapAssPath, snapAss), "cannot write snap_kf.ass");
    CHECK(document->openFile(QUrl::fromLocalFile(snapAssPath)), "cannot open snap_kf.ass");
    CHECK(grid->lineCount() == 6, "expected 6 lines, got" << grid->lineCount());
    const QStringList snapBaseline = snapshotEntries(grid);

    QSignalSpy dialogSpy(automation, &aegisub_qt::automation::AutomationViewModel::dialogRequested);
    QSignalSpy finishSpy(automation, &aegisub_qt::automation::AutomationViewModel::operationFinished);
    QSignalSpy errorSpy(automation, &aegisub_qt::automation::AutomationViewModel::executionError);

    // Case 2A: No keyframes loaded (with row 0 selected) -> friendly notice dialog, no edits.
    video->closeVideo();
    video->closeKeyframesFile();
    video->closeTimecodesFile();
    CHECK(automation->runMacro(snapMacroId), "failed to start Snap to Keyframes without keyframes");
    CHECK(QTest::qWaitFor([&] { return dialogSpy.count() >= 1; }, 5000), "missing no-keyframes notice dialog");
    const auto noticeReq = dialogSpy.takeFirst().at(0).toMap();
    const auto noticeControls = noticeReq.value(QStringLiteral("controls")).toList();
    CHECK(!noticeControls.isEmpty() &&
          noticeControls.at(0).toMap().value(QStringLiteral("label")).toString().contains(QStringLiteral("No keyframes")),
          "unexpected no-keyframes notice:" << noticeControls);
    automation->completeDialog(QStringLiteral("OK"), {});
    CHECK(QTest::qWaitFor([&] { return finishSpy.count() >= 1; }, 5000), "no-keyframes run did not finish");
    CHECK(finishSpy.takeFirst().at(0).toBool() && errorSpy.isEmpty(), "no-keyframes run errored");
    CHECK(snapshotEntries(grid) == snapBaseline && !undo->canUndo(), "no-keyframes run modified document");

    // Case 2B: Load 25fps dummy video + external keyframes (frames 25=1000ms, 50=2000ms, 100=4000ms, 150=6000ms).
    // Select rows {0, 2, 3, 4, 5} while leaving row 1 (WithinBothUnselected, also within tolerance) unselected.
    const QString kfPath = tempDir.filePath(QStringLiteral("test_keyframes.txt"));
    CHECK(writeTextFile(kfPath, "# keyframe format v1\nfps 0\n25\n50\n100\n150\n"), "cannot write keyframes file");
    CHECK(video->openDummyVideo(640, 360, 25.0, 250), "cannot open 25fps dummy video");
    CHECK(video->loadKeyframesFile(kfPath), "cannot load keyframes file");

    grid->selectSingle(0);
    grid->toggleSelect(2);
    grid->toggleSelect(3);
    grid->toggleSelect(4);
    grid->toggleSelect(5);
    CHECK(grid->selectionCount() == 5 && !grid->isRowSelected(1),
          "expected rows {0,2,3,4,5} selected and row 1 unselected");

    CHECK(automation->runMacro(snapMacroId), "failed to start Snap to Keyframes with video+keyframes");
    CHECK(QTest::qWaitFor([&] { return dialogSpy.count() >= 1; }, 5000), "missing Snap to Keyframes config dialog");
    const auto cfgControls = dialogSpy.takeFirst().at(0).toMap().value(QStringLiteral("controls")).toList();
    for (const auto &ctrl : cfgControls) {
        CHECK(ctrl.toMap().value(QStringLiteral("name")).toString() != QStringLiteral("scope"),
              "scope option should not be present in selection-only Snap to Keyframes dialog");
    }
    automation->completeDialog(QStringLiteral("Snap"), {
        {QStringLiteral("skip_comments"), true},
        {QStringLiteral("snap_start"), true},
        {QStringLiteral("snap_end"), true},
        {QStringLiteral("before_ms"), 200},
        {QStringLiteral("after_ms"), 150},
    });
    CHECK(QTest::qWaitFor([&] { return finishSpy.count() >= 1; }, 5000), "Snap to Keyframes did not finish");
    CHECK(finishSpy.takeFirst().at(0).toBool() && errorSpy.isEmpty(), "Snap to Keyframes failed:" << errorSpy);

    const int kf25 = video->timeAtFrameMs(25, false);
    const int kf50 = video->timeAtFrameMs(50, false);
    const int kf100 = video->timeAtFrameMs(100, false);
    CHECK(kf25 == 980 && kf50 == 1980 && kf100 == 3980,
          "unexpected 25fps vfr::START keyframe times:" << kf25 << kf50 << kf100);

    // Row 0 (selected, within tolerance): 850..2130 -> 980..1980
    CHECK(static_cast<int>(grid->dialogueAt(0)->Start) == kf25 && static_cast<int>(grid->dialogueAt(0)->End) == kf50,
          "row 0 snap mismatch:" << static_cast<int>(grid->dialogueAt(0)->Start) << static_cast<int>(grid->dialogueAt(0)->End));
    // Row 1 (UNSELECTED, equally within tolerance): 880..2100 -> must stay completely untouched!
    CHECK(static_cast<int>(grid->dialogueAt(1)->Start) == 880 && static_cast<int>(grid->dialogueAt(1)->End) == 2100 &&
          QString::fromStdString(grid->dialogueAt(1)->GetEntryData()) == snapBaseline[1],
          "unselected row 1 within tolerance should remain completely unchanged:"
              << static_cast<int>(grid->dialogueAt(1)->Start) << static_cast<int>(grid->dialogueAt(1)->End));
    // Row 2 (selected): 780..2140 -> 980..2140 (780 is exactly 200ms before 980; 2140 is 160ms > 150ms after 1980)
    CHECK(static_cast<int>(grid->dialogueAt(2)->Start) == kf25 && static_cast<int>(grid->dialogueAt(2)->End) == 2140,
          "row 2 snap mismatch:" << static_cast<int>(grid->dialogueAt(2)->Start) << static_cast<int>(grid->dialogueAt(2)->End));
    // Row 3 (selected): 2500..3500 -> unchanged
    CHECK(static_cast<int>(grid->dialogueAt(3)->Start) == 2500 && static_cast<int>(grid->dialogueAt(3)->End) == 3500,
          "row 3 should stay unchanged");
    // Row 4 (selected comment): 3900..6100 -> unchanged (skip_comments=true)
    CHECK(static_cast<int>(grid->dialogueAt(4)->Start) == 3900 && static_cast<int>(grid->dialogueAt(4)->End) == 6100,
          "row 4 comment should be skipped");
    // Row 5 (selected): 3900..4030 straddling KF 3980 -> end snaps (50ms < 80ms), start kept to preserve start < end
    CHECK(static_cast<int>(grid->dialogueAt(5)->Start) == 3900 && static_cast<int>(grid->dialogueAt(5)->End) == kf100,
          "row 5 start<end protection mismatch:" << static_cast<int>(grid->dialogueAt(5)->Start)
                                                 << static_cast<int>(grid->dialogueAt(5)->End));

    // Single-step Ctrl+Z (edit/undo) must restore exact baseline.
    CHECK(undo->canUndo(), "undo not available after Snap to Keyframes");
    CHECK(hotkeys->dispatch(QStringLiteral("edit/undo")), "edit/undo dispatch failed after Snap to Keyframes");
    CHECK(snapshotEntries(grid) == snapBaseline && !undo->canUndo(), "single-step undo did not restore Snap to Keyframes");

    // Case 2C: Empty selection and comment-only selection -> notice dialog, document untouched.
    grid->setToolSelection({});
    CHECK(grid->selectionCount() == 0, "expected empty selection");
    CHECK(automation->runMacro(snapMacroId), "failed to start Snap to Keyframes with empty selection");
    CHECK(QTest::qWaitFor([&] { return dialogSpy.count() >= 1; }, 5000), "missing empty-selection notice dialog");
    const auto emptySelControls = dialogSpy.takeFirst().at(0).toMap().value(QStringLiteral("controls")).toList();
    CHECK(!emptySelControls.isEmpty() &&
          emptySelControls.at(0).toMap().value(QStringLiteral("label")).toString().contains(QStringLiteral("No subtitle lines")),
          "unexpected empty-selection notice:" << emptySelControls);
    automation->completeDialog(QStringLiteral("OK"), {});
    CHECK(QTest::qWaitFor([&] { return finishSpy.count() >= 1; }, 5000), "empty-selection run did not finish");
    CHECK(finishSpy.takeFirst().at(0).toBool() && errorSpy.isEmpty(), "empty-selection run errored:" << errorSpy);
    CHECK(snapshotEntries(grid) == snapBaseline && !undo->canUndo(), "empty-selection run modified document");

    // Comment-only selection with skip_comments=true -> no processable lines notice, document untouched.
    grid->selectSingle(4);
    CHECK(automation->runMacro(snapMacroId), "failed to start Snap to Keyframes with comment-only selection");
    CHECK(QTest::qWaitFor([&] { return dialogSpy.count() >= 1; }, 5000), "missing config dialog for comment-only selection");
    dialogSpy.clear();
    automation->completeDialog(QStringLiteral("Snap"), {
        {QStringLiteral("skip_comments"), true},
        {QStringLiteral("snap_start"), true},
        {QStringLiteral("snap_end"), true},
        {QStringLiteral("before_ms"), 200},
        {QStringLiteral("after_ms"), 150},
    });
    CHECK(QTest::qWaitFor([&] { return dialogSpy.count() >= 1; }, 5000), "missing no-processable-lines notice dialog");
    const auto noProcControls = dialogSpy.takeFirst().at(0).toMap().value(QStringLiteral("controls")).toList();
    CHECK(!noProcControls.isEmpty() &&
          noProcControls.at(0).toMap().value(QStringLiteral("label")).toString().contains(QStringLiteral("No processable subtitle lines")),
          "unexpected no-processable-lines notice:" << noProcControls);
    automation->completeDialog(QStringLiteral("OK"), {});
    CHECK(QTest::qWaitFor([&] { return finishSpy.count() >= 1; }, 5000), "comment-only run did not finish");
    CHECK(finishSpy.takeFirst().at(0).toBool() && errorSpy.isEmpty(), "comment-only run errored:" << errorSpy);
    CHECK(snapshotEntries(grid) == snapBaseline && !undo->canUndo(), "comment-only run modified document");

    // Case 2D: External timecodes + external keyframes WITHOUT video (verifies Qt Lua host parity).
    const QString tcPath = tempDir.filePath(QStringLiteral("test_timecodes.txt"));
    CHECK(writeTextFile(tcPath, "# timecode format v1\nAssume 25.0\n"), "cannot write timecodes file");
    video->closeVideo();
    CHECK(!video->hasVideo(), "video should be closed");
    CHECK(video->loadTimecodesFile(tcPath), "cannot load external timecodes without video");
    CHECK(video->loadKeyframesFile(kfPath), "cannot load external keyframes without video");

    grid->selectSingle(0);
    CHECK(automation->runMacro(snapMacroId), "failed to start Snap to Keyframes with external timecodes+keyframes");
    CHECK(QTest::qWaitFor([&] { return dialogSpy.count() >= 1; }, 5000), "missing dialog in external-timecodes run");
    dialogSpy.clear();
    automation->completeDialog(QStringLiteral("Snap"), {
        {QStringLiteral("skip_comments"), true},
        {QStringLiteral("snap_start"), true},
        {QStringLiteral("snap_end"), true},
        {QStringLiteral("before_ms"), 200},
        {QStringLiteral("after_ms"), 150},
    });
    CHECK(QTest::qWaitFor([&] { return finishSpy.count() >= 1; }, 5000), "external-timecodes run did not finish");
    CHECK(finishSpy.takeFirst().at(0).toBool() && errorSpy.isEmpty(), "external-timecodes run failed:" << errorSpy);
    CHECK(static_cast<int>(grid->dialogueAt(0)->Start) == kf25 && static_cast<int>(grid->dialogueAt(0)->End) == kf50,
          "row 0 external-timecodes snap mismatch");
    CHECK(static_cast<int>(grid->dialogueAt(1)->Start) == 880 && static_cast<int>(grid->dialogueAt(1)->End) == 2100,
          "unselected row 1 within tolerance should remain unchanged");
    CHECK(static_cast<int>(grid->dialogueAt(2)->Start) == 780 && static_cast<int>(grid->dialogueAt(2)->End) == 2140,
          "unselected row 2 should remain unchanged");

    CHECK(hotkeys->dispatch(QStringLiteral("edit/undo")), "edit/undo failed after external-timecodes snap");
    CHECK(snapshotEntries(grid) == snapBaseline && !undo->canUndo(), "undo failed after external-timecodes snap");

    // Ensure any LuaDialog / progress popup exit transitions finish before UI wheel tests.
    if (auto *luaDlg = mainWindow->findChild<QObject *>(QStringLiteral("luaDialog")))
        QMetaObject::invokeMethod(luaDlg, "close");
    if (auto *progDlg = mainWindow->findChild<QObject *>(QStringLiteral("automationProgressDialog")))
        QMetaObject::invokeMethod(progDlg, "close");
    QTest::qWait(250);
    QCoreApplication::processEvents();

    // -------------------------------------------------------------------------
    // Task 3: AudioWaveformItem horizontal touchpad scroll & smooth micro-delta
    // -------------------------------------------------------------------------
    CHECK(audio->openDummyAudio(), "cannot open dummy audio");
    QTest::qWait(80);
    QCoreApplication::processEvents();
    auto *waveform = qobject_cast<AudioWaveformItem *>(visualChild(mainWindow->contentItem(), QStringLiteral("audioWaveform")));
    CHECK(waveform && waveform->isVisible() && waveform->width() > 50.0,
          "audioWaveform missing or not laid out");
    audio->zoomBy(4.0);
    audio->scrollByMs(2000);
    QCoreApplication::processEvents();
    const int start0 = audio->viewStartMs();
    CHECK(start0 > 0, "expected non-zero initial audio viewStartMs, got" << start0);

    // Horizontal pixelDelta (negative x -> pan forward in time)
    sendWheelDirect(mainWindow, waveform, QPoint(-40, 0), QPoint(0, 0));
    const int startAfterRightPx = audio->viewStartMs();
    CHECK(startAfterRightPx > start0,
          "horizontal pixelDelta(-40,0) did not pan forward:" << start0 << "->" << startAfterRightPx);

    // Horizontal pixelDelta back (positive x -> pan backward in time)
    sendWheelDirect(mainWindow, waveform, QPoint(40, 0), QPoint(0, 0));
    const int startAfterLeftPx = audio->viewStartMs();
    CHECK(std::abs(startAfterLeftPx - start0) <= 2,
          "horizontal pixelDelta(+40,0) did not return near start:" << start0 << "vs" << startAfterLeftPx);

    // Horizontal angleDelta (pixelDelta null)
    sendWheelDirect(mainWindow, waveform, QPoint(0, 0), QPoint(-120, 0));
    const int startAfterAngleX = audio->viewStartMs();
    CHECK(startAfterAngleX > startAfterLeftPx,
          "horizontal angleDelta(-120,0) did not pan forward:" << startAfterLeftPx << "->" << startAfterAngleX);

    // High-frequency tiny vertical pixelDelta must move smoothly, NOT jump by full coarse steps
    const int beforeMicro = audio->viewStartMs();
    for (int i = 0; i < 5; ++i)
        sendWheelDirect(mainWindow, waveform, QPoint(0, -3), QPoint(0, -15));
    const int microDeltaMs = audio->viewStartMs() - beforeMicro;
    const int coarseStepMs = startAfterAngleX - startAfterLeftPx;
    CHECK(microDeltaMs > 0 && microDeltaMs < coarseStepMs,
          "micro pixelDelta.y jumped too far or did not move:" << microDeltaMs << "coarseStep:" << coarseStepMs);

    // -------------------------------------------------------------------------
    // Stage 43B: Precision Touchpad NativeGesture pinch-zoom & smooth Ctrl+Wheel
    // -------------------------------------------------------------------------
    audio->setSpectrumMode(true);
    QTest::qWait(80);
    QCoreApplication::processEvents();

    // Start in the middle of the 10s dummy audio at ~200 px/s so cursor anchor is unclamped.
    audio->zoomBy(200.0 / std::max(1.0, audio->zoomPxPerSec()));
    audio->scrollByMs(3000 - audio->viewStartMs());
    QTest::qWait(80);
    QCoreApplication::processEvents();

    const double pinchAnchorX = waveform->width() * 0.30;
    const QPointF pinchPos(pinchAnchorX, waveform->height() * 0.5);
    const double zoomBeforePinch = audio->zoomPxPerSec();
    const double anchorMsBeforePinch = audio->viewStartMsF() + pinchAnchorX * 1000.0 / zoomBeforePinch;

    sendNativeZoom(mainWindow, waveform, Qt::BeginNativeGesture, pinchPos, 0.0);
    double prevZoom = zoomBeforePinch;
    for (int i = 0; i < 6; ++i) {
        sendNativeZoom(mainWindow, waveform, Qt::ZoomNativeGesture, pinchPos, 0.08);
        const double z = audio->zoomPxPerSec();
        const double anchorMsNow = audio->viewStartMsF() + pinchAnchorX * 1000.0 / z;
        CHECK(z > prevZoom, "NativeGesture zoom-in did not strictly increase at step" << i << prevZoom << "->" << z);
        CHECK(std::abs(anchorMsNow - anchorMsBeforePinch) <= 1.0,
              "NativeGesture zoom-in cursor anchor drifted:" << anchorMsBeforePinch << "vs" << anchorMsNow);
        prevZoom = z;
    }
    const int visibleAfterZoomIn = audio->visibleMs();
    for (int i = 0; i < 6; ++i) {
        sendNativeZoom(mainWindow, waveform, Qt::ZoomNativeGesture, pinchPos, -0.08);
        const double z = audio->zoomPxPerSec();
        const double anchorMsNow = audio->viewStartMsF() + pinchAnchorX * 1000.0 / z;
        CHECK(z < prevZoom, "NativeGesture zoom-out did not strictly decrease at step" << i << prevZoom << "->" << z);
        CHECK(std::abs(anchorMsNow - anchorMsBeforePinch) <= 1.0,
              "NativeGesture zoom-out cursor anchor drifted:" << anchorMsBeforePinch << "vs" << anchorMsNow);
        prevZoom = z;
    }
    sendNativeZoom(mainWindow, waveform, Qt::EndNativeGesture, pinchPos, 0.0);
    CHECK(audio->visibleMs() > visibleAfterZoomIn && std::abs(audio->zoomPxPerSec() - zoomBeforePinch) <= 0.5,
          "NativeGesture symmetric zoom in/out did not return near initial zoom:"
          << zoomBeforePinch << "vs" << audio->zoomPxPerSec());

    // High-frequency tiny Ctrl+Wheel with pixelDelta (Precision Touchpad) anchored at 70% width.
    const double wheelAnchorX = waveform->width() * 0.70;
    const QPointF wheelPos(wheelAnchorX, waveform->height() * 0.5);
    const double anchorMsBeforeCtrlPx = audio->viewStartMsF() + wheelAnchorX * 1000.0 / audio->zoomPxPerSec();
    prevZoom = audio->zoomPxPerSec();
    for (int i = 0; i < 10; ++i) {
        sendWheelDirect(mainWindow, waveform, QPoint(0, 4), QPoint(0, 10), Qt::ControlModifier, wheelPos);
        const double z = audio->zoomPxPerSec();
        const double anchorMsNow = audio->viewStartMsF() + wheelAnchorX * 1000.0 / z;
        CHECK(z > prevZoom, "Ctrl+Wheel tiny pixelDelta dropped at step" << i << prevZoom << "->" << z);
        CHECK(std::abs(anchorMsNow - anchorMsBeforeCtrlPx) <= 1.0,
              "Ctrl+Wheel pixelDelta anchor drifted:" << anchorMsBeforeCtrlPx << "vs" << anchorMsNow);
        prevZoom = z;
    }

    // High-frequency fine-grained Ctrl+Wheel with angleDelta only (no pixelDelta).
    const double anchorMsBeforeCtrlAngle = audio->viewStartMsF() + wheelAnchorX * 1000.0 / audio->zoomPxPerSec();
    for (int i = 0; i < 10; ++i) {
        sendWheelDirect(mainWindow, waveform, QPoint(0, 0), QPoint(0, -15), Qt::ControlModifier, wheelPos);
        const double z = audio->zoomPxPerSec();
        const double anchorMsNow = audio->viewStartMsF() + wheelAnchorX * 1000.0 / z;
        CHECK(z < prevZoom, "Ctrl+Wheel fine angleDelta dropped at step" << i << prevZoom << "->" << z);
        CHECK(std::abs(anchorMsNow - anchorMsBeforeCtrlAngle) <= 1.0,
              "Ctrl+Wheel angleDelta anchor drifted:" << anchorMsBeforeCtrlAngle << "vs" << anchorMsNow);
        prevZoom = z;
    }
    CHECK(QTest::qWaitFor([&] { return !waveform->isZoomAnimating(); }, 1500),
          "fine angleDelta Ctrl+Wheel easing did not converge");

    // Discrete Ctrl+Wheel (angleDelta.y = +120, pixelDelta = (0,0), matching Windows
    // Precision Touchpad pinch translated to WM_MOUSEWHEEL): must ease across multiple
    // frames rather than hard-jumping in a single frame, keep cursor anchor pinned,
    // trigger a full high-detail refresh upon convergence, and abort immediately on pan.
    audio->zoomBy(200.0 / std::max(1.0, audio->zoomPxPerSec()));
    audio->scrollByMs(3000 - audio->viewStartMs());
    QTest::qWait(80);
    QCoreApplication::processEvents();
    const double smoothAnchorX = waveform->width() * 0.40;
    const QPointF smoothPos(smoothAnchorX, waveform->height() * 0.5);
    const double zoomStart = audio->zoomPxPerSec();
    const double anchorMsStart = audio->viewStartMsF() + smoothAnchorX * 1000.0 / zoomStart;
    const int refreshesBefore = waveform->fullRefreshCount();

    sendWheelDirect(mainWindow, waveform, QPoint(0, 0), QPoint(0, 120), Qt::ControlModifier, smoothPos);
    const double targetZoom = waveform->targetZoomPxPerSec();
    const double zoomImmediate = audio->zoomPxPerSec();
    CHECK(waveform->isZoomAnimating(), "discrete Ctrl+Wheel did not start smooth zoom animation");
    CHECK(targetZoom > zoomStart * 1.10 && zoomImmediate > zoomStart && zoomImmediate < targetZoom - 5.0,
          "discrete Ctrl+Wheel jumped immediately instead of easing:"
          << zoomStart << "->" << zoomImmediate << "target=" << targetZoom);

    int intermediateSamples = 0;
    double lastSampleZoom = zoomImmediate;
    for (int step = 0; step < 60 && waveform->isZoomAnimating(); ++step) {
        QTest::qWait(20);
        const double z = audio->zoomPxPerSec();
        const double anchorMsNow = audio->viewStartMsF() + smoothAnchorX * 1000.0 / z;
        CHECK(z >= lastSampleZoom - 1e-6, "smooth zoom moved backwards:" << lastSampleZoom << "->" << z);
        CHECK(std::abs(anchorMsNow - anchorMsStart) <= 1.0,
              "smooth zoom anchor drifted mid-animation:" << anchorMsStart << "vs" << anchorMsNow);
        if (z > lastSampleZoom + 0.2 && z < targetZoom - 0.5)
            ++intermediateSamples;
        lastSampleZoom = z;
    }
    CHECK(!waveform->isZoomAnimating() && intermediateSamples >= 2,
          "smooth zoom did not converge across multiple frames: animating="
          << waveform->isZoomAnimating() << "intermediateSamples=" << intermediateSamples);
    CHECK(std::abs(audio->zoomPxPerSec() - targetZoom) <= 0.5,
          "smooth zoom did not reach target:" << audio->zoomPxPerSec() << "vs" << targetZoom);
    const double anchorMsConverged = audio->viewStartMsF() + smoothAnchorX * 1000.0 / audio->zoomPxPerSec();
    CHECK(std::abs(anchorMsConverged - anchorMsStart) <= 1.0,
          "smooth zoom anchor drifted after convergence:" << anchorMsStart << "vs" << anchorMsConverged);
    CHECK(QTest::qWaitFor([&] { return waveform->fullRefreshCount() > refreshesBefore; }, 500),
          "high-detail refresh did not run after smooth zoom convergence");

    // Panning immediately interrupts an active smooth zoom animation.
    sendWheelDirect(mainWindow, waveform, QPoint(0, 0), QPoint(0, -120), Qt::ControlModifier, smoothPos);
    CHECK(waveform->isZoomAnimating(), "second discrete Ctrl+Wheel did not start animation");
    const double zoomAtInterrupt = audio->zoomPxPerSec();
    sendWheelDirect(mainWindow, waveform, QPoint(-30, 0), QPoint(0, 0), Qt::NoModifier, smoothPos);
    CHECK(!waveform->isZoomAnimating(), "horizontal pan did not abort active smooth zoom animation");
    QTest::qWait(60);
    CHECK(std::abs(audio->zoomPxPerSec() - zoomAtInterrupt) <= 0.5,
          "aborted zoom animation kept modifying zoom:" << zoomAtInterrupt << "->" << audio->zoomPxPerSec());

    // Let deferred high-detail spectrum refresh settle cleanly before closing audio.
    QTest::qWait(100);
    QCoreApplication::processEvents();
    audio->setSpectrumMode(false);
    audio->closeAudio();
    QCoreApplication::processEvents();

    // -------------------------------------------------------------------------
    // Task 4: SubtitleGrid vertical touchpad (pixelDelta) and wheel (angleDelta)
    // -------------------------------------------------------------------------
    const QString longAssPath = tempDir.filePath(QStringLiteral("long_grid.ass"));
    QByteArray longAss =
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 1280\n"
        "PlayResY: 720\n\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
        "Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
    for (int i = 0; i < 60; ++i) {
        longAss += QByteArray("Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,Row ") + QByteArray::number(i + 1) + "\n";
    }
    CHECK(writeTextFile(longAssPath, longAss), "cannot write long_grid.ass");
    CHECK(document->openFile(QUrl::fromLocalFile(longAssPath)), "cannot open long_grid.ass");
    CHECK(QTest::qWaitForWindowExposed(mainWindow, 5000), "mainWindow not exposed");
    auto *gridList = visualChild(mainWindow->contentItem(), QStringLiteral("subtitleGridList"));
    CHECK(gridList && gridList->isVisible(), "subtitleGridList missing");
    CHECK(QTest::qWaitFor([&] {
        return !gridList->property("restoringScroll").toBool()
            && gridList->property("contentHeight").toDouble() > gridList->height() + 100.0;
    }, 3000), "subtitleGridList did not finish layout/restore");
    gridList->setProperty("contentY", 0.0);
    QTest::qWait(20);
    QCoreApplication::processEvents();

    // Touchpad pixelDelta: 1:1 pixel tracking (pixelDelta takes priority over angleDelta)
    sendWheelToWindow(mainWindow, gridList, QPoint(0, -45), QPoint(0, -60));
    const double yAfterPx = gridList->property("contentY").toDouble();
    CHECK(std::abs(yAfterPx - 45.0) <= 1.5,
          "SubtitleGrid pixelDelta(-45) expected contentY ~45, got" << yAfterPx);

    // Mouse angleDelta: ~3 rows per 120-unit notch
    sendWheelToWindow(mainWindow, gridList, QPoint(0, 0), QPoint(0, -120));
    const double yAfterAngle = gridList->property("contentY").toDouble();
    const double deltaAngleY = yAfterAngle - yAfterPx;
    CHECK(deltaAngleY >= 40.0 && deltaAngleY <= 150.0,
          "SubtitleGrid angleDelta(-120) produced unexpected scroll delta:" << deltaAngleY);

    // Scroll back up with pixelDelta
    sendWheelToWindow(mainWindow, gridList, QPoint(0, 45), QPoint(0, 60));
    const double yAfterUp = gridList->property("contentY").toDouble();
    CHECK(std::abs((yAfterAngle - yAfterUp) - 45.0) <= 1.5,
          "SubtitleGrid upward pixelDelta(+45) mismatch:" << yAfterAngle << "->" << yAfterUp);

    // -------------------------------------------------------------------------
    // Task 5: Preferences Hotkeys page — no jump on record & preserve contentY
    // -------------------------------------------------------------------------
    prefs->setPreferencePage(9); // Hotkeys page
    CHECK(hotkeys->dispatch(QStringLiteral("app/options")), "cannot dispatch app/options");
    auto *prefsWindow = mainWindow->property("preferencesWindow").value<QQuickWindow *>();
    CHECK(prefsWindow && QTest::qWaitForWindowExposed(prefsWindow, 5000),
          "preferencesWindow did not open");
    QTest::qWait(80);
    QCoreApplication::processEvents();

    auto *hotkeyList = visualChild(prefsWindow->contentItem(), QStringLiteral("hotkeyList"));
    CHECK(hotkeyList && hotkeyList->isVisible(), "hotkeyList missing in PreferencesWindow");
    const double maxHotkeyY = std::max(0.0, hotkeyList->property("contentHeight").toDouble() - hotkeyList->height());
    CHECK(maxHotkeyY > 200.0, "hotkeyList is not tall enough to test mid-list scroll:" << maxHotkeyY);

    const double targetScrollY = std::min(maxHotkeyY * 0.5, 420.0);
    hotkeyList->setProperty("contentY", targetScrollY);
    QTest::qWait(60);
    QCoreApplication::processEvents();
    const double scrollBefore = hotkeyList->property("contentY").toDouble();
    CHECK(scrollBefore >= 150.0, "hotkeyList did not scroll to target position:" << scrollBefore);

    auto *editBtn = firstVisibleChildWithPrefix(hotkeyList, QStringLiteral("hotkeyEdit/"), hotkeyList);
    CHECK(editBtn != nullptr, "no visible hotkeyEdit button in scrolled viewport");
    const QString editBtnName = editBtn->objectName();
    const QPointF listPosBefore = hotkeyList->mapToScene(QPointF(0, 0));
    const QPointF btnPosBefore = editBtn->mapToScene(QPointF(0, 0));
    const QSizeF btnSizeBefore(editBtn->width(), editBtn->height());

    // Enter recording mode by clicking the shortcut button
    CHECK(QMetaObject::invokeMethod(editBtn, "clicked"), "could not click hotkeyEdit button");
    QTest::qWait(40);
    QCoreApplication::processEvents();
    CHECK(hotkeys->recording(), "hotkeyVM did not enter recording mode");

    const QPointF listPosDuring = hotkeyList->mapToScene(QPointF(0, 0));
    const QPointF btnPosDuring = editBtn->mapToScene(QPointF(0, 0));
    const QSizeF btnSizeDuring(editBtn->width(), editBtn->height());
    CHECK(std::abs(listPosDuring.y() - listPosBefore.y()) <= 0.5,
          "hotkeyList jumped vertically on recording start:" << listPosBefore.y() << "->" << listPosDuring.y());
    CHECK(std::abs(btnPosDuring.y() - btnPosBefore.y()) <= 0.5 &&
          std::abs(btnSizeDuring.width() - btnSizeBefore.width()) <= 0.5 &&
          std::abs(btnSizeDuring.height() - btnSizeBefore.height()) <= 0.5,
          "hotkey button jumped or resized on recording start");

    // Press a key combination to complete rebinding
    QTest::keyClick(prefsWindow, Qt::Key_F9, Qt::ControlModifier | Qt::AltModifier);
    QTest::qWait(60);
    QCoreApplication::processEvents();
    CHECK(!hotkeys->recording(), "hotkeyVM did not exit recording mode after key press");

    const double scrollAfter = hotkeyList->property("contentY").toDouble();
    CHECK(std::abs(scrollAfter - scrollBefore) <= 2.0,
          "hotkeyList reset/jumped scroll position after rebind:" << scrollBefore << "->" << scrollAfter);

    // Verify the button still exists at the same name and restore defaults cleanly
    CHECK(visualChild(hotkeyList, editBtnName) != nullptr, "rebound hotkey button disappeared");
    hotkeys->restoreDefaults();
    prefsWindow->close();
    QCoreApplication::processEvents();

    // -------------------------------------------------------------------------
    // Task 6: ShiftTimesDialog masked TimeEdit behavior (overwrite, Backspace/Delete,
    // paste normalization, Insert Mode preference, frames mode toggle)
    // -------------------------------------------------------------------------
    auto *shiftVM = contextObject<ShiftTimesViewModel>(engine, "shiftTimesVM");
    CHECK(shiftVM != nullptr, "missing shiftTimesVM");
    CHECK(prefs->setOption(QStringLiteral("Subtitle/Time Edit/Insert Mode"), true),
          "cannot enable time edit overwrite mode");
    shiftVM->setByFrames(false);
    shiftVM->setBackward(false);
    shiftVM->setAffectScope(0);
    shiftVM->setTimeTarget(0);
    shiftVM->setShiftTime(QStringLiteral("0:00:00.00"));
    QCoreApplication::processEvents();
    CHECK(shiftVM->timeEditOverwrite(), "shiftTimesVM.timeEditOverwrite should be true");

    CHECK(QMetaObject::invokeMethod(mainWindow, "openShiftTimes"), "cannot open ShiftTimesDialog");
    auto *shiftWindow = qobject_cast<QQuickWindow *>(mainWindow->property("shiftTimesWindow").value<QObject *>());
    CHECK(shiftWindow && QTest::qWaitForWindowExposed(shiftWindow, 5000),
          "ShiftTimesDialog did not expose");
    QTest::qWait(40);
    QCoreApplication::processEvents();

    auto *shiftTimeField = visualChild(shiftWindow->contentItem(), QStringLiteral("shiftTimeField"));
    CHECK(shiftTimeField != nullptr, "shiftTimeField missing in ShiftTimesDialog");
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:00:00.00"),
          "unexpected initial shiftTimeField text:" << shiftTimeField->property("text"));

    auto sendKeyToItem = [](QQuickItem *target, Qt::Key key, const QString &text = QString(),
                            Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QKeyEvent press(QEvent::KeyPress, key, mods, text);
        QCoreApplication::sendEvent(target, &press);
        QKeyEvent release(QEvent::KeyRelease, key, mods, text);
        QCoreApplication::sendEvent(target, &release);
        QCoreApplication::processEvents();
    };

    // Select all and type pure digits "0031416" without typing ':' or '.'
    shiftTimeField->forceActiveFocus();
    QMetaObject::invokeMethod(shiftTimeField, "selectAll");
    QCoreApplication::processEvents();
    const QString digitSeq = QStringLiteral("0031416");
    for (int i = 0; i < digitSeq.size(); ++i) {
        const QChar ch = digitSeq.at(i);
        sendKeyToItem(shiftTimeField, static_cast<Qt::Key>(Qt::Key_0 + (ch.unicode() - u'0')), QString(ch));
        const QString cur = shiftTimeField->property("text").toString();
        CHECK(cur.count(u':') == 2 && cur.count(u'.') == 1,
              "separators lost while typing digit" << i << cur);
    }
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:03:14.16"),
          "continuous digit overwrite did not produce 0:03:14.16:" << shiftTimeField->property("text"));
    CHECK(shiftVM->shiftTime() == QStringLiteral("0:03:14.16") && shiftVM->shiftTimeMs() == 194160,
          "shiftTimesVM mismatch after digit typing:" << shiftVM->shiftTime() << shiftVM->shiftTimeMs());

    // Backspace / Delete / non-digit printable chars preserve ':' and '.'
    shiftTimeField->setProperty("cursorPosition", 5);
    sendKeyToItem(shiftTimeField, Qt::Key_Backspace);
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:03:14.16")
              && shiftTimeField->property("cursorPosition").toInt() == 4,
          "overwrite Backspace altered text or cursor:"
              << shiftTimeField->property("text") << shiftTimeField->property("cursorPosition"));
    sendKeyToItem(shiftTimeField, Qt::Key_Delete);
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:03:14.16"),
          "overwrite Delete modified text:" << shiftTimeField->property("text"));
    sendKeyToItem(shiftTimeField, Qt::Key_X, QStringLiteral("x"));
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:03:14.16"),
          "invalid printable char corrupted TimeEdit:" << shiftTimeField->property("text"));
    QMetaObject::invokeMethod(shiftTimeField, "selectAll");
    sendKeyToItem(shiftTimeField, Qt::Key_Backspace);
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:03:14.16"),
          "selectAll + Backspace deleted separators:" << shiftTimeField->property("text"));

    // Direct paste of padded and SRT-style timestamps normalizes cleanly; invalid text is rejected
    shiftTimeField->setProperty("cursorPosition", 3);
    QGuiApplication::clipboard()->setText(QStringLiteral("00:05:23.45"));
    sendKeyToItem(shiftTimeField, Qt::Key_V, QString(), Qt::ControlModifier);
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:05:23.45")
              && shiftVM->shiftTimeMs() == 323450,
          "Ctrl+V padded time failed:" << shiftTimeField->property("text") << shiftVM->shiftTimeMs());

    QGuiApplication::clipboard()->setText(QStringLiteral("  0:03:14,16  "));
    sendKeyToItem(shiftTimeField, Qt::Key_Insert, QString(), Qt::ShiftModifier);
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:03:14.16")
              && shiftVM->shiftTimeMs() == 194160,
          "Shift+Insert SRT time failed:" << shiftTimeField->property("text") << shiftVM->shiftTimeMs());

    QGuiApplication::clipboard()->setText(QStringLiteral("not-a-timestamp"));
    sendKeyToItem(shiftTimeField, Qt::Key_V, QString(), Qt::ControlModifier);
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:03:14.16")
              && shiftVM->shiftTimeMs() == 194160,
          "invalid clipboard paste corrupted TimeEdit:" << shiftTimeField->property("text"));

    // Applying the shift advances subtitle timestamps by exactly 194160 ms, reversible in one undo
    CHECK(grid->lineCount() > 0 && grid->dialogueAt(0) != nullptr, "expected dialogue rows for shift");
    const int origStart0 = static_cast<int>(grid->dialogueAt(0)->Start);
    const int origEnd0 = static_cast<int>(grid->dialogueAt(0)->End);
    CHECK(shiftVM->applyShift() == grid->lineCount(), "applyShift did not shift all rows");
    CHECK(static_cast<int>(grid->dialogueAt(0)->Start) == origStart0 + 194160
              && static_cast<int>(grid->dialogueAt(0)->End) == origEnd0 + 194160,
          "shifted row 0 time mismatch:" << static_cast<int>(grid->dialogueAt(0)->Start)
                                         << static_cast<int>(grid->dialogueAt(0)->End));
    undo->undo();
    QCoreApplication::processEvents();
    CHECK(static_cast<int>(grid->dialogueAt(0)->Start) == origStart0
              && static_cast<int>(grid->dialogueAt(0)->End) == origEnd0,
          "undo did not restore shifted row 0");

    // External backfill (e.g. history recall) and Frames mode toggle keep time intact
    shiftWindow->contentItem()->forceActiveFocus();
    QCoreApplication::processEvents();
    shiftVM->setShiftTime(QStringLiteral("0:01:02.03"));
    QCoreApplication::processEvents();
    CHECK(shiftTimeField->property("text").toString() == QStringLiteral("0:01:02.03")
              && shiftVM->shiftTimeMs() == 62030,
          "external shiftTime backfill did not sync field:" << shiftTimeField->property("text"));
    if (shiftVM->framesAvailable()) {
        shiftVM->setByFrames(true);
        QCoreApplication::processEvents();
        CHECK(!shiftTimeField->isEnabled(), "shiftTimeField should be disabled in Frames mode");
        shiftVM->setByFrames(false);
        QCoreApplication::processEvents();
        CHECK(shiftTimeField->isEnabled()
                  && shiftTimeField->property("text").toString() == QStringLiteral("0:01:02.03"),
              "toggling Frames mode lost shiftTime:" << shiftTimeField->property("text"));
    }

    // Turning Subtitle/Time Edit/Insert Mode off restores normal insert/backspace editing
    CHECK(prefs->setOption(QStringLiteral("Subtitle/Time Edit/Insert Mode"), false),
          "cannot disable time edit overwrite mode");
    QCoreApplication::processEvents();
    CHECK(!shiftVM->timeEditOverwrite(), "shiftTimesVM.timeEditOverwrite did not follow pref=false");
    shiftTimeField->forceActiveFocus();
    shiftTimeField->setProperty("cursorPosition", shiftTimeField->property("text").toString().size());
    sendKeyToItem(shiftTimeField, Qt::Key_Backspace);
    CHECK(shiftTimeField->property("text").toString().size() == 9,
          "insert mode Backspace did not delete character:" << shiftTimeField->property("text"));
    CHECK(prefs->setOption(QStringLiteral("Subtitle/Time Edit/Insert Mode"), true),
          "cannot restore time edit overwrite mode");
    shiftWindow->close();
    QCoreApplication::processEvents();

    // -------------------------------------------------------------------------
    // Task 7: FontFamilyComboBox prefix/substring matching and popup ListView scrolling
    // -------------------------------------------------------------------------
    CHECK(QMetaObject::invokeMethod(mainWindow, "openStyles"), "cannot open StylesWindow");
    auto *stylesWindow = qobject_cast<QQuickWindow *>(mainWindow->property("stylesWindow").value<QObject *>());
    CHECK(stylesWindow && QTest::qWaitForWindowExposed(stylesWindow, 5000),
          "StylesWindow did not expose");
    QTest::qWait(60);
    QCoreApplication::processEvents();

    auto *fontCombo = visualChild(stylesWindow->contentItem(), QStringLiteral("stylesFontCombo"));
    CHECK(fontCombo != nullptr, "stylesFontCombo missing in StylesWindow");
    auto *fontEditor = qobject_cast<QQuickItem *>(fontCombo->property("contentItem").value<QObject *>());
    auto *fontIndicator = qobject_cast<QQuickItem *>(fontCombo->property("indicator").value<QObject *>());
    auto *fontPopup = fontCombo->property("popup").value<QObject *>();
    auto *fontList = fontPopup ? qobject_cast<QQuickItem *>(fontPopup->property("contentItem").value<QObject *>()) : nullptr;
    CHECK(fontEditor && fontIndicator && fontPopup && fontList && fontList->inherits("QQuickListView"),
          "FontFamilyComboBox internals missing");

    const QStringList families = prefs->installedFontFamilies();
    CHECK(families.size() > 16, "need >16 installed font families to verify scrolling:" << families.size());

    auto findExpectedMatch = [&](const QString &query) {
        const QString trimmed = query.trimmed();
        for (int i = 0; i < families.size(); ++i) {
            if (families.at(i).startsWith(trimmed, Qt::CaseInsensitive))
                return i;
        }
        for (int i = 0; i < families.size(); ++i) {
            if (families.at(i).contains(trimmed, Qt::CaseInsensitive))
                return i;
        }
        return -1;
    };

    // Pick a font in the latter third whose lowercase prefix first matches well past index 10.
    int lateMatchIdx = -1;
    QString latePrefix;
    for (int i = families.size() - 3; i >= families.size() / 2; --i) {
        const QString &fam = families.at(i);
        if (fam.size() < 4)
            continue;
        const QString candidate = fam.left(std::min<qsizetype>(5, fam.size())).toLower();
        const int matched = findExpectedMatch(candidate);
        if (matched >= 12) {
            lateMatchIdx = matched;
            latePrefix = candidate;
            break;
        }
    }
    CHECK(lateMatchIdx >= 12 && !latePrefix.isEmpty(), "could not find late font prefix candidate");

    auto evalQml = [](QObject *scope, const QString &expr) {
        QQmlExpression e(qmlContext(scope), scope, expr);
        return e.evaluate();
    };

    // Set partial prefix while popup is closed (preserving exact user prefix), then click indicator to open.
    fontEditor->forceActiveFocus();
    fontCombo->setProperty("editText", latePrefix);
    QCoreApplication::processEvents();
    CHECK(fontCombo->property("editText").toString() == latePrefix,
          "setting prefix did not populate editText:" << fontCombo->property("editText"));

    const QPoint indicatorCenter = fontIndicator->mapToScene(
        QPointF(fontIndicator->width() * 0.5, fontIndicator->height() * 0.5)).toPoint();
    QTest::mouseClick(stylesWindow, Qt::LeftButton, Qt::NoModifier, indicatorCenter);
    CHECK(QTest::qWaitFor([&] { return fontPopup->property("opened").toBool(); }, 2000),
          "FontFamilyComboBox popup did not open on indicator click");
    QCoreApplication::processEvents();

    CHECK(fontCombo->property("editText").toString() == latePrefix,
          "opening popup overwrote user prefix:" << fontCombo->property("editText"));
    CHECK(fontCombo->property("activeHighlightIndex").toInt() == lateMatchIdx
              && fontList->property("currentIndex").toInt() == lateMatchIdx,
          "popup did not highlight late match:" << lateMatchIdx
              << "active:" << fontCombo->property("activeHighlightIndex")
              << "listCurrent:" << fontList->property("currentIndex"));
    const double lateContentY = fontList->property("contentY").toDouble();
    CHECK(lateContentY > 0.0,
          "FontFamilyComboBox ListView did not scroll down to late match:" << lateContentY);
    QQuickItem *lateDelegate = nullptr;
    CHECK(QTest::qWaitFor([&] {
        lateDelegate = qobject_cast<QQuickItem *>(
            evalQml(fontCombo, QStringLiteral("popup.contentItem.itemAtIndex(%1)").arg(lateMatchIdx)).value<QObject *>());
        return lateDelegate && lateDelegate->isVisible() && lateDelegate->property("highlighted").toBool();
    }, 1500), "matched late delegate not visible or not highlighted");
    const double delTop = lateDelegate->y();
    const double delBottom = delTop + lateDelegate->height();
    CHECK(delTop >= lateContentY - 1.0 && delBottom <= lateContentY + fontList->height() + 1.0,
          "matched delegate outside viewport:" << delTop << delBottom << lateContentY << fontList->height());

    // Live typing while popup is already open follows along to a different font and arrow keys continue naturally.
    int midMatchIdx = -1;
    QString midPrefix;
    for (int i = families.size() / 3; i < families.size() * 2 / 3; ++i) {
        const QString &fam = families.at(i);
        if (fam.size() < 4)
            continue;
        const QString candidate = fam.left(std::min<qsizetype>(5, fam.size())).toLower();
        const int matched = findExpectedMatch(candidate);
        if (matched >= 10 && matched + 1 < families.size() && std::abs(matched - lateMatchIdx) >= 10) {
            midMatchIdx = matched;
            midPrefix = candidate;
            break;
        }
    }
    CHECK(midMatchIdx >= 10 && !midPrefix.isEmpty(), "could not find distinct mid font prefix candidate");
    fontCombo->setProperty("editText", midPrefix);
    QCoreApplication::processEvents();
    CHECK(fontCombo->property("editText").toString() == midPrefix,
          "live typing while open overwrote editText:" << fontCombo->property("editText"));
    CHECK(fontCombo->property("activeHighlightIndex").toInt() == midMatchIdx
              && fontList->property("currentIndex").toInt() == midMatchIdx
              && fontList->property("contentY").toDouble() > 0.0,
          "live typing while open did not reposition list:" << midMatchIdx
              << fontCombo->property("activeHighlightIndex") << fontList->property("contentY"));
    QTest::keyClick(stylesWindow, Qt::Key_Down);
    QCoreApplication::processEvents();
    CHECK(fontCombo->property("activeHighlightIndex").toInt() == midMatchIdx + 1,
          "Key_Down after live match did not advance from matched index:"
              << fontCombo->property("activeHighlightIndex") << "expected:" << (midMatchIdx + 1));

    // Close popup and verify both Alt+Down and plain Down open scrolled to the matched late font.
    QTest::keyClick(stylesWindow, Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&] { return !fontPopup->property("visible").toBool(); }, 1500),
          "FontFamilyComboBox popup did not close on Escape");
    fontEditor->forceActiveFocus();
    fontCombo->setProperty("editText", latePrefix);
    QCoreApplication::processEvents();
    QTest::keyClick(stylesWindow, Qt::Key_Down, Qt::AltModifier);
    CHECK(QTest::qWaitFor([&] { return fontPopup->property("opened").toBool(); }, 2000),
          "Alt+Down did not open FontFamilyComboBox popup");
    QCoreApplication::processEvents();
    CHECK(fontCombo->property("editText").toString() == latePrefix
              && fontCombo->property("activeHighlightIndex").toInt() == lateMatchIdx
              && fontList->property("contentY").toDouble() > 0.0,
          "Alt+Down did not jump to matched late font:"
              << fontCombo->property("activeHighlightIndex") << fontList->property("contentY"));
    QTest::keyClick(stylesWindow, Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&] { return !fontPopup->property("visible").toBool(); }, 1500),
          "FontFamilyComboBox popup did not close after Alt+Down");

    // Plain Down from closed state also opens scrolled to a substring match (non-prefix fallback).
    int subMatchIdx = -1;
    QString subQuery;
    for (int i = families.size() - 2; i >= 12; --i) {
        const QString &fam = families.at(i);
        if (fam.size() < 7)
            continue;
        const QString candidate = fam.mid(3, 4).toLower();
        if (candidate.trimmed().size() < 3)
            continue;
        bool anyPrefix = false;
        for (const QString &f : families) {
            if (f.startsWith(candidate, Qt::CaseInsensitive)) {
                anyPrefix = true;
                break;
            }
        }
        if (anyPrefix)
            continue;
        const int matched = findExpectedMatch(candidate);
        if (matched >= 10) {
            subMatchIdx = matched;
            subQuery = candidate;
            break;
        }
    }
    if (subMatchIdx >= 10) {
        fontEditor->forceActiveFocus();
        fontCombo->setProperty("editText", subQuery);
        QCoreApplication::processEvents();
        QTest::keyClick(stylesWindow, Qt::Key_Down);
        CHECK(QTest::qWaitFor([&] { return fontPopup->property("opened").toBool(); }, 2000),
              "Down key did not open FontFamilyComboBox popup");
        QCoreApplication::processEvents();
        CHECK(fontCombo->property("editText").toString() == subQuery
                  && fontCombo->property("activeHighlightIndex").toInt() == subMatchIdx
                  && fontList->property("contentY").toDouble() > 0.0,
              "Down key substring fallback mismatch:"
                  << subQuery << subMatchIdx << fontCombo->property("activeHighlightIndex")
                  << fontList->property("contentY"));
        QTest::keyClick(stylesWindow, Qt::Key_Escape);
        CHECK(QTest::qWaitFor([&] { return !fontPopup->property("visible").toBool(); }, 1500),
              "FontFamilyComboBox popup did not close after Down key");
    }

    // Real keyboard Ctrl+V prefix input (even with Qt inline completion) still scrolls to the match.
    fontEditor->forceActiveFocus();
    QGuiApplication::clipboard()->setText(latePrefix);
    QTest::keyClick(stylesWindow, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(stylesWindow, Qt::Key_V, Qt::ControlModifier);
    QCoreApplication::processEvents();
    QTest::mouseClick(stylesWindow, Qt::LeftButton, Qt::NoModifier, indicatorCenter);
    CHECK(QTest::qWaitFor([&] { return fontPopup->property("opened").toBool(); }, 2000),
          "FontFamilyComboBox popup did not open after keyboard paste");
    QCoreApplication::processEvents();
    CHECK(fontCombo->property("activeHighlightIndex").toInt() == lateMatchIdx
              && fontList->property("contentY").toDouble() > 0.0,
          "keyboard paste + open did not scroll to late match:"
              << fontCombo->property("activeHighlightIndex") << fontList->property("contentY"));
    QTest::keyClick(stylesWindow, Qt::Key_Escape);
    CHECK(QTest::qWaitFor([&] { return !fontPopup->property("visible").toBool(); }, 1500),
          "FontFamilyComboBox popup did not close after keyboard paste");

    stylesWindow->close();
    QCoreApplication::processEvents();

    qInfo() << "Stage 43 integration test passed";
    return 0;
}
