import QtQuick
import QtQuick.Controls.Material

GroupBox {
    id: control

    background: Rectangle {
        y: control.topPadding - control.bottomPadding
        width: parent.width
        height: parent.height - control.topPadding + control.bottomPadding
        radius: themeVM.radiusCard
        color: themeVM.surfaceContainerLow
        border.width: 1
        border.color: themeVM.outlineVariant
    }
}
