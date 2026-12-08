import QtQuick
import QtQuick.Controls.Material

Menu {
    id: control
    Material.elevation: 0
    Material.roundedScale: themeVM.radiusCard

    background: Rectangle {
        implicitWidth: 200
        implicitHeight: 36
        radius: themeVM.radiusCard
        color: themeVM.surfaceContainerHigh
        border.width: 1
        border.color: themeVM.outlineVariant
    }
}
