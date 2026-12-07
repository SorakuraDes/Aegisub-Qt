#include "viewmodels/assistant_vms.h"
#include "../ass_dialogue.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/theme_vm.h"
#include "viewmodels/translation_service.h"
#include "viewmodels/video_vm.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

namespace {

#define CHECK(condition) do { \
    if (!(condition)) { \
        qCritical() << "Stage 25:" << __LINE__ << #condition; \
        return 1; \
    } \
} while (false)

constexpr auto fixture = R"ASS([Script Info]
ScriptType: v4.00+
PlayResX: 640
PlayResY: 360
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
Style: Dialogue,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
Style: Dialogue Alt,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.20,0:00:00.64,Default,,0,0,0,,甲{\i1}乙{\i0}丙
Dialogue: 0,0:00:01.20,0:00:02.00,Default,,0,0,0,,{\i1}   {\i0}{comment}{\p1}m 0 0 l 20 20{\p0}
Dialogue: 0,0:00:02.20,0:00:03.00,Default,,0,0,0,,Last {unterminated
)ASS";

template<class T>
T *vm(QQmlApplicationEngine &engine, const char *name) {
    return qobject_cast<T *>(engine.rootContext()->contextProperty(QString::fromLatin1(name)).value<QObject *>());
}

bool activate(QQuickWindow *window) {
    if (!QTest::qWaitFor([&] { return window->isVisible(); }, 2000))
        return false;
    window->requestActivate();
    if (!QTest::qWaitFor([&] { return QGuiApplication::focusWindow() == window; }, 2000))
        return false;
    QCoreApplication::processEvents();
    return true;
}

bool takeScreenshot(QQuickWindow *window, const QDir &dir, const QString &name) {
    QTest::qWait(120);
    const auto frame = window->grabWindow();
    return !frame.isNull() && frame.pixelColor(1, 1).alpha() == 255 && frame.save(dir.filePath(name));
}

QQuickItem *findItem(QQuickItem *parent, const QString &name) {
    if (parent->objectName() == name)
        return parent;
    for (auto *child : parent->childItems()) {
        if (auto *item = findItem(child, name))
            return item;
    }
    return nullptr;
}

} // namespace

