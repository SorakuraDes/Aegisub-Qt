import QtQuick
import QtQuick.Controls.Material

Dialog {
    id: control
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.background: themeVM.surfaceContainer
    Material.foreground: themeVM.onSurface
    Material.elevation: 0
    Material.roundedScale: themeVM.radiusDialog

    background: Rectangle {
        radius: themeVM.radiusDialog
        color: themeVM.surfaceContainer
        border.width: 1
        border.color: themeVM.outlineVariant
    }

    header: Label {
        text: control.title
        visible: control.title.length > 0
        elide: Label.ElideRight
        leftPadding: control.leftPadding
        rightPadding: control.rightPadding
        topPadding: 18
        bottomPadding: 4
        font.pixelSize: Material.dialogTitleFontPixelSize
        color: themeVM.onSurface
        background: null
    }

    footer: ThemedDialogButtonBox {
        visible: count > 0
    }
}
