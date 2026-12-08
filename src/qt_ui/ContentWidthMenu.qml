import QtQuick
import QtQuick.Controls.Material

ThemedMenu {
    id: menu

    width: {
        let widest = 0
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item)
                widest = Math.max(widest, item.implicitWidth)
        }
        const available = Overlay.overlay ? Overlay.overlay.width : 600
        return Math.min(Math.max(1, available - 16), 600,
                        Math.ceil(Math.max(200, widest + leftPadding + rightPadding)))
    }
}
