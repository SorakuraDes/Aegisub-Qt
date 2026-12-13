// Must come before any Qt header: agi::signal (via ass_file.h) has a member
// named `slots`, and Qt defines `signals`/`slots` as macros.
#include "../ass_file.h"

#include <libaegisub/exception.h>

#include "aegisub_core.h"
#include "asr/asr_vm.h"
#include "qt_background_runner.h"
#include "automation/automation_vm.h"
#include "audio_waveform_item.h"
#include "video_bridge.h"
#include "video_viewport_item.h"
#include "visual_overlay_item.h"
#include "viewmodels/visual_tools_vm.h"
#include "viewmodels/about_vm.h"
#include "viewmodels/app_info_vm.h"
#include "viewmodels/audio_vm.h"
#include "viewmodels/karaoke_vm.h"
#include "viewmodels/kanji_timer_vm.h"
#include "viewmodels/document_vm.h"
#include "viewmodels/edit_box_vm.h"
#include "viewmodels/preferences_vm.h"
#include "viewmodels/hotkey_vm.h"
#include "viewmodels/assistant_vms.h"
#include "viewmodels/spell_checker_vm.h"
#include "viewmodels/timing_processor_vm.h"
#include "align_image_picker_item.h"
#include "viewmodels/mru_vm.h"
#include "viewmodels/log_vm.h"
#include "viewmodels/theme_vm.h"
#include "ass_syntax_highlighter.h"
#include "spell_service.h"
#include "viewmodels/properties_vm.h"
#include "viewmodels/resample_vm.h"
#include "viewmodels/search_vm.h"
#include "viewmodels/select_lines_vm.h"
#include "viewmodels/paste_over_vm.h"
#include "viewmodels/attachments_vm.h"
#include "viewmodels/color_picker_vm.h"
#include "viewmodels/fonts_collector_vm.h"
#include "viewmodels/shift_times_vm.h"
#include "viewmodels/styles_vm.h"
#include "viewmodels/subtitle_grid_model.h"
#include "viewmodels/translation_service.h"
#include "viewmodels/undo_manager.h"
#include "viewmodels/video_vm.h"
#include "windows_frameless_helper.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDesktopServices>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QScopeGuard>
#include <QSvgRenderer>
#include <QtQml>
#include <QWindow>

#include <exception>