int runStage25IntegrationTest(QQmlApplicationEngine &engine) {
    auto *main = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    auto *style = main->findChild<QQuickWindow *>("stylingAssistantDialog");
    auto *translate = main->findChild<QQuickWindow *>("translationAssistantDialog");
    auto *notice = main->findChild<QObject *>("translationAssistantNotice");
    auto *document = vm<DocumentViewModel>(engine, "documentVM");
    auto *grid = vm<SubtitleGridModel>(engine, "gridModel");
    auto *video = vm<VideoViewModel>(engine, "videoVM");
    auto *audio = vm<AudioViewModel>(engine, "audioVM");
    auto *hotkeys = vm<HotkeyViewModel>(engine, "hotkeyVM");
    auto *preferences = vm<PreferencesViewModel>(engine, "preferencesVM");
    auto *theme = vm<ThemeViewModel>(engine, "themeVM");
    auto *i18n = vm<TranslationService>(engine, "i18n");
    auto *translator = vm<TranslationAssistantViewModel>(engine, "translationAssistantVM");
    CHECK(style && translate && notice && document && grid && video && audio && hotkeys &&
          preferences && theme && i18n && translator);
    auto *styleField = style->findChild<QQuickItem *>("stylingAssistantStyle");
    auto *styleList = style->findChild<QQuickItem *>("stylingAssistantStyles");
    auto *input = translate->findChild<QQuickItem *>("translationAssistantInput");
    auto *original = translate->findChild<QQuickItem *>("translationAssistantOriginal");
    CHECK(styleField && styleList && input && original);

    QFile defaultKeys(":/default_hotkey.json");
    CHECK(defaultKeys.open(QIODevice::ReadOnly));
    QSet<QString> defaultCommands, managedCommands;
    const auto defaults = QJsonDocument::fromJson(defaultKeys.readAll()).object();
    for (const auto &context : defaults) {
        for (const auto &id : context.toObject().keys())
            defaultCommands.insert(id);
    }
    for (const auto &value : hotkeys->rows({}, {})) {
        const auto row = value.toMap();
        if (row.value("managed").toBool())
            managedCommands.insert(row.value("command").toString());
    }
    CHECK(defaultCommands.size() == 91);
    CHECK((defaultCommands - managedCommands).isEmpty());

    QTemporaryDir dir;
    CHECK(dir.isValid());
    QFile ass(dir.filePath("assistants.ass"));
    CHECK(ass.open(QIODevice::WriteOnly));
    CHECK(ass.write(fixture) == QByteArray(fixture).size());
    ass.close();
    CHECK(document->openLocalPath(ass.fileName()));
    CHECK(video->openDummyVideo(320, 180, 25, 125));
    CHECK(audio->openDummyAudio());
    grid->selectSingle(0);

    CHECK(hotkeys->dispatch("tool/style/assistant") && activate(style));
    CHECK(style->modality() == Qt::NonModal);
    CHECK(QTest::qWaitFor([&] { return styleField->hasActiveFocus(); }, 2000));
    CHECK(QTest::qWaitFor([&] { return styleField->property("selectedText").toString() == "Default"; }, 2000));
    QTest::keyClick(style, Qt::Key_D);
    QTest::keyClick(style, Qt::Key_I);
    CHECK(styleField->property("text").toString() == "Dialogue");
    CHECK(styleField->property("selectionStart").toInt() == 2);
    QTest::keyClick(style, Qt::Key_Backspace);
    CHECK(styleField->property("text").toString() == "Default");
    CHECK(styleField->property("selectionStart").toInt() == 1);
    QTest::keyClick(style, Qt::Key_X);
    CHECK(styleField->property("invalid").toBool());
    QTest::keyClick(style, Qt::Key_F8);
    CHECK(grid->getActiveDialogue()->Style.get() == "Default");
    QTest::keyClick(style, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(style, Qt::Key_D);
    QTest::keyClick(style, Qt::Key_I);
    CHECK(styleField->property("text").toString() == "Dialogue");
    QTest::keyClick(style, Qt::Key_F8);
    CHECK(grid->activeRow() == 0 && grid->getActiveDialogue()->Style.get() == "Dialogue");

    QTest::keyClick(style, Qt::Key_Return);
    CHECK(grid->activeRow() == 1 && video->currentFrame() == video->frameAtTimeMs(1200, false));
    QTest::keyClick(style, Qt::Key_PageDown);
    QTest::keyClick(style, Qt::Key_PageDown);
    CHECK(grid->activeRow() == 2);
    QTest::keyClick(style, Qt::Key_PageUp);
    CHECK(grid->activeRow() == 1);
    QTest::keyClick(style, Qt::Key_Home);
    CHECK(video->isPlaying() && audio->isPlaying());
    CHECK(QTest::qWaitFor([&] { return !video->isPlaying() && !audio->isPlaying(); }, 2500));
    CHECK(video->currentFrame() == video->frameAtTimeMs(2000, true));
    QTest::keyClick(style, Qt::Key_End);
    CHECK(audio->isPlaying() && !video->isPlaying());
    auto *listContent = styleList->property("contentItem").value<QQuickItem *>();
    CHECK(listContent);
    const auto listPoint = [&](const QString &name) {
        for (auto *row : listContent->childItems()) {
            if (row->objectName() == "stylingAssistantStyleRow" && row->property("text").toString() == name)
                return row->mapToScene(QPointF(30, row->height() / 2)).toPoint();
        }
        return QPoint(-1, -1);
    };
    const auto dialogue = listPoint("Dialogue");
    const auto alt = listPoint("Dialogue Alt");
    CHECK(dialogue.x() >= 0 && alt.x() >= 0);
    QTest::mouseClick(style, Qt::LeftButton, Qt::NoModifier, dialogue);
    CHECK(QTest::qWaitFor([&] { return grid->dialogueAt(1)->Style.get() == "Dialogue"; }, 1200));
    CHECK(grid->activeRow() == 1);
    QTest::mouseDClick(style, Qt::LeftButton, Qt::NoModifier, alt);
    CHECK(QTest::qWaitFor([&] { return grid->activeRow() == 2; }, 1200));
    CHECK(grid->dialogueAt(1)->Style.get() == "Dialogue Alt");
    style->close();

    CHECK(activate(main));
    QTest::keyClick(main, Qt::Key_Z, Qt::ControlModifier);
    CHECK(grid->dialogueAt(1)->Style.get() == "Dialogue");
    QTest::keyClick(main, Qt::Key_Z, Qt::ControlModifier);
    CHECK(grid->dialogueAt(1)->Style.get() == "Default");
    QTest::keyClick(main, Qt::Key_Z, Qt::ControlModifier);
    CHECK(grid->dialogueAt(0)->Style.get() == "Dialogue");
    QTest::keyClick(main, Qt::Key_Z, Qt::ControlModifier);
    CHECK(grid->dialogueAt(0)->Style.get() == "Default");
    grid->selectSingle(0);

    CHECK(hotkeys->dispatch("tool/translation_assistant") && activate(translate));
    CHECK(QTest::qWaitFor([&] { return input->hasActiveFocus(); }, 2000));
    CHECK(translate->modality() == Qt::WindowModal);
    CHECK(translator->lineNumber() == 1 && translator->lineCount() == 3);
    CHECK(translator->currentBlock() == QStringLiteral("甲"));
    QInputMethodEvent composing(QStringLiteral("zhong"), {});
    QCoreApplication::sendEvent(input, &composing);
    QTest::keyClick(translate, Qt::Key_Return);
    CHECK(translator->currentBlock() == QStringLiteral("甲"));
    QInputMethodEvent composed;
    QCoreApplication::sendEvent(input, &composed);
    CHECK(original->property("text").toString().contains(QStringLiteral("{\\i1}")));
    CHECK(translator->originalHtml("#0000ff").contains(QStringLiteral("甲</b>{\\i1}乙")));
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->currentBlock() == QStringLiteral("乙"));
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->currentBlock() == QStringLiteral("丙"));
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->currentBlock() == "Last ");
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->currentBlock() == "{unterminated");
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->lineNumber() == 3 && translate->isVisible());
    QTest::keyClick(translate, Qt::Key_PageUp);
    CHECK(translator->currentBlock() == "Last ");
    QTest::keyClick(translate, Qt::Key_PageUp);
    CHECK(translator->currentBlock() == QStringLiteral("丙"));
    QTest::keyClick(translate, Qt::Key_PageUp);
    CHECK(translator->currentBlock() == QStringLiteral("乙"));
    QTest::keyClick(translate, Qt::Key_Insert);
    QTest::keyClick(translate, Qt::Key_Return, Qt::ShiftModifier);
    QTest::keyClick(translate, Qt::Key_B);
    CHECK(input->property("text").toString() == QStringLiteral("乙\nb"));
    QTest::keyClick(translate, Qt::Key_F8);
    CHECK(translator->currentBlock() == QStringLiteral("乙\\Nb") && input->property("text").toString().isEmpty());
    CHECK(grid->dialogueAt(0)->Text.get() == QStringLiteral("甲{\\i1}乙\\Nb{\\i0}丙").toStdString());
    QTest::keyClick(translate, Qt::Key_S, Qt::ControlModifier);
    CHECK(document->dirty());
    CHECK(preferences->setOption("Audio/Medusa Timing Hotkeys", true));
    QTest::keyClick(translate, Qt::Key_Enter, Qt::KeypadModifier);
    CHECK(translator->lineNumber() == 3 && translator->currentBlock() == "Last ");
    CHECK(grid->dialogueAt(0)->Text.get() == QStringLiteral("甲{\\i1}乙\\Nb{\\i0}丙").toStdString());
    grid->selectSingle(0);
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->currentBlock() == QStringLiteral("乙\\Nb"));
    CHECK(preferences->setOption("Audio/Medusa Timing Hotkeys", false));
    QTest::keyClick(translate, Qt::Key_Insert);
    QTest::keyClick(translate, Qt::Key_Enter, Qt::KeypadModifier);
    CHECK(translator->currentBlock() == QStringLiteral("丙"));
    translate->close();

    CHECK(activate(main));
    QTest::keyClick(main, Qt::Key_Z, Qt::ControlModifier);
    QTest::keyClick(main, Qt::Key_Z, Qt::ControlModifier);
    CHECK(grid->dialogueAt(0)->Text.get() == QStringLiteral("甲{\\i1}乙{\\i0}丙").toStdString());
    const QString skipKey = "Tool/Translation Assistant/Skip Whitespace";
    preferences->setPreferencePage(4);
    CHECK(hotkeys->dispatch("app/options"));
    auto *settings = qobject_cast<QQuickWindow *>(main->property("preferencesWindow").value<QObject *>());
    CHECK(settings && activate(settings));
    auto *skip = findItem(settings->contentItem(), skipKey);
    CHECK(skip && skip->property("checked").toBool());
    CHECK(skip->setProperty("checked", false) && QMetaObject::invokeMethod(skip, "toggled"));
    CHECK(!preferences->option(skipKey).toBool());
    settings->close();
    QFile config(preferences->configFilePath());
    CHECK(config.open(QIODevice::ReadOnly));
    const auto persisted = QJsonDocument::fromJson(config.readAll()).object()
        .value("Tool").toObject().value("Translation Assistant").toObject().value("Skip Whitespace");
    config.close();
    CHECK(persisted.isBool() && !persisted.toBool());
    grid->selectSingle(1);
    CHECK(hotkeys->dispatch("tool/translation_assistant") && activate(translate));
    CHECK(translator->lineNumber() == 2 && translator->currentBlock() == "   ");
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->lineNumber() == 3);
    QTest::keyClick(translate, Qt::Key_PageDown);
    CHECK(translator->currentBlock() == "{unterminated");
    QTest::keyClick(translate, Qt::Key_Insert);
    QTest::keyClick(translate, Qt::Key_Return);
    CHECK(!translate->isVisible() && notice->property("visible").toBool());
    CHECK(notice->property("message").toString() == i18n->t("No more lines to translate."));
    CHECK(QMetaObject::invokeMethod(notice, "close"));
    CHECK(QTest::qWaitFor([&] { return !notice->property("visible").toBool(); }, 1500));
    grid->selectSingle(1);
    CHECK(hotkeys->dispatch("tool/translation_assistant") && activate(translate));
    CHECK(QTest::qWaitFor([&] { return input->hasActiveFocus(); }, 2000));
    QTest::keyClick(translate, Qt::Key_Delete, Qt::ControlModifier);
    CHECK(grid->lineCount() == 2);
    CHECK(QTest::qWaitFor([&] { return translator->currentBlock() == "Last "; }, 1000));
    QTest::keyClick(translate, Qt::Key_X);
    translate->close();
    CHECK(grid->dialogueAt(1)->Text.get() == "Last {unterminated");
    CHECK(preferences->setOption(skipKey, true));
    CHECK(document->newDocument());
    CHECK(hotkeys->dispatch("tool/translation_assistant"));
    CHECK(!translate->isVisible() && notice->property("visible").toBool());
    CHECK(notice->property("message").toString() == i18n->t("There is nothing to translate in the file."));
    CHECK(QMetaObject::invokeMethod(notice, "close"));
    CHECK(QTest::qWaitFor([&] { return !notice->property("visible").toBool(); }, 1500));

    const auto screenshotPath = qEnvironmentVariable("AEGISUB_STAGE25_SCREENSHOTS");
    if (!screenshotPath.isEmpty()) {
        CHECK(QDir().mkpath(screenshotPath));
        CHECK(document->openLocalPath(ass.fileName()));
        for (const QString &locale : {QStringLiteral("en_US"), QStringLiteral("zh_CN")}) {
            CHECK(i18n->setLanguage(locale));
            for (const bool dark : {true, false}) {
                theme->setDarkMode(dark);
                const QString suffix = locale + (dark ? "-dark.png" : "-light.png");
                grid->selectSingle(0);
                CHECK(hotkeys->dispatch("tool/style/assistant") && activate(style));
                CHECK(takeScreenshot(style, QDir(screenshotPath), "styling-" + suffix));
                style->close();
                CHECK(hotkeys->dispatch("tool/translation_assistant") && activate(translate));
                CHECK(takeScreenshot(translate, QDir(screenshotPath), "translation-" + suffix));
                translate->close();
            }
        }
    }
    qInfo() << "Stage 25 assistants and hotkeys passed (91/91 default command IDs)";
    return 0;
}
