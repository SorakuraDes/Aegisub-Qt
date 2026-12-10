import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs

ApplicationWindow {
    id: mainWindow
    objectName: "mainWindow"
    visible: true
    width: 1000
    height: 700
    minimumWidth: 880
    minimumHeight: 570
    title: documentVM.displayName + (documentVM.dirty ? " *" : "") + " - Aegisub Qt6"

    color: themeVM.surface
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.background: themeVM.surfaceContainer
    Material.foreground: themeVM.onSurface

    property var aboutWindow: null
    property var preferencesWindow: null
    property var propertiesWindow: null
    property var searchWindow: null
    property var stylesWindow: null
    property var shiftTimesWindow: null
    property var selectLinesWindow: null

    function openSelectLines() {
        if (selectLinesWindow === null) {
            const component = Qt.createComponent("qrc:/SelectLinesDialog.qml")
            if (component.status !== Component.Ready) {
                console.error("Failed to load SelectLinesDialog.qml", component.errorString())
                return
            }
            selectLinesWindow = component.createObject(mainWindow)
            if (selectLinesWindow === null) return
        }
        selectLinesWindow.openForSelectLines()
        raiseAndActivate(selectLinesWindow)
    }

    function openPasteOver() { if (hasSelection && !pasteOverDialog.visible) pasteOverDialog.open() }
    function openColorPicker(hex, mode, alpha, callback) {
        globalColorPicker.openForColor(hex, mode, alpha, callback)
    }
    function showError(message) {
        automationErrorText.text = message
        automationErrorDialog.open()
    }
    function openAttachments() { attachmentsDialog.open() }
    property var fontsCollectorDialog: null
    function openFontsCollector() {
        if (fontsCollectorDialog === null) {
            const component = Qt.createComponent("qrc:/FontsCollectorDialog.qml")
            if (component.status !== Component.Ready) {
                console.error(component.errorString())
                return
            }
            fontsCollectorDialog = component.createObject(mainWindow, { transientParent: mainWindow })
        }
        if (fontsCollectorDialog !== null) {
            fontsCollectorDialog.open()
            raiseAndActivate(fontsCollectorDialog)
        }
    }
    function pasteGridLines() { gridModel.pasteRows() }

    AttachmentsDialog { id: attachmentsDialog }
    PasteOverDialog { id: pasteOverDialog; transientParent: mainWindow }
    property var trackPickerWindow: null
    property string pendingSaveCharset: ""
    property url pendingSrtSaveUrl: ""
    property string pendingSrtSaveAction: ""
    property url pendingCharsetOpenUrl: ""

    Connections {
        target: documentVM
        function onSubtitleTrackSelectionRequired(path, tracks) {
            mainWindow.openTrackPicker(path, "subtitle", tracks)
        }
    }
    property var logWindow: null
    property int workspaceLayout: 3
    readonly property bool showVideoPanel: videoVM.hasVideo && !videoVM.detached
                                           && (workspaceLayout === 1 || workspaceLayout === 3)
    readonly property Item activeVideoPanel: videoVM.detached ? detachedVideo.panel
                                                               : (showVideoPanel ? videoPanelLoader.item : null)

    DetachedVideoWindow {
        id: detachedVideo
        transientParent: mainWindow
        hotkeysBlocked: mainWindow.hotkeysBlocked
        onReturnRequested: mainWindow.returnVideoToMain(true, true)
    }

    function detachVideo() {
        if (!videoVM.hasVideo || videoVM.detached)
            return
        const panel = videoPanelLoader.item
        const width = showVideoPanel && panel ? panel.width : 0
        const height = showVideoPanel && panel ? panel.height : 0
        if (panel)
            panel.finishInteraction()
        videoVM.stopPlayback()
        videoVM.setDetached(true, true)
        detachedVideo.present(width, height)
        mainWindow.raiseAndActivate(detachedVideo)
    }

    function returnVideoToMain(remember, restorePanel) {
        if (!videoVM.detached)
            return
        detachedVideo.finishPresentation()
        videoVM.stopPlayback()
        detachedVideo.visibility = Window.Hidden
        if (restorePanel && videoVM.hasVideo)
            workspaceLayout |= 1
        videoVM.setDetached(false, remember)
        if (restorePanel && videoVM.hasVideo) {
            mainWindow.raiseAndActivate(mainWindow)
            if (videoPanelLoader.item)
                videoPanelLoader.item.focusViewport()
        }
    }

    Connections {
        target: videoVM
        function onHasVideoChanged() {
            if (!videoVM.hasVideo) {
                resolutionMismatchDialog.close()
                mainWindow.returnVideoToMain(false, false)
            } else if (videoVM.preferDetached()) {
                mainWindow.detachVideo()
            }
        }
    }
    readonly property bool showAudioPanel: audioVM.hasAudio && (workspaceLayout === 2 || workspaceLayout === 3)
    property string recentSubtitle: ""

    // Pending File-menu action while the unsaved-changes dialog is up, and the
    // action to resume once a (possibly Save As) save finished.
    property string pendingAction: ""
    property string pendingAfterSave: ""
    property var pendingDropBatch: null
    // Set once the user chose to discard; lets close() get through onClosing.
    property bool forceClose: false
    property bool pendingCloseAfterAutomation: false

    // ---- Windows ---------------------------------------------------------

    function windowFor(kind) {
        if (kind === "about")
            return aboutWindow
        if (kind === "preferences")
            return preferencesWindow
        return kind === "log" ? logWindow : propertiesWindow
    }

    function setWindow(kind, win) {
        if (kind === "about")
            aboutWindow = win
        else if (kind === "preferences")
            preferencesWindow = win
        else if (kind === "log")
            logWindow = win
        else
            propertiesWindow = win
    }

    function raiseAndActivate(win) {
        if (nativeWindowRaise) win.raise()
        win.requestActivate()
    }

    function openWindow(kind) {
        if (kind === "preferences") {
            preferencesVM.refreshInstalledFontFamilies()
            preferencesVM.refreshStyleCatalogs()
        }
        var existing = windowFor(kind)
        if (existing !== null) {
            existing.show()
            raiseAndActivate(existing)
            return
        }

        var url = "qrc:/" + (kind === "about" ? "AboutWindow.qml"
                            : kind === "preferences" ? "PreferencesWindow.qml"
                            : kind === "log" ? "LogWindow.qml"
                            : "PropertiesWindow.qml")
        var component = Qt.createComponent(url)
        if (component.status !== Component.Ready) {
            console.error("Failed to load", url, component.errorString())
            return
        }
        var win = component.createObject(null)
        setWindow(kind, win)
        win.show()
        raiseAndActivate(win)
    }

    // Non-modal Find & Replace window; both menu entries reuse the same
    // instance and just move the focus to the matching input.
    function openSearch(useReplace) {
        if (searchWindow === null) {
            var component = Qt.createComponent("qrc:/SearchDialog.qml")
            if (component.status !== Component.Ready) {
                console.error("Failed to load SearchDialog.qml", component.errorString())
                return
            }
            searchWindow = component.createObject(null)
        }
        searchWindow.show()
        raiseAndActivate(searchWindow)
        searchWindow.focusField(useReplace)
    }

    function openStyles() {
        preferencesVM.refreshInstalledFontFamilies()
        if (stylesWindow === null) {
            var component = Qt.createComponent("qrc:/StylesWindow.qml")
            if (component.status !== Component.Ready) {
                console.error("Failed to load StylesWindow.qml", component.errorString())
                return
            }
            stylesWindow = component.createObject(null)
        }
        if (!stylesWindow.visible) stylesVM.openCatalogs()
        stylesWindow.show()
        raiseAndActivate(stylesWindow)
    }

    // Non-modal Shift Times window (one instance, reopened from Subtitle menu).
    function openShiftTimes() {
        if (shiftTimesWindow === null) {
            var component = Qt.createComponent("qrc:/ShiftTimesDialog.qml")
            if (component.status !== Component.Ready) {
                console.error("Failed to load ShiftTimesDialog.qml", component.errorString())
                return
            }
            shiftTimesWindow = component.createObject(null)
        }
        shiftTimesWindow.show()
        raiseAndActivate(shiftTimesWindow)
    }

    // Qt track picker for multi-track video/audio containers. The view models
    // probe the file first and only ask for this window when there is a real
    // choice (see TrackPickerDialog.qml).
    function openTrackPicker(path, kind, tracks) {
        if (trackPickerWindow === null) {
            var component = Qt.createComponent("qrc:/TrackPickerDialog.qml")
            if (component.status !== Component.Ready) {
                console.error("Failed to load TrackPickerDialog.qml", component.errorString())
                return
            }
            trackPickerWindow = component.createObject(null)
        }
        trackPickerWindow.openFor(path, kind, tracks)
    }

    Connections {
        target: videoVM
        function onTrackSelectionRequired(path, kind, tracks) {
            mainWindow.openTrackPicker(path, kind, tracks)
        }
        function onResolutionMismatchDetected(scriptW, scriptH, videoW, videoH) {
            resolutionMismatchDialog.scriptWidth = scriptW
            resolutionMismatchDialog.scriptHeight = scriptH
            resolutionMismatchDialog.videoWidth = videoW
            resolutionMismatchDialog.videoHeight = videoH
            resolutionMismatchDialog.open()
        }
    }

    Connections {
        target: audioVM
        function onTrackSelectionRequired(path, kind, tracks) {
            mainWindow.openTrackPicker(path, kind, tracks)
        }
    }

    property bool skipLinkedVideo: false
    property bool skipLinkedAudio: false
    function openLinkedMedia(videoPath, audioPath, timecodesPath, keyframesPath, zoomPercent, frame, skipVideo, skipAudio, interactive) {
        let videoChanged = false
        if (!skipVideo) {
            if (videoPath.length === 0) {
                if (videoVM.hasVideo) {
                    videoVM.closeVideo()
                    videoChanged = true
                }
            } else if (videoPath === videoVM.filePath) {
                videoVM.zoomPercent = zoomPercent
                if (frame >= 0) videoVM.seekFrame(frame)
            } else if (interactive ? videoVM.openVideoPath(videoPath) : videoVM.openLocalPath(videoPath)) {
                videoChanged = true
                videoVM.applyDocumentAspectRatio()
                videoVM.zoomPercent = zoomPercent
                if (frame >= 0) videoVM.seekFrame(frame)
            }
        }
        if (!skipAudio) {
            if (audioPath.length === 0) {
                if (audioVM.hasAudio) audioVM.closeAudio()
            } else if (audioPath !== audioVM.filePath) {
                audioVM.openLocalPath(audioPath)
            }
        }
        // The wx project loads a non-empty associated timecodes/keyframes file
        // after the video; empty fields only unload when the video itself changed.
        if (timecodesPath.length > 0) {
            if (timecodesPath !== videoVM.timecodesFilePath)
                videoVM.loadTimecodesFile(timecodesPath)
        } else if (videoChanged && videoVM.hasExternalTimecodes) {
            videoVM.closeTimecodesFile()
        }
        if (keyframesPath.length > 0) {
            if (keyframesPath !== videoVM.keyframesFilePath)
                videoVM.loadKeyframesFile(keyframesPath)
        } else if (videoChanged && videoVM.hasExternalKeyframes) {
            videoVM.closeKeyframesFile()
        }
    }

    Connections {
        target: documentVM
        function onLinkedMediaRequested(videoPath, audioPath, timecodesPath, keyframesPath, ask, zoomPercent, frame) {
            const skipVideo = mainWindow.skipLinkedVideo
            const skipAudio = mainWindow.skipLinkedAudio
            const videoMatches = skipVideo || (videoPath === videoVM.filePath && (videoPath.length > 0 || !videoVM.hasVideo))
            const audioMatches = skipAudio || (audioPath === audioVM.filePath && (audioPath.length > 0 || !audioVM.hasAudio))
            if (ask && (!videoMatches || !audioMatches)) {
                linkedMediaDialog.videoPath = videoPath
                linkedMediaDialog.audioPath = audioPath
                linkedMediaDialog.timecodesPath = timecodesPath
                linkedMediaDialog.keyframesPath = keyframesPath
                linkedMediaDialog.zoomPercent = zoomPercent
                linkedMediaDialog.frame = frame
                linkedMediaDialog.skipVideo = skipVideo
                linkedMediaDialog.skipAudio = skipAudio
                linkedMediaDialog.open()
            } else {
                mainWindow.openLinkedMedia(videoPath, audioPath, timecodesPath, keyframesPath,
                                           zoomPercent, frame, skipVideo, skipAudio, false)
            }
        }
    }

    // The EditBox style shortcut already selected the active line's style in
    // stylesVM; opening the manager now shows that style's form.
    Connections {
        target: editBoxVM
        function onStyleEditorRequested(styleName) { mainWindow.openStyles() }
    }

    function closeChildWindows() {
        returnVideoToMain(false, false)
        resampleDialog.close()
        kanjiTimerDialog.close()
        aiAutoTimingDialog.close()
        resolutionMismatchDialog.close()
        jumpDialog.close()
        detailsDialog.close()
        dummyVideoDialog.close()
        autosaveDialog.close()
        globalColorPicker.close()
        attachmentsDialog.close()
        if (fontsCollectorDialog !== null) fontsCollectorDialog.close()
        pasteOverDialog.close()
        if (selectLinesWindow !== null) selectLinesWindow.close()
        if (logWindow !== null) logWindow.close()
        if (searchWindow !== null) {
            searchWindow.close()
            searchWindow = null
        }
        if (stylesWindow !== null) {
            stylesWindow.close()
            stylesWindow = null
        }
        if (shiftTimesWindow !== null) {
            shiftTimesWindow.close()
            shiftTimesWindow = null
        }
        if (trackPickerWindow !== null) {
            trackPickerWindow.close()
            trackPickerWindow = null
        }
        if (aboutWindow !== null) {
            aboutWindow.close()
            aboutWindow = null
        }
        if (preferencesWindow !== null) {
            preferencesWindow.close()
            preferencesWindow = null
        }
        if (propertiesWindow !== null) {
            propertiesWindow.close()
            propertiesWindow = null
        }
    }

    // ---- File actions ----------------------------------------------------

    function saveDocument() {
        pendingAfterSave = ""
        if (documentVM.filePath === "")
            saveAsDialog.open()
        else
            documentVM.saveFile()
    }

    // Called by main.cpp's MainShortcutFilter (Ctrl+Shift+S; see the comment
    // there for why this is not a QML Shortcut).
    function openSaveAsDialog() {
        saveAsDialog.open()
    }

    // Run a File-menu action. "quit" is routed through close() so the window
    // close guard (onClosing) is the only place that decides about quitting.
    function performAction(action) {
        if (action === "new") {
            documentVM.newDocument()
        } else if (action === "open") {
            openDialog.open()
        } else if (action === "openCharset") {
            openCharsetFileDialog.open()
        } else if (action === "openFromVideo") {
            documentVM.openSubtitlesFromVideo(videoVM.filePath)
        } else if (action === "recent") {
            documentVM.openLocalPath(recentSubtitle)
        } else if (action === "autosave") {
            documentVM.openSelectedAutosave()
        } else if (action === "dropBatch") {
            const batch = pendingDropBatch
            pendingDropBatch = null
            applyDroppedBatch(batch)
        } else if (action === "quit") {
            forceClose = true
            mainWindow.close()
        }
        pendingAction = ""
    }

    // Used by File -> New / Open and the window close box: never throw away
    // unsaved changes without asking.
    function requestAction(action, path) {
        if (action === "recent")
            recentSubtitle = path
        if (action === "autosave" && !documentVM.selectAutosave(path))
            return
        if (documentVM.dirty) {
            pendingAction = action
            unsavedDialog.open()
            return
        }
        performAction(action)
    }

    function saveThenContinue() {
        if (documentVM.filePath === "") {
            // No file name yet: ask for one, then resume the pending action.
            pendingAfterSave = pendingAction
            saveAsDialog.open()
            return
        }
        pendingAfterSave = ""
        if (documentVM.saveFile())
            performAction(pendingAction)
        else
            cancelPendingAction()
    }

    function finishSaveAs(file) {
        const action = pendingAfterSave
        pendingAfterSave = ""
        if (file.toString().toLowerCase().endsWith(".srt") && !documentVM.canSaveAsSrt()) {
            pendingSrtSaveUrl = file
            pendingSrtSaveAction = action
            srtLossyWarningDialog.open()
            return
        }
        const ok = pendingSaveCharset.length > 0
            ? documentVM.saveFileAsWithCharset(file, pendingSaveCharset)
            : documentVM.saveFileAs(file)
        pendingSaveCharset = ""
        if (ok && action !== "")
            performAction(action)
        else
            cancelPendingAction()
    }

    function cancelPendingAction() {
        pendingAfterSave = ""
        pendingAction = ""
        pendingDropBatch = null
        documentVM.clearSelectedAutosave()
    }

    function applyDroppedBatch(batch) {
        if (!batch)
            return
        const subPath = batch.subtitle || ""
        const vidPath = batch.video || ""
        const audPath = batch.audio || ""
        const tcPath = batch.timecodes || ""
        const kfPath = batch.keyframes || ""
        if (subPath.length > 0) {
            mainWindow.skipLinkedVideo = vidPath.length > 0
            mainWindow.skipLinkedAudio = audPath.length > 0
            documentVM.openLocalPath(subPath)
            mainWindow.skipLinkedVideo = false
            mainWindow.skipLinkedAudio = false
        }
        if (vidPath.length > 0)
            videoVM.openVideo(batch.videoUrl)
        if (tcPath.length > 0)
            videoVM.loadTimecodesFile(tcPath)
        if (kfPath.length > 0)
            videoVM.loadKeyframesFile(kfPath)
        if (audPath.length > 0)
            audioVM.openAudio(batch.audioUrl)
    }

    function openDroppedBatch(batch) {
        if (!batch || !batch.hasSupported)
            return
        const subPath = batch.subtitle || ""
        if (subPath.length > 0 && documentVM.dirty) {
            pendingDropBatch = batch
            pendingAction = "dropBatch"
            unsavedDialog.open()
            return
        }
        applyDroppedBatch(batch)
    }

    readonly property bool hasSelection: gridModel.selectionCount > 0
    readonly property bool canSplit: videoVM.hasVideo && hasSelection
    readonly property bool canJoin: gridModel.selectionCount >= 2
    readonly property bool canJump: videoVM.hasVideo && gridModel.activeRow >= 0

    // In-window dialogs share the main QQuickWindow.
    readonly property bool hotkeysBlocked: unsavedDialog.visible || linkedMediaDialog.visible
                                           || assistantNotice.visible || subtitleToolNotice.visible
        || jumpDialog.visible || detailsDialog.visible || resampleDialog.visible || resolutionMismatchDialog.visible
        || attachmentsDialog.visible || languageDialog.visible || exportSubtitlesDialog.visible
        || automationManagerDialog.visible || automationErrorDialog.visible || automationForm.visible
        || automationProgress.visible || backgroundProgress.visible || openDialog.visible || saveAsDialog.visible
        || videoDialog.visible || audioDialog.visible
        || timecodeOpenDialog.visible || timecodeSaveDialog.visible
        || charsetPickerDialog.visible || srtLossyWarningDialog.visible || openCharsetFileDialog.visible
        || keyframeOpenDialog.visible || keyframeSaveDialog.visible || customArDialog.visible
        || dummyVideoDialog.visible || autosaveDialog.visible || globalColorPicker.visible
        || (editBoxLoader.item ? editBoxLoader.item.fontDialogOpen : false)

    function findNext() {
        if (searchVM.query.length === 0)
            openSearch(false)
        else
            searchVM.findNext()
    }

    function resumeCloseAfterAutomation() {
        if (!pendingCloseAfterAutomation || automationVM.busy)
            return
        pendingCloseAfterAutomation = false
        mainWindow.close()
    }

    onClosing: function(close) {
        if (fontsCollectorVM.running) {
            close.accepted = false
            return
        }
        if (automationVM.busy) {
            close.accepted = false
            if (!pendingCloseAfterAutomation) {
                pendingCloseAfterAutomation = true
                automationVM.cancelOperation()
                automationForm.dismissRequest()
                automationPicker.dismissRequest()
            }
            return
        }
        pendingCloseAfterAutomation = false
        if (!forceClose && documentVM.dirty) {
            close.accepted = false
            requestAction("quit")
            return
        }
        if (asrVM.running)
            asrVM.cancel()
        // Do not leave the auxiliary windows (search, styles, ...) open: they
        // would keep the application alive after the main window closes.
        closeChildWindows()
    }

    // ---- Compact desktop menu bar ----------------------------------------

    component CommandMenuItem: ShortcutMenuItem {
        property string commandId
        property string hotkeyContext: "Default"
        shortcutText: {
            hotkeyVM.revision
            return hotkeyVM.menuShortcut(commandId, hotkeyContext)
        }
        onTriggered: hotkeyVM.dispatch(commandId)
    }

    function showCommandUi(commandId) {
        switch (commandId) {
        case "subtitle/new": mainWindow.requestAction("new"); break
        case "subtitle/open": mainWindow.requestAction("open"); break
        case "subtitle/open/charset": mainWindow.requestAction("openCharset"); break
        case "subtitle/open/video": mainWindow.requestAction("openFromVideo"); break
        case "subtitle/open/autosave": autosaveDialog.openDialog(); break
        case "subtitle/save": mainWindow.saveDocument(); break
        case "subtitle/save/as": saveAsDialog.open(); break
        case "tool/export": exportSubtitlesDialog.open(); break
        case "subtitle/properties": mainWindow.openWindow("properties"); break
        case "subtitle/attachment": mainWindow.openAttachments(); break
        case "tool/font_collector": mainWindow.openFontsCollector(); break
        case "app/exit": mainWindow.close(); break
        case "edit/line/paste/over": mainWindow.openPasteOver(); break
        case "subtitle/find": mainWindow.openSearch(false); break
        case "subtitle/find/next": mainWindow.findNext(); break
        case "edit/find_replace": mainWindow.openSearch(true); break
        case "tool/style/manager": mainWindow.openStyles(); break
        case "tool/style/assistant": stylingAssistantDialog.openDialog(); break
        case "tool/translation_assistant":
            if (translationAssistantVM.open()) {
                translationAssistantDialog.visible = true
                if (nativeWindowRaise) translationAssistantDialog.raise()
                translationAssistantDialog.requestActivate()
            } else {
                assistantNotice.message = i18n.t("There is nothing to translate in the file.")
                assistantNotice.open()
            }
            break
        case "tool/resampleres": resampleDialog.open(); break
        case "subtitle/spellcheck": spellCheckerDialog.openDialog(); break
        case "tool/line/select": mainWindow.openSelectLines(); break
        case "time/shift": mainWindow.openShiftTimes(); break
        case "tool/time/postprocess": timingProcessorDialog.openDialog(); break
        case "tool/time/kanji": kanjiTimerDialog.openDialog(); break
        case "time/align": alignVideoDialog.openDialog(); break
        case "qt/time/ai_auto_timing": aiAutoTimingDialog.openDialog(); break
        case "video/open": videoDialog.open(); break
        case "video/open/dummy": dummyVideoDialog.openDialog(); break
        case "video/details": detailsDialog.refresh(); detailsDialog.open(); break
        case "video/jump": jumpDialog.open(); break
        case "video/detach":
            if (videoVM.detached)
                mainWindow.returnVideoToMain(true, true)
            else
                mainWindow.detachVideo()
            break
        case "video/focus_seek":
            if (mainWindow.activeVideoPanel)
                mainWindow.activeVideoPanel.focusSeek()
            break
        case "video/copy_coordinates":
            if (mainWindow.activeVideoPanel)
                mainWindow.activeVideoPanel.copyCoordinatesToClipboard()
            break
        case "timecode/open": timecodeOpenDialog.open(); break
        case "timecode/save": timecodeSaveDialog.open(); break
        case "keyframe/open": keyframeOpenDialog.open(); break
        case "keyframe/save": keyframeSaveDialog.open(); break
        case "video/aspect/custom": customArDialog.open(); break
        case "audio/save/clip": saveAudioClipDialog.open(); break
        case "audio/open": audioDialog.open(); break
        case "am/manager": Qt.callLater(() => automationManagerDialog.open()); break
        case "am/reload": Qt.callLater(() => automationVM.reloadAll()); break
        case "am/reload/autoload": Qt.callLater(() => automationVM.reloadAutoload()); break
        case "app/language": languageDialog.open(); break
        case "app/options": mainWindow.openWindow("preferences"); break
        case "app/about": mainWindow.openWindow("about"); break
        case "app/log": mainWindow.openWindow("log"); break
        case "app/display/subs": mainWindow.workspaceLayout = 0; break
        case "app/display/video_subs": mainWindow.workspaceLayout = 1; break
        case "app/display/audio_subs": mainWindow.workspaceLayout = 2; break
        case "app/display/full": mainWindow.workspaceLayout = 3; break
        }
    }

    menuBar: MainTitleBar {
        id: mainTitleBar
        menuBarItem: mainMenuBar
        titleText: mainWindow.title
        isMaximized: mainWindow.visibility === Window.Maximized
        windowActive: mainWindow.active
        showBottomDivider: !preferencesVM.showToolbar
        hasOpenPopup: mainWindow.hotkeysBlocked
        onMinimizeClicked: mainWindow.showMinimized()
        onMaximizeRestoreClicked: {
            if (mainWindow.visibility === Window.Maximized)
                mainWindow.showNormal()
            else
                mainWindow.showMaximized()
        }
        onCloseClicked: mainWindow.close()

        MenuBar {
            id: mainMenuBar
            objectName: "mainMenuBar"
            parent: mainTitleBar.menuSlot
            anchors.verticalCenter: parent ? parent.verticalCenter : undefined
            width: implicitWidth
            height: themeVM.menuBarHeight
            padding: 0
            spacing: 0

            background: Rectangle {
                implicitHeight: themeVM.menuBarHeight
                color: "transparent"
            }

            delegate: MenuBarItem {
                id: barItem
                implicitHeight: themeVM.menuBarHeight
                topPadding: 0
                bottomPadding: 0
                leftPadding: 8
                rightPadding: 8

                contentItem: Label {
                    text: barItem.text.length > 0
                          ? barItem.text
                          : (barItem.action ? barItem.action.text : "")
                    font.pixelSize: 13
                    color: barItem.highlighted ? Material.accent
                         : (mainWindow.active ? themeVM.onSurface : themeVM.onSurfaceVariant)
                    opacity: mainWindow.active || barItem.highlighted ? 1.0 : 0.72
                    verticalAlignment: Text.AlignVCenter
                }

                background: Rectangle {
                    radius: themeVM.radiusSmall
                    color: barItem.highlighted ? themeVM.surfaceContainerHighest : "transparent"
                }
            }

        ThemedMenu {
            title: i18n.t("File")
            width: 310
            delegate: ShortcutMenuItem {}
            CommandMenuItem { text: i18n.t("New Subtitles"); commandId: "subtitle/new"}
            CommandMenuItem { text: i18n.t("Open Subtitles..."); commandId: "subtitle/open"}
            CommandMenuItem { objectName: "openCharsetMenuItem"; text: i18n.t("Open Subtitles with Charset..."); commandId: "subtitle/open/charset"}
            CommandMenuItem { objectName: "openFromVideoMenuItem"; text: i18n.t("Open Subtitles from Video"); commandId: "subtitle/open/video"}
            CommandMenuItem { objectName: "openAutosavedMenuItem"; text: i18n.t("Open Autosaved Subtitles..."); commandId: "subtitle/open/autosave"}
            CommandMenuItem { text: i18n.t("Save Subtitles"); commandId: "subtitle/save"}
            CommandMenuItem { text: i18n.t("Save Subtitles as..."); commandId: "subtitle/save/as"}
            MenuItem {
                objectName: "saveWithCharsetMenuItem"
                text: i18n.t("Save Subtitles with Charset...")
                onTriggered: charsetPickerDialog.openForSave()
            }
            CommandMenuItem {
                objectName: "exportSubtitlesMenuItem"
                text: i18n.t("Export Subtitles...")
                enabled: !automationVM.busy
                commandId: "tool/export"
            }
            RecentMenu { objectName: "recentSubtitlesMenu"; paths: mruVM.subtitles; onOpenPath: path => mainWindow.requestAction("recent", path) }
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Properties..."); commandId: "subtitle/properties"}
            CommandMenuItem { objectName: "attachmentsMenuItem"; text: i18n.t("Attachments..."); commandId: "subtitle/attachment"}
            CommandMenuItem { objectName: "fontsCollectorMenuItem"; text: i18n.t("Fonts Collector..."); commandId: "tool/font_collector"}
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Exit"); commandId: "app/exit"}
        }

        ThemedMenu {
            title: i18n.t("Edit")
            width: 295
            CommandMenuItem {
                objectName: "undoMenuItem"
                // Dynamic label in the style of the wxWidgets frontend:
                // "Undo <what will be undone>".
                text: undoVM.canUndo && undoVM.undoDescription.length > 0
                      ? i18n.t("Undo") + " " + i18n.t(undoVM.undoDescription)
                      : i18n.t("Undo")
                enabled: undoVM.canUndo
                commandId: "edit/undo"
            }
            CommandMenuItem {
                objectName: "redoMenuItem"
                text: undoVM.canRedo && undoVM.redoDescription.length > 0
                      ? i18n.t("Redo") + " " + i18n.t(undoVM.redoDescription)
                      : i18n.t("Redo")
                enabled: undoVM.canRedo
                commandId: "edit/redo"
            }
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Cut Lines"); enabled: mainWindow.hasSelection; commandId: "edit/line/cut"}
            CommandMenuItem { text: i18n.t("Copy Lines"); enabled: mainWindow.hasSelection; commandId: "edit/line/copy"}
            CommandMenuItem { text: i18n.t("Paste Lines"); commandId: "edit/line/paste"}
            CommandMenuItem { objectName: "pasteOverMenuItem"; text: i18n.t("Paste Lines Over..."); enabled: mainWindow.hasSelection; commandId: "edit/line/paste/over"}
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Find..."); commandId: "subtitle/find"}
            CommandMenuItem { text: i18n.t("Find Next"); commandId: "subtitle/find/next"}
            CommandMenuItem { text: i18n.t("Find and Replace..."); commandId: "edit/find_replace"}
        }

        ThemedMenu {
            title: i18n.t("Subtitle")
            width: 365
            delegate: ShortcutMenuItem {}
            CommandMenuItem { text: i18n.t("Styles Manager..."); commandId: "tool/style/manager"}
            CommandMenuItem { text: i18n.t("Styling Assistant..."); commandId: "tool/style/assistant" }
            CommandMenuItem { text: i18n.t("Translation Assistant..."); commandId: "tool/translation_assistant" }
            CommandMenuItem { text: i18n.t("Resample Resolution..."); commandId: "tool/resampleres"}
            CommandMenuItem { text: i18n.t("Spell Checker..."); commandId: "subtitle/spellcheck" }
            MenuSeparator {}
            ThemedMenu {
                title: i18n.t("Insert Lines")
                width: 210
                CommandMenuItem { text: i18n.t("Before Current"); commandId: "subtitle/insert/before"}
                CommandMenuItem { text: i18n.t("After Current"); commandId: "subtitle/insert/after"}
                CommandMenuItem { text: i18n.t("Before Current, at Video Time"); enabled: videoVM.hasVideo; commandId: "subtitle/insert/before/videotime"}
                CommandMenuItem { text: i18n.t("After Current, at Video Time"); enabled: videoVM.hasVideo; commandId: "subtitle/insert/after/videotime"}
            }
            CommandMenuItem {
                text: i18n.t("Duplicate Lines")
                enabled: mainWindow.hasSelection
                commandId: "edit/line/duplicate"
            }
            CommandMenuItem {
                text: i18n.t("Split lines before current frame")
                enabled: mainWindow.canSplit
                commandId: "edit/line/split/before"
            }
            CommandMenuItem {
                text: i18n.t("Split lines after current frame")
                enabled: mainWindow.canSplit
                commandId: "edit/line/split/after"
            }
            CommandMenuItem {
                text: i18n.t("Delete Lines")
                enabled: mainWindow.hasSelection
                commandId: "edit/line/delete"
            }
            MenuSeparator {}
            ThemedMenu {
                id: joinLinesMenu
                title: i18n.t("Join Lines")
                width: 210
                CommandMenuItem { text: i18n.t("Concatenate"); enabled: mainWindow.canJoin; commandId: "edit/line/join/concatenate"}
                CommandMenuItem { text: i18n.t("Keep First"); enabled: mainWindow.canJoin; commandId: "edit/line/join/keep_first"}
                CommandMenuItem { objectName: "joinAsKaraokeMenuItem"; text: i18n.t("As Karaoke"); enabled: mainWindow.canJoin; commandId: "edit/line/join/as_karaoke"}
            }
            CommandMenuItem { objectName: "recombineLinesMenuItem"; text: i18n.t("Recombine Lines"); enabled: mainWindow.canJoin; commandId: "edit/line/recombine" }
            CommandMenuItem { objectName: "splitByKaraokeMenuItem"; text: i18n.t("Split Lines (by karaoke)"); enabled: mainWindow.hasSelection; commandId: "edit/line/split/by_karaoke" }
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Open all Folds"); enabled: gridModel.hasFolds; commandId: "grid/fold/open_all"}
            CommandMenuItem { text: i18n.t("Close all Folds"); enabled: gridModel.hasFolds; commandId: "grid/fold/close_all"}
            CommandMenuItem { text: i18n.t("Clear all Folds"); enabled: gridModel.hasFolds; commandId: "grid/fold/clear_all"}
            MenuSeparator {}
            ThemedMenu {
                title: i18n.t("Sort All Lines")
                width: 210
                CommandMenuItem { text: i18n.t("Start Time"); commandId: "grid/sort/start"}
                CommandMenuItem { text: i18n.t("End Time"); commandId: "grid/sort/end"}
                CommandMenuItem { text: i18n.t("Style Name"); commandId: "grid/sort/style"}
                CommandMenuItem { text: i18n.t("Actor Name"); commandId: "grid/sort/actor"}
                CommandMenuItem { text: i18n.t("Effect"); commandId: "grid/sort/effect"}
                CommandMenuItem { text: i18n.t("Text"); commandId: "grid/sort/text"}
                CommandMenuItem { text: i18n.t("Stripped Text"); commandId: "grid/sort/text_stripped"}
                CommandMenuItem { text: i18n.t("Layer"); commandId: "grid/sort/layer"}
            }
            ThemedMenu {
                title: i18n.t("Sort Selected Lines")
                width: 210
                CommandMenuItem { text: i18n.t("Start Time"); enabled: mainWindow.canJoin; commandId: "grid/sort/start/selected"}
                CommandMenuItem { text: i18n.t("End Time"); enabled: mainWindow.canJoin; commandId: "grid/sort/end/selected"}
                CommandMenuItem { text: i18n.t("Style Name"); enabled: mainWindow.canJoin; commandId: "grid/sort/style/selected"}
                CommandMenuItem { text: i18n.t("Actor Name"); enabled: mainWindow.canJoin; commandId: "grid/sort/actor/selected"}
                CommandMenuItem { text: i18n.t("Effect"); enabled: mainWindow.canJoin; commandId: "grid/sort/effect/selected"}
                CommandMenuItem { text: i18n.t("Text"); enabled: mainWindow.canJoin; commandId: "grid/sort/text/selected"}
                CommandMenuItem { text: i18n.t("Stripped Text"); enabled: mainWindow.canJoin; commandId: "grid/sort/text_stripped/selected"}
                CommandMenuItem { text: i18n.t("Layer"); enabled: mainWindow.canJoin; commandId: "grid/sort/layer/selected"}
            }
            CommandMenuItem { text: i18n.t("Swap Lines"); enabled: gridModel.selectionCount === 2; commandId: "grid/swap"}
            CommandMenuItem { objectName: "selectLinesMenuItem"; text: i18n.t("Select Lines..."); commandId: "tool/line/select"}
            CommandMenuItem { text: i18n.t("Select All"); commandId: "subtitle/select/all"; hotkeyContext: "Subtitle Grid"}
        }

        ThemedMenu {
            title: i18n.t("Timing")
            width: 320
            delegate: ShortcutMenuItem {}
            CommandMenuItem { text: i18n.t("Shift Times..."); commandId: "time/shift"}
            CommandMenuItem { text: i18n.t("Timing Post-Processor..."); commandId: "tool/time/postprocess" }
            CommandMenuItem { objectName: "kanjiTimerMenuItem"; text: i18n.t("Kanji Timer..."); commandId: "tool/time/kanji" }
            CommandMenuItem {
                objectName: "alignVideoMenuItem"
                text: i18n.t("Align to Video by Key Point...")
                commandId: "time/align"
                hotkeyContext: "Subtitle Grid"
                enabled: videoVM.hasVideo && gridModel.activeRow >= 0
            }
            CommandMenuItem {
                objectName: "aiAutoTimingMenuItem"
                text: i18n.t("AI Auto-Timing (Experimental)...")
                commandId: "qt/time/ai_auto_timing"
            }
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Snap Start to Video"); enabled: mainWindow.canSplit; commandId: "time/snap/start_video"}
            CommandMenuItem { text: i18n.t("Snap End to Video"); enabled: mainWindow.canSplit; commandId: "time/snap/end_video"}
            CommandMenuItem { text: i18n.t("Snap to Scene"); enabled: mainWindow.canSplit && videoVM.keyframeCount > 0; commandId: "time/snap/scene"}
            CommandMenuItem { text: i18n.t("Shift to Current Frame"); enabled: mainWindow.canSplit; commandId: "time/frame/current"}
            MenuSeparator {}
            ThemedMenu {
                title: i18n.t("Make Times Continuous")
                width: 210
                CommandMenuItem { text: i18n.t("Change Start"); enabled: mainWindow.canJoin; commandId: "time/continuous/start"}
                CommandMenuItem { text: i18n.t("Change End"); enabled: mainWindow.canJoin; commandId: "time/continuous/end"}
            }
            MenuSeparator {}
            CommandMenuItem { objectName: "addLeadInMenuItem"; text: i18n.t("Add lead in"); enabled: mainWindow.hasSelection; commandId: "time/lead/in"; hotkeyContext: "Audio"}
            CommandMenuItem { objectName: "addLeadOutMenuItem"; text: i18n.t("Add lead out"); enabled: mainWindow.hasSelection; commandId: "time/lead/out"; hotkeyContext: "Audio"}
        }

        ThemedMenu {
            title: i18n.t("Video")
            objectName: "videoMenu"
            width: 300
            delegate: ShortcutMenuItem {}
            CommandMenuItem { text: i18n.t("Open Video..."); commandId: "video/open"}
            CommandMenuItem { text: i18n.t("Close Video"); enabled: videoVM.hasVideo; commandId: "video/close"}
            RecentMenu { objectName: "recentVideosMenu"; paths: mruVM.videos; onOpenPath: path => videoVM.openVideoPath(path) }
            CommandMenuItem { text: i18n.t("Use Dummy Video..."); commandId: "video/open/dummy"}
            CommandMenuItem { text: i18n.t("Show Video Details"); enabled: videoVM.hasVideo; commandId: "video/details"}
            MenuSeparator {}
            CommandMenuItem { objectName: "openTimecodesMenuItem"; text: i18n.t("Open Timecodes File..."); commandId: "timecode/open"}
            CommandMenuItem {
                objectName: "saveTimecodesMenuItem"
                text: i18n.t("Save Timecodes File...")
                enabled: videoVM.hasExternalTimecodes || videoVM.hasVideo
                commandId: "timecode/save"
            }
            CommandMenuItem { text: i18n.t("Close Timecodes File"); enabled: videoVM.hasExternalTimecodes; commandId: "timecode/close"}
            RecentMenu { objectName: "recentTimecodesMenu"; paths: mruVM.timecodes; onOpenPath: path => videoVM.loadTimecodesFile(path) }
            MenuSeparator {}
            CommandMenuItem { objectName: "openKeyframesMenuItem"; text: i18n.t("Open Keyframes..."); commandId: "keyframe/open"}
            CommandMenuItem {
                objectName: "saveKeyframesMenuItem"
                text: i18n.t("Save Keyframes...")
                enabled: videoVM.keyframeCount > 0
                commandId: "keyframe/save"
            }
            CommandMenuItem { text: i18n.t("Close Keyframes"); enabled: videoVM.hasExternalKeyframes; commandId: "keyframe/close"}
            RecentMenu { objectName: "recentKeyframesMenu"; paths: mruVM.keyframes; onOpenPath: path => videoVM.loadKeyframesFile(path) }
            MenuSeparator {}
            CommandMenuItem {
                objectName: "detachVideoMenuItem"
                text: i18n.t("Detach Video")
                commandId: "video/detach"
                enabled: videoVM.hasVideo
                checkable: true
                checked: videoVM.detached
            }
            ThemedMenu {
                objectName: "zoomMenu"
                title: i18n.t("Set Zoom")
                enabled: videoVM.hasVideo
                CommandMenuItem { text: i18n.t("Fit"); checkable: true; autoExclusive: true; checked: videoVM.zoomPercent === 0; commandId: "qt/video/zoom/fit"; hotkeyContext: "Video"}
                CommandMenuItem { text: "50%"; enabled: !videoVM.detached; checkable: true; autoExclusive: true; checked: videoVM.zoomPercent === 50; commandId: "video/zoom/50"; hotkeyContext: "Video"}
                CommandMenuItem { text: "100%"; enabled: !videoVM.detached; checkable: true; autoExclusive: true; checked: videoVM.zoomPercent === 100; commandId: "video/zoom/100"; hotkeyContext: "Video"}
                CommandMenuItem { text: "200%"; enabled: !videoVM.detached; checkable: true; autoExclusive: true; checked: videoVM.zoomPercent === 200; commandId: "video/zoom/200"; hotkeyContext: "Video"}
            }
            ThemedMenu {
                objectName: "aspectRatioMenu"
                title: i18n.t("Override AR")
                enabled: videoVM.hasVideo
                CommandMenuItem { objectName: "aspectDefaultItem"; text: i18n.t("Default"); checkable: true; autoExclusive: true; checked: videoVM.aspectRatioMode === 0; commandId: "video/aspect/default"}
                CommandMenuItem { objectName: "aspectFullItem"; text: i18n.t("Fullscreen (4:3)"); checkable: true; autoExclusive: true; checked: videoVM.aspectRatioMode === 1; commandId: "video/aspect/full"}
                CommandMenuItem { objectName: "aspectWideItem"; text: i18n.t("Widescreen (16:9)"); checkable: true; autoExclusive: true; checked: videoVM.aspectRatioMode === 2; commandId: "video/aspect/wide"}
                CommandMenuItem { objectName: "aspectCinematicItem"; text: i18n.t("Cinematic (2.35)"); checkable: true; autoExclusive: true; checked: videoVM.aspectRatioMode === 3; commandId: "video/aspect/cinematic"}
                CommandMenuItem { objectName: "aspectCustomItem"; text: i18n.t("Custom..."); checkable: true; autoExclusive: true; checked: videoVM.aspectRatioMode === 4; commandId: "video/aspect/custom"}
            }
            CommandMenuItem {
                objectName: "overscanMaskItem"
                text: i18n.t("Show Overscan Mask")
                checkable: true
                checked: videoVM.overscanMask
                enabled: videoVM.hasVideo
                commandId: "video/show_overscan"
            }
            CommandMenuItem {
                objectName: "resetVideoPanItem"
                text: i18n.t("Reset Video Pan")
                enabled: videoVM.hasVideo
                commandId: "video/pan_reset"
            }
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Jump to..."); enabled: videoVM.hasVideo; commandId: "video/jump"}
            CommandMenuItem { text: i18n.t("Jump Video to Start"); enabled: mainWindow.canJump; commandId: "video/jump/start"}
            CommandMenuItem { text: i18n.t("Jump Video to End"); enabled: mainWindow.canJump; commandId: "video/jump/end"}
        }

        ThemedMenu {
            title: i18n.t("Audio")
            width: 300
            delegate: ShortcutMenuItem {}
            CommandMenuItem { text: i18n.t("Open Audio File..."); commandId: "audio/open"}
            CommandMenuItem {
                text: i18n.t("Open Audio from Video")
                enabled: videoVM.hasVideo && videoVM.filePath.length > 0
                commandId: "audio/open/video"
            }
            CommandMenuItem { text: i18n.t("Select Audio Track..."); enabled: audioVM.hasAudio; commandId: "qt/audio/select_track"}
            CommandMenuItem { text: i18n.t("Close Audio"); enabled: audioVM.hasAudio; commandId: "audio/close"}
            RecentMenu { objectName: "recentAudioMenu"; paths: mruVM.audio; onOpenPath: path => audioVM.openLocalPath(path) }
            CommandMenuItem { text: i18n.t("Use Dummy Audio"); commandId: "qt/audio/open/dummy"}
            MenuSeparator {}
            CommandMenuItem {
                text: i18n.t("Spectrum Display")
                checkable: true
                autoExclusive: true
                checked: audioVM.spectrumMode
                commandId: "audio/view/spectrum"
            }
            CommandMenuItem {
                text: i18n.t("Waveform Display")
                checkable: true
                autoExclusive: true
                checked: !audioVM.spectrumMode
                commandId: "audio/view/waveform"
            }
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Play Line"); enabled: audioVM.hasAudio; commandId: "audio/play/line"; hotkeyContext: "Audio"}
            CommandMenuItem { text: i18n.t("Stop"); enabled: audioVM.hasAudio && audioVM.isPlaying; commandId: "audio/stop"; hotkeyContext: "Audio"}
            CommandMenuItem {
                text: i18n.t("Follow Playhead")
                checkable: true
                checked: audioVM.followPlayhead
                commandId: "qt/audio/follow_playhead"
            }
        }

        ThemedMenu {
            id: automationMenu
            objectName: "automationMenu"
            title: i18n.t("Automation")
            width: 350
            delegate: ShortcutMenuItem {}
            onAboutToShow: automationVM.validateMenu()
            property AutomationMacroMenu macroEntries: AutomationMacroMenu {
                targetMenu: automationMenu
                submenuFactory: automationSubmenuFactory
                entries: automationVM.menu
                firstMacroIndex: 3
            }

            CommandMenuItem {
                objectName: "automationManagerMenuItem"
                text: i18n.t("Automation...")
                commandId: "am/manager"
            }
            CommandMenuItem {
                objectName: "automationReloadAutoloadMenuItem"
                text: i18n.t("Reload autoload Automation scripts")
                commandId: "am/reload/autoload"
            }
            MenuSeparator {
                objectName: "automationMacroSeparator"
                visible: automationVM.menu.length > 0
                height: visible ? implicitHeight : 0
            }
        }

        ThemedMenu {
            title: i18n.t("View")
            width: 240
            CommandMenuItem {
                objectName: "languageMenuItem"
                text: i18n.t("Language") + "..."
                commandId: "app/language"
            }
            CommandMenuItem {
                icon.source: "qrc:/icons/settings.svg"
                text: i18n.t("Options...")
                commandId: "app/options"
            }
            MenuSeparator {}
            ButtonGroup { id: workspaceGroup }
            CommandMenuItem { text: i18n.t("Subs Only View"); checkable: true; ButtonGroup.group: workspaceGroup; checked: mainWindow.workspaceLayout === 0; commandId: "app/display/subs"}
            CommandMenuItem { text: i18n.t("Video+Subs View"); checkable: true; ButtonGroup.group: workspaceGroup; checked: mainWindow.workspaceLayout === 1; commandId: "app/display/video_subs"}
            CommandMenuItem { text: i18n.t("Audio+Subs View"); checkable: true; ButtonGroup.group: workspaceGroup; checked: mainWindow.workspaceLayout === 2; commandId: "app/display/audio_subs"}
            CommandMenuItem { text: i18n.t("Full view"); checkable: true; ButtonGroup.group: workspaceGroup; checked: mainWindow.workspaceLayout === 3; commandId: "app/display/full"}
            MenuSeparator {}
            ButtonGroup { id: tagGroup }
            CommandMenuItem { text: i18n.t("Show Tags"); checkable: true; ButtonGroup.group: tagGroup; checked: gridModel.tagDisplayMode === 0; commandId: "grid/tags/show"}
            CommandMenuItem { text: i18n.t("Simplify Tags"); checkable: true; ButtonGroup.group: tagGroup; checked: gridModel.tagDisplayMode === 1; commandId: "grid/tags/simplify"}
            CommandMenuItem { text: i18n.t("Hide Tags"); checkable: true; ButtonGroup.group: tagGroup; checked: gridModel.tagDisplayMode === 2; commandId: "grid/tags/hide"}
            MenuSeparator {}
            CommandMenuItem {
                text: i18n.t("Dark Mode")
                checkable: true
                checked: themeVM.darkMode
                commandId: "qt/app/dark_mode"
            }
            MenuSeparator {}
            CommandMenuItem {
                objectName: "toggleToolbarMenuItem"
                text: preferencesVM.showToolbar ? i18n.t("Hide Toolbar") : i18n.t("Show Toolbar")
                commandId: "app/toggle/toolbar"
            }
        }

        ThemedMenu {
            title: i18n.t("Help")
            delegate: ShortcutMenuItem {}
            CommandMenuItem { text: i18n.t("Contents"); commandId: "help/contents" }
            CommandMenuItem { text: i18n.t("Visual Typesetting"); commandId: "help/video" }
            MenuSeparator {}
            CommandMenuItem { text: i18n.t("Website"); commandId: "help/website" }
            CommandMenuItem { text: i18n.t("Bug Tracker..."); commandId: "help/bugs" }
            CommandMenuItem { text: i18n.t("IRC Channel"); commandId: "help/irc" }
            MenuSeparator {}
            CommandMenuItem {
                text: i18n.t("About")
                commandId: "app/about"
            }
            CommandMenuItem { text: i18n.t("Log Window"); commandId: "app/log"}
        }
        }
    }

    header: MainToolbar {
        id: mainToolbar
    }

    // ---- Dialogs ---------------------------------------------------------

    LanguageDialog { id: languageDialog }
    StylingAssistantDialog { id: stylingAssistantDialog; transientParent: mainWindow }
    TranslationAssistantDialog { id: translationAssistantDialog; transientParent: mainWindow }
    SpellCheckerDialog { id: spellCheckerDialog; transientParent: mainWindow }
    TimingProcessorDialog { id: timingProcessorDialog; transientParent: mainWindow }
    KanjiTimerDialog { id: kanjiTimerDialog; transientParent: mainWindow }
    AlignVideoDialog { id: alignVideoDialog; transientParent: mainWindow }
    AiAutoTimingDialog { id: aiAutoTimingDialog; transientParent: mainWindow }
    Connections {
        target: documentVM
        function onDocumentReloaded() {
            if (spellCheckerDialog.visible) spellCheckerDialog.close()
            if (kanjiTimerDialog.visible) kanjiTimerDialog.close()
            if (resolutionMismatchDialog.visible) resolutionMismatchDialog.close()
        }
    }
    Connections {
        target: spellCheckerVM
        function onNotice(message) {
            subtitleToolNotice.title = i18n.t("Spell Checker")
            subtitleToolNotice.message = i18n.t(message)
            subtitleToolNotice.open()
        }
    }
    Connections {
        target: timingProcessorVM
        function onNotice(message) {
            subtitleToolNotice.title = i18n.t("Timing Post-Processor")
            subtitleToolNotice.message = i18n.t(message)
            subtitleToolNotice.open()
        }
    }
    ThemedDialog {
        id: subtitleToolNotice
        objectName: "subtitleToolNotice"
        property string message: ""
        anchors.centerIn: parent
        width: Math.min(480, mainWindow.width - 32)
        modal: true
        contentItem: Label { text: subtitleToolNotice.message; wrapMode: Text.WordWrap }
        footer: ThemedDialogButtonBox {
            ToolDialogButton { text: i18n.t("OK"); primary: true; onClicked: subtitleToolNotice.close() }
        }
    }
    Connections {
        target: translationAssistantVM
        function onFinished() {
            translationAssistantDialog.close()
            assistantNotice.message = i18n.t("No more lines to translate.")
            assistantNotice.open()
        }
    }
    ThemedDialog {
        id: assistantNotice
        objectName: "translationAssistantNotice"
        title: i18n.t("Translation Assistant")
        anchors.centerIn: parent
        width: Math.min(420, mainWindow.width - 32)
        modal: true
        property string message
        contentItem: Label { text: assistantNotice.message; wrapMode: Text.WordWrap }
        footer: ThemedDialogButtonBox {
            ToolDialogButton { text: i18n.t("OK"); primary: true; onClicked: assistantNotice.close() }
        }
    }

    AutomationManagerDialog { id: automationManagerDialog }
    LuaDialog { id: automationForm }
    AutomationProgressDialog {
        id: automationProgress
        visible: automationVM.progressVisible && !dismissed && !mainWindow.pendingCloseAfterAutomation
    }
    BackgroundProgressDialog {
        id: backgroundProgress
    }
    AutomationFileDialog { id: automationPicker }
    ExportSubtitlesDialog { id: exportSubtitlesDialog }
    Component {
        id: automationSubmenuFactory
        ThemedMenu {
            id: automationSubmenu
            property var entries: []
            width: 320
            delegate: ShortcutMenuItem {}
            property AutomationMacroMenu macroEntries: AutomationMacroMenu {
                targetMenu: automationSubmenu
                submenuFactory: automationSubmenuFactory
                entries: automationSubmenu.entries
            }
        }
    }

    Connections {
        target: automationVM
        function onOperationFinished(success) {
            if (mainWindow.pendingCloseAfterAutomation)
                Qt.callLater(mainWindow.resumeCloseAfterAutomation)
        }
        function onExecutionError(message) {
            automationErrorText.text = message
            automationErrorDialog.open()
        }
    }

    ThemedDialog {
        id: automationErrorDialog
        objectName: "automationErrorDialog"
        title: i18n.t("Error")
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(600, parent ? parent.width - 32 : 600)
        height: 300
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Ok

        contentItem: ScrollView {
            contentWidth: availableWidth
            TextArea {
                id: automationErrorText
                objectName: "automationErrorText"
                readOnly: true
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
            }
        }
    }

    ThemedDialog {
        id: jumpDialog
        objectName: "jumpDialog"
        title: i18n.t("Jump to...")
        modal: true
        focus: true
        anchors.centerIn: parent
        width: 320
        standardButtons: Dialog.Cancel
        property bool invalid: false
        function jump() {
            if (videoVM.jumpTo(jumpInput.text)) close()
            else invalid = true
        }
        onOpened: {
            invalid = false
            jumpInput.text = String(videoVM.currentFrame)
            jumpInput.forceActiveFocus()
            jumpInput.selectAll()
        }
        contentItem: ColumnLayout {
            TextField {
                id: jumpInput
                objectName: "jumpInput"
                Layout.fillWidth: true
                placeholderText: i18n.t("Frame or H:MM:SS.CC")
                onAccepted: jumpDialog.jump()
                onTextEdited: jumpDialog.invalid = false
            }
            Label { visible: jumpDialog.invalid; text: i18n.t("Invalid frame or timecode") }
            ToolDialogButton { Layout.alignment: Qt.AlignRight; text: i18n.t("Jump"); primary: true; onClicked: jumpDialog.jump() }
        }
    }

    VideoDetailsDialog {
        id: detailsDialog
    }

    ColorPickerDialog {
        id: globalColorPicker
    }

    DummyVideoDialog {
        id: dummyVideoDialog
        colorPicker: globalColorPicker
    }

    AutosaveDialog {
        id: autosaveDialog
        onOpenRequested: path => mainWindow.requestAction("autosave", path)
    }

    ThemedDialog {
        id: linkedMediaDialog
        title: i18n.t("Load Linked Files?")
        modal: true
        anchors.centerIn: parent
        width: Math.min(540, mainWindow.width - 32)
        standardButtons: Dialog.Yes | Dialog.No
        property string videoPath: ""
        property string audioPath: ""
        property string timecodesPath: ""
        property string keyframesPath: ""
        property int zoomPercent: 0
        property int frame: -1
        property bool skipVideo: false
        property bool skipAudio: false
        onAccepted: mainWindow.openLinkedMedia(videoPath, audioPath, timecodesPath, keyframesPath,
                                               zoomPercent, frame, skipVideo, skipAudio, true)
        contentItem: Label {
            wrapMode: Text.WrapAnywhere
            text: [linkedMediaDialog.skipVideo ? "" : (linkedMediaDialog.videoPath || (videoVM.hasVideo ? i18n.t("Close Video") : "")),
                   linkedMediaDialog.skipAudio ? "" : (linkedMediaDialog.audioPath || (audioVM.hasAudio ? i18n.t("Close Audio") : "")),
                   linkedMediaDialog.timecodesPath,
                   linkedMediaDialog.keyframesPath]
                  .filter(path => path.length > 0).join("\n")
        }
    }

    ResampleDialog { id: resampleDialog }

    ThemedDialog {
        id: resolutionMismatchDialog
        objectName: "resolutionMismatchDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(520, mainWindow.width - 32)
        modal: true
        title: i18n.t("Resolution mismatch")
        property int scriptWidth: 0
        property int scriptHeight: 0
        property int videoWidth: 0
        property int videoHeight: 0
        readonly property bool arChanged: {
            if (scriptWidth <= 0 || scriptHeight <= 0 || videoWidth <= 0 || videoHeight <= 0)
                return false
            const sar = scriptWidth / scriptHeight
            const varRatio = videoWidth / videoHeight
            return Math.abs(sar - varRatio) / varRatio > 0.01
        }
        standardButtons: Dialog.Ok | Dialog.Cancel
        onAboutToShow: {
            const saved = videoVM.lastResolutionMismatchChoice()
            const choice = Math.max(1, Math.min(saved, arChanged ? 4 : 2))
            mismatchSetRadio.checked = (choice === 1)
            mismatchResampleRadio.checked = (choice === 2)
            mismatchAddBordersRadio.checked = (choice === 3)
            mismatchRemoveBordersRadio.checked = (choice === 4)
        }
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.preferredWidth: Math.min(472, mainWindow.width - 80)
                wrapMode: Text.Wrap
                color: themeVM.onSurface
                text: i18n.t("The resolution of the loaded video and the resolution specified for the subtitles don't match.")
                    + "\n\n" + i18n.t("Video resolution:") + " " + resolutionMismatchDialog.videoWidth + " x " + resolutionMismatchDialog.videoHeight
                    + "\n" + i18n.t("Script resolution:") + " " + resolutionMismatchDialog.scriptWidth + " x " + resolutionMismatchDialog.scriptHeight
            }
            RadioButton {
                id: mismatchSetRadio
                objectName: "resolutionMismatchSetRadio"
                checked: true
                text: i18n.t("Set to video resolution")
            }
            RadioButton {
                id: mismatchResampleRadio
                objectName: "resolutionMismatchResampleRadio"
                text: resolutionMismatchDialog.arChanged
                    ? i18n.t("Resample script (stretch to new aspect ratio)")
                    : i18n.t("Resample script")
            }
            RadioButton {
                id: mismatchAddBordersRadio
                objectName: "resolutionMismatchAddBordersRadio"
                visible: resolutionMismatchDialog.arChanged
                text: i18n.t("Resample script (add borders)")
            }
            RadioButton {
                id: mismatchRemoveBordersRadio
                objectName: "resolutionMismatchRemoveBordersRadio"
                visible: resolutionMismatchDialog.arChanged
                text: i18n.t("Resample script (remove borders)")
            }
        }
        onAccepted: {
            let choice = 1
            if (resolutionMismatchDialog.arChanged && mismatchRemoveBordersRadio.checked) {
                choice = 4
                videoVM.resampleScriptToVideo(2)
            } else if (resolutionMismatchDialog.arChanged && mismatchAddBordersRadio.checked) {
                choice = 3
                videoVM.resampleScriptToVideo(1)
            } else if (mismatchResampleRadio.checked) {
                choice = 2
                videoVM.resampleScriptToVideo(0)
            } else {
                choice = 1
                videoVM.setScriptResolutionToVideo()
            }
            videoVM.setLastResolutionMismatchChoice(choice)
        }
    }

    FileDialog {
        id: saveAudioClipDialog
        objectName: "saveAudioClipDialog"
        title: i18n.t("Save audio clip")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "wav"
        nameFilters: [i18n.t("WAV audio") + " (*.wav)"]
        onAccepted: {
            if (!audioVM.saveSelectionClip(selectedFile) && audioVM.lastError.length)
                mainWindow.showError(audioVM.lastError)
        }
    }

    FileDialog {
        id: openDialog
        objectName: "openSubtitleDialog"
        title: i18n.t("Open subtitle file")
        nameFilters: [i18n.t("Subtitle files") + " (*.ass *.ssa *.srt *.mkv *.mka *.mks)",
                      i18n.t("ASS subtitles") + " (*.ass *.ssa)",
                      i18n.t("SRT subtitles") + " (*.srt)",
                      i18n.t("Matroska subtitles") + " (*.mkv *.mka *.mks)",
                      i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.OpenFile
        onAccepted: documentVM.openFile(selectedFile)
    }

    FileDialog {
        id: openCharsetFileDialog
        objectName: "openCharsetFileDialog"
        title: i18n.t("Open subtitle file")
        nameFilters: [i18n.t("Subtitle files") + " (*.ass *.ssa *.srt)",
                      i18n.t("ASS subtitles") + " (*.ass *.ssa)",
                      i18n.t("SRT subtitles") + " (*.srt)",
                      i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.OpenFile
        onAccepted: {
            mainWindow.pendingCharsetOpenUrl = selectedFile
            charsetPickerDialog.openForOpen()
        }
    }

    FileDialog {
        id: saveAsDialog
        objectName: "saveSubtitleAsDialog"
        title: i18n.t("Save subtitle file as")
        nameFilters: [i18n.t("Subtitle files") + " (*.ass *.ssa *.srt)",
                      i18n.t("ASS subtitles") + " (*.ass *.ssa)",
                      i18n.t("SRT subtitles") + " (*.srt)",
                      i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.SaveFile
        defaultSuffix: "ass"
        onAccepted: mainWindow.finishSaveAs(selectedFile)
        onRejected: {
            mainWindow.pendingSaveCharset = ""
            mainWindow.cancelPendingAction()
        }
    }

    ThemedDialog {
        id: charsetPickerDialog
        objectName: "charsetPickerDialog"
        property string mode: "open"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: 380
        title: mode === "save" ? i18n.t("Save Subtitles with Charset") : i18n.t("Open Subtitles with Charset")
        standardButtons: Dialog.Ok | Dialog.Cancel

        function openForOpen() {
            mode = "open"
            const idx = documentVM.availableCharsets.indexOf("Unicode (UTF-8)")
            charsetCombo.currentIndex = idx >= 0 ? idx : 0
            open()
        }

        function openForSave() {
            mode = "save"
            let idx = documentVM.availableCharsets.indexOf(documentVM.encoding)
            if (idx < 0 && documentVM.encoding.toUpperCase() === "UTF-8")
                idx = documentVM.availableCharsets.indexOf("Unicode (UTF-8)")
            const fallbackIdx = documentVM.availableCharsets.indexOf("Unicode (UTF-8)")
            charsetCombo.currentIndex = idx >= 0 ? idx : (fallbackIdx >= 0 ? fallbackIdx : 0)
            open()
        }

        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                text: i18n.t("Choose character encoding:")
                wrapMode: Text.Wrap
            }
            ComboBox {
                id: charsetCombo
                objectName: "charsetPickerCombo"
                Layout.fillWidth: true
                model: documentVM.availableCharsets
            }
        }

        onAccepted: {
            const chosen = charsetCombo.currentText
            if (mode === "open") {
                documentVM.openFileWithCharset(mainWindow.pendingCharsetOpenUrl, chosen)
            } else {
                mainWindow.pendingSaveCharset = chosen
                saveAsDialog.open()
            }
        }
    }

    ThemedDialog {
        id: srtLossyWarningDialog
        objectName: "srtLossyWarningDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: 440
        title: i18n.t("Save as SubRip (.srt)?")
        standardButtons: Dialog.Save | Dialog.Cancel

        contentItem: Label {
            width: 400
            wrapMode: Text.Wrap
            text: i18n.t("This script uses ASS styles, attachments, or override tags that cannot be represented in SubRip (.srt) and will be lost on save. Save anyway?")
        }

        onAccepted: {
            const url = mainWindow.pendingSrtSaveUrl
            const action = mainWindow.pendingSrtSaveAction
            const charset = mainWindow.pendingSaveCharset
            mainWindow.pendingSrtSaveUrl = ""
            mainWindow.pendingSrtSaveAction = ""
            mainWindow.pendingSaveCharset = ""
            const ok = charset.length > 0
                ? documentVM.saveFileAsWithCharset(url, charset)
                : documentVM.saveFileAs(url)
            if (ok && action !== "")
                mainWindow.performAction(action)
            else
                mainWindow.cancelPendingAction()
        }

        onRejected: {
            mainWindow.pendingSrtSaveUrl = ""
            mainWindow.pendingSrtSaveAction = ""
            mainWindow.pendingSaveCharset = ""
            mainWindow.cancelPendingAction()
        }
    }

    FileDialog {
        id: videoDialog
        objectName: "openVideoDialog"
        title: i18n.t("Open video file")
        nameFilters: [i18n.t("Video files") + " (*.mp4 *.mkv *.avi *.webm *.mov *.ts)", i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.OpenFile
        onAccepted: videoVM.openVideo(selectedFile)
    }

    FileDialog {
        id: audioDialog
        objectName: "openAudioDialog"
        title: i18n.t("Open audio file")
        nameFilters: [i18n.t("Audio/Video files") + " (*.wav *.flac *.mp3 *.aac *.m4a *.ogg *.opus *.mp4 *.mkv *.avi)",
                      i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.OpenFile
        onAccepted: audioVM.openAudio(selectedFile)
    }

    FileDialog {
        id: timecodeOpenDialog
        objectName: "timecodeOpenDialog"
        title: i18n.t("Open timecodes file")
        nameFilters: [i18n.t("Timecodes files") + " (*.txt)", i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.OpenFile
        onAccepted: videoVM.loadTimecodesFile(selectedFile)
    }

    FileDialog {
        id: timecodeSaveDialog
        objectName: "timecodeSaveDialog"
        title: i18n.t("Save timecodes file")
        nameFilters: timecodeOpenDialog.nameFilters
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        onAccepted: videoVM.saveTimecodesFile(selectedFile)
    }

    FileDialog {
        id: keyframeOpenDialog
        objectName: "keyframeOpenDialog"
        title: i18n.t("Open keyframes file")
        nameFilters: [i18n.t("Keyframe files") + " (*.txt *.pass *.stats *.log)", i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.OpenFile
        onAccepted: videoVM.loadKeyframesFile(selectedFile)
    }

    FileDialog {
        id: keyframeSaveDialog
        objectName: "keyframeSaveDialog"
        title: i18n.t("Save keyframes file")
        nameFilters: [i18n.t("Keyframe files") + " (*.txt)", i18n.t("All Files") + " (*)"]
        fileMode: FileDialog.SaveFile
        defaultSuffix: "txt"
        onAccepted: videoVM.saveKeyframesFile(selectedFile)
    }

    ThemedDialog {
        id: customArDialog
        objectName: "customArDialog"
        title: i18n.t("Enter aspect ratio")
        modal: true
        anchors.centerIn: parent
        width: Math.min(460, mainWindow.width - 32)
        standardButtons: Dialog.Ok | Dialog.Cancel
        property bool invalid: false
        onOpened: {
            invalid = false
            customArField.text = Number(videoVM.aspectRatioValue).toFixed(3)
            customArField.forceActiveFocus()
            customArField.selectAll()
        }
        onAccepted: {
            if (!videoVM.setCustomAspectRatio(customArField.text)) {
                invalid = true
                Qt.callLater(() => customArDialog.open())
            }
        }
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: i18n.t("Enter aspect ratio in either:") + "\n"
                      + i18n.t("  decimal (e.g. 2.35)") + "\n"
                      + i18n.t("  fractional (e.g. 16:9)") + "\n"
                      + i18n.t("  specific resolution (e.g. 853x480)")
            }
            TextField {
                id: customArField
                objectName: "customArField"
                Layout.fillWidth: true
                onAccepted: customArDialog.accept()
            }
            Label {
                visible: customArDialog.invalid
                color: themeVM.danger
                text: i18n.t("Invalid value! Aspect ratio must be between 0.5 and 5.0.")
            }
        }
    }

    // Material 3 style guard against losing unsaved changes.
    ThemedDialog {
        id: unsavedDialog
        objectName: "unsavedDialog"
        anchors.centerIn: Overlay.overlay
        width: 460
        modal: true
        title: i18n.t("Unsaved Changes")
        standardButtons: Dialog.NoButton
        closePolicy: Popup.NoAutoClose

        contentItem: ColumnLayout {
            spacing: 16

            Label {
                objectName: "unsavedMessage"
                Layout.fillWidth: true
                font.pixelSize: 13
                wrapMode: Text.WordWrap
                text: i18n.t("The current subtitle file has unsaved changes.\nDo you want to save them before continuing?")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Item { Layout.fillWidth: true }

                ToolDialogButton {
                    objectName: "unsavedSaveButton"
                    text: i18n.t("Save")
                    primary: true
                    onClicked: {
                        unsavedDialog.close()
                        mainWindow.saveThenContinue()
                    }
                }
                ToolDialogButton {
                    objectName: "unsavedDiscardButton"
                    text: i18n.t("Discard")
                    onClicked: {
                        unsavedDialog.close()
                        mainWindow.performAction(mainWindow.pendingAction)
                    }
                }
                ToolDialogButton {
                    objectName: "unsavedCancelButton"
                    text: i18n.t("Cancel")
                    onClicked: {
                        unsavedDialog.close()
                        mainWindow.cancelPendingAction()
                    }
                }
            }
        }
    }

    // ---- Workspace -------------------------------------------------------

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        // Error banner (e.g. failed open/save); closable.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? themeVM.controlHeight : 0
            visible: documentVM.lastError.length > 0
            color: themeVM.surfaceContainerHighest
            radius: themeVM.radiusSmall

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 6
                spacing: 8

                Label {
                    Layout.fillWidth: true
                    text: documentVM.lastError
                    color: themeVM.danger
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }

                CompactIconButton {
                    text: i18n.t("Dismiss error")
                    icon.source: "qrc:/icons/close.svg"
                    onClicked: documentVM.clearError()
                }
            }
        }

        // Desktop workspace: draggable vertical split. The top media row holds
        // the video preview and the audio waveform side by side; each one fills
        // the whole row when the other is hidden, and the row collapses
        // completely (back to the M1 layout) when both are closed.
        SplitView {
            id: mainSplit
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical

            handle: Rectangle {
                implicitHeight: 6
                color: SplitHandle.hovered ? themeVM.outlineVariant : themeVM.surface
            }

            SplitView {
                id: mediaSplit
                objectName: "mediaSplit"
                visible: mainWindow.showVideoPanel || mainWindow.showAudioPanel
                SplitView.preferredHeight: 300
                SplitView.minimumHeight: 180
                orientation: Qt.Horizontal

                handle: Rectangle {
                    implicitWidth: 6
                    color: SplitHandle.hovered ? themeVM.outlineVariant : themeVM.surface
                }

                Loader {
                    id: videoPanelLoader
                    objectName: "videoPanelLoader"
                    sourceComponent: VideoPanel { presentationActive: mainWindow.showVideoPanel }
                    visible: mainWindow.showVideoPanel
                    SplitView.preferredWidth: 460
                    SplitView.minimumWidth: 320
                    SplitView.fillWidth: !mainWindow.showAudioPanel
                }

                Loader {
                    id: audioPanelLoader
                    objectName: "audioPanelLoader"
                    source: "qrc:/AudioPanel.qml"
                    visible: mainWindow.showAudioPanel
                    SplitView.fillWidth: true
                    SplitView.minimumWidth: 320
                }
            }

            Loader {
                id: gridLoader
                source: "qrc:/SubtitleGrid.qml"
                SplitView.fillHeight: true
                SplitView.minimumHeight: 160
            }

            Loader {
                id: editBoxLoader
                source: "qrc:/EditBox.qml"
                SplitView.preferredHeight: 185
                SplitView.minimumHeight: 164
            }
        }
    }

    DropArea {
        id: workspaceDropArea
        objectName: "workspaceDropArea"
        anchors.fill: parent
        z: 200
        onEntered: function(drag) {
            if (mainWindow.hotkeysBlocked || !drag.hasUrls || !documentVM.hasLocalFileUrls(drag.urls)) {
                drag.accepted = false
                return
            }
            drag.accepted = true
        }
        onDropped: function(drop) {
            if (mainWindow.hotkeysBlocked || !drop.hasUrls)
                return
            const batch = documentVM.classifyDroppedUrls(drop.urls)
            if (!batch.hasSupported)
                return
            drop.acceptProposedAction()
            mainWindow.openDroppedBatch(batch)
        }

        Rectangle {
            id: dropOverlay
            objectName: "workspaceDropOverlay"
            anchors.fill: parent
            anchors.margins: 8
            visible: workspaceDropArea.containsDrag
            radius: themeVM.radiusCard
            color: Qt.rgba(themeVM.primaryContainer.r, themeVM.primaryContainer.g,
                           themeVM.primaryContainer.b, 0.22)
            border.width: 2
            border.color: themeVM.primary

            Rectangle {
                anchors.centerIn: parent
                width: Math.min(parent.width - 32, dropHintRow.implicitWidth + 32)
                height: dropHintRow.implicitHeight + 20
                radius: themeVM.radiusCard
                color: themeVM.surfaceContainerHigh
                border.width: 1
                border.color: themeVM.primary

                RowLayout {
                    id: dropHintRow
                    anchors.centerIn: parent
                    spacing: 10

                    Button {
                        flat: true
                        focusPolicy: Qt.NoFocus
                        padding: 0
                        implicitWidth: 22
                        implicitHeight: 22
                        display: AbstractButton.IconOnly
                        icon.source: "qrc:/icons/folder_open.svg"
                        icon.width: 20
                        icon.height: 20
                        icon.color: themeVM.primary
                        background: null
                    }

                    Label {
                        text: i18n.t("Drop files to open")
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        color: themeVM.onSurface
                    }
                }
            }
        }
    }

    // ---- Compact status bar ---------------------------------------------

    footer: Rectangle {
        height: themeVM.statusBarHeight
        color: themeVM.surfaceContainer

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 8

            Label {
                text: gridModel.lineCount + " " + i18n.t("lines")
                      + (gridModel.selectionCount > 1
                         ? " | " + gridModel.selectionCount + " " + i18n.t("selected")
                         : "")
                font.pixelSize: 11
                color: themeVM.onSurfaceVariant
            }

            Label {
                objectName: "mainStatusTextLabel"
                Layout.fillWidth: true
                visible: text.length > 0
                text: automationVM.statusText
                font.pixelSize: 11
                color: themeVM.onSurface
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignLeft
            }

            Item {
                Layout.fillWidth: true
                visible: automationVM.statusText.length === 0
            }

            Label {
                text: documentVM.encoding + " | Aegisub " + appInfo.version
                font.pixelSize: 11
                color: themeVM.onSurfaceVariant
            }
        }
    }
}
