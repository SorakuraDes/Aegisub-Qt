import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import Aegisub 1.0

Window {
    id: root
    objectName: "alignVideoDialog"
    title: i18n.t("Align subtitle to video by key point")
    modality: Qt.NonModal
    width: 1024
    height: 700
    minimumWidth: 560
    minimumHeight: 340
    color: themeVM.surface
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.foreground: themeVM.onSurface

    function openDialog() {
        if (!visible) {
            if (!alignVideoVM.open()) return
            // Reset uncommitted input from the previous opening.
            xField.text = String(alignVideoVM.pointX)
            yField.text = String(alignVideoVM.pointY)
            if (alignVideoVM.maximized) showMaximized()
            else showNormal()
        }
        if (nativeWindowRaise) raise()
        requestActivate()
    }

    onClosing: {
        picker.close()
        alignVideoVM.close()
    }

    Shortcut { sequence: StandardKey.Cancel; enabled: !picker.visible; onActivated: root.close() }
    Connections {
        target: alignVideoVM
        function onCloseRequested() { root.close() }
        function onPointChanged() {
            if (xField.coordinateValue() !== alignVideoVM.pointX) xField.text = String(alignVideoVM.pointX)
            if (yField.coordinateValue() !== alignVideoVM.pointY) yField.text = String(alignVideoVM.pointY)
        }
    }

    ColorPickerDialog { id: picker }

    component CoordinateField: TextField {
        selectByMouse: true
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        validator: RegularExpressionValidator { regularExpression: /[+-]?[0-9]{1,10}/ }
        enabled: !alignVideoVM.running
        function coordinateValue() {
            if (!/^[+-]?[0-9]+$/.test(text)) return -1
            const value = Number(text)
            return value >= -2147483648 && value <= 2147483647 ? value : -1
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 160
                Layout.minimumHeight: 120
                Layout.preferredWidth: 740
                Layout.preferredHeight: 560
                color: themeVM.surfaceContainer
                clip: true
                AlignImagePicker {
                    objectName: "alignVideoPreview"
                    anchors.fill: parent
                    viewModel: alignVideoVM
                    onAccepted: alignVideoVM.applyAlign()
                }
            }

            GridLayout {
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 214
                columns: 2

                Label { text: i18n.t("X") }
                CoordinateField {
                    id: xField
                    objectName: "alignVideoX"
                    Accessible.name: i18n.t("X")
                    Layout.fillWidth: true
                    onTextEdited: alignVideoVM.pointX = coordinateValue()
                }
                Label { text: i18n.t("Y") }
                CoordinateField {
                    id: yField
                    objectName: "alignVideoY"
                    Accessible.name: i18n.t("Y")
                    Layout.fillWidth: true
                    onTextEdited: alignVideoVM.pointY = coordinateValue()
                }
                Label { text: i18n.t("Color") }
                ToolDialogButton {
                    objectName: "alignVideoColor"
                    Layout.fillWidth: true
                    Accessible.name: i18n.t("Color") + " " + alignVideoVM.targetColor
                    enabled: !alignVideoVM.running
                    onClicked: picker.openForColor(String(alignVideoVM.targetColor), 0, 255,
                                                  hex => alignVideoVM.targetColor = hex)
                    contentItem: Rectangle {
                        implicitWidth: 56
                        implicitHeight: 20
                        color: alignVideoVM.targetColor
                        border.color: themeVM.outline
                        radius: themeVM.radiusSmall
                    }
                }
                Label { text: i18n.t("Tolerance") }
                SpinBox {
                    objectName: "alignVideoTolerance"
                    Accessible.name: i18n.t("Tolerance")
                    Layout.fillWidth: true
                    enabled: !alignVideoVM.running
                    editable: true
                    from: 0
                    to: 255
                    value: alignVideoVM.tolerance
                    onValueModified: alignVideoVM.tolerance = value
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                color: themeVM.onSurface
                text: alignVideoVM.statusText ? i18n.t(alignVideoVM.statusText) : ""
                wrapMode: Text.WordWrap
            }
            ToolDialogButton {
                objectName: "alignVideoOK"
                text: i18n.t("OK")
                primary: true
                enabled: alignVideoVM.canApply
                onClicked: alignVideoVM.applyAlign()
            }
            ToolDialogButton {
                objectName: "alignVideoCancel"
                text: i18n.t("Cancel")
                onClicked: root.close()
            }
        }
    }
}