namespace {

QString medusaKey() { return QStringLiteral("Audio/Medusa Timing Hotkeys"); }

void showCommandUi(QQuickWindow *window, const char *id) {
    if (!QMetaObject::invokeMethod(window, "showCommandUi", Q_ARG(QVariant, QVariant(QString::fromLatin1(id)))))
        qWarning() << "Could not invoke visual action for" << id;
}

void openHelpLink(const char *url) {
    if (!QDesktopServices::openUrl(QUrl(QString::fromLatin1(url))))
        qWarning() << "Could not open help link" << url;
}

QIcon buildAppWindowIcon() {
    QSvgRenderer renderer(QStringLiteral(":/icons/aegisub_app_icon.svg"));
    if (!renderer.isValid())
        return {};
    QIcon icon;
    for (const int sz : {16, 24, 32, 48, 64, 128, 256}) {
        QImage image(sz, sz, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        renderer.render(&painter, QRectF(0, 0, sz, sz));
        painter.end();
        icon.addPixmap(QPixmap::fromImage(image));
    }
    return icon;
}

bool hasBodyFocus() {
    const auto *focus = QGuiApplication::focusObject();
    return focus && focus->objectName() == QStringLiteral("editBoxTextArea");
}

void registerHotkeyCommands(HotkeyViewModel &hotkeyVM, QQuickWindow *main,
                            PreferencesViewModel &preferencesVM, ThemeViewModel &themeVM,
                            SubtitleGridModel &gridModel, EditBoxViewModel &editBoxVM,
                            DocumentViewModel &documentVM,
                            UndoManager &undoManager, VideoViewModel &videoVM,
                            AudioViewModel &audioVM, KaraokeViewModel &karaokeVM,
                            VisualToolsViewModel &visualToolsVM,
                            StylingAssistantViewModel &stylingAssistantVM,
                            TranslationAssistantViewModel &translationAssistantVM,
                            aegisub_qt::automation::AutomationViewModel &automationVM) {
    auto command = [&](const char *id, const char *context, std::function<void()> action,
                       std::function<bool()> enabled = {}) {
        hotkeyVM.registerCommand(QString::fromLatin1(id), QString::fromLatin1(context),
                                 std::move(action), std::move(enabled));
    };
#include "hotkey_commands.inc"
    hotkeyVM.setSoftLineBreakHandler([&editBoxVM] { editBoxVM.handleEnterKey(true); });
}

} // namespace

#ifdef AEGISUB_STAGE15_TEST
#include <QTemporaryDir>
#include <cstdio>
int runStage15IntegrationTest(QQmlApplicationEngine &engine);
int runStage15BIntegrationTest(QQmlApplicationEngine &engine);
int runStage15BReloadTest(QQmlApplicationEngine &engine);
int runStage16AIntegrationTest(QQmlApplicationEngine &engine);
int runStage16BIntegrationTest(QQmlApplicationEngine &engine);
int runStage17AIntegrationTest(QQmlApplicationEngine &engine, bool restart);
int RunStage17BIntegrationTest(QQmlApplicationEngine &, DocumentViewModel &, FontsCollectorViewModel &);
int RunStage17BRestartCheck(FontsCollectorViewModel &);
int runStage17CIntegrationTest(QQmlApplicationEngine &engine);
int runStage18AIntegrationTest(QQmlApplicationEngine &engine, bool restart);
bool writeStage18BHotkeyFixture();
int runStage18BIntegrationTest(QGuiApplication &, QQmlApplicationEngine &, bool restart);
int runStage19AIntegrationTest(QQmlApplicationEngine &engine);
int runStage19BIntegrationTest(QQmlApplicationEngine &engine);
int runStage20IntegrationTest(QQmlApplicationEngine &engine);
int runStage21IntegrationTest(QQmlApplicationEngine &engine);
int runStage22IntegrationTest(QQmlApplicationEngine &engine);
int runStage23IntegrationTest(QQmlApplicationEngine &engine);
int runStage25IntegrationTest(QQmlApplicationEngine &engine);
int runStage26AIntegrationTest(QQmlApplicationEngine &engine, bool restart);
int runStage26BIntegrationTest(QQmlApplicationEngine &engine, bool restart);
int runStage27AIntegrationTest(QQmlApplicationEngine &engine);
int runStage27BIntegrationTest(QQmlApplicationEngine &engine);
int runStage28AIntegrationTest(QQmlApplicationEngine &engine);
int runStage29AIntegrationTest(QQmlApplicationEngine &engine);
int runStage29BIntegrationTest(QQmlApplicationEngine &engine, bool restart);
int runStage30AIntegrationTest(QQmlApplicationEngine &engine);
int runStage30BIntegrationTest(QQmlApplicationEngine &engine);
int runStage31AIntegrationTest(QQmlApplicationEngine &engine);
int runStage31BIntegrationTest(QQmlApplicationEngine &engine);
int runStage31C1IntegrationTest(QQmlApplicationEngine &engine);
int runStage31C2IntegrationTest(QQmlApplicationEngine &engine);
int runStage31C3IntegrationTest(QQmlApplicationEngine &engine);
int runStage31C4IntegrationTest(QQmlApplicationEngine &engine);
int runStage32AIntegrationTest(QQmlApplicationEngine &engine);
int runStage32BIntegrationTest(QQmlApplicationEngine &engine);
int runStage32CIntegrationTest(QQmlApplicationEngine &engine);
int runStage33IntegrationTest(QQmlApplicationEngine &engine);
int runStage34IntegrationTest(QQmlApplicationEngine &engine);
int runStage35AIntegrationTest(QQmlApplicationEngine &engine);
int runStage35BIntegrationTest(QQmlApplicationEngine &engine);
int runStage36AIntegrationTest(QQmlApplicationEngine &engine);
int runStage36BIntegrationTest(QQmlApplicationEngine &engine);
int runStage37IntegrationTest(QQmlApplicationEngine &engine);
int runStage40IntegrationTest(QQmlApplicationEngine &engine);
int runStage41IntegrationTest(QQmlApplicationEngine &engine);
int runStage42IntegrationTest(QQmlApplicationEngine &engine);
int runStage43IntegrationTest(QQmlApplicationEngine &engine);
int runStage44IntegrationTest(QQmlApplicationEngine &engine);
#endif

int main(int argc, char *argv[]) {
#ifdef AEGISUB_STAGE15_TEST
    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &, const QString &message) {
        std::fprintf(type == QtInfoMsg || type == QtDebugMsg ? stdout : stderr,
                     "%s\n", qPrintable(message));
    });
    qunsetenv("AEGISUB_QT_LANGUAGE");
    bool reloadTest = false;
    bool automationTest = false;
    bool automationInteractiveTest = false;
    bool stage17ATest = false;
    bool stage17ARestart = false;
    bool stage17BTest = false;
    bool stage17BRestart = false;
    bool stage17CTest = false;
    bool stage18ATest = false;
    bool stage18ARestart = false;
    bool stage18BTest = false;
    bool stage18BRestart = false;
    bool stage19ATest = false;
    bool stage19BTest = false;
    bool stage20Test = false;
    bool stage21Test = false;
    bool stage22Test = false;
    bool stage23Test = false;
    bool stage25Test = false;
    bool stage26ATest = false;
    bool stage26ARestart = false;
    bool stage27ATest = false;
    bool stage27BTest = false;
    bool stage28ATest = false;
    bool stage29ATest = false;
    bool stage29BTest = false;
    bool stage29BRestart = false;
    bool stage30ATest = false;
    bool stage30BTest = false;
    bool stage31ATest = false;
    bool stage31BTest = false;
    bool stage31C1Test = false;
    bool stage31C2Test = false;
    bool stage31C3Test = false;
    bool stage31C4Test = false;
    bool stage32ATest = false;
    bool stage32BTest = false;
    bool stage32CTest = false;
    bool stage33Test = false;
    bool stage34Test = false;
    bool stage35ATest = false;
    bool stage35BTest = false;
    bool stage36ATest = false;
    bool stage36BTest = false;
    bool stage37Test = false;
    bool stage40Test = false;
    bool stage41Test = false;
    bool stage42Test = false;
    bool stage43Test = false;
    bool stage44Test = false;
    bool stage26BTest = false;
    bool stage26BRestart = false;
    for (int i = 1; i < argc; ++i) {
        reloadTest |= QByteArray(argv[i]) == "--stage15b-reload";
        automationTest |= QByteArray(argv[i]) == "--stage16a";
        automationInteractiveTest |= QByteArray(argv[i]) == "--stage16b";
        stage17ATest |= QByteArray(argv[i]) == "--stage17a";
        stage17ARestart |= QByteArray(argv[i]) == "--stage17a-restart";
        stage17BTest |= QByteArray(argv[i]) == "--stage17b";
        stage17BRestart |= QByteArray(argv[i]) == "--stage17b-restart";
        stage17CTest |= QByteArray(argv[i]) == "--stage17c";
        stage18ATest |= QByteArray(argv[i]) == "--stage18a";
        stage18ARestart |= QByteArray(argv[i]) == "--stage18a-restart";
        stage18BTest |= QByteArray(argv[i]) == "--stage18b";
        stage18BRestart |= QByteArray(argv[i]) == "--stage18b-restart";
        stage19ATest |= QByteArray(argv[i]) == "--stage19a";
        stage19BTest |= QByteArray(argv[i]) == "--stage19b";
        stage20Test |= QByteArray(argv[i]) == "--stage20";
        stage21Test |= QByteArray(argv[i]) == "--stage21";
        stage22Test |= QByteArray(argv[i]) == "--stage22";
        stage23Test |= QByteArray(argv[i]) == "--stage23";
        stage25Test |= QByteArray(argv[i]) == "--stage25";
        stage26ATest |= QByteArray(argv[i]) == "--stage26a";
        stage26ARestart |= QByteArray(argv[i]) == "--stage26a-restart";
        stage27ATest |= QByteArray(argv[i]) == "--stage27a";
        stage27BTest |= QByteArray(argv[i]) == "--stage27b";
        stage28ATest |= QByteArray(argv[i]) == "--stage28a";
        stage29ATest |= QByteArray(argv[i]) == "--stage29a";
        stage29BTest |= QByteArray(argv[i]) == "--stage29b";
        stage29BRestart |= QByteArray(argv[i]) == "--stage29b-restart";
        stage30ATest |= QByteArray(argv[i]) == "--stage30a";
        stage30BTest |= QByteArray(argv[i]) == "--stage30b";
        stage31ATest |= QByteArray(argv[i]) == "--stage31a";
        stage31BTest |= QByteArray(argv[i]) == "--stage31b";
        stage31C1Test |= QByteArray(argv[i]) == "--stage31c1";
        stage31C2Test |= QByteArray(argv[i]) == "--stage31c2";
        stage31C3Test |= QByteArray(argv[i]) == "--stage31c3";
        stage31C4Test |= QByteArray(argv[i]) == "--stage31c4";
        stage32ATest |= QByteArray(argv[i]) == "--stage32a";
        stage32BTest |= QByteArray(argv[i]) == "--stage32b";
        stage32CTest |= QByteArray(argv[i]) == "--stage32c";
        stage33Test |= QByteArray(argv[i]) == "--stage33";
        stage34Test |= QByteArray(argv[i]) == "--stage34";
        stage35ATest |= QByteArray(argv[i]) == "--stage35a";
        stage35BTest |= QByteArray(argv[i]) == "--stage35b";
        stage36ATest |= QByteArray(argv[i]) == "--stage36a";
        stage36BTest |= QByteArray(argv[i]) == "--stage36b";
        stage37Test |= QByteArray(argv[i]) == "--stage37";
        stage40Test |= QByteArray(argv[i]) == "--stage40";
        stage41Test |= QByteArray(argv[i]) == "--stage41";
        stage42Test |= QByteArray(argv[i]) == "--stage42";
        stage43Test |= QByteArray(argv[i]) == "--stage43";
        stage44Test |= QByteArray(argv[i]) == "--stage44";
        stage26BTest |= QByteArray(argv[i]) == "--stage26b";
        stage26BRestart |= QByteArray(argv[i]) == "--stage26b-restart";
    }
    reloadTest |= stage17ARestart || stage17BRestart || stage18ARestart || stage18BRestart
               || stage26ARestart || stage26BRestart || stage29BRestart;
    QTemporaryDir testConfig(QStringLiteral("stage15-config-XXXXXX"));
    if (!reloadTest) {
        if (!testConfig.isValid()) {
            qCritical() << testConfig.errorString();
            return 1;
        }
        auto configPath = QFileInfo(testConfig.path()).absoluteFilePath();
        if (stage29BTest)
            configPath += QStringLiteral("/\u4fbf\u643a\u6d4b\u8bd5/.qt_user");
        qputenv("AEGISUB_QT_CONFIG_DIR", configPath.toUtf8());
    } else if (qEnvironmentVariableIsEmpty("AEGISUB_QT_CONFIG_DIR")) {
        return 1;
    }
