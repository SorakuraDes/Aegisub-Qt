import QtQuick
import QtQuick.Controls.Material

DialogButtonBox {
    id: control
    spacing: 8
    padding: 16
    topPadding: 0
    bottomPadding: 14
    rightPadding: 20
    Material.roundedScale: themeVM.radiusDialog
    background: null
    delegate: ToolDialogButton {
        primary: DialogButtonBox.buttonRole === DialogButtonBox.AcceptRole
              || DialogButtonBox.buttonRole === DialogButtonBox.YesRole
    }
}
