import QtQuick
import QtQuick.Controls.Material
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts

Window {
    id: root
    objectName: "aiAutoTimingDialog"
    title: i18n.t("AI Auto-Timing")
    modality: Qt.WindowModal
    width: Math.max(720, minimumWidth)
    height: Math.max(780, minimumHeight)
    minimumWidth: 660
    minimumHeight: 560
    color: themeVM.surface
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.background: themeVM.surfaceContainer
    Material.foreground: themeVM.onSurface

    property bool showApiKey: false
    property bool logExpanded: false

    function openDialog() {
        asrVM.open()
        syncAllControlsFromVm()
        show()
        if (nativeWindowRaise) raise()
        requestActivate()
    }

    function syncAllControlsFromVm() {
        if (baseUrlField.text !== asrVM.baseUrl)
            baseUrlField.text = asrVM.baseUrl
        if (apiKeyField.text !== asrVM.apiKey)
            apiKeyField.text = asrVM.apiKey
        if (modelField.text !== asrVM.model)
            modelField.text = asrVM.model
        if (promptField.text !== asrVM.prompt)
            promptField.text = asrVM.prompt
        if (whisperExeField.text !== asrVM.whisperExePath)
            whisperExeField.text = asrVM.whisperExePath
        if (whisperModelField.text !== asrVM.whisperModelPath)
            whisperModelField.text = asrVM.whisperModelPath
        if (whisperExtraArgsField.text !== asrVM.whisperExtraArgs)
            whisperExtraArgsField.text = asrVM.whisperExtraArgs
        if (customExeField.text !== asrVM.customExePath)
            customExeField.text = asrVM.customExePath
        if (customModelField.text !== asrVM.customModelPath)
            customModelField.text = asrVM.customModelPath
        if (customArgsField.text !== asrVM.customArgsTemplate)
            customArgsField.text = asrVM.customArgsTemplate

        const langIdx = languageCombo.model.indexOf(asrVM.language)
        if (!languageCombo.activeFocus || languageCombo.editText.trim() !== asrVM.language) {
            if (langIdx >= 0) {
                if (languageCombo.currentIndex !== langIdx)
                    languageCombo.currentIndex = langIdx
                if (languageCombo.editText !== asrVM.language)
                    languageCombo.editText = asrVM.language
            } else {
                languageCombo.currentIndex = -1
                if (languageCombo.editText !== asrVM.language)
                    languageCombo.editText = asrVM.language
            }
        }

        cliPresetCombo.currentIndex = asrVM.cliPreset
        writeModeCombo.currentIndex = asrVM.writeMode
        const styleIdx = targetStyleCombo.model ? targetStyleCombo.model.indexOf(asrVM.targetStyle) : -1
        targetStyleCombo.currentIndex = styleIdx >= 0 ? styleIdx : 0
        saveApiKeyCheck.checked = asrVM.saveApiKey
        rangeFullRadio.checked = (asrVM.audioRange === 0)
        rangeSelectionRadio.checked = (asrVM.audioRange === 1)
    }

    Component.onCompleted: syncAllControlsFromVm()

    onClosing: function(close) {
        if (asrVM.running)
            asrVM.cancel()
    }

    Connections {
        target: asrVM
        function onSettingsChanged() { root.syncAllControlsFromVm() }
        function onTargetStyleChanged() { root.syncAllControlsFromVm() }
        function onStylesChanged() { root.syncAllControlsFromVm() }
        function onSaveApiKeyChanged() { root.syncAllControlsFromVm() }
        function onApiKeyChanged() {
            if (apiKeyField.text !== asrVM.apiKey)
                apiKeyField.text = asrVM.apiKey
        }
    }

    Connections {
        target: i18n
        function onLanguageChanged() {
            root.syncAllControlsFromVm()
            Qt.callLater(root.syncAllControlsFromVm)
        }
    }

    Shortcut {
        sequence: StandardKey.Cancel
        enabled: !cliPresetCombo.popup.visible
              && !languageCombo.popup.visible
              && !writeModeCombo.popup.visible
              && !targetStyleCombo.popup.visible
        onActivated: root.close()
    }

    Dialogs.FileDialog {
        id: whisperExeDialog
        objectName: "asrWhisperExeDialog"
        title: i18n.t("Select ASR Executable")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [
            i18n.t("Executable files") + " (*.exe *.bat *.cmd)",
            i18n.t("All Files") + " (*)"
        ]
        onAccepted: asrVM.setWhisperExeUrl(selectedFile)
    }

    Dialogs.FileDialog {
        id: whisperModelDialog
        objectName: "asrWhisperModelDialog"
        title: i18n.t("Select ASR Model")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [
            i18n.t("Model files") + " (*.bin *.gguf *.onnx *.pt)",
            i18n.t("All Files") + " (*)"
        ]
        onAccepted: asrVM.setWhisperModelUrl(selectedFile)
    }

    Dialogs.FileDialog {
        id: customExeDialog
        objectName: "asrCustomExeDialog"
        title: i18n.t("Select ASR Executable")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [
            i18n.t("Executable files") + " (*.exe *.bat *.cmd *.py)",
            i18n.t("All Files") + " (*)"
        ]
        onAccepted: asrVM.setCustomExeUrl(selectedFile)
    }

    Dialogs.FileDialog {
        id: customModelDialog
        objectName: "asrCustomModelDialog"
        title: i18n.t("Select ASR Model")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [
            i18n.t("Model files") + " (*.bin *.gguf *.onnx *.pt)",
            i18n.t("All Files") + " (*)"
        ]
        onAccepted: asrVM.setCustomModelUrl(selectedFile)
    }

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 12
        spacing: 8

        // Header bar
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Label {
                objectName: "asrDialogTitleLabel"
                text: i18n.t("AI Auto-Timing")
                textFormat: Text.PlainText
                font.pixelSize: 18
                font.bold: true
                color: themeVM.onSurface
            }

            Rectangle {
                id: experimentalBadge
                objectName: "asrExperimentalBadge"
                implicitWidth: badgeLabel.implicitWidth + 18
                implicitHeight: badgeLabel.implicitHeight + 8
                radius: themeVM.radiusSmall
                color: themeVM.secondaryContainer
                border.width: 1
                border.color: themeVM.outlineVariant

                Label {
                    id: badgeLabel
                    anchors.centerIn: parent
                    text: i18n.t("Experimental")
                    textFormat: Text.PlainText
                    font.pixelSize: 11
                    font.bold: true
                    color: themeVM.onSecondaryContainer
                }
            }

            Label {
                objectName: "asrAudioSummaryLabel"
                Layout.fillWidth: true
                text: asrVM.audioSummary
                textFormat: Text.PlainText
                font.pixelSize: 12
                color: themeVM.onSurfaceVariant
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideMiddle
            }
        }

        // Top backend switcher
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: backendRow.implicitHeight + 8
            radius: themeVM.radiusCard
            color: themeVM.surfaceContainerLow
            border.width: 1
            border.color: themeVM.outlineVariant

            RowLayout {
                id: backendRow
                anchors.fill: parent
                anchors.margins: 4
                spacing: 6

                ToolDialogButton {
                    objectName: "asrBackendApiTab"
                    Layout.fillWidth: true
                    text: i18n.t("Cloud / Compatible API")
                    primary: asrVM.backendMode === 0
                    enabled: !asrVM.running
                    onClicked: asrVM.backendMode = 0
                }

                ToolDialogButton {
                    objectName: "asrBackendCliTab"
                    Layout.fillWidth: true
                    text: i18n.t("Local CLI Engine")
                    primary: asrVM.backendMode === 1
                    enabled: !asrVM.running
                    onClicked: asrVM.backendMode = 1
                }
            }
        }

        // No-audio warning banner
        Rectangle {
            id: noAudioBanner
            objectName: "asrNoAudioBanner"
            visible: !asrVM.hasAudio
            Layout.fillWidth: true
            implicitHeight: noAudioLabel.implicitHeight + 16
            radius: themeVM.radiusCard
            color: themeVM.surfaceContainerHigh
            border.width: 1
            border.color: themeVM.warning

            Label {
                id: noAudioLabel
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 12
                text: i18n.t("Load an audio or video file first to enable AI Auto-Timing.")
                textFormat: Text.PlainText
                font.pixelSize: 12
                font.weight: Font.Medium
                color: themeVM.onSurface
                wrapMode: Text.WordWrap
            }
        }

        // Scrollable content area
        ScrollView {
            id: contentScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: ScrollBar.AsNeeded

            ColumnLayout {
                width: contentScroll.availableWidth
                spacing: 8

                // Backend A: Cloud / Compatible API
                Rectangle {
                    id: apiBackendCard
                    visible: asrVM.backendMode === 0
                    Layout.fillWidth: true
                    implicitHeight: apiBackendLayout.implicitHeight + 16
                    radius: themeVM.radiusCard
                    color: themeVM.surfaceContainerLow
                    border.width: 1
                    border.color: themeVM.outlineVariant
                    enabled: !asrVM.running

                    GridLayout {
                        id: apiBackendLayout
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 4

                        Label {
                            text: i18n.t("Base URL")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        TextField {
                            id: baseUrlField
                            objectName: "asrBaseUrlField"
                            Accessible.name: i18n.t("Base URL")
                            Layout.fillWidth: true
                            placeholderText: "https://api.openai.com/v1"
                            placeholderTextColor: themeVM.onSurfaceVariant
                            selectByMouse: true
                            onTextChanged: {
                                if (asrVM.baseUrl !== text)
                                    asrVM.baseUrl = text
                            }
                        }

                        Label {
                            text: i18n.t("API Key")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            TextField {
                                id: apiKeyField
                                objectName: "asrApiKeyField"
                                Accessible.name: i18n.t("API Key")
                                Layout.fillWidth: true
                                echoMode: root.showApiKey ? TextInput.Normal : TextInput.Password
                                selectByMouse: true
                                onTextChanged: {
                                    if (asrVM.apiKey !== text)
                                        asrVM.apiKey = text
                                }
                            }

                            ToolDialogButton {
                                objectName: "asrToggleApiKeyBtn"
                                text: root.showApiKey ? i18n.t("Hide") : i18n.t("Show")
                                onClicked: root.showApiKey = !root.showApiKey
                            }
                        }

                        Item { Layout.preferredWidth: 1; Layout.preferredHeight: 1 }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            CheckBox {
                                id: saveApiKeyCheck
                                objectName: "asrSaveApiKeyCheck"
                                Layout.fillWidth: true
                                text: i18n.t("Save API key (Windows DPAPI encrypted)")
                                checked: asrVM.saveApiKey
                                onToggled: asrVM.saveApiKey = checked
                            }

                            Label {
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.leftMargin: 32
                                text: i18n.t("Session-only by default; saved keys are encrypted with Windows DPAPI.")
                                textFormat: Text.PlainText
                                font.pixelSize: 11
                                color: themeVM.onSurfaceVariant
                                wrapMode: Text.WordWrap
                            }
                        }

                        Label {
                            text: i18n.t("Model")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        TextField {
                            id: modelField
                            objectName: "asrModelField"
                            Accessible.name: i18n.t("Model")
                            Layout.fillWidth: true
                            placeholderText: "whisper-1"
                            placeholderTextColor: themeVM.onSurfaceVariant
                            selectByMouse: true
                            onTextChanged: {
                                if (asrVM.model !== text)
                                    asrVM.model = text
                            }
                        }

                        Label {
                            text: i18n.t("Prompt")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        TextField {
                            id: promptField
                            objectName: "asrPromptField"
                            Accessible.name: i18n.t("Prompt")
                            Layout.fillWidth: true
                            placeholderText: i18n.t("Optional context or glossary hint")
                            placeholderTextColor: themeVM.onSurfaceVariant
                            selectByMouse: true
                            onTextChanged: {
                                if (asrVM.prompt !== text)
                                    asrVM.prompt = text
                            }
                        }
                    }
                }

                // Backend B: Local CLI Engine
                Rectangle {
                    id: cliBackendCard
                    visible: asrVM.backendMode === 1
                    Layout.fillWidth: true
                    implicitHeight: cliBackendLayout.implicitHeight + 16
                    radius: themeVM.radiusCard
                    color: themeVM.surfaceContainerLow
                    border.width: 1
                    border.color: themeVM.outlineVariant

                    ColumnLayout {
                        id: cliBackendLayout
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        spacing: 6

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 4
                            enabled: !asrVM.running

                            Label {
                                text: i18n.t("CLI Preset")
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                Layout.minimumWidth: 120
                            }
                            ComboBox {
                                id: cliPresetCombo
                                objectName: "asrCliPresetCombo"
                                Accessible.name: i18n.t("CLI Preset")
                                Layout.fillWidth: true
                                model: [
                                    i18n.t("whisper.cpp (whisper-cli)"),
                                    i18n.t("Custom CLI")
                                ]
                                onModelChanged: currentIndex = asrVM.cliPreset
                                onActivated: function(index) {
                                    asrVM.cliPreset = index
                                }
                            }

                            // WhisperCpp preset fields
                            Label {
                                visible: asrVM.cliPreset === 0
                                text: i18n.t("Executable")
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                Layout.minimumWidth: 120
                            }
                            RowLayout {
                                visible: asrVM.cliPreset === 0
                                Layout.fillWidth: true
                                spacing: 6

                                TextField {
                                    id: whisperExeField
                                    objectName: "asrWhisperExeField"
                                    Accessible.name: i18n.t("Executable")
                                    Layout.fillWidth: true
                                    selectByMouse: true
                                    onTextChanged: {
                                        if (asrVM.whisperExePath !== text)
                                            asrVM.whisperExePath = text
                                    }
                                }

                                ToolDialogButton {
                                    objectName: "asrWhisperExeBrowseBtn"
                                    text: i18n.t("Browse...")
                                    onClicked: whisperExeDialog.open()
                                }
                            }

                            Label {
                                visible: asrVM.cliPreset === 0
                                text: i18n.t("Model File")
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                Layout.minimumWidth: 120
                            }
                            RowLayout {
                                visible: asrVM.cliPreset === 0
                                Layout.fillWidth: true
                                spacing: 6

                                TextField {
                                    id: whisperModelField
                                    objectName: "asrWhisperModelField"
                                    Accessible.name: i18n.t("Model File")
                                    Layout.fillWidth: true
                                    selectByMouse: true
                                    onTextChanged: {
                                        if (asrVM.whisperModelPath !== text)
                                            asrVM.whisperModelPath = text
                                    }
                                }

                                ToolDialogButton {
                                    objectName: "asrWhisperModelBrowseBtn"
                                    text: i18n.t("Browse...")
                                    onClicked: whisperModelDialog.open()
                                }
                            }

                            Label {
                                visible: asrVM.cliPreset === 0
                                text: i18n.t("Extra Arguments")
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                Layout.minimumWidth: 120
                            }
                            TextField {
                                id: whisperExtraArgsField
                                visible: asrVM.cliPreset === 0
                                objectName: "asrWhisperExtraArgsField"
                                Accessible.name: i18n.t("Extra Arguments")
                                Layout.fillWidth: true
                                selectByMouse: true
                                onTextChanged: {
                                    if (asrVM.whisperExtraArgs !== text)
                                        asrVM.whisperExtraArgs = text
                                }
                            }

                            // Custom CLI preset fields
                            Label {
                                visible: asrVM.cliPreset === 1
                                text: i18n.t("Executable")
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                Layout.minimumWidth: 120
                            }
                            RowLayout {
                                visible: asrVM.cliPreset === 1
                                Layout.fillWidth: true
                                spacing: 6

                                TextField {
                                    id: customExeField
                                    objectName: "asrCustomExeField"
                                    Accessible.name: i18n.t("Executable")
                                    Layout.fillWidth: true
                                    selectByMouse: true
                                    onTextChanged: {
                                        if (asrVM.customExePath !== text)
                                            asrVM.customExePath = text
                                    }
                                }

                                ToolDialogButton {
                                    objectName: "asrCustomExeBrowseBtn"
                                    text: i18n.t("Browse...")
                                    onClicked: customExeDialog.open()
                                }
                            }

                            Label {
                                visible: asrVM.cliPreset === 1
                                text: i18n.t("Model File")
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                Layout.minimumWidth: 120
                            }
                            RowLayout {
                                visible: asrVM.cliPreset === 1
                                Layout.fillWidth: true
                                spacing: 6

                                TextField {
                                    id: customModelField
                                    objectName: "asrCustomModelField"
                                    Accessible.name: i18n.t("Model File")
                                    Layout.fillWidth: true
                                    selectByMouse: true
                                    onTextChanged: {
                                        if (asrVM.customModelPath !== text)
                                            asrVM.customModelPath = text
                                    }
                                }

                                ToolDialogButton {
                                    objectName: "asrCustomModelBrowseBtn"
                                    text: i18n.t("Browse...")
                                    onClicked: customModelDialog.open()
                                }
                            }

                            Label {
                                visible: asrVM.cliPreset === 1
                                Layout.alignment: Qt.AlignTop
                                Layout.topMargin: 8
                                text: i18n.t("Arguments Template")
                                textFormat: Text.PlainText
                                color: themeVM.onSurface
                                Layout.minimumWidth: 120
                            }
                            ColumnLayout {
                                visible: asrVM.cliPreset === 1
                                Layout.fillWidth: true
                                spacing: 4

                                TextField {
                                    id: customArgsField
                                    objectName: "asrCustomArgsField"
                                    Accessible.name: i18n.t("Arguments Template")
                                    Layout.fillWidth: true
                                    selectByMouse: true
                                    onTextChanged: {
                                        if (asrVM.customArgsTemplate !== text)
                                            asrVM.customArgsTemplate = text
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    text: i18n.t("Placeholders: {audio}, {model}, {lang}, {out_json}, {out_srt}, {out_dir}")
                                    textFormat: Text.PlainText
                                    font.pixelSize: 11
                                    color: themeVM.onSurfaceVariant
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        // Collapsible log drawer
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: themeVM.outlineVariant
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            ToolDialogButton {
                                objectName: "asrLogToggle"
                                text: root.logExpanded ? i18n.t("Hide Log") : i18n.t("Show Log")
                                onClicked: root.logExpanded = !root.logExpanded
                            }

                            Label {
                                Layout.fillWidth: true
                                text: i18n.t("Process Log")
                                textFormat: Text.PlainText
                                font.pixelSize: 12
                                color: themeVM.onSurfaceVariant
                            }

                            ToolDialogButton {
                                objectName: "asrClearLogButton"
                                text: i18n.t("Clear Log")
                                enabled: asrVM.logText.length > 0
                                onClicked: asrVM.clearLog()
                            }
                        }

                        Rectangle {
                            visible: root.logExpanded
                            Layout.fillWidth: true
                            Layout.preferredHeight: 140
                            radius: themeVM.radiusCard
                            color: themeVM.surface
                            border.width: 1
                            border.color: themeVM.outlineVariant

                            ScrollView {
                                anchors.fill: parent
                                anchors.margins: 4
                                contentWidth: availableWidth
                                clip: true

                                TextArea {
                                    id: logTextArea
                                    objectName: "asrLogTextArea"
                                    readOnly: true
                                    selectByMouse: true
                                    text: asrVM.logText
                                    textFormat: TextEdit.PlainText
                                    wrapMode: TextEdit.Wrap
                                    font.pixelSize: 11
                                    color: themeVM.onSurface
                                    background: null
                                }
                            }
                        }
                    }
                }

                // Shared Options
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: sharedOptionsLayout.implicitHeight + 16
                    radius: themeVM.radiusCard
                    color: themeVM.surfaceContainerLow
                    border.width: 1
                    border.color: themeVM.outlineVariant
                    enabled: !asrVM.running

                    ButtonGroup { id: audioRangeGroup }

                    GridLayout {
                        id: sharedOptionsLayout
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        columns: 2
                        columnSpacing: 12
                        rowSpacing: 4

                        Label {
                            text: i18n.t("Audio Range")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            RadioButton {
                                id: rangeFullRadio
                                objectName: "asrRangeFullRadio"
                                ButtonGroup.group: audioRangeGroup
                                text: i18n.t("Full Audio")
                                checked: asrVM.audioRange === 0
                                onToggled: {
                                    if (checked)
                                        asrVM.audioRange = 0
                                }
                            }

                            RadioButton {
                                id: rangeSelectionRadio
                                objectName: "asrRangeSelectionRadio"
                                ButtonGroup.group: audioRangeGroup
                                text: i18n.t("Selection")
                                enabled: asrVM.selectionAvailable
                                checked: asrVM.audioRange === 1
                                onToggled: {
                                    if (checked)
                                        asrVM.audioRange = 1
                                }
                            }

                            Label {
                                objectName: "asrSelectionRangeLabel"
                                Layout.fillWidth: true
                                text: asrVM.selectionRangeText
                                textFormat: Text.PlainText
                                font.pixelSize: 12
                                color: themeVM.onSurfaceVariant
                                elide: Text.ElideRight
                            }
                        }

                        Label {
                            text: i18n.t("Language")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        ComboBox {
                            id: languageCombo
                            objectName: "asrLanguageCombo"
                            Accessible.name: i18n.t("Language")
                            Layout.fillWidth: true
                            editable: true
                            model: ["auto", "zh", "ja", "en", "ko", "yue", "fr", "de", "es"]
                            onActivated: function(index) {
                                asrVM.language = textAt(index)
                            }
                            onEditTextChanged: {
                                const trimmed = editText.trim()
                                if (trimmed.length > 0 && asrVM.language !== trimmed)
                                    asrVM.language = trimmed
                            }
                            onAccepted: {
                                asrVM.language = editText
                            }
                        }

                        Label {
                            text: i18n.t("Write Mode")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        ComboBox {
                            id: writeModeCombo
                            objectName: "asrWriteModeCombo"
                            Accessible.name: i18n.t("Write Mode")
                            Layout.fillWidth: true
                            model: [
                                i18n.t("Append to script"),
                                i18n.t("Insert after active line"),
                                i18n.t("Replace selection")
                            ]
                            onModelChanged: currentIndex = asrVM.writeMode
                            onActivated: function(index) {
                                asrVM.writeMode = index
                            }
                        }

                        Label {
                            text: i18n.t("Target Style")
                            textFormat: Text.PlainText
                            color: themeVM.onSurface
                            Layout.minimumWidth: 120
                        }
                        ComboBox {
                            id: targetStyleCombo
                            objectName: "asrTargetStyleCombo"
                            Accessible.name: i18n.t("Target Style")
                            Layout.fillWidth: true
                            model: asrVM.availableStyles
                            onModelChanged: {
                                const idx = model ? model.indexOf(asrVM.targetStyle) : -1
                                currentIndex = idx >= 0 ? idx : 0
                            }
                            onActivated: function(index) {
                                asrVM.targetStyle = textAt(index)
                            }
                        }
                    }
                }
            }
        }

        // Footer
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8

            ProgressBar {
                id: progressBar
                objectName: "asrProgressBar"
                Layout.fillWidth: true
                from: 0
                to: 1
                indeterminate: asrVM.running && asrVM.progress < 0
                value: asrVM.progress >= 0 ? asrVM.progress : 0
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Label {
                    id: statusLabel
                    objectName: "asrStatusLabel"
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    text: asrVM.errorText.length > 0 ? asrVM.errorText : asrVM.statusText
                    textFormat: Text.PlainText
                    color: asrVM.errorText.length > 0 ? themeVM.danger : themeVM.onSurfaceVariant
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                ToolDialogButton {
                    objectName: "asrStartButton"
                    text: i18n.t("Start Recognition")
                    primary: true
                    enabled: asrVM.canStart
                    onClicked: asrVM.start()
                }

                ToolDialogButton {
                    objectName: "asrCancelButton"
                    text: i18n.t("Cancel")
                    enabled: asrVM.running
                    onClicked: asrVM.cancel()
                }

                ToolDialogButton {
                    objectName: "asrCloseButton"
                    text: i18n.t("Close")
                    onClicked: root.close()
                }
            }
        }
    }
}