#endif
    QGuiApplication app(argc, argv);
    app.setApplicationName("aegisub-qt");
    app.setWindowIcon(buildAppWindowIcon());

    // Bring up the libaegisub core (paths + option store) before creating any
    // view model that reads configuration.
    QString core_error;
    const bool core_ok = aegisub_qt::InitializeCore(&core_error);
    if (!core_ok)
        qWarning() << "Aegisub core initialization failed:" << core_error;

#ifdef AEGISUB_STAGE15_TEST
    if (stage18BTest && !writeStage18BHotkeyFixture()) return 1;
#endif

    // libass library + the background font-cache build. Doing this at startup
    // (like src/main.cpp does for the wx frontend) keeps the first video frame
    // from paying for the font index.
    if (core_ok)
        aegisub_qt::VideoBridge::Initialize();

    // The document currently being edited. DocumentViewModel fills it with
    // either the default new-file content or a file passed on the command line.
    AssFile script;

    // The undo stack must exist before the view models: it owns the clean
    // baseline that DocumentViewModel::dirty is derived from.
    UndoManager undoManager(&script);

    TranslationService i18n;
#ifdef AEGISUB_STAGE15_TEST
    if (!reloadTest && !i18n.setLanguage(QStringLiteral("en_US"))) {
        qCritical() << "Cannot set isolated test language:" << i18n.error();
        return 1;
    }
