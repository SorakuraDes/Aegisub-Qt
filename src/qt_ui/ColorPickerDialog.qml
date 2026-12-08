import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

// Shared colour picker (Styles Manager, Preferences -> Colors, Dummy Video).
//
// Pure view: RGB/HSV/hex conversion and recent-colour persistence live in
// ColorPickerViewModel. The two Canvas widgets implement the original
// spectrum + hue slider; both respond to press and drag. The alpha slider can
// be hidden (alphaMode 0), show ordinary opacity (1) or ASS transparency (2,
// where 00 is opaque and FF is transparent).
ThemedDialog {
    id: root
    objectName: "colorPickerDialog"
    title: i18n.t("Select Color")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(540, parent && parent.width > 0 ? parent.width - 16 : 540)
    height: Math.min(650, parent && parent.height > 0 ? parent.height - 16 : 650)
    padding: 14
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        color: themeVM.surfaceContainer
        radius: themeVM.radiusDialog
        border.width: 1
        border.color: themeVM.outline
    }

    signal colorAccepted(string hex, int alpha)

    // 0 = no alpha, 1 = opacity 0..255, 2 = ASS transparency (&HAA, 00 opaque).
    property int alphaMode: 1
    readonly property bool alphaEnabled: alphaMode !== 0
    property string initialHex: "#FFFFFF"
    property int initialOpacity: 255

    property int red: 255
    property int green: 255
    property int blue: 255
    property int hue: 0
    property int saturation: 0
    property int hsvValue: 255
    property int alphaValue: 255
    property bool syncing: false
    property var callback: null

    readonly property string currentHex: colorPickerVM.hexForRgb(red, green, blue)
    readonly property string initialDisplayHex: colorPickerVM.normalizeHex(initialHex)

    function pad2(value) {
        const text = Math.max(0, Math.min(255, Math.round(value))).toString(16)
        return text.length < 2 ? "0" + text : text
    }

    function assColorText() {
        const transparency = 255 - alphaValue
        return "&H" + pad2(transparency) + pad2(blue) + pad2(green) + pad2(red) + "&"
    }

    function refreshSpins() {
        redSpin.value = red
        greenSpin.value = green
        blueSpin.value = blue
        hueSpin.value = hue
        satSpin.value = saturation
        valueSpin.value = hsvValue
        alphaSpin.value = alphaMode === 2 ? (255 - alphaValue) : alphaValue
        if (!hexField.activeFocus)
            hexField.text = currentHex
        alphaPreview.text = alphaMode === 2 ? assColorText() : "A " + alphaValue
    }

    function requestRepaints() {
        svCanvas.requestPaint()
        hueCanvas.requestPaint()
        alphaCanvas.requestPaint()
    }

    function applyHsvToRgb() {
        const hex = colorPickerVM.hsvToHex(hue, saturation, hsvValue)
        const components = colorPickerVM.rgbComponents(hex)
        red = components.red
        green = components.green
        blue = components.blue
        refreshSpins()
        requestRepaints()
    }

    function setRgb(r, g, b) {
        if (syncing)
            return
        syncing = true
        red = Math.max(0, Math.min(255, r))
        green = Math.max(0, Math.min(255, g))
        blue = Math.max(0, Math.min(255, b))
        const hsv = colorPickerVM.rgbToHsv(red, green, blue)
        hue = hsv.hue
        saturation = hsv.saturation
        hsvValue = hsv.value
        syncing = false
        refreshSpins()
        requestRepaints()
    }

    function setHsv(h, s, v) {
        if (syncing)
            return
        syncing = true
        hue = Math.max(0, Math.min(359, h))
        saturation = Math.max(0, Math.min(255, s))
        hsvValue = Math.max(0, Math.min(255, v))
        syncing = false
        applyHsvToRgb()
    }

    function setHex(hex) {
        const normalized = colorPickerVM.normalizeHex(hex)
        if (normalized.length === 0)
            return false
        const components = colorPickerVM.rgbComponents(normalized)
        setRgb(components.red, components.green, components.blue)
        hexField.text = currentHex
        return true
    }

    function setRgbComponent(which, value) {
        if (which === 0)
            setRgb(value, green, blue)
        else if (which === 1)
            setRgb(red, value, blue)
        else
            setRgb(red, green, value)
    }

    function setHsvComponent(which, value) {
        if (which === 0)
            setHsv(value, saturation, hsvValue)
        else if (which === 1)
            setHsv(hue, value, hsvValue)
        else
            setHsv(hue, saturation, value)
    }

    function setOpacityFromSpin(value) {
        alphaValue = alphaMode === 2 ? (255 - Math.max(0, Math.min(255, value)))
                                  : Math.max(0, Math.min(255, value))
        refreshSpins()
        requestRepaints()
    }

    /// u,v are 0..1 positions inside the SV square.
    function chooseSv(u, v) {
        saturation = Math.round(Math.max(0, Math.min(1, u)) * 255)
        hsvValue = Math.round((1 - Math.max(0, Math.min(1, v))) * 255)
        applyHsvToRgb()
    }

    /// y is a 0..1 position inside the hue bar (top = 0, bottom = 359).
    function chooseHue(y) {
        hue = Math.round(Math.max(0, Math.min(1, y)) * 359)
        applyHsvToRgb()
    }

    /// y is a 0..1 position inside the alpha slider (top = opaque).
    /// u is a 0..1 position inside the horizontal alpha slider (left = opaque).
    function chooseAlpha(u) {
        const clamped = Math.max(0, Math.min(1, u))
        alphaValue = alphaMode === 2 ? 255 - Math.round(clamped * 255)
                                  : Math.round((1 - clamped) * 255)
        refreshSpins()
        requestRepaints()
    }

    function openForColor(hex, mode, alpha, resultCallback) {
        alphaMode = mode
        initialHex = colorPickerVM.normalizeHex(hex)
        if (initialHex.length === 0)
            initialHex = "#FFFFFF"
        initialOpacity = Math.max(0, Math.min(255, alpha))
        alphaValue = initialOpacity
        setHex(initialHex)
        alphaValue = initialOpacity
        callback = resultCallback
        refreshSpins()
        requestRepaints()
        open()
    }

    function confirm() {
        const hex = currentHex
        colorPickerVM.recordColor(hex)
        const result = callback
        callback = null
        if (result)
            result(hex, alphaValue)
        colorAccepted(hex, alphaValue)
        close()
    }

    function cancel() {
        callback = null
        close()
    }

    Shortcut {
        sequence: "Return"
        context: Qt.WindowShortcut
        enabled: root.visible
        onActivated: root.confirm()
    }

    contentItem: ColumnLayout {
        spacing: 8

        ScrollView {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: scroll.availableWidth
                spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 160

                Canvas {
                    id: svCanvas
                    objectName: "colorPickerSv"
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d")
                        const w = width
                        const h = height
                        ctx.fillStyle = Qt.hsva(root.hue / 359.0, 1.0, 1.0, 1.0)
                        ctx.fillRect(0, 0, w, h)
                        const white = ctx.createLinearGradient(0, 0, w, 0)
                        white.addColorStop(0, "rgba(255,255,255,1)")
                        white.addColorStop(1, "rgba(255,255,255,0)")
                        ctx.fillStyle = white
                        ctx.fillRect(0, 0, w, h)
                        const black = ctx.createLinearGradient(0, 0, 0, h)
                        black.addColorStop(0, "rgba(0,0,0,0)")
                        black.addColorStop(1, "rgba(0,0,0,1)")
                        ctx.fillStyle = black
                        ctx.fillRect(0, 0, w, h)
                        const cx = root.saturation / 255.0 * w
                        const cy = (1.0 - root.hsvValue / 255.0) * h
                        ctx.beginPath()
                        ctx.arc(cx, cy, 6, 0, Math.PI * 2)
                        ctx.lineWidth = 2
                        ctx.strokeStyle = "#FFFFFFFF"
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.arc(cx, cy, 7, 0, Math.PI * 2)
                        ctx.lineWidth = 1
                        ctx.strokeStyle = "#FF000000"
                        ctx.stroke()
                    }
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.CrossCursor
                    onPressed: mouse => root.chooseSv(mouse.x / width, mouse.y / height)
                    onPositionChanged: mouse => {
                        if (pressed)
                            root.chooseSv(mouse.x / width, mouse.y / height)
                    }
                }

                Connections {
                    target: root
                    function onHueChanged() { svCanvas.requestPaint() }
                    function onSaturationChanged() { svCanvas.requestPaint() }
                    function onHsvValueChanged() { svCanvas.requestPaint() }
                }
            }

            Item {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 160

                Canvas {
                    id: hueCanvas
                    objectName: "colorPickerHueBar"
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d")
                        const gradient = ctx.createLinearGradient(0, 0, 0, height)
                        gradient.addColorStop(0.0, "#FF0000")
                        gradient.addColorStop(1.0 / 6.0, "#FFFF00")
                        gradient.addColorStop(2.0 / 6.0, "#00FF00")
                        gradient.addColorStop(3.0 / 6.0, "#00FFFF")
                        gradient.addColorStop(4.0 / 6.0, "#0000FF")
                        gradient.addColorStop(5.0 / 6.0, "#FF00FF")
                        gradient.addColorStop(1.0, "#FF0000")
                        ctx.fillStyle = gradient
                        ctx.fillRect(0, 0, width, height)
                        const y = root.hue / 359.0 * height
                        ctx.beginPath()
                        ctx.moveTo(0, y)
                        ctx.lineTo(width, y)
                        ctx.lineWidth = 3
                        ctx.strokeStyle = "#FFFFFFFF"
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.moveTo(0, y)
                        ctx.lineTo(width, y)
                        ctx.lineWidth = 1
                        ctx.strokeStyle = "#FF000000"
                        ctx.stroke()
                    }
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.SizeVerCursor
                    onPressed: mouse => root.chooseHue(mouse.y / height)
                    onPositionChanged: mouse => {
                        if (pressed)
                            root.chooseHue(mouse.y / height)
                    }
                }

                Connections {
                    target: root
                    function onHueChanged() { hueCanvas.requestPaint() }
                }
            }
        }

        // Alpha slider (hidden when the caller wants an opaque colour).
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            visible: root.alphaEnabled

            Label {
                text: root.alphaMode === 2 ? i18n.t("ASS transparency") : i18n.t("Alpha")
                color: themeVM.onSurfaceVariant
                font.pixelSize: 12
                Layout.preferredWidth: 130
            }

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 24

                Canvas {
                    id: alphaChecker
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d")
                        const cell = 6
                        for (let y = 0; y < height; y += cell) {
                            for (let x = 0; x < width; x += cell) {
                                ctx.fillStyle = ((x / cell + y / cell) % 2 === 0)
                                        ? "#FFB0B0B0" : "#FFE0E0E0"
                                ctx.fillRect(x, y, cell, cell)
                            }
                        }
                    }
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                }

                Canvas {
                    id: alphaCanvas
                    objectName: "colorPickerAlphaBar"
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d")
                        const gradient = ctx.createLinearGradient(0, 0, width, 0)
                        gradient.addColorStop(0, "rgba(" + root.red + "," + root.green + ","
                                             + root.blue + ",1)")
                        gradient.addColorStop(1, "rgba(" + root.red + "," + root.green + ","
                                             + root.blue + ",0)")
                        ctx.fillStyle = gradient
                        ctx.fillRect(0, 0, width, height)
                        const x = (1.0 - root.alphaValue / 255.0) * width
                        ctx.beginPath()
                        ctx.moveTo(x, 0)
                        ctx.lineTo(x, height)
                        ctx.lineWidth = 3
                        ctx.strokeStyle = "#FFFFFFFF"
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.moveTo(x, 0)
                        ctx.lineTo(x, height)
                        ctx.lineWidth = 1
                        ctx.strokeStyle = "#FF000000"
                        ctx.stroke()
                    }
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.SizeHorCursor
                    onPressed: mouse => root.chooseAlpha(mouse.x / width)
                    onPositionChanged: mouse => {
                        if (pressed)
                            root.chooseAlpha(mouse.x / width)
                    }
                }

                Connections {
                    target: root
                    function onOpacityChanged() { alphaCanvas.requestPaint() }
                    function onRedChanged() { alphaCanvas.requestPaint() }
                    function onGreenChanged() { alphaCanvas.requestPaint() }
                    function onBlueChanged() { alphaCanvas.requestPaint() }
                }
            }

            SpinBox {
                id: alphaSpin
                objectName: "colorPickerAlpha"
                Layout.preferredWidth: 96
                implicitHeight: themeVM.controlHeight
                from: 0
                to: 255
                editable: true
                onValueModified: root.setOpacityFromSpin(value)
            }
        }

        // Old / new comparison.
        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Label {
                text: i18n.t("Old")
                color: themeVM.onSurfaceVariant
                font.pixelSize: 11
            }
            Rectangle {
                Layout.preferredWidth: 52
                Layout.preferredHeight: 24
                radius: themeVM.radiusSmall
                color: root.initialDisplayHex
                border.width: 1
                border.color: themeVM.outline
            }
            Label {
                text: i18n.t("New")
                color: themeVM.onSurfaceVariant
                font.pixelSize: 11
            }
            Rectangle {
                objectName: "colorPickerNewSwatch"
                Layout.preferredWidth: 52
                Layout.preferredHeight: 24
                radius: themeVM.radiusSmall
                color: root.currentHex
                border.width: 1
                border.color: themeVM.outline
            }
            Label {
                id: alphaPreview
                Layout.fillWidth: true
                text: root.alphaMode === 2 ? root.assColorText() : "A " + root.alphaValue
                color: themeVM.onSurfaceVariant
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }

        // RGB inputs.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label { text: "R"; color: themeVM.onSurfaceVariant; font.pixelSize: 11 }
            SpinBox {
                id: redSpin
                objectName: "colorPickerRed"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                from: 0; to: 255
                editable: true
                onValueModified: root.setRgb(value, root.green, root.blue)
            }
            Label { text: "G"; color: themeVM.onSurfaceVariant; font.pixelSize: 11 }
            SpinBox {
                id: greenSpin
                objectName: "colorPickerGreen"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                from: 0; to: 255
                editable: true
                onValueModified: root.setRgb(root.red, value, root.blue)
            }
            Label { text: "B"; color: themeVM.onSurfaceVariant; font.pixelSize: 11 }
            SpinBox {
                id: blueSpin
                objectName: "colorPickerBlue"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                from: 0; to: 255
                editable: true
                onValueModified: root.setRgb(root.red, root.green, value)
            }
        }

        // HSV inputs.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label { text: "H"; color: themeVM.onSurfaceVariant; font.pixelSize: 11 }
            SpinBox {
                id: hueSpin
                objectName: "colorPickerHue"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                from: 0; to: 359
                editable: true
                onValueModified: root.setHsv(value, root.saturation, root.hsvValue)
            }
            Label { text: "S"; color: themeVM.onSurfaceVariant; font.pixelSize: 11 }
            SpinBox {
                id: satSpin
                objectName: "colorPickerSat"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                from: 0; to: 255
                editable: true
                onValueModified: root.setHsv(root.hue, value, root.hsvValue)
            }
            Label { text: "V"; color: themeVM.onSurfaceVariant; font.pixelSize: 11 }
            SpinBox {
                id: valueSpin
                objectName: "colorPickerVal"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                from: 0; to: 255
                editable: true
                onValueModified: root.setHsv(root.hue, root.saturation, value)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label { text: i18n.t("Hex"); color: themeVM.onSurfaceVariant; font.pixelSize: 12 }
            TextField {
                id: hexField
                objectName: "colorPickerHex"
                Layout.preferredWidth: 130
                implicitHeight: themeVM.controlHeight
                font.family: "Consolas"
                font.pixelSize: 12
                maximumLength: 7
                selectByMouse: true
                validator: RegularExpressionValidator { regularExpression: /#[0-9a-fA-F]{6}/ }
                onTextEdited: {
                    if (colorPickerVM.isValidHex(text))
                        root.setHex(text)
                }
                onEditingFinished: text = root.currentHex
            }
            Item { Layout.fillWidth: true }
        }

        Label {
            text: i18n.t("Recent colors")
            color: themeVM.onSurfaceVariant
            font.pixelSize: 11
        }

        Flow {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: colorPickerVM.recentColors
                delegate: Rectangle {
                    required property string modelData
                    width: 24
                    height: 24
                    radius: themeVM.radiusSmall
                    color: modelData
                    border.width: 1
                    border.color: themeVM.outlineVariant
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.setHex(modelData)
                    }
                }
            }
        }

            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: themeVM.outlineVariant
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            ToolDialogButton {
                objectName: "colorPickerOkButton"
                text: i18n.t("OK")
                primary: true
                onClicked: root.confirm()
            }
            ToolDialogButton {
                objectName: "colorPickerCancelButton"
                text: i18n.t("Cancel")
                onClicked: root.cancel()
            }
        }
    }
}
