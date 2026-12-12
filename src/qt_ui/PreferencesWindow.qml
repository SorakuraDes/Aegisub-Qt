import QtQuick
import QtQuick.Controls.Material
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts

Window {
    id: prefs
    objectName: "preferencesWindow"
    width: 670
    height: 435
    minimumWidth: 560
    minimumHeight: 325
    title: i18n.t("Preferences")
    color: themeVM.surface

    ColorPickerDialog {
        id: prefsColorPicker
    }

    Dialogs.FolderDialog {
        id: folderPicker
        property string targetKey: ""
        property var targetField: null
        title: i18n.t("Please choose the folder:")
        onAccepted: {
            if (targetField && preferencesVM.setPathOption(targetKey, selectedFolder))
                targetField.text = preferencesVM.optionValues[targetKey] || ""
        }
    }

    function pickPreferenceColor(key, value) {
        const initial = String(value)
        prefsColorPicker.openForColor(initial, 0, 255, function(hex) {
            preferencesVM.setOption(key, hex)
        })
    }

    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.background: themeVM.surfaceContainer
    Material.foreground: themeVM.onSurface

    readonly property int page: preferencesVM.preferencePage
    readonly property int hotkeysPageIndex: 9
    readonly property var pageNames: ["General", "Appearance", "Audio", "Video", "Interface", "Backup", "Advanced", "Automation", "Colors", "Hotkeys"]
    readonly property var zoomStepLabels: Array.from({ length: 24 }, (_, i) =>
        i === 7 ? i18n.t("Fit") : ((i + 1) * 12.5) + "%")
    readonly property var zoomStepValues: Array.from({ length: 24 }, (_, i) => i)
    readonly property var fields: [
        [["Show main toolbar", "App/Show Toolbar", "check"],
         ["Toolbar Icon Size", "App/Toolbar Icon Size", 16, 32],
         ["Save UI state in subtitles files", "App/Save UI State"], ["Undo Levels", "Limits/Undo Levels", 2, 10000],
         ["Recently used files", "Limits/MRU", 0, 16], ["Automatically load linked files", "App/Auto/Load Linked Files", ["Never", "Always", "Ask"], [0, 1, 2]],
         ["Default styles", "", "section"],
         ["New files", "Subtitle Format/ASS/Default Style Catalog", "catalog"],
         ["SRT import", "Subtitle Format/SRT/Default Style Catalog", "catalog"]],
        [["Dark mode", "App/Dark Mode"]],
        [["Default timing length (ms)", "Timing/Default Duration", 0, 36000], ["Default lead-in length (ms)", "Audio/Lead/IN", 0, 36000], ["Default lead-out length (ms)", "Audio/Lead/OUT", 0, 36000], ["Lock scroll on cursor", "Audio/Lock Scroll on Cursor"],
         ["Snap markers by default", "Audio/Snap/Enable"], ["Maximum snap distance (px)", "Audio/Snap/Distance", 0, 25],
         ["Default mouse wheel to zoom", "Audio/Wheel Default to Zoom"],
         ["Auto-focus on mouse over", "Audio/Auto/Focus"],
         ["Play audio when stepping in video", "Audio/Plays When Stepping Video"],
         ["Left-click-drag moves end marker", "Audio/Drag Timing"],
         ["Marker drag-start sensitivity (px)", "Audio/Start Drag Sensitivity", 1, 15],
         ["Line boundary thickness (px)", "Audio/Line Boundaries Thickness", 1, 5],
         ["Show inactive lines", "Audio/Inactive Lines Display Mode", ["Don't show", "Show previous", "Show previous and next", "Show all"], [0, 1, 2, 3]],
         ["Include commented inactive lines", "Audio/Display/Draw/Inactive Comments"],
         ["Display", "", "section"],
         ["Keyframes in dialogue mode", "Audio/Display/Draw/Keyframes in Dialogue Mode"],
         ["Keyframes in karaoke mode", "Audio/Display/Draw/Keyframes in Karaoke Mode"],
         ["Cursor time", "Audio/Display/Draw/Cursor Time"],
         ["Video position", "Audio/Display/Draw/Video Position"],
         ["Seconds boundaries", "Audio/Display/Draw/Seconds"],
         ["Waveform Style", "Audio/Display/Waveform Style", ["Maximum", "Maximum + Average"], [0, 1]],
         ["Audio labels", "", "section"],
         ["Font Face", "Audio/Karaoke/Font Face", "font"],
         ["Font Size", "Audio/Karaoke/Font Size", 3, 42]],
        [["Seek video to line start on selection change", "Video/Subtitle Sync"], ["Fast jump step in frames", "Video/Slider/Fast Jump Step", 1, 1000], ["Automatically open audio when opening video", "Video/Open Audio"],
         ["Show keyframes in slider", "Video/Slider/Show Keyframes"],
         ["Only show visual tools when mouse is over video", "Tool/Visual/Autohide"],
         ["Default Zoom", "Video/Default Zoom", zoomStepLabels, zoomStepValues],
         ["Automatic subtitle resolution", "Subtitle/Default Resolution/Auto"],
         ["Default subtitle width", "Subtitle/Default Resolution/Width", 1, 32768], ["Default subtitle height", "Subtitle/Default Resolution/Height", 1, 32768],
         ["Match video resolution on open", "Video/Script Resolution Mismatch", ["Never", "Ask", "Always set", "Always resample"], [0, 1, 2, 3]],
         ["Screenshot save path", "Path/Screenshot", ["?video", "?script", "."], ["?video", "?script", "."]],
         ["Default to Video Zoom", "Video/Default to Video Zoom"],
         ["Disable zooming with scroll bar", "Video/Disable Scroll Zoom"],
         ["Reverse zoom direction", "Video/Reverse Zoom"]],
        [["Enable call tips", "App/Call Tips"], ["Overwrite in time boxes", "Subtitle/Time Edit/Insert Mode"],
         ["Enable syntax highlighting", "Subtitle/Highlight/Syntax"], ["Shift+Enter adds \\n", "Subtitle/Edit Box/Soft Line Break"],
         ["Edit box font face", "Subtitle/Edit Box/Font Face", "font"], ["Edit box font size", "Subtitle/Edit Box/Font Size", 3, 42],
         ["Dictionaries path", "Path/Dictionary", "dir"],
         ["Focus grid on click", "Subtitle/Grid/Focus Allow"],
         ["Highlight visible subtitles", "Subtitle/Grid/Highlight Subtitles in Frame"],
         ["Shape handle size", "Tool/Visual/Shape Handle Size", 1, 15],
         ["Subtitle grid font face", "Subtitle/Grid/Font Face", "font"], ["Subtitle grid font size", "Subtitle/Grid/Font Size", 3, 42], ["Replace override tags with", "Subtitle/Grid/Hide Overrides Char", "text"],
         ["Maximum characters per line", "Subtitle/Character Limit", 0, 1000], ["CPS warning threshold", "Subtitle/Character Counter/CPS Warning Threshold", 0, 1000],
         ["CPS error threshold", "Subtitle/Character Counter/CPS Error Threshold", 0, 1000], ["Ignore whitespace", "Subtitle/Character Counter/Ignore Whitespace"], ["Ignore punctuation", "Subtitle/Character Counter/Ignore Punctuation"],
         ["Skip over whitespace", "Tool/Translation Assistant/Skip Whitespace", "check"]],
        [["Automatic Save", "App/Auto/Save"], ["Interval in seconds", "App/Auto/Save Every Seconds", 1, 2147483],
         ["Autosave path", "Path/Auto/Save", "text"], ["Autosave after every change", "App/Auto/Save on Every Change"],
         ["Automatic Backup", "App/Auto/Backup"], ["Backup path", "Path/Auto/Backup", "text"]],
        [["Audio (FFmpegSource)", "", "section"],
         ["Cache type", "Audio/Cache/Type", ["No cache", "RAM cache", "Hard Disk (not available)"], [0, 1, 2]],
         ["Audio indexing error handling mode", "Provider/Audio/FFmpegSource/Decode Error Handling", ["Ignore", "Clear", "Stop", "Abort"], ["ignore", "clear", "stop", "abort"]],
         ["Always index all audio tracks", "Provider/FFmpegSource/Index All Tracks"],
         ["Downmix to stereo", "Provider/Audio/FFmpegSource/Downmix"],
         ["Video (FFmpegSource)", "", "section"],
         ["Debug log verbosity", "Provider/FFmpegSource/Log Level", ["Quiet", "Panic", "Fatal", "Error", "Warning", "Info", "Verbose", "Debug", "Trace"],
          ["quiet", "panic", "fatal", "error", "warning", "info", "verbose", "debug", "trace"]],
         ["Decoding threads", "Provider/Video/FFmpegSource/Decoding Threads", -1, 256], ["Enable unsafe seeking", "Provider/Video/FFmpegSource/Unsafe Seeking"]],
        [["Base path", "Path/Automation/Base", "dir"], ["Include path", "Path/Automation/Include", "text"], ["Auto-load path", "Path/Automation/Autoload", "text"],
         ["Trace level", "Automation/Trace Level", ["0: Fatal", "1: Error", "2: Warning", "3: Hint", "4: Debug", "5: Trace"], [0, 1, 2, 3, 4, 5]]],
        [], []
    ]

    readonly property var hotkeysItem: hotkeysLoader.item
    Shortcut {
        sequence: StandardKey.Cancel
        context: Qt.WindowShortcut
        enabled: !restoreDialog.visible && !restoreDefaultsDialog.visible && (!hotkeysItem || !hotkeysItem.recording)
        onActivated: prefs.close()
    }
    onClosing: {
        restoreDialog.close()
        restoreDefaultsDialog.close()
        if (hotkeysItem) hotkeysItem.cancelRecording()
    }
    onActiveChanged: if (!active && hotkeysItem) hotkeysItem.cancelRecording()

    ThemedDialog {
        id: restoreDialog
        objectName: "hotkeyRestoreDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(380, prefs.width - 32)
        modal: true
        title: i18n.t("Restore default shortcuts?")
        contentItem: Label {
            text: i18n.t("Custom shortcuts for commands available in Qt will be replaced.")
            color: themeVM.onSurface
            wrapMode: Text.Wrap
        }
        footer: ThemedDialogButtonBox {
            ToolDialogButton {
                objectName: "hotkeyCancelRestoreDefaults"
                text: i18n.t("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            ToolDialogButton {
                objectName: "hotkeyConfirmRestoreDefaults"
                text: i18n.t("Restore Defaults")
                primary: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: if (prefs.hotkeysItem) prefs.hotkeysItem.restoreDefaults()
    }

    ThemedDialog {
        id: restoreDefaultsDialog
        objectName: "restoreDefaultsDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, prefs.width - 32)
        modal: true
        title: i18n.t("Restore defaults?")
        contentItem: Label {
            text: i18n.t("Are you sure that you want to restore the defaults? All your settings will be overridden.")
            color: themeVM.onSurface
            wrapMode: Text.Wrap
        }
        footer: ThemedDialogButtonBox {
            ToolDialogButton {
                objectName: "preferencesRestoreDefaultsCancel"
                text: i18n.t("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            ToolDialogButton {
                objectName: "preferencesRestoreDefaultsConfirm"
                text: i18n.t("Restore Defaults")
                primary: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: {
            if (prefs.hotkeysItem) prefs.hotkeysItem.cancelRecording()
            preferencesVM.restoreDefaults()
            if (!hotkeyVM.restoreDefaults())
                console.warn("Could not restore default shortcuts:", hotkeyVM.error)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16
            ListView {
                id: nav
                objectName: "preferencesNavigation"
                Layout.fillHeight: true
                Layout.preferredWidth: 152
                clip: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                model: prefs.pageNames
                currentIndex: prefs.page
                activeFocusOnTab: true
                keyNavigationEnabled: false
                Keys.onUpPressed: preferencesVM.preferencePage = Math.max(0, prefs.page - 1)
                Keys.onDownPressed: preferencesVM.preferencePage = Math.min(count - 1, prefs.page + 1)
                delegate: ItemDelegate {
                    required property int index
                    required property string modelData
                    objectName: index === prefs.hotkeysPageIndex ? "preferencesHotkeysNav" : ""
                    width: nav.width
                    height: 37
                    text: i18n.t(modelData)
                    highlighted: index === prefs.page
                    onClicked: preferencesVM.preferencePage = index
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Label { text: i18n.t(prefs.pageNames[prefs.page]); color: themeVM.onSurface; font.pixelSize: 19; font.bold: true }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: themeVM.outlineVariant }
                ScrollView {
                    id: formScroll
                    visible: prefs.page !== prefs.hotkeysPageIndex
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    Connections {
                        target: prefs
                        function onPageChanged() { formScroll.contentItem.contentY = 0 }
                    }
                    ColumnLayout {
                        width: formScroll.availableWidth
                        RowLayout {
                            Layout.fillWidth: true
                            visible: prefs.page === 0
                            Label {
                                Layout.fillWidth: true
                                text: i18n.t("Language")
                                color: themeVM.onSurface
                            }
                            ComboBox {
                                id: languagePicker
                                objectName: "preferencesLanguagePicker"
                                Layout.preferredWidth: 200
                                Accessible.name: i18n.t("Language")
                                enabled: !i18n.forced
                                model: [{ code: "", name: i18n.t("System default") }].concat(i18n.availableLanguages)
                                textRole: "name"
                                valueRole: "code"
                                function configuredIndex() {
                                    const code = i18n.forced ? i18n.language : i18n.preference
                                    return Math.max(0, model.findIndex(entry => entry.code === code))
                                }
                                currentIndex: configuredIndex()
                                onActivated: {
                                    if (!i18n.setLanguage(currentValue))
                                        currentIndex = Qt.binding(configuredIndex)
                                }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: prefs.page === 0 && i18n.error.length > 0
                            text: i18n.error
                            textFormat: Text.PlainText
                            color: themeVM.danger
                            wrapMode: Text.WrapAnywhere
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: prefs.page === 7
                            text: i18n.t("Path separator") + ": |"
                            color: themeVM.onSurfaceVariant
                        }
                        Repeater {
                            model: {
                                preferencesVM.formRevision
                                return prefs.fields[prefs.page].slice()
                            }
                            delegate: RowLayout {
                                id: row
                                required property var modelData
                                readonly property bool isSection: modelData.length >= 3 && modelData[2] === "section"
                                readonly property string key: isSection ? "" : modelData[1]
                                readonly property var value: isSection ? undefined : preferencesVM.optionValues[key]
                                readonly property string label: i18n.t(modelData[0])
                                Layout.fillWidth: true
                                Layout.topMargin: isSection ? 8 : 0
                                spacing: 12
                                Label {
                                    Layout.fillWidth: true
                                    text: row.label
                                    wrapMode: Text.Wrap
                                    color: themeVM.onSurface
                                    font.bold: row.isSection
                                    font.pixelSize: row.isSection ? 15 : 13
                                }
                                Loader {
                                    visible: !row.isSection
                                    active: !row.isSection
                                    sourceComponent: row.isSection ? null :
                                                     row.modelData.length === 2 ? toggle :
                                                     row.modelData[2] === "text" ? edit :
                                                     row.modelData[2] === "font" ? fontPicker :
                                                     row.modelData[2] === "check" ? checkbox :
                                                     row.modelData[2] === "dir" ? dirEdit :
                                                     row.modelData[2] === "catalog" ? catalogChoice :
                                                     Array.isArray(row.modelData[2]) ? choice : number
                                }
                                Component {
                                    id: checkbox
                                    CheckBox {
                                        objectName: row.key
                                        Accessible.name: row.label
                                        checked: !!row.value
                                        onToggled: preferencesVM.setOption(row.key, checked)
                                    }
                                }
                                Component {
                                    id: toggle
                                    Switch {
                                        objectName: row.key
                                        Accessible.name: row.label
                                        checked: !!row.value
                                        onToggled: preferencesVM.setOption(row.key, checked)
                                    }
                                }
                                Component {
                                    id: number
                                    SpinBox {
                                        objectName: row.key
                                        Accessible.name: row.label
                                        width: 155
                                        editable: true
                                        from: row.modelData[2]; to: row.modelData[3]
                                        value: Number(row.value)
                                        onValueModified: preferencesVM.setOption(row.key, value)
                                    }
                                }
                                Component {
                                    id: choice
                                    ComboBox {
                                        objectName: row.key
                                        Accessible.name: row.label
                                        width: 155
                                        model: row.modelData[2].map(label => i18n.t(label))
                                        currentIndex: row.modelData[3].indexOf(typeof row.modelData[3][0] === "number" ? Number(row.value) : row.value)
                                        onActivated: index => preferencesVM.setOption(row.key, row.modelData[3][index])
                                    }
                                }
                                Component {
                                    id: fontPicker
                                    FontFamilyComboBox {
                                        objectName: row.key
                                        Accessible.name: row.label
                                        width: 165
                                        family: row.value || ""
                                        onFamilyCommitted: name => preferencesVM.setOption(row.key, name)
                                    }
                                }
                                Component {
                                    id: edit
                                    TextField {
                                        objectName: row.key
                                        Accessible.name: row.label
                                        width: 165
                                        text: row.value || ""
                                        selectByMouse: true
                                        onEditingFinished: preferencesVM.setOption(row.key, text)
                                    }
                                }
                                Component {
                                    id: dirEdit
                                    RowLayout {
                                        spacing: 4
                                        TextField {
                                            id: dirField
                                            objectName: row.key
                                            Accessible.name: row.label
                                            width: 165
                                            text: row.value || ""
                                            selectByMouse: true
                                            onEditingFinished: preferencesVM.setOption(row.key, text)
                                        }
                                        ToolDialogButton {
                                            objectName: row.key + "/browse"
                                            text: i18n.t("Browse...")
                                            onClicked: {
                                                folderPicker.targetKey = row.key
                                                folderPicker.targetField = dirField
                                                folderPicker.open()
                                            }
                                        }
                                    }
                                }
                                Component {
                                    id: catalogChoice
                                    ComboBox {
                                        objectName: row.key
                                        Accessible.name: row.label
                                        width: 200
                                        model: preferencesVM.styleCatalogs
                                        currentIndex: Math.max(0, model.indexOf(row.value))
                                        onActivated: preferencesVM.setOption(row.key, currentText)
                                    }
                                }
                            }
                        }
                        Loader {
                            Layout.fillWidth: true
                            active: prefs.page === 1
                            sourceComponent: accents
                        }
                        Loader {
                            Layout.fillWidth: true
                            active: prefs.page === 8
                            sourceComponent: colors
                        }
                    }
                }
                Loader {
                    id: hotkeysLoader
                    objectName: "preferencesHotkeysLoader"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    active: prefs.page === prefs.hotkeysPageIndex
                    visible: active
                    sourceComponent: hotkeysPage
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: themeVM.outlineVariant }
        RowLayout {
            Layout.fillWidth: true
            visible: preferencesVM.persistenceError.length !== 0
            Label {
                objectName: "preferencesPersistenceError"
                Layout.fillWidth: true
                text: i18n.t("Could not save preferences") + ": " + preferencesVM.persistenceError
                color: themeVM.danger
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
                Accessible.role: Accessible.AlertMessage
            }
            ToolDialogButton {
                objectName: "preferencesRetrySave"
                text: i18n.t("Retry Save")
                onClicked: preferencesVM.retrySave()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: "config.json: " + preferencesVM.configFilePath
                font.pixelSize: 11
                color: themeVM.onSurfaceVariant
                elide: Text.ElideMiddle
            }
            ToolDialogButton {
                objectName: "preferencesRestoreDefaults"
                text: i18n.t("Restore Defaults")
                onClicked: restoreDefaultsDialog.open()
            }
            ToolDialogButton { text: i18n.t("Close"); onClicked: prefs.close() }
        }
    }
    Component {
        id: hotkeysPage
        ColumnLayout {
            id: hotkeys
            objectName: "preferencesHotkeysPage"
            spacing: 6

            property var recordingTarget: null
            property string actionError: ""
            property string selectedContext: ""
            readonly property bool recording: recordingTarget !== null
            readonly property int shortcutButtonWidth: 168
            readonly property int rowActionWidth: 28
            readonly property int bindingSpacing: 2

            function syncFilter() {
                hotkeyVM.setFilter(selectedContext, searchField.text)
            }
            onSelectedContextChanged: syncFilter()
            Component.onCompleted: syncFilter()

            function startRecording(context, command, oldKey) {
                actionError = ""
                recordingTarget = { context: context, command: command, oldKey: oldKey }
                if (hotkeyVM.beginRecording(prefs) === false) {
                    recordingTarget = null
                    actionError = hotkeyVM.error || i18n.t("Could not start shortcut recording")
                }
            }

            function cancelRecording() {
                if (!recording) return
                recordingTarget = null
                hotkeyVM.cancelRecording()
            }

            function changeBinding(context, command, oldKey, newKey) {
                actionError = hotkeyVM.rebind(context, command, oldKey, newKey) === false
                    ? (hotkeyVM.error || i18n.t("Could not change shortcut")) : ""
            }

            function restoreDefaults() {
                actionError = hotkeyVM.restoreDefaults() === false
                    ? (hotkeyVM.error || i18n.t("Could not restore default shortcuts")) : ""
            }

            Component.onDestruction: cancelRecording()
            Connections {
                target: hotkeyVM
                function onRecorded(key) {
                    const target = hotkeys.recordingTarget
                    hotkeys.recordingTarget = null
                    if (target && key.length > 0)
                        hotkeys.changeBinding(target.context, target.command, target.oldKey, key)
                }
            }

            RowLayout {
                Layout.fillWidth: true
                enabled: !hotkeys.recording
                ComboBox {
                    id: contextPicker
                    objectName: "hotkeyContext"
                    Layout.preferredWidth: 146
                    Accessible.name: i18n.t("Context")
                    textRole: "label"
                    valueRole: "context"
                    currentIndex: Math.max(0, indexOfValue(hotkeys.selectedContext))
                    onActivated: hotkeys.selectedContext = currentValue || ""
                    model: {
                        hotkeyVM.revision
                        return [{ label: i18n.t("All contexts"), context: "" }].concat(
                            Array.from(hotkeyVM.contexts, name => ({ label: hotkeyVM.contextName(name), context: name })))
                    }
                }
                TextField {
                    id: searchField
                    objectName: "hotkeySearch"
                    Layout.fillWidth: true
                    placeholderText: i18n.t("Search shortcuts")
                    placeholderTextColor: themeVM.onSurfaceVariant
                    Accessible.name: placeholderText
                    selectByMouse: true
                    onTextChanged: hotkeys.syncFilter()
                }
            }

            Item {
                id: recordingBanner
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                Layout.minimumHeight: 34
                Layout.maximumHeight: 34

                Label {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !hotkeys.recording
                    text: i18n.t("Click a shortcut to change it, or + to add one")
                    color: themeVM.onSurfaceVariant
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }

                RowLayout {
                    anchors.fill: parent
                    visible: hotkeys.recording
                    Label {
                        objectName: "hotkeyRecordingPrompt"
                        Layout.fillWidth: true
                        Accessible.role: Accessible.AlertMessage
                        text: i18n.t("Press a key combination")
                        color: themeVM.primary
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    ToolDialogButton {
                        objectName: "hotkeyCancelRecording"
                        text: i18n.t("Cancel")
                        onClicked: hotkeys.cancelRecording()
                    }
                }
            }

            ListView {
                id: hotkeyList
                objectName: "hotkeyList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                enabled: !hotkeys.recording
                model: hotkeyVM.rowModel
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: ColumnLayout {
                    id: commandRow
                    required property var modelData
                    readonly property string suffix: "/" + modelData.context + "/" + modelData.command
                    objectName: "hotkeyRow" + suffix
                    width: Math.max(0, hotkeyList.width - 14)
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Layout.bottomMargin: 4
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 2
                            Label {
                                id: commandTitle
                                objectName: "hotkeyTitle" + commandRow.suffix
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: commandRow.modelData.displayName
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                elide: Text.ElideRight
                                HoverHandler { id: titleHover }
                                ToolTip.visible: truncated && titleHover.hovered
                                ToolTip.text: text
                                ToolTip.delay: 400
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Label {
                                    objectName: "hotkeyDetails" + commandRow.suffix
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: commandRow.modelData.contextName + " · " + commandRow.modelData.command
                                    textFormat: Text.PlainText
                                    color: themeVM.onSurfaceVariant
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                    HoverHandler { id: detailsHover }
                                    ToolTip.visible: truncated && detailsHover.hovered
                                    ToolTip.text: text
                                    ToolTip.delay: 400
                                }
                                Label {
                                    objectName: "hotkeyConflict" + commandRow.suffix
                                    visible: commandRow.modelData.conflict
                                    text: i18n.t("Conflict")
                                    color: themeVM.danger
                                    font.pixelSize: 11
                                    font.bold: true
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                visible: !commandRow.modelData.managed
                                text: i18n.t("Not available in Qt")
                                color: themeVM.onSurfaceVariant
                                font.pixelSize: 11
                                elide: Text.ElideRight
                            }
                        }
                        ColumnLayout {
                            Layout.preferredWidth: hotkeys.shortcutButtonWidth + hotkeys.bindingSpacing + hotkeys.rowActionWidth
                            Layout.minimumWidth: Layout.preferredWidth
                            Layout.maximumWidth: Layout.preferredWidth
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                visible: commandRow.modelData.bindings.length === 0
                                text: i18n.t("Unassigned")
                                color: themeVM.onSurfaceVariant
                                horizontalAlignment: Text.AlignRight
                            }
                            Repeater {
                                model: commandRow.modelData.bindings
                                delegate: RowLayout {
                                    id: bindingRow
                                    required property string modelData
                                    required property int index
                                    Layout.fillWidth: true
                                    spacing: hotkeys.bindingSpacing
                                    Label {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        visible: !commandRow.modelData.managed
                                        text: commandRow.modelData.displayBindings[bindingRow.index]
                                        textFormat: Text.PlainText
                                        color: themeVM.onSurfaceVariant
                                        wrapMode: Text.WrapAnywhere
                                        horizontalAlignment: Text.AlignRight
                                    }
                                    ToolDialogButton {
                                        id: editBinding
                                        objectName: "hotkeyEdit" + commandRow.suffix + "/" + bindingRow.index
                                        leftPadding: 10
                                        rightPadding: 10
                                        Layout.preferredWidth: hotkeys.shortcutButtonWidth
                                        Layout.minimumWidth: Layout.preferredWidth
                                        Layout.maximumWidth: Layout.preferredWidth
                                        Layout.preferredHeight: 32
                                        Layout.minimumHeight: 32
                                        Layout.maximumHeight: 32
                                        visible: commandRow.modelData.managed
                                        text: commandRow.modelData.displayBindings[bindingRow.index]
                                        Accessible.name: i18n.t("Change shortcut") + ": " + text + " (" + commandTitle.text + ")"
                                        ToolTip.visible: hovered || visualFocus
                                        ToolTip.text: Accessible.name
                                        ToolTip.delay: 400
                                        contentItem: Label {
                                            text: editBinding.text
                                            font: editBinding.font
                                            color: editBinding.enabled ? themeVM.onSurface : themeVM.onSurfaceVariant
                                            textFormat: Text.PlainText
                                            elide: Text.ElideMiddle
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                        onClicked: hotkeys.startRecording(commandRow.modelData.context, commandRow.modelData.command, bindingRow.modelData)
                                    }
                                    ToolButton {
                                        id: removeShortcutBtn
                                        objectName: "hotkeyRemove" + commandRow.suffix + "/" + bindingRow.index
                                        visible: commandRow.modelData.managed
                                        Accessible.name: i18n.t("Remove shortcut") + ": " + editBinding.text + " (" + commandTitle.text + ")"
                                        icon.source: "qrc:/icons/close.svg"
                                        icon.width: 16; icon.height: 16
                                        icon.color: enabled ? themeVM.onSurface : themeVM.onSurfaceVariant
                                        Layout.preferredWidth: hotkeys.rowActionWidth
                                        Layout.minimumWidth: Layout.preferredWidth
                                        Layout.maximumWidth: Layout.preferredWidth
                                        Layout.preferredHeight: 32
                                        background: Rectangle {
                                            radius: themeVM.radiusSmall
                                            color: removeShortcutBtn.down ? themeVM.surfaceContainerHighest
                                                 : removeShortcutBtn.hovered && removeShortcutBtn.enabled ? themeVM.surfaceContainerHigh : "transparent"
                                            border.color: removeShortcutBtn.visualFocus ? themeVM.primary : "transparent"
                                        }
                                        ToolTip.visible: hovered || visualFocus
                                        ToolTip.text: Accessible.name
                                        ToolTip.delay: 400
                                        onClicked: hotkeys.changeBinding(commandRow.modelData.context, commandRow.modelData.command, bindingRow.modelData, "")
                                    }
                                }
                            }
                        }
                        ToolButton {
                            id: addShortcutBtn
                            objectName: "hotkeyAdd" + commandRow.suffix
                            enabled: commandRow.modelData.managed
                            opacity: enabled ? 1 : 0
                            Accessible.name: i18n.t("Add shortcut") + ": " + commandTitle.text
                            icon.source: "qrc:/icons/add.svg"
                            icon.width: 16; icon.height: 16
                            icon.color: enabled ? themeVM.onSurface : themeVM.onSurfaceVariant
                            Layout.preferredWidth: hotkeys.rowActionWidth
                            Layout.minimumWidth: Layout.preferredWidth
                            Layout.maximumWidth: Layout.preferredWidth
                            Layout.preferredHeight: 32
                            background: Rectangle {
                                radius: themeVM.radiusSmall
                                color: addShortcutBtn.down ? themeVM.surfaceContainerHighest
                                     : addShortcutBtn.hovered && addShortcutBtn.enabled ? themeVM.surfaceContainerHigh : "transparent"
                                border.color: addShortcutBtn.visualFocus ? themeVM.primary : "transparent"
                            }
                            ToolTip.visible: hovered || visualFocus
                            ToolTip.text: Accessible.name
                            ToolTip.delay: 400
                            onClicked: hotkeys.startRecording(commandRow.modelData.context, commandRow.modelData.command, "")
                        }
                    }
                    Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: themeVM.outlineVariant }
                }
                Label {
                    anchors.centerIn: parent
                    width: Math.max(0, hotkeyList.width - 16)
                    visible: hotkeyList.count === 0
                    text: i18n.t("No matching shortcuts")
                    color: themeVM.onSurfaceVariant
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
            }

            Label {
                objectName: "hotkeyError"
                Layout.fillWidth: true
                visible: text.length > 0
                text: hotkeys.actionError
                textFormat: Text.PlainText
                color: themeVM.danger
                wrapMode: Text.WrapAnywhere
                Accessible.role: Accessible.AlertMessage
            }
            RowLayout {
                Layout.fillWidth: true
                Switch {
                    objectName: "hotkeyAlwaysEnabled"
                    Layout.fillWidth: true
                    enabled: !hotkeys.recording
                    text: i18n.t("Enable Medusa timing hotkeys")
                    checked: !!preferencesVM.optionValues["Audio/Medusa Timing Hotkeys"]
                    onToggled: {
                        if (!preferencesVM.setOption("Audio/Medusa Timing Hotkeys", checked))
                            checked = Qt.binding(() => !!preferencesVM.optionValues["Audio/Medusa Timing Hotkeys"])
                    }
                }
                ToolDialogButton {
                    objectName: "hotkeyRestoreDefaults"
                    enabled: !hotkeys.recording
                    text: i18n.t("Restore Defaults")
                    onClicked: restoreDialog.open()
                }
            }
        }
    }
    Component {
        id: colors
        ColumnLayout {
            Repeater {
                model: [
                    ["audio", "Audio Display", "Colour/Audio Display/", ["Play Cursor", "Line boundary Start", "Line boundary End", "Line Boundary Inactive Line", "Keyframe", "Syllable Boundaries", "Seconds Line"]],
                    ["syntax", "Syntax Highlighting", "Colour/Subtitle/Syntax/", ["Colour/Subtitle/Background", "Normal", "Comment", "Drawing Command", "Drawing X", "Drawing Y", "Underline/Drawing Endpoint", "Brackets", "Slashes", "Tags", "Parameters", "Error", "Background/Error", "Line Break", "Karaoke Template", "Karaoke Variable"]],
                    ["grid", "Subtitle Grid", "Colour/Subtitle Grid/", ["Standard", "Selection", "Collision", "Active Border", "CPS Error", "Background/Background", "Background/Selection", "Background/Inframe", "Background/Comment", "Background/Selected Comment", "Background/Open Fold", "Background/Closed Fold", "Header", "Left Column", "Lines"]],
                    ["visual", "Visual Tools", "Colour/Visual Tools/", ["Lines Primary", "Lines Secondary", "Highlight Primary", "Highlight Secondary", "Shaded Area Alpha"]]
                ]
                delegate: ColumnLayout {
                    id: group
                    required property var modelData
                    readonly property string groupId: modelData[0]
                    readonly property string prefix: modelData[2]
                    readonly property bool custom: {
                        preferencesVM.colorRevision
                        return preferencesVM.colorOverridesEnabled(groupId)
                    }
                    Layout.fillWidth: true
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            Layout.fillWidth: true
                            text: i18n.t(group.modelData[1])
                            color: themeVM.onSurface
                            wrapMode: Text.Wrap
                            font.bold: true
                        }
                        Switch {
                            objectName: "colorOverrides/" + group.groupId
                            text: group.custom ? i18n.t("Custom override") : i18n.t("Follow Monet theme")
                            Accessible.name: i18n.t(group.modelData[1]) + ": " + text
                            checked: group.custom
                            onToggled: preferencesVM.setColorOverridesEnabled(group.groupId, checked)
                        }
                    }
                    Repeater {
                        model: group.custom ? group.modelData[3] : []
                        delegate: RowLayout {
                            id: colorRow
                            required property string modelData
                            readonly property string key: modelData.startsWith("Colour/") ? modelData : (group.prefix + modelData)
                            readonly property bool alpha: modelData === "Shaded Area Alpha"
                            readonly property bool toggle: modelData === "Underline/Drawing Endpoint"
                            readonly property var value: preferencesVM.optionValues[key]
                            readonly property string label: i18n.t(
                                modelData === "Colour/Subtitle/Background" ? "Background"
                                : modelData === "Underline/Drawing Endpoint" ? "Underline Spline Endpoints"
                                : modelData === "Background/Error" ? "Error background"
                                : modelData.startsWith("Background/") ? modelData.substring(11) + " background" : modelData)
                            Layout.fillWidth: true
                            Label { Layout.fillWidth: true; text: colorRow.label; color: themeVM.onSurface; wrapMode: Text.Wrap }
                            Rectangle {
                                objectName: "colorSwatch/" + colorRow.key
                                visible: !colorRow.alpha && !colorRow.toggle
                                Layout.preferredWidth: 24
                                Layout.preferredHeight: 24
                                radius: themeVM.radiusSmall
                                color: colorRow.alpha || colorRow.toggle ? "transparent" : colorRow.value
                                border.color: themeVM.outline
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: prefs.pickPreferenceColor(colorRow.key,
                                                                        colorRow.value)
                                }
                            }
                            Loader {
                                sourceComponent: colorRow.alpha ? alphaSpin : colorRow.toggle ? boolToggle : rgbInput
                            }
                            Component {
                                id: boolToggle
                                Switch {
                                    objectName: colorRow.key
                                    Accessible.name: colorRow.label
                                    checked: !!colorRow.value
                                    onToggled: preferencesVM.setOption(colorRow.key, checked)
                                }
                            }
                            Component {
                                id: rgbInput
                                TextField {
                                    objectName: colorRow.key
                                    Accessible.name: colorRow.label
                                    width: 110
                                    text: String(colorRow.value).toUpperCase()
                                    selectByMouse: true
                                    maximumLength: 7
                                    validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{6}/ }
                                    onEditingFinished: {
                                        if (acceptableInput)
                                            preferencesVM.setOption(colorRow.key, text)
                                        text = Qt.binding(() => String(colorRow.value).toUpperCase())
                                    }
                                    onActiveFocusChanged: if (!activeFocus && !acceptableInput) text = Qt.binding(() => String(colorRow.value).toUpperCase())
                                }
                            }
                            Component {
                                id: alphaSpin
                                SpinBox {
                                    objectName: colorRow.key
                                    Accessible.name: colorRow.label
                                    width: 110
                                    from: 0; to: 10; stepSize: 1
                                    value: Math.round(10 * Number(colorRow.value))
                                    textFromValue: (value, locale) => Number(value / 10).toLocaleString(locale, "f", 1)
                                    onValueModified: preferencesVM.setOption(colorRow.key, value / 10)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Component {
        id: accents
        ColumnLayout {
            RowLayout {
                Layout.fillWidth: true
                Label { Layout.fillWidth: true; text: i18n.t("Accent color"); color: themeVM.onSurface }
                Repeater {
                    model: themeVM.presetColors
                    delegate: ToolButton {
                        id: swatch
                        required property var modelData
                        readonly property bool selected: Qt.colorEqual(themeVM.seedColor, modelData.color)
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 36
                        padding: 0
                        hoverEnabled: true
                        Accessible.name: i18n.t(modelData.name)
                        Accessible.checkable: true
                        Accessible.checked: selected
                        ToolTip.visible: hovered || visualFocus
                        ToolTip.text: i18n.t(modelData.name)
                        ToolTip.delay: 400
                        onClicked: themeVM.seedColor = modelData.color
                        background: Rectangle {
                            radius: themeVM.radiusSmall
                            color: swatch.down ? themeVM.surfaceContainerHighest
                                 : swatch.hovered && swatch.enabled ? themeVM.surfaceContainerHigh : "transparent"
                        }
                        contentItem: Item {
                            Rectangle {
                                anchors.centerIn: parent
                                width: 26; height: 26; radius: 13
                                color: themeVM.surface
                                border.width: swatch.visualFocus ? 3 : swatch.selected ? 2 : 1
                                border.color: swatch.visualFocus || swatch.selected ? themeVM.onSurface : themeVM.outlineVariant
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    radius: width / 2
                                    color: swatch.modelData.color
                                }
                            }
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Label { Layout.fillWidth: true; text: i18n.t("Custom color"); color: themeVM.onSurface }
                TextField {
                    Layout.preferredWidth: 120
                    Accessible.name: i18n.t("Custom color")
                    text: themeVM.seedColor.toString().toUpperCase()
                    selectByMouse: true
                    maximumLength: 7
                    validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{6}/ }
                    color: acceptableInput ? themeVM.onSurface : themeVM.danger
                    onTextEdited: if (acceptableInput && !Qt.colorEqual(themeVM.seedColor, text)) themeVM.seedColor = text
                    onActiveFocusChanged: if (!activeFocus && !acceptableInput) text = Qt.binding(() => themeVM.seedColor.toString().toUpperCase())
                }
            }
        }
    }
}