#endif
    AppInfoViewModel appInfoVM;
    BackgroundProgressViewModel backgroundProgressVM;
    aegisub_qt::SetBackgroundTaskHandler([&backgroundProgressVM](std::function<void(agi::ProgressSink *)> task) {
        backgroundProgressVM.runTask(std::move(task));
    });
    const auto clearBackgroundHandler = qScopeGuard([] { aegisub_qt::SetBackgroundTaskHandler({}); });
    AboutViewModel aboutVM(&i18n);
    PreferencesViewModel preferencesVM;
    HotkeyViewModel hotkeyVM(i18n);
    ThemeViewModel themeVM;
    PropertiesViewModel propertiesVM(&script, &i18n, &undoManager);
    ColorPickerViewModel colorPickerVM;
    // The grid model is constructed before the edit box so that it rebuilds its
    // row index first when UndoManager::restored fires (see undo_manager.h).
    SubtitleGridModel gridModel(&script, &undoManager);
    EditBoxViewModel editBoxVM(&gridModel, &script, &undoManager);
    DocumentViewModel documentVM(&script, &gridModel, &undoManager);
    SearchViewModel searchVM(&script, &gridModel);
    SelectLinesViewModel selectLinesVM(&script, &gridModel);
    PasteOverViewModel pasteOverVM(&script, &gridModel);
    AttachmentsViewModel attachmentsVM(&script, &undoManager, &documentVM);
    FontsCollectorViewModel fontsCollectorVM(&script, &documentVM);
    StylesViewModel stylesVM(&script, &undoManager);
    VideoViewModel videoVM(&script, &gridModel, &undoManager);
    StylingAssistantViewModel stylingAssistantVM(script, gridModel, videoVM, undoManager);
    TranslationAssistantViewModel translationAssistantVM(script, gridModel, videoVM, undoManager);
    SpellService spellService;
    SpellCheckerViewModel spellCheckerVM(script, gridModel, editBoxVM, spellService);
    TimingProcessorViewModel timingProcessorVM(script, gridModel, videoVM);
    AlignVideoViewModel alignVideoVM(script, gridModel, videoVM);
    propertiesVM.setVideoViewModel(&videoVM);
    AudioViewModel audioVM(&script, &gridModel, &undoManager);
    AsrViewModel asrVM(&script, &gridModel, &audioVM, &undoManager, &i18n);
    // Stage 19B: karaoke split/timing view model. It shares the wx-free
    // AssKaraoke parser and auditions syllables through AudioViewModel.
    KaraokeViewModel karaokeVM(&script, &gridModel, &audioVM, &undoManager);
    KanjiTimerViewModel kanjiTimerVM(&script);
    QObject::connect(&undoManager, &UndoManager::restored, &kanjiTimerVM, &KanjiTimerViewModel::open);
    MruViewModel mruVM;
    LogViewModel logVM;
    aegisub_qt::automation::AutomationViewModel automationVM(script, gridModel, documentVM, videoVM, audioVM, i18n, &editBoxVM);
    QObject::connect(&documentVM, &DocumentViewModel::fileOpened, &mruVM, &MruViewModel::recordSubtitle);
    QObject::connect(&videoVM, &VideoViewModel::fileOpened, &mruVM, &MruViewModel::recordVideo);
    QObject::connect(&audioVM, &AudioViewModel::fileOpened, &mruVM, &MruViewModel::recordAudio);
    QObject::connect(&videoVM, &VideoViewModel::videoNameChanged, &documentVM, [&] {
        documentVM.setLinkedVideoPath(videoVM.filePath());
    });
    QObject::connect(&audioVM, &AudioViewModel::audioChanged, &documentVM, [&] {
        documentVM.setLinkedAudioPath(audioVM.filePath());
    });
    QObject::connect(&videoVM, &VideoViewModel::timecodesChanged, &documentVM, [&] {
        documentVM.setLinkedTimecodesPath(videoVM.timecodesFilePath());
    });
    QObject::connect(&videoVM, &VideoViewModel::keyframesChanged, &documentVM, [&] {
        documentVM.setLinkedKeyframesPath(videoVM.keyframesFilePath());
    });
    QObject::connect(&videoVM, &VideoViewModel::timecodesFileUsed,
                     &mruVM, &MruViewModel::recordTimecode);
    QObject::connect(&videoVM, &VideoViewModel::keyframesFileUsed,
                     &mruVM, &MruViewModel::recordKeyframe);
    QObject::connect(&videoVM, &VideoViewModel::timecodesFileRejected,
                     &mruVM, &MruViewModel::removeTimecode);
    QObject::connect(&videoVM, &VideoViewModel::keyframesFileRejected,
                     &mruVM, &MruViewModel::removeKeyframe);
    auto recordVideoUiState = [&] {
        documentVM.setVideoUiState(videoVM.hasVideo() ? videoVM.zoomPercent() / 100. : 0.,
                                   videoVM.hasVideo() ? videoVM.currentFrame() : 0);
    };
    QObject::connect(&videoVM, &VideoViewModel::currentFrameChanged, &documentVM, recordVideoUiState);
    QObject::connect(&videoVM, &VideoViewModel::zoomPercentChanged, &documentVM, recordVideoUiState);
    auto syncGridPreferences = [&] {
        gridModel.setHideOverridesChar(preferencesVM.hideOverridesChar());
        gridModel.setCpsIgnoreOptions(preferencesVM.ignoreWhitespace(), preferencesVM.ignorePunctuation());
    };
    syncGridPreferences();
    QObject::connect(&preferencesVM, &PreferencesViewModel::optionsChanged, &gridModel, syncGridPreferences);
    // A/V synchronised playback: the video transport starts the audio player at
    // the current video position and then follows the audio clock.
    videoVM.setAudioViewModel(&audioVM);
    // The edit box needs the effective timebase (frame mode) and the style
    // manager (the "Edit" button next to the Style combo).
    editBoxVM.setVideoViewModel(&videoVM);
    editBoxVM.setStylesViewModel(&stylesVM);
    gridModel.setVideoViewModel(&videoVM);
    ShiftTimesViewModel shiftTimesVM(&script, &gridModel, &videoVM);
    ResampleViewModel resampleVM(&script, &videoVM);
    videoVM.setResampleViewModel(&resampleVM);
    VisualToolsViewModel visualToolsVM(&script, &gridModel, &videoVM, &undoManager);

    // New/Open does not go through AssFile::Commit, so the style index has to
    // be told about a fresh document explicitly.
    documentVM.setVideoResolutionProvider([&videoVM]() -> QSize {
        if (!videoVM.hasVideo())
            return {};
        return QSize(videoVM.videoWidth(), videoVM.videoHeight());
    });
    documentVM.setVideoDisplayResolutionProvider([&videoVM]() -> QSize {
        if (!videoVM.hasVideo())
            return {};
        const int w = videoVM.displayWidth() > 0 ? videoVM.displayWidth() : videoVM.videoWidth();
        const int h = videoVM.displayHeight() > 0 ? videoVM.displayHeight() : videoVM.videoHeight();
        return QSize(w, h);
    });
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &propertiesVM, &PropertiesViewModel::handleDocumentReload);
    QObject::connect(&documentVM, &DocumentViewModel::scriptInfoUpdated,
                     &propertiesVM, &PropertiesViewModel::handleDocumentReload);
    QObject::connect(&propertiesVM, &PropertiesViewModel::layoutResExplicitlyClearedChanged,
                     &documentVM, &DocumentViewModel::setLayoutResExplicitlyCleared);
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &stylesVM, &StylesViewModel::handleDocumentReload);
    // The video preview caches a libass track, so it needs the same treatment.
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &videoVM, &VideoViewModel::handleDocumentReload);
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &visualToolsVM, &VisualToolsViewModel::handleDocumentReload);
    // The audio panel caches the active line to draw its red/blue lines.
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &audioVM, &AudioViewModel::handleDocumentReload);
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &karaokeVM, &KaraokeViewModel::handleDocumentReload);
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &kanjiTimerVM, &KanjiTimerViewModel::open);
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &asrVM, &AsrViewModel::handleDocumentReload);
    // The edit box recaptures the Show Original reference for the new document.
    QObject::connect(&documentVM, &DocumentViewModel::documentReloaded,
                     &editBoxVM, &EditBoxViewModel::handleDocumentReload);

    // Stage 11B: video keyframes drive the waveform overlay and the snapping.
    QObject::connect(&videoVM, &VideoViewModel::keyframeTimesChanged, &audioVM, [&] {
        audioVM.setKeyframeTimesMs(videoVM.keyframeTimesMsVector());
    });
    // Stage 31B: the waveform's video-position marker follows the current frame.
    const auto syncVideoPosition = [&] {
        audioVM.setVideoTimeMs(videoVM.hasVideo() ? videoVM.currentTimeMs() : -1);
    };
    QObject::connect(&videoVM, &VideoViewModel::currentFrameChanged, &audioVM, syncVideoPosition);
    QObject::connect(&videoVM, &VideoViewModel::hasVideoChanged, &audioVM, syncVideoPosition);
    QObject::connect(&videoVM, &VideoViewModel::frameStepped, &audioVM, [&](int startMs, int endMs) {
        if (audioVM.playsWhenSteppingVideo() && audioVM.hasAudio())
            audioVM.playRangeMs(startMs, endMs);
    });
    syncVideoPosition();

    // QML-only wrappers that paint the media view models.
    qmlRegisterType<VideoViewportItem>("Aegisub", 1, 0, "VideoViewport");
    qmlRegisterType<AlignImagePickerItem>("Aegisub", 1, 0, "AlignImagePicker");
    qmlRegisterType<VisualOverlayItem>("Aegisub", 1, 0, "VisualOverlay");
    qmlRegisterType<AudioWaveformItem>("Aegisub", 1, 0, "AudioWaveform");
    qmlRegisterType<AssSyntaxHighlighter>("Aegisub", 1, 0, "AssSyntaxHighlighter");
    // Stage 22: expose the visual tool enum values to QML. The instance itself
    // stays the visualToolsVM context property.
    qmlRegisterUncreatableType<VisualToolsViewModel>(
        "Aegisub", 1, 0, "VisualToolsViewModel",
        QStringLiteral("Use the visualToolsVM context property"));
    qmlRegisterUncreatableType<AsrViewModel>(
        "Aegisub", 1, 0, "AsrViewModel",
        QStringLiteral("Use the asrVM context property"));

    QQmlApplicationEngine engine;
    WindowsFramelessHelper framelessHelper;
    framelessHelper.setDarkMode(themeVM.darkMode());
    QObject::connect(&themeVM, &ThemeViewModel::themeChanged, &framelessHelper, [&] {
        framelessHelper.setDarkMode(themeVM.darkMode());
    });
    i18n.setQmlEngine(&engine);
    QObject::connect(&i18n, &TranslationService::languageChanged, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("nativeWindowRaise", QGuiApplication::platformName() != QStringLiteral("offscreen"));
    engine.rootContext()->setContextProperty("framelessHelper", &framelessHelper);
    engine.rootContext()->setContextProperty("i18n", &i18n);
    engine.rootContext()->setContextProperty("appInfo", &appInfoVM);
    engine.rootContext()->setContextProperty("backgroundProgressVM", &backgroundProgressVM);
    engine.rootContext()->setContextProperty("aboutVM", &aboutVM);
    engine.rootContext()->setContextProperty("preferencesVM", &preferencesVM);
    engine.rootContext()->setContextProperty("hotkeyVM", &hotkeyVM);
    engine.rootContext()->setContextProperty("stylingAssistantVM", &stylingAssistantVM);
    engine.rootContext()->setContextProperty("translationAssistantVM", &translationAssistantVM);
    engine.rootContext()->setContextProperty("spellingVM", &spellService);
    engine.rootContext()->setContextProperty("spellCheckerVM", &spellCheckerVM);
    engine.rootContext()->setContextProperty("timingProcessorVM", &timingProcessorVM);
    engine.rootContext()->setContextProperty("alignVideoVM", &alignVideoVM);
    engine.rootContext()->setContextProperty("mruVM", &mruVM);
    engine.rootContext()->setContextProperty("logVM", &logVM);
    engine.rootContext()->setContextProperty("automationVM", &automationVM);
    engine.rootContext()->setContextProperty("themeVM", &themeVM);
    engine.rootContext()->setContextProperty("propertiesVM", &propertiesVM);
    engine.rootContext()->setContextProperty("gridModel", &gridModel);
    engine.rootContext()->setContextProperty("editBoxVM", &editBoxVM);
    engine.rootContext()->setContextProperty("documentVM", &documentVM);
    engine.rootContext()->setContextProperty("undoVM", &undoManager);
    engine.rootContext()->setContextProperty("searchVM", &searchVM);
    engine.rootContext()->setContextProperty("selectLinesVM", &selectLinesVM);
    engine.rootContext()->setContextProperty("pasteOverVM", &pasteOverVM);
    engine.rootContext()->setContextProperty("attachmentsVM", &attachmentsVM);
    engine.rootContext()->setContextProperty("fontsCollectorVM", &fontsCollectorVM);
    engine.rootContext()->setContextProperty("stylesVM", &stylesVM);
    engine.rootContext()->setContextProperty("colorPickerVM", &colorPickerVM);
    engine.rootContext()->setContextProperty("videoVM", &videoVM);
    engine.rootContext()->setContextProperty("visualToolsVM", &visualToolsVM);
    engine.rootContext()->setContextProperty("audioVM", &audioVM);
    engine.rootContext()->setContextProperty("asrVM", &asrVM);
    engine.rootContext()->setContextProperty("karaokeVM", &karaokeVM);
    engine.rootContext()->setContextProperty("kanjiTimerVM", &kanjiTimerVM);
    engine.rootContext()->setContextProperty("shiftTimesVM", &shiftTimesVM);
    engine.rootContext()->setContextProperty("resampleVM", &resampleVM);

    // Command line: positional files (subtitles, video, audio, timecodes,
    // keyframes) dispatched by extension per Project::LoadList, plus explicit
    // "--video <path>" and "--audio <path>" overrides.
    const QVariantMap cliFiles = DocumentViewModel::parseCommandLineFiles(QCoreApplication::arguments());
    const QString startup_file = cliFiles.value(QStringLiteral("subtitle")).toString();
    const QString startup_video = cliFiles.value(QStringLiteral("video")).toString();
    const QString startup_audio = cliFiles.value(QStringLiteral("audio")).toString();
    const QString startup_timecodes = cliFiles.value(QStringLiteral("timecodes")).toString();
    const QString startup_keyframes = cliFiles.value(QStringLiteral("keyframes")).toString();

    const bool hasStartupSubtitle = !startup_file.isEmpty() && QFileInfo(startup_file).isFile();
    if (!hasStartupSubtitle && !documentVM.newDocument())
        qWarning() << "Failed to create a new document:" << documentVM.lastError();

    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (hasStartupSubtitle) {
        auto *root = engine.rootObjects().first();
        root->setProperty("skipLinkedVideo", QFileInfo(startup_video).isFile());
        root->setProperty("skipLinkedAudio", QFileInfo(startup_audio).isFile());
        if (!documentVM.openLocalPath(startup_file))
            qWarning() << "Failed to open" << startup_file << ":" << documentVM.lastError();
        root->setProperty("skipLinkedVideo", false);
        root->setProperty("skipLinkedAudio", false);
    }

    auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!mainWindow)
        return 1;
    framelessHelper.attachMainWindow(mainWindow,
                                     mainWindow->findChild<QQuickItem *>(QStringLiteral("mainTitleBar")));
    registerHotkeyCommands(hotkeyVM, mainWindow, preferencesVM, themeVM, gridModel,
                           editBoxVM, documentVM, undoManager, videoVM, audioVM, karaokeVM,
                           visualToolsVM, stylingAssistantVM, translationAssistantVM, automationVM);
    hotkeyVM.attachMainWindow(mainWindow);

    // Open command-line media after QML is up so startup can present the
    // video in the saved window and handle any track selection. These calls run
    // before the event loop, where an uncaught C++ exception would
    // call std::terminate -> abort (see docs/qt6-frontend.md pitfall 56).
    if (!startup_video.isEmpty() && QFileInfo(startup_video).isFile()) {
        try {
            if (!videoVM.openLocalPath(startup_video))
                qWarning() << "Failed to open video" << startup_video << ":" << videoVM.lastError();
        } catch (agi::Exception const &ex) {
            // agi::Exception does not derive from std::exception.
            qWarning() << "Failed to open video" << startup_video << ":"
                       << QString::fromStdString(ex.GetMessage());
        } catch (std::exception const &ex) {
            qWarning() << "Failed to open video" << startup_video << ":" << ex.what();
        } catch (...) {
            qWarning() << "Failed to open video" << startup_video << ": unknown error";
        }
    }

    if (!startup_timecodes.isEmpty() && QFileInfo(startup_timecodes).isFile()) {
        try {
            if (!videoVM.loadTimecodesFile(startup_timecodes))
                qWarning() << "Failed to load timecodes" << startup_timecodes << ":" << videoVM.lastError();
        } catch (agi::Exception const &ex) {
            qWarning() << "Failed to load timecodes" << startup_timecodes << ":"
                       << QString::fromStdString(ex.GetMessage());
        } catch (std::exception const &ex) {
            qWarning() << "Failed to load timecodes" << startup_timecodes << ":" << ex.what();
        } catch (...) {
            qWarning() << "Failed to load timecodes" << startup_timecodes << ": unknown error";
        }
    }

    if (!startup_keyframes.isEmpty() && QFileInfo(startup_keyframes).isFile()) {
        try {
            if (!videoVM.loadKeyframesFile(startup_keyframes))
                qWarning() << "Failed to load keyframes" << startup_keyframes << ":" << videoVM.lastError();
        } catch (agi::Exception const &ex) {
            qWarning() << "Failed to load keyframes" << startup_keyframes << ":"
                       << QString::fromStdString(ex.GetMessage());
        } catch (std::exception const &ex) {
            qWarning() << "Failed to load keyframes" << startup_keyframes << ":" << ex.what();
        } catch (...) {
            qWarning() << "Failed to load keyframes" << startup_keyframes << ": unknown error";
        }
    }

    if (!startup_audio.isEmpty() && QFileInfo(startup_audio).isFile()) {
        try {
            if (!audioVM.openLocalPath(startup_audio))
                qWarning() << "Failed to open audio" << startup_audio << ":" << audioVM.lastError();
        } catch (agi::Exception const &ex) {
            qWarning() << "Failed to open audio" << startup_audio << ":"
                       << QString::fromStdString(ex.GetMessage());
        } catch (std::exception const &ex) {
            qWarning() << "Failed to open audio" << startup_audio << ":" << ex.what();
        } catch (...) {
            qWarning() << "Failed to open audio" << startup_audio << ": unknown error";
        }
    }

    automationVM.reloadAutoload();
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [] {
        QString error;
        if (!aegisub_qt::FlushOptions(&error))
            qWarning() << "Failed to flush options on exit:" << error;
    });

