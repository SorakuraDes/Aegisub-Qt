import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

Window {
    id: root
    objectName: "spellCheckerDialog"
    title: i18n.t("Spell Checker")
    modality: Qt.NonModal
    width: Math.max(600, minimumWidth)
    height: Math.max(550, minimumHeight)
    minimumWidth: Math.ceil(form.implicitWidth + 32)
    minimumHeight: Math.ceil(form.implicitHeight + 32)
    color: themeVM.surface
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.foreground: themeVM.onSurface

    component ActionButton: ToolDialogButton {
        Layout.fillWidth: true
        Layout.preferredHeight: 39
    }

    function openDialog() {
        if (!visible && !spellCheckerVM.open())
            return
        visible = true
        if (nativeWindowRaise) raise()
        requestActivate()
    }

    onClosing: spellCheckerVM.close()
    Shortcut { sequence: StandardKey.Cancel; onActivated: root.close() }
    Connections {
        target: spellCheckerVM
        function onFinished() { if (root.visible) root.close() }
        function onReplacementChanged() {
            if (replacement.text !== spellCheckerVM.replacement)
                replacement.text = spellCheckerVM.replacement
        }
    }

    ColumnLayout {
        id: form
        anchors.fill: parent
        anchors.margins: 16

        GridLayout {
            columns: 2
            Layout.fillWidth: true
            Label { text: i18n.t("Misspelled word:") }
            TextField {
                objectName: "spellCheckerWord"
                Layout.fillWidth: true
                text: spellCheckerVM.word
                readOnly: true
                selectByMouse: true
            }
            Label { text: i18n.t("Replace with:") }
            TextField {
                id: replacement
                objectName: "spellCheckerReplacement"
                Layout.fillWidth: true
                selectByMouse: true
                onTextEdited: spellCheckerVM.replacement = text
                onAccepted: spellCheckerVM.replace(false)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 220
                    elide: Text.ElideRight
                    text: spellCheckerVM.word.length > 0
                          ? i18n.t('Spell checker suggestions for "%s"').replace("%s", spellCheckerVM.word)
                          : i18n.t("Suggestions")
                }
                Frame {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    background: Rectangle {
                        radius: themeVM.radiusCard
                        color: themeVM.surfaceContainerLow
                        border.width: 1
                        border.color: themeVM.outlineVariant
                    }
                    ListView {
                        id: suggestions
                        objectName: "spellCheckerSuggestions"
                        anchors.fill: parent
                        clip: true
                        model: spellCheckerVM.suggestions
                        onModelChanged: currentIndex = count > 0 ? 0 : -1
                        ScrollBar.vertical: ScrollBar {}
                        delegate: ItemDelegate {
                            required property string modelData
                            required property int index
                            width: ListView.view.width
                            highlighted: ListView.isCurrentItem
                            text: modelData
                            onClicked: {
                                suggestions.currentIndex = index
                                spellCheckerVM.replacement = modelData
                            }
                            onDoubleClicked: {
                                spellCheckerVM.replacement = modelData
                                spellCheckerVM.replace(false)
                            }
                        }
                    }
                }
                ComboBox {
                    objectName: "spellCheckerLanguage"
                    Accessible.name: i18n.t("Language")
                    Layout.fillWidth: true
                    model: spellCheckerVM.languages
                    currentIndex: spellCheckerVM.languageIndex
                    onActivated: index => spellCheckerVM.changeLanguage(index)
                }
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                Layout.minimumWidth: 166
                Layout.preferredWidth: 195
                CheckBox {
                    Layout.preferredHeight: 42
                    text: i18n.t("Skip Comments")
                    checked: spellCheckerVM.skipComments
                    onToggled: spellCheckerVM.skipComments = checked
                }
                CheckBox {
                    Layout.preferredHeight: 42
                    text: i18n.t("Ignore UPPERCASE words")
                    checked: spellCheckerVM.skipUppercase
                    onToggled: spellCheckerVM.skipUppercase = checked
                }
                ActionButton {
                    objectName: "spellCheckerReplace"
                    text: i18n.t("Replace")
                    primary: true
                    enabled: spellCheckerVM.word.length > 0
                    onClicked: spellCheckerVM.replace(false)
                }
                ActionButton {
                    text: i18n.t("Replace all")
                    enabled: spellCheckerVM.word.length > 0
                    onClicked: spellCheckerVM.replace(true)
                }
                ActionButton {
                    text: i18n.t("Ignore")
                    enabled: spellCheckerVM.word.length > 0
                    onClicked: spellCheckerVM.ignore(false)
                }
                ActionButton {
                    text: i18n.t("Ignore all")
                    enabled: spellCheckerVM.word.length > 0
                    onClicked: spellCheckerVM.ignore(true)
                }
                ActionButton {
                    text: i18n.t("Add to dictionary")
                    enabled: spellCheckerVM.canAdd
                    onClicked: spellCheckerVM.addWord()
                }
                ActionButton {
                    text: i18n.t("Remove from dictionary")
                    enabled: spellCheckerVM.canRemove
                    onClicked: spellCheckerVM.removeWord()
                }
                ActionButton {
                    objectName: "spellCheckerCancel"
                    text: i18n.t("Cancel")
                    onClicked: root.close()
                }
            }
        }
    }
}
