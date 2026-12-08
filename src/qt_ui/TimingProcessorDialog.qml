import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

Window {
    id: root
    objectName: "timingProcessorDialog"
    title: i18n.t("Timing Post-Processor")
    modality: Qt.WindowModal
    width: Math.max(780, minimumWidth)
    height: Math.max(570, minimumHeight)
    minimumWidth: Math.ceil(form.implicitWidth + 32)
    minimumHeight: Math.ceil(form.implicitHeight + 32)
    color: themeVM.surface
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.foreground: themeVM.onSurface

    function openDialog() {
        if (!visible) timingProcessorVM.open()
        visible = true
        if (nativeWindowRaise) raise()
        requestActivate()
    }

    Shortcut { sequence: StandardKey.Cancel; onActivated: root.close() }

    component OptionCheck: CheckBox {
        required property string optionKey
        checked: !!timingProcessorVM.options[optionKey]
        onToggled: timingProcessorVM.setOption(optionKey, checked)
    }

    component Milliseconds: SpinBox {
        required property string optionKey
        editable: true
        from: 0
        to: 2147483647
        value: timingProcessorVM.options[optionKey] ?? 0
        onValueModified: timingProcessorVM.setOption(optionKey, value)
    }

    GridLayout {
        id: form
        anchors.fill: parent
        anchors.margins: 16
        columns: 2
        rowSpacing: 12
        columnSpacing: 12

        ThemedGroupBox {
            title: i18n.t("Apply to styles")
            Layout.fillHeight: true
            Layout.preferredWidth: 194
            ColumnLayout {
                anchors.fill: parent
                ListView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: timingProcessorVM.styles
                    ScrollBar.vertical: ScrollBar {}
                    delegate: CheckBox {
                        required property string modelData
                        required property int index
                        width: ListView.view.width
                        text: modelData
                        checked: !!timingProcessorVM.checkedStyles[index]
                        onToggled: timingProcessorVM.checkStyle(index, checked)
                    }
                }
                RowLayout {
                    ToolDialogButton { text: i18n.t("All"); onClicked: timingProcessorVM.checkAll(true) }
                    ToolDialogButton { text: i18n.t("None"); onClicked: timingProcessorVM.checkAll(false) }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            OptionCheck { text: i18n.t("Affect selection only"); optionKey: "Only Selection" }
            ThemedGroupBox {
                title: i18n.t("Lead-in/Lead-out")
                Layout.fillWidth: true
                GridLayout {
                    anchors.fill: parent
                    columns: 4
                    OptionCheck { id: leadIn; text: i18n.t("Add lead in:"); optionKey: "Enable/Lead/IN" }
                    Milliseconds { optionKey: "Lead/IN"; enabled: leadIn.checked; Accessible.name: leadIn.text }
                    OptionCheck { id: leadOut; text: i18n.t("Add lead out:"); optionKey: "Enable/Lead/OUT" }
                    Milliseconds { optionKey: "Lead/OUT"; enabled: leadOut.checked; Accessible.name: leadOut.text }
                }
            }
            ThemedGroupBox {
                title: i18n.t("Make adjacent subtitles continuous")
                Layout.fillWidth: true
                ColumnLayout {
                    anchors.fill: parent
                    OptionCheck { id: adjacent; text: i18n.t("Enable"); optionKey: "Enable/Adjacent" }
                    GridLayout {
                        columns: 4
                        Label { text: i18n.t("Max gap:") }
                        Milliseconds { optionKey: "Threshold/Adjacent Gap"; enabled: adjacent.checked; Accessible.name: i18n.t("Max gap:") }
                        Label { text: i18n.t("Max overlap:") }
                        Milliseconds { optionKey: "Threshold/Adjacent Overlap"; enabled: adjacent.checked; Accessible.name: i18n.t("Max overlap:") }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: i18n.t("Bias: Start <- ") }
                        Slider {
                            Layout.fillWidth: true
                            Accessible.name: i18n.t("Bias")
                            from: 0
                            to: 100
                            stepSize: 1
                            value: timingProcessorVM.options["Adjacent Bias"] ?? 0
                            onMoved: timingProcessorVM.setOption("Adjacent Bias", value)
                        }
                        Label { text: i18n.t(" -> End") }
                    }
                }
            }
            ThemedGroupBox {
                title: i18n.t("Keyframe snapping")
                Layout.fillWidth: true
                enabled: timingProcessorVM.keyframesAvailable
                ColumnLayout {
                    anchors.fill: parent
                    CheckBox {
                        id: keyframes
                        text: i18n.t("Enable")
                        checked: timingProcessorVM.keyframesAvailable && !!timingProcessorVM.options["Enable/Keyframe"]
                        onToggled: timingProcessorVM.setOption("Enable/Keyframe", checked)
                    }
                    GridLayout {
                        columns: 4
                        Label { text: i18n.t("Starts before thres.:") }
                        Milliseconds { optionKey: "Threshold/Key Start Before"; enabled: keyframes.checked; Accessible.name: i18n.t("Starts before thres.:") }
                        Label { text: i18n.t("Starts after thres.:") }
                        Milliseconds { optionKey: "Threshold/Key Start After"; enabled: keyframes.checked; Accessible.name: i18n.t("Starts after thres.:") }
                        Label { text: i18n.t("Ends before thres.:") }
                        Milliseconds { optionKey: "Threshold/Key End Before"; enabled: keyframes.checked; Accessible.name: i18n.t("Ends before thres.:") }
                        Label { text: i18n.t("Ends after thres.:") }
                        Milliseconds { optionKey: "Threshold/Key End After"; enabled: keyframes.checked; Accessible.name: i18n.t("Ends after thres.:") }
                    }
                }
            }
            Item { Layout.fillHeight: true }
        }
        RowLayout {
            Layout.columnSpan: 2
            Layout.alignment: Qt.AlignRight
            ToolDialogButton {
                objectName: "timingProcessorOK"
                text: i18n.t("OK")
                primary: true
                enabled: timingProcessorVM.canApply
                onClicked: {
                    timingProcessorVM.apply()
                    root.close()
                }
            }
            ToolDialogButton {
                objectName: "timingProcessorCancel"
                text: i18n.t("Cancel")
                onClicked: root.close()
            }
        }
    }
}
