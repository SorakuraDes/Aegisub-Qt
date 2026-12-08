import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

Window {
    id: root
    objectName: "stylingAssistantDialog"
    readonly property string assistantHotkeyContext: "Styling Assistant"
    title: i18n.t("Styling Assistant")
    width: 640
    height: 450
    minimumWidth: 520
    minimumHeight: 390
    color: themeVM.surface
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.foreground: themeVM.onSurface

    function openDialog() {
        visible = true
        stylingAssistantVM.setOpened(true)
        if (nativeWindowRaise)
            raise()
        requestActivate()
    }
    onClosing: stylingAssistantVM.setOpened(false)
    onActiveChanged: {
        stylingAssistantVM.setActive(active)
        if (active)
            styleField.forceActiveFocus()
    }
    Shortcut { sequence: StandardKey.Cancel; onActivated: root.close() }

    Connections {
        target: stylingAssistantVM
        function onLineChanged() {
            styleField.loadStyle()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10

        Label { text: i18n.t("Current line"); font.bold: true }
        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 74
            TextArea {
                text: stylingAssistantVM.lineText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
            }
        }

        RowLayout {
            Layout.fillHeight: true
            Layout.fillWidth: true
            spacing: 16
            ColumnLayout {
                Layout.fillHeight: true
                Layout.preferredWidth: 220
                Label { text: i18n.t("Styles available"); font.bold: true }
                ScrollView {
                    Layout.fillHeight: true
                    Layout.fillWidth: true
                    ListView {
                        id: stylesList
                        objectName: "stylingAssistantStyles"
                        clip: true
                        model: stylingAssistantVM.styles
                        delegate: ItemDelegate {
                            id: styleRow
                            required property string modelData
                            objectName: "stylingAssistantStyleRow"
                            text: modelData
                            width: ListView.view.width
                            highlighted: modelData === stylingAssistantVM.lineStyle
                            Accessible.onPressAction: applyStyle(false)

                            function applyStyle(next) {
                                styleField.text = modelData
                                styleField.invalid = false
                                stylingAssistantVM.styleName = modelData
                                stylingAssistantVM.commit(next)
                                styleField.forceActiveFocus()
                            }

                            TapHandler {
                                exclusiveSignals: TapHandler.SingleTap | TapHandler.DoubleTap
                                onSingleTapped: styleRow.applyStyle(false)
                                onDoubleTapped: styleRow.applyStyle(true)
                            }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Label { text: i18n.t("Set style"); font.bold: true }
                TextField {
                    id: styleField
                    objectName: "stylingAssistantStyle"
                    Accessible.name: i18n.t("Set style")
                    property bool invalid: false
                    focus: true
                    Layout.fillWidth: true
                    selectByMouse: true
                    background: Rectangle {
                        implicitHeight: 36
                        radius: themeVM.radiusControl
                        color: styleField.invalid ? (themeVM.darkMode ? "#64363c" : "#ffdadb")
                                                  : themeVM.surfaceContainerHighest
                        border.color: styleField.activeFocus ? themeVM.primary : themeVM.outlineVariant
                    }
                    function loadStyle() {
                        text = stylingAssistantVM.lineStyle
                        invalid = false
                        forceActiveFocus()
                        selectAll()
                    }
                    onTextEdited: {
                        const prefix = text.slice(0, selectedText.length ? selectionStart : cursorPosition)
                        const result = stylingAssistantVM.complete(prefix)
                        invalid = !result.valid
                        if (prefix.length && result.valid) {
                            text = result.text
                            select(prefix.length, text.length)
                        }
                        stylingAssistantVM.styleName = text
                    }
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Backspace && event.modifiers === Qt.NoModifier
                                && selectionStart > 0 && !inputMethodComposing)
                            select(selectionStart - 1, selectionEnd)
                        event.accepted = false
                    }
                }

                AssistantKeys {
                    Layout.fillWidth: true
                    assistantContext: root.assistantHotkeyContext
                    commands: [
                        ["Accept changes", "tool/styling_assistant/commit"],
                        ["Preview changes", "tool/styling_assistant/preview"],
                        ["Previous line", "grid/line/prev"],
                        ["Next line", "grid/line/next"],
                        ["Play video", "video/play/line"],
                        ["Play audio", "audio/play/selection"]
                    ]
                }
                CheckBox {
                    text: i18n.t("Seek video to line start time")
                    checked: true
                    onToggled: stylingAssistantVM.seek = checked
                }
                Item { Layout.fillHeight: true }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            ToolDialogButton {
                text: i18n.t("Play Audio")
                enabled: audioVM.hasAudio
                onClicked: { hotkeyVM.dispatch("audio/play/selection"); styleField.forceActiveFocus() }
            }
            ToolDialogButton {
                text: i18n.t("Play Video")
                enabled: videoVM.hasVideo
                onClicked: { hotkeyVM.dispatch("video/play/line"); styleField.forceActiveFocus() }
            }
            Item { Layout.fillWidth: true }
            ToolDialogButton { text: i18n.t("Cancel"); onClicked: root.close() }
        }
    }
}
