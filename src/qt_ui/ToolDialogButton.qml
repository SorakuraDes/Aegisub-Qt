import QtQuick
import QtQuick.Controls.Material
import QtQuick.Controls.impl as ControlsImpl

Button {
    id: control
    property bool primary: false
    readonly property bool effectivePrimary: primary || highlighted
    readonly property color foregroundColor: !enabled ? themeVM.onSurfaceVariant
        : effectivePrimary ? themeVM.onPrimary : themeVM.onSurface
    readonly property color fillColor: !enabled ? themeVM.surfaceContainerHighest
        : effectivePrimary ? (pressed ? Qt.darker(themeVM.primary, 1.1)
                            : hovered ? (themeVM.darkMode ? Qt.lighter(themeVM.primary, 1.07) : Qt.darker(themeVM.primary, 1.06))
                            : themeVM.primary)
        : pressed ? themeVM.secondaryContainer : themeVM.surfaceContainerHighest

    icon.width: 18
    icon.height: 18

    background: Rectangle {
        implicitWidth: 64
        implicitHeight: 34
        radius: themeVM.radiusControl
        color: control.fillColor
        border.width: control.visualFocus ? 2 : (!control.effectivePrimary || !control.enabled ? 1 : 0)
        border.color: control.visualFocus ? (control.effectivePrimary ? themeVM.onPrimary : themeVM.primary)
                    : (control.hovered && control.enabled && !control.effectivePrimary ? themeVM.outline : themeVM.outlineVariant)
    }
    contentItem: Item {
        property alias text: buttonLabel.text
        property alias color: buttonLabel.color
        implicitWidth: contentRow.implicitWidth
        implicitHeight: contentRow.implicitHeight
        Row {
            id: contentRow
            anchors.centerIn: parent
            spacing: control.spacing
            ControlsImpl.IconImage {
                visible: control.icon.source.toString().length > 0
                anchors.verticalCenter: parent.verticalCenter
                width: control.icon.width
                height: control.icon.height
                source: control.icon.source
                sourceSize: Qt.size(control.icon.width, control.icon.height)
                color: control.foregroundColor
            }
            Label {
                id: buttonLabel
                anchors.verticalCenter: parent.verticalCenter
                visible: text.length > 0
                text: control.text
                font: control.font
                color: control.foregroundColor
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
            }
        }
    }
}