#ifdef AEGISUB_STAGE15_TEST
    if (stage28ATest) return runStage28AIntegrationTest(engine);
    if (stage29ATest) return runStage29AIntegrationTest(engine);
    if (stage29BTest || stage29BRestart) return runStage29BIntegrationTest(engine, stage29BRestart);
    if (stage30ATest) return runStage30AIntegrationTest(engine);
    if (stage30BTest) return runStage30BIntegrationTest(engine);
    if (stage31ATest) return runStage31AIntegrationTest(engine);
    if (stage31BTest) return runStage31BIntegrationTest(engine);
    if (stage31C1Test) return runStage31C1IntegrationTest(engine);
    if (stage31C2Test) return runStage31C2IntegrationTest(engine);
    if (stage31C3Test) return runStage31C3IntegrationTest(engine);
    if (stage31C4Test) return runStage31C4IntegrationTest(engine);
    if (stage32ATest) return runStage32AIntegrationTest(engine);
    if (stage32BTest) return runStage32BIntegrationTest(engine);
    if (stage32CTest) return runStage32CIntegrationTest(engine);
    if (stage33Test) return runStage33IntegrationTest(engine);
    if (stage34Test) return runStage34IntegrationTest(engine);
    if (stage35ATest) return runStage35AIntegrationTest(engine);
    if (stage35BTest) return runStage35BIntegrationTest(engine);
    if (stage36ATest) return runStage36AIntegrationTest(engine);
    if (stage36BTest) return runStage36BIntegrationTest(engine);
    if (stage37Test) return runStage37IntegrationTest(engine);
    if (stage40Test) return runStage40IntegrationTest(engine);
    if (stage41Test) return runStage41IntegrationTest(engine);
    if (stage42Test) return runStage42IntegrationTest(engine);
    if (stage43Test) return runStage43IntegrationTest(engine);
    if (stage44Test) return runStage44IntegrationTest(engine);
    if (stage23Test) return runStage23IntegrationTest(engine);
    if (stage25Test) return runStage25IntegrationTest(engine);
    if (stage26ATest || stage26ARestart) return runStage26AIntegrationTest(engine, stage26ARestart);
    if (stage26BTest || stage26BRestart) return runStage26BIntegrationTest(engine, stage26BRestart);
    if (stage27ATest) return runStage27AIntegrationTest(engine);
    if (stage27BTest) return runStage27BIntegrationTest(engine);
    if (stage22Test) return runStage22IntegrationTest(engine);
    if (stage21Test) return runStage21IntegrationTest(engine);
    if (stage20Test) return runStage20IntegrationTest(engine);
    if (stage19BTest) return runStage19BIntegrationTest(engine);
    if (stage19ATest) return runStage19AIntegrationTest(engine);
    if (stage18BTest || stage18BRestart) return runStage18BIntegrationTest(app, engine, stage18BRestart);
    if (stage18ATest || stage18ARestart) return runStage18AIntegrationTest(engine, stage18ARestart);
    if (stage17CTest) return runStage17CIntegrationTest(engine);
    if (stage17BRestart) return RunStage17BRestartCheck(fontsCollectorVM);
    if (stage17BTest) return RunStage17BIntegrationTest(engine, documentVM, fontsCollectorVM);
    if (stage17ATest || stage17ARestart) return runStage17AIntegrationTest(engine, stage17ARestart);
    if (automationInteractiveTest) return runStage16BIntegrationTest(engine);
    if (automationTest) return runStage16AIntegrationTest(engine);
    if (reloadTest) return runStage15BReloadTest(engine);
    if (const int result = runStage15IntegrationTest(engine)) return result;
    return runStage15BIntegrationTest(engine);
#else
    return app.exec();
#endif
}
