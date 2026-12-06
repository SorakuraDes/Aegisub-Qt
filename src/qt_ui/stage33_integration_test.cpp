#include "viewmodels/document_vm.h"
#include "automation/automation_vm.h"
#include "viewmodels/edit_box_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/theme_vm.h"
#include "viewmodels/translation_service.h"
#include "viewmodels/undo_manager.h"
#include "viewmodels/video_vm.h"
#include "stage17a_attachments_test.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest/QTest>

#include <cmath>
#include <vector>

namespace {
using namespace stage17a_attachments_test;

#define CHECK(condition, message) do { if (!(condition)) { \
    qCritical() << "Stage 33:" << __LINE__ << message; return 1; \
} } while (false)

double luminance(const QColor &color) {
    const auto linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

double contrast(const QColor &a, const QColor &b) {
    const double first = luminance(a), second = luminance(b);
    return (qMax(first, second) + 0.05) / (qMin(first, second) + 0.05);
}

QVariant configValue(const PreferencesViewModel &prefs, const char *key) {
    QFile file(prefs.configFilePath());
    if (!file.open(QIODevice::ReadOnly)) return {};
    QJsonValue value(QJsonDocument::fromJson(file.readAll()).object());
    for (const auto &part : QString::fromLatin1(key).split('/')) value = value.toObject().value(part);
    return value.toVariant();
}

void collectItemsByPrefix(QQuickItem *root, const QString &prefix, QList<QQuickItem *> &out) {
    if (!root) return;
    if (root->objectName().startsWith(prefix))
        out.append(root);
    for (auto *child : root->childItems())
        collectItemsByPrefix(child, prefix, out);
}

bool hasMacroNamed(const aegisub_qt::automation::AutomationViewModel &automation, const QString &name) {
    for (const auto &entry : automation.menu()) {
        if (entry.toMap().value(QStringLiteral("title")).toString() == name)
            return true;
    }
    return false;
}

bool writeLuaMacro(const QString &path, const QString &scriptName, const QString &macroTitle) {
    const QByteArray code = QStringLiteral(
        "script_name = \"%1\"\n"
        "aegisub.register_macro(\"%2\", \"Stage 33 test macro\", function(sub, sel) end)\n")
        .arg(scriptName, macroTitle).toUtf8();
    return writeBytes(path, code);
}

void clickWithModifiers(QQuickItem *item, Qt::KeyboardModifiers mods) {
    auto *win = item->window();
    const QPoint pt = item->mapToScene(QPointF(item->width() * 0.5, item->height() * 0.5)).toPoint();
    QTest::mouseClick(win, Qt::LeftButton, mods, pt);
    QCoreApplication::processEvents();
    QTest::qWait(50);
    QCoreApplication::processEvents();
}

} // namespace

int runStage33IntegrationTest(QQmlApplicationEngine &engine) {
    auto *ctx = engine.rootContext();
    const auto vm = [&](const char *name) { return object(ctx->contextProperty(QLatin1String(name))); };
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
    auto *prefs = qobject_cast<PreferencesViewModel *>(vm("preferencesVM"));
    auto *hotkeys = qobject_cast<HotkeyViewModel *>(vm("hotkeyVM"));
    auto *i18n = qobject_cast<TranslationService *>(vm("i18n"));
    auto *theme = qobject_cast<ThemeViewModel *>(vm("themeVM"));
    auto *document = qobject_cast<DocumentViewModel *>(vm("documentVM"));
    auto *grid = qobject_cast<SubtitleGridModel *>(vm("gridModel"));
    auto *editBox = qobject_cast<EditBoxViewModel *>(vm("editBoxVM"));
    auto *undo = qobject_cast<UndoManager *>(vm("undoVM"));
    auto *video = qobject_cast<VideoViewModel *>(vm("videoVM"));
    auto *automation = qobject_cast<aegisub_qt::automation::AutomationViewModel *>(vm("automationVM"));
    CHECK(window && prefs && hotkeys && i18n && theme && document && grid && editBox && undo && video && automation,
          "missing VMs or main window");
    CHECK(prefs->setOption(QStringLiteral("App/Auto/Load Linked Files"), 0), "cannot disable linked-file prompt");

    window->resize(1000, 700);
    window->show();
    window->requestActivate();
    QTest::qWait(80);
    QCoreApplication::processEvents();

    // 1. Verify 28 buttons and 6 separators exist in exact default_toolbar.json order,
    // with zero broken icon resources and no consecutive separators.
    auto *toolbar = visualItem(window->contentItem(), QStringLiteral("mainToolbar"));
    auto *flick = visualItem(window->contentItem(), QStringLiteral("mainToolbarFlickable"));
    CHECK(toolbar && flick && toolbar->isVisible() && toolbar->height() > 0,
          "main toolbar missing or hidden by default");

    const QStringList expectedCommands = {
        QStringLiteral("subtitle/new"),
        QStringLiteral("subtitle/open"),
        QStringLiteral("subtitle/save"),
        QStringLiteral("video/jump"),
        QStringLiteral("video/zoom/in"),
        QStringLiteral("video/zoom/out"),
        QStringLiteral("video/jump/start"),
        QStringLiteral("video/jump/end"),
        QStringLiteral("time/snap/start_video"),
        QStringLiteral("time/snap/end_video"),
        QStringLiteral("subtitle/select/visible"),
        QStringLiteral("time/snap/scene"),
        QStringLiteral("time/frame/current"),
        QStringLiteral("time/align"),
        QStringLiteral("tool/style/manager"),
        QStringLiteral("subtitle/properties"),
        QStringLiteral("subtitle/attachment"),
        QStringLiteral("tool/font_collector"),
        QStringLiteral("am/meta"),
        QStringLiteral("time/shift"),
        QStringLiteral("tool/style/assistant"),
        QStringLiteral("tool/translation_assistant"),
        QStringLiteral("tool/resampleres"),
        QStringLiteral("tool/time/postprocess"),
        QStringLiteral("tool/time/kanji"),
        QStringLiteral("subtitle/spellcheck"),
        QStringLiteral("app/options"),
        QStringLiteral("grid/tag/cycle_hiding"),
    };

    QList<QQuickItem *> buttons;
    QList<QQuickItem *> separators;
    collectItemsByPrefix(toolbar, QStringLiteral("toolbarButton/"), buttons);
    collectItemsByPrefix(toolbar, QStringLiteral("mainToolbarSeparator/"), separators);
    CHECK(buttons.size() == 28, "expected 28 toolbar buttons, got:" << buttons.size());
    CHECK(separators.size() == 6, "expected 6 toolbar separators, got:" << separators.size());

    qreal prevX = -1.0;
    for (int i = 0; i < expectedCommands.size(); ++i) {
        const auto &cmd = expectedCommands.at(i);
        auto *btn = visualItem(toolbar, QStringLiteral("toolbarButton/") + cmd);
        CHECK(btn && btn->isVisible() && btn->width() > 0 && btn->height() > 0,
              "missing or zero-sized toolbar button:" << cmd);
        const qreal sceneX = btn->mapToScene(QPointF(0, 0)).x();
        CHECK(sceneX > prevX, "toolbar buttons out of horizontal order at:" << cmd << sceneX << prevX);
        prevX = sceneX;

        const QVariant iconVar = btn->property("icon");
        const QUrl src = iconVar.isValid() ? iconVar.value<QVariantMap>().value(QStringLiteral("source")).toUrl() : QUrl();
        // QQuickIcon is a Q_GADGET value type; check source via QQmlExpression / QMetaProperty.
        QString qrcPath;
        if (src.isValid() && !src.isEmpty()) {
            qrcPath = src.toString();
        } else {
            const auto *mo = QMetaType(iconVar.metaType()).metaObject();
            CHECK(mo, "cannot inspect QQuickIcon metaObject for:" << cmd);
            const int propIdx = mo->indexOfProperty("source");
            CHECK(propIdx >= 0, "QQuickIcon missing source property");
            qrcPath = mo->property(propIdx).readOnGadget(iconVar.constData()).toUrl().toString();
        }
        CHECK(qrcPath.startsWith(QStringLiteral("qrc:/icons/")) && qrcPath.endsWith(QStringLiteral(".svg")),
              "unexpected icon URL for" << cmd << qrcPath);
        QFile iconFile(QStringLiteral(":/") + qrcPath.mid(5));
        CHECK(iconFile.open(QIODevice::ReadOnly), "broken qrc icon resource:" << qrcPath);
        const QByteArray svgData = iconFile.readAll();
        CHECK(svgData.contains("<svg") && svgData.size() > 50, "invalid SVG content:" << qrcPath);
    }

    // Verify no consecutive separators: every separator index has buttons on both sides.
    QList<int> sepIndices;
    for (auto *sep : separators) {
        const int idx = sep->objectName().section(u'/', 1, 1).toInt();
        sepIndices.append(idx);
    }
    std::sort(sepIndices.begin(), sepIndices.end());
    CHECK(sepIndices == QList<int>({3, 9, 16, 21, 23, 31}), "unexpected separator positions:" << sepIndices);

    // 2. Verify Validate / enabled states (clean vs dirty, no video vs video vs detached vs keyframes).
    const auto btn = [&](const char *cmd) {
        return visualItem(toolbar, QStringLiteral("toolbarButton/") + QLatin1String(cmd));
    };
    CHECK(!document->dirty() && !btn("subtitle/save")->isEnabled(), "Save button should be disabled when clean");
    CHECK(!video->hasVideo() && !btn("video/jump")->isEnabled() && !btn("video/zoom/in")->isEnabled() &&
          !btn("video/zoom/out")->isEnabled() && !btn("subtitle/select/visible")->isEnabled() &&
          !btn("time/snap/scene")->isEnabled() && !btn("time/align")->isEnabled(),
          "video-dependent buttons should be disabled without video");
    CHECK(btn("subtitle/new")->isEnabled() && btn("subtitle/open")->isEnabled() &&
          btn("tool/style/manager")->isEnabled() && btn("am/meta")->isEnabled() &&
          btn("app/options")->isEnabled() && btn("grid/tag/cycle_hiding")->isEnabled(),
          "always-enabled buttons should be enabled");

    // Dirty toggle enables Save; Undo disables Save again.
    editBox->setText(QStringLiteral("{\\b1}Stage 33 dirty check"));
    QCoreApplication::processEvents();
    CHECK(document->dirty() && btn("subtitle/save")->isEnabled(), "Save button did not enable when dirty");
    undo->undo();
    QCoreApplication::processEvents();
    CHECK(!document->dirty() && !btn("subtitle/save")->isEnabled(), "Save button did not disable after undo");

    // Open dummy video -> video buttons enable, snap/scene stays disabled (0 keyframes).
    CHECK(video->openDummyVideo(640, 360, 25, 250), "cannot open dummy video");
    QCoreApplication::processEvents();
    CHECK(btn("video/jump")->isEnabled() && btn("video/zoom/in")->isEnabled() && btn("video/zoom/out")->isEnabled() &&
          btn("video/jump/start")->isEnabled() && btn("video/jump/end")->isEnabled() &&
          btn("time/snap/start_video")->isEnabled() && btn("time/snap/end_video")->isEnabled() &&
          btn("subtitle/select/visible")->isEnabled() && btn("time/frame/current")->isEnabled() &&
          btn("time/align")->isEnabled(),
          "video buttons did not enable after opening video");
    CHECK(!btn("time/snap/scene")->isEnabled(), "snap/scene should remain disabled with 0 keyframes");

    // Load keyframes -> snap/scene enables.
    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "cannot create temp dir");
    const QString kfPath = tempDir.filePath(QStringLiteral("keyframes.txt"));
    CHECK(writeBytes(kfPath, "# keyframe format v1\nfps 0\n0\n50\n100\n"), "cannot write keyframes");
    CHECK(video->loadKeyframesFile(kfPath), "cannot load keyframes");
    QCoreApplication::processEvents();
    CHECK(video->keyframeCount() > 0 && btn("time/snap/scene")->isEnabled(),
          "snap/scene did not enable with keyframes");

    // Detach video -> zoom in/out disable, jump remains enabled; re-attach -> zoom in/out re-enable.
    CHECK(hotkeys->dispatch(QStringLiteral("video/detach")), "cannot detach video");
    QTest::qWait(50);
    QCoreApplication::processEvents();
    CHECK(video->detached() && !btn("video/zoom/in")->isEnabled() && !btn("video/zoom/out")->isEnabled() &&
          btn("video/jump")->isEnabled(),
          "zoom buttons did not disable while video detached");
    CHECK(hotkeys->dispatch(QStringLiteral("video/detach")), "cannot re-attach video");
    QTest::qWait(50);
    QCoreApplication::processEvents();
    CHECK(!video->detached() && btn("video/zoom/in")->isEnabled() && btn("video/zoom/out")->isEnabled(),
          "zoom buttons did not re-enable after video re-attached");

    // 3. Test subtitle/select/visible behavior.
    const QString assPath = tempDir.filePath(QStringLiteral("stage33.ass"));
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
        "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\\b1}Line Zero\n"
        "Dialogue: 0,0:00:01.50,0:00:03.00,Default,,0,0,0,,{\\i1}Line One\n"
        "Dialogue: 0,0:00:02.00,0:00:03.50,Default,,0,0,0,,{\\u1}Line Two\n";
    CHECK(writeBytes(assPath, assContent), "cannot write stage33.ass");
    CHECK(document->openLocalPath(assPath), "cannot open stage33.ass");
    QCoreApplication::processEvents();
    CHECK(grid->lineCount() == 3, "expected 3 lines in stage33.ass");

    // Seek to frame 55 (2200ms at 25fps): lines 1 and 2 are visible.
    video->seekFrame(55);
    QCoreApplication::processEvents();
    clickWithModifiers(btn("subtitle/select/visible"), Qt::NoModifier);
    CHECK(grid->sortedSelectedRows() == QList<int>({1, 2}) && grid->activeRow() == 1,
          "subtitle/select/visible selected wrong rows:" << grid->sortedSelectedRows() << "active:" << grid->activeRow());

    // Seek to frame 150 (6000ms): no lines visible -> empty selection.
    video->seekFrame(150);
    QCoreApplication::processEvents();
    clickWithModifiers(btn("subtitle/select/visible"), Qt::NoModifier);
    CHECK(grid->selectionCount() == 0, "subtitle/select/visible should clear selection on blank frame");
    grid->selectSingle(0);
    QCoreApplication::processEvents();

    // 4. Test grid/tag/cycle_hiding behavior (0 -> 1 -> 2 -> 0).
    CHECK(grid->tagDisplayMode() == 0, "expected initial tagDisplayMode == 0");
    const auto displayTextRow0 = [&] {
        return grid->data(grid->index(0), SubtitleGridModel::DisplayTextRole).toString();
    };
    CHECK(displayTextRow0() == QStringLiteral("{\\b1}Line Zero"), "unexpected ShowTags text:" << displayTextRow0());
    clickWithModifiers(btn("grid/tag/cycle_hiding"), Qt::NoModifier);
    CHECK(grid->tagDisplayMode() == 1 && displayTextRow0().contains(QStringLiteral("Line Zero")) &&
          !displayTextRow0().contains(QStringLiteral("\\b1")),
          "SimplifyTags failed:" << grid->tagDisplayMode() << displayTextRow0());
    clickWithModifiers(btn("grid/tag/cycle_hiding"), Qt::NoModifier);
    CHECK(grid->tagDisplayMode() == 2 && displayTextRow0() == QStringLiteral("Line Zero"),
          "HideTags failed:" << grid->tagDisplayMode() << displayTextRow0());
    clickWithModifiers(btn("grid/tag/cycle_hiding"), Qt::NoModifier);
    CHECK(grid->tagDisplayMode() == 0 && displayTextRow0() == QStringLiteral("{\\b1}Line Zero"),
          "Cycle back to ShowTags failed:" << grid->tagDisplayMode() << displayTextRow0());

    // 5. Test am/meta (plain click -> manager, Ctrl+click -> reloadAutoload, Ctrl+Shift+click -> reloadAll).
    const QString autoDir = tempDir.filePath(QStringLiteral("autoload"));
    const QString localDir = tempDir.filePath(QStringLiteral("local"));
    CHECK(QDir().mkpath(autoDir) && QDir().mkpath(localDir), "cannot create automation test dirs");
    const QString autoLua = QDir(autoDir).filePath(QStringLiteral("stage33_auto.lua"));
    const QString localLua = QDir(localDir).filePath(QStringLiteral("stage33_local.lua"));
    CHECK(writeLuaMacro(autoLua, QStringLiteral("Stage33Auto"), QStringLiteral("Stage33AutoV1")), "cannot write auto lua");
    CHECK(writeLuaMacro(localLua, QStringLiteral("Stage33Local"), QStringLiteral("Stage33LocalV1")), "cannot write local lua");
    const QString origAutoload = prefs->option(QStringLiteral("Path/Automation/Autoload")).toString();
    CHECK(prefs->setOption(QStringLiteral("Path/Automation/Autoload"), autoDir), "cannot override autoload path");
    automation->reloadAutoload();
    automation->addScripts({QUrl::fromLocalFile(localLua)});
    QCoreApplication::processEvents();
    CHECK(hasMacroNamed(*automation, QStringLiteral("Stage33AutoV1")) &&
          hasMacroNamed(*automation, QStringLiteral("Stage33LocalV1")),
          "initial Stage 33 automation macros missing");

    // Plain click opens Automation Manager dialog.
    auto *amDialog = window->findChild<QObject *>(QStringLiteral("automationManagerDialog"));
    CHECK(amDialog, "automationManagerDialog not found");
    clickWithModifiers(btn("am/meta"), Qt::NoModifier);
    CHECK(QTest::qWaitFor([&] { return amDialog->property("visible").toBool(); }, timeout),
          "plain click on am/meta did not open Automation Manager");
    QMetaObject::invokeMethod(amDialog, "close");
    CHECK(QTest::qWaitFor([&] { return !amDialog->property("visible").toBool(); }, timeout),
          "cannot close Automation Manager");

    // Modify both scripts; Ctrl+click reloads autoload ONLY.
    CHECK(writeLuaMacro(autoLua, QStringLiteral("Stage33Auto"), QStringLiteral("Stage33AutoV2")), "cannot update auto lua");
    CHECK(writeLuaMacro(localLua, QStringLiteral("Stage33Local"), QStringLiteral("Stage33LocalV2")), "cannot update local lua");
    clickWithModifiers(btn("am/meta"), Qt::ControlModifier);
    CHECK(QTest::qWaitFor([&] { return hasMacroNamed(*automation, QStringLiteral("Stage33AutoV2")); }, timeout),
          "Ctrl+click on am/meta did not reload autoload scripts");
    CHECK(hasMacroNamed(*automation, QStringLiteral("Stage33LocalV1")) &&
          !hasMacroNamed(*automation, QStringLiteral("Stage33LocalV2")),
          "Ctrl+click on am/meta unexpectedly reloaded local scripts");
    CHECK(!amDialog->property("visible").toBool(), "Ctrl+click on am/meta should not open Automation Manager");

    // Ctrl+Shift+click reloads BOTH autoload and local scripts.
    CHECK(writeLuaMacro(autoLua, QStringLiteral("Stage33Auto"), QStringLiteral("Stage33AutoV3")), "cannot update auto lua v3");
    clickWithModifiers(btn("am/meta"), Qt::ControlModifier | Qt::ShiftModifier);
    CHECK(QTest::qWaitFor([&] {
        return hasMacroNamed(*automation, QStringLiteral("Stage33AutoV3")) &&
               hasMacroNamed(*automation, QStringLiteral("Stage33LocalV2"));
    }, timeout), "Ctrl+Shift+click on am/meta did not reload all scripts");
    CHECK(!amDialog->property("visible").toBool(), "Ctrl+Shift+click on am/meta should not open Automation Manager");

    // Restore autoload path.
    CHECK(prefs->setOption(QStringLiteral("Path/Automation/Autoload"), origAutoload), "cannot restore autoload path");
    automation->reloadAutoload();

    // 6. Test app/toggle/toolbar, View menu label, App/Show Toolbar, and App/Toolbar Icon Size sync + persistence.
    auto *toggleMenu = window->findChild<QObject *>(QStringLiteral("toggleToolbarMenuItem"));
    CHECK(toggleMenu, "toggleToolbarMenuItem missing from View menu");
    CHECK(prefs->showToolbar() && toggleMenu->property("text").toString() == QStringLiteral("Hide Toolbar"),
          "unexpected initial toggle toolbar menu text:" << toggleMenu->property("text"));

    CHECK(hotkeys->dispatch(QStringLiteral("app/toggle/toolbar")), "cannot dispatch app/toggle/toolbar");
    QCoreApplication::processEvents();
    QTest::qWait(30);
    CHECK(!prefs->showToolbar() && !toolbar->isVisible() && toolbar->height() == 0 &&
          toggleMenu->property("text").toString() == QStringLiteral("Show Toolbar") &&
          !configValue(*prefs, "App/Show Toolbar").toBool(),
          "toolbar did not hide or persist on app/toggle/toolbar");

    CHECK(prefs->setOption(QStringLiteral("App/Show Toolbar"), true), "cannot re-enable App/Show Toolbar");
    QCoreApplication::processEvents();
    QTest::qWait(30);
    CHECK(prefs->showToolbar() && toolbar->isVisible() && toolbar->height() > 0 &&
          toggleMenu->property("text").toString() == QStringLiteral("Hide Toolbar") &&
          configValue(*prefs, "App/Show Toolbar").toBool(),
          "toolbar did not re-show from App/Show Toolbar preference");

    const qreal h16 = toolbar->height();
    const qreal bw16 = btn("subtitle/new")->width();
    CHECK(prefs->setOption(QStringLiteral("App/Toolbar Icon Size"), 24), "cannot set Toolbar Icon Size to 24");
    QCoreApplication::processEvents();
    QTest::qWait(30);
    const qreal h24 = toolbar->height();
    const qreal bw24 = btn("subtitle/new")->width();
    CHECK(h24 > h16 && bw24 > bw16 && configValue(*prefs, "App/Toolbar Icon Size").toInt() == 24,
          "toolbar did not resize for icon size 24:" << h16 << h24 << bw16 << bw24);

    CHECK(prefs->setOption(QStringLiteral("App/Toolbar Icon Size"), 32), "cannot set Toolbar Icon Size to 32");
    QCoreApplication::processEvents();
    QTest::qWait(30);
    const qreal h32 = toolbar->height();
    CHECK(h32 > h24 && configValue(*prefs, "App/Toolbar Icon Size").toInt() == 32,
          "toolbar did not resize for icon size 32:" << h24 << h32);

    // 7. Narrow 880px overflow safety (both iconSize 32 and iconSize 16).
    window->resize(880, 570);
    QCoreApplication::processEvents();
    QTest::qWait(40);
    CHECK(window->width() == 880 && toolbar->width() <= 880.0,
          "toolbar expanded narrow 880px window at iconSize 32:" << window->width() << toolbar->width());
    CHECK(flick->property("contentWidth").toDouble() > flick->width(),
          "expected horizontal scroll overflow at 880px with iconSize 32");

    CHECK(prefs->setOption(QStringLiteral("App/Toolbar Icon Size"), 16), "cannot restore Toolbar Icon Size to 16");
    QCoreApplication::processEvents();
    QTest::qWait(40);
    CHECK(window->width() == 880 && toolbar->width() <= 880.0 &&
          flick->property("contentWidth").toDouble() <= flick->width(),
          "default iconSize 16 should fit cleanly inside 880px:" << flick->property("contentWidth") << flick->width());

    // 8. Tooltip localization + live hotkey suffix update.
    CHECK(i18n->setLanguage(QStringLiteral("en_US")), "cannot switch to en_US");
    QCoreApplication::processEvents();
    const QString saveTipEn = btn("subtitle/save")->property("tooltipText").toString();
    const QString alignTipEn = btn("time/align")->property("tooltipText").toString();
    CHECK(saveTipEn.contains(QStringLiteral("Save the current subtitles")) &&
          saveTipEn.contains(QStringLiteral("Ctrl+S")),
          "unexpected English save tooltip:" << saveTipEn);
    CHECK(alignTipEn.contains(QStringLiteral("KP_TAB")),
          "unexpected English align tooltip:" << alignTipEn);

    // Rebind subtitle/save and verify tooltip updates live.
    CHECK(hotkeys->rebind(QStringLiteral("Default"), QStringLiteral("subtitle/save"),
                          QStringLiteral("Ctrl-S"), QStringLiteral("Ctrl-F9")),
          "cannot rebind subtitle/save");
    QCoreApplication::processEvents();
    const QString saveTipRebound = btn("subtitle/save")->property("tooltipText").toString();
    CHECK(saveTipRebound.contains(QStringLiteral("Ctrl+F9")),
          "save tooltip did not update after rebind:" << saveTipRebound);
    CHECK(hotkeys->restoreDefaults(), "cannot restore default hotkeys");
    QCoreApplication::processEvents();
    CHECK(btn("subtitle/save")->property("tooltipText").toString().contains(QStringLiteral("Ctrl+S")),
          "save tooltip did not restore Ctrl+S");

    // Switch to zh_CN and verify localized tooltip + hotkey suffix + View menu text.
    CHECK(i18n->setLanguage(QStringLiteral("zh_CN")), "cannot switch to zh_CN");
    QCoreApplication::processEvents();
    const QString saveTipZh = btn("subtitle/save")->property("tooltipText").toString();
    CHECK(QRegularExpression(QStringLiteral("\\p{Han}")).match(saveTipZh).hasMatch() &&
          saveTipZh.contains(QStringLiteral("Ctrl+S")),
          "unexpected zh_CN save tooltip:" << saveTipZh);
    CHECK(toggleMenu->property("text").toString() == QStringLiteral("隐藏工具栏"),
          "unexpected zh_CN Hide Toolbar menu text:" << toggleMenu->property("text"));

    // 9. Contrast verification and optional screenshots (EN/zh_CN x Light/Dark).
    window->resize(1000, 700);
    QTest::mouseMove(window, QPoint(4, 4));
    // Keep document dirty so both enabled (e.g. Save) and enabled video buttons show crisp contrast.
    editBox->setText(QStringLiteral("{\\b1}Stage 33 preview"));
    QCoreApplication::processEvents();

    const QString screenshotDir = qEnvironmentVariable("AEGISUB_STAGE33_SCREENSHOTS");
    if (!screenshotDir.isEmpty())
        CHECK(QDir().mkpath(screenshotDir), "cannot create screenshot directory");

    for (const auto &lang : {QStringLiteral("en_US"), QStringLiteral("zh_CN")}) {
        CHECK(i18n->setLanguage(lang), "cannot set language for screenshot");
        for (bool dark : {false, true}) {
            theme->setDarkMode(dark);
            QCoreApplication::processEvents();
            QTest::qWait(80);
            const double iconContrast = contrast(theme->onSurface(), theme->surfaceContainer());
            qInfo() << "Stage 33 contrast" << lang << (dark ? "dark" : "light") << iconContrast;
            CHECK(iconContrast >= 4.5, "toolbar icon contrast below 4.5:" << iconContrast);
            if (!screenshotDir.isEmpty()) {
                QTest::qWait(120);
                const QString name = QStringLiteral("toolbar-%1-%2.png")
                    .arg(lang, dark ? QStringLiteral("dark") : QStringLiteral("light"));
                CHECK(window->grabWindow().save(QDir(screenshotDir).filePath(name)),
                      "cannot save screenshot:" << name);
            }
        }
    }

    if (!screenshotDir.isEmpty()) {
        CHECK(i18n->setLanguage(QStringLiteral("en_US")), "cannot set en_US for narrow screenshot");
        theme->setDarkMode(true);
        window->resize(880, 570);
        QCoreApplication::processEvents();
        QTest::qWait(120);
        CHECK(window->grabWindow().save(QDir(screenshotDir).filePath(QStringLiteral("toolbar-880px-dark.png"))),
              "cannot save 880px screenshot");
    }

    video->closeVideo();
    CHECK(i18n->setLanguage(QStringLiteral("en_US")), "cannot reset language");
    qInfo() << "Stage 33 passed";
    return 0;
}
