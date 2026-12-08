import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs as Native

// The catalog and script lists share a style editor.
Window {
    id: stylesWindow
    objectName: "automationStylesWindow"
    width: 1080
    height: 650
    minimumWidth: 980
    minimumHeight: 540
    title: i18n.t("Styles Manager")
    color: themeVM.surface

    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.background: themeVM.surfaceContainer
    Material.foreground: themeVM.onSurface

    readonly property int fieldHeight: themeVM.controlHeight
    readonly property var alignmentNames: [
        i18n.t("Top left"), i18n.t("Top center"), i18n.t("Top right"),
        i18n.t("Middle left"), i18n.t("Middle center"), i18n.t("Middle right"),
        i18n.t("Bottom left"), i18n.t("Bottom center"), i18n.t("Bottom right")
    ]

    // True while loadStyleForm() is assigning fields. Without it the controls'
    // initial values (SpinBox starts at `from`) fire their change handlers and
    // overwrite the style before the form is ever populated.
    property bool loadingForm: true

    function safeColor(value) {
        return /^#[0-9a-fA-F]{6}$/.test(value) ? value : "#000000"
    }

    // 0 primary, 1 secondary, 2 outline, 3 shadow. The picker returns the
    // colour and opacity together and StylesViewModel applies both in one
    // commit, so choosing a colour is a single undo step.
    function pickStyleColor(which) {
        let hex = "#FFFFFF"
        let alpha = 255
        if (which === 0) {
            hex = stylesVM.primaryColor
            alpha = stylesVM.primaryAlpha
        } else if (which === 1) {
            hex = stylesVM.secondaryColor
            alpha = stylesVM.secondaryAlpha
        } else if (which === 2) {
            hex = stylesVM.outlineColor
            alpha = stylesVM.outlineAlpha
        } else {
            hex = stylesVM.shadowColor
            alpha = stylesVM.shadowAlpha
        }
        styleColorPicker.openForColor(hex, 1, alpha, function(chosenHex, chosenAlpha) {
            stylesVM.setStyleColor(which, chosenHex, chosenAlpha)
            stylesWindow.loadStyleForm()
        })
    }

    ColorPickerDialog {
        id: styleColorPicker
    }

    function formatDecimal(value, maxDecimals) {
        return Number(Number(value).toFixed(maxDecimals)).toString()
    }

    function encodingIndexForCode(code) {
        const options = stylesVM.encodingOptions
        for (let i = 0; i < options.length; ++i) {
            if (options[i].code === code)
                return i
        }
        return 2
    }

    function loadStyleForm() {
        if (!stylesVM.editing && stylesVM.currentIndex < 0)
            return

        loadingForm = true
        nameField.text = stylesVM.name
        fontField.showFamily()
        fontSizeSpin.value = Math.round(stylesVM.fontSize)
        boldCheck.checked = stylesVM.bold
        italicCheck.checked = stylesVM.italic
        underlineCheck.checked = stylesVM.underline
        strikeoutCheck.checked = stylesVM.strikeout

        primaryHex.text = stylesVM.primaryColor
        primaryAlphaSpin.value = stylesVM.primaryAlpha
        secondaryHex.text = stylesVM.secondaryColor
        secondaryAlphaSpin.value = stylesVM.secondaryAlpha
        outlineHex.text = stylesVM.outlineColor
        outlineAlphaSpin.value = stylesVM.outlineAlpha
        shadowHex.text = stylesVM.shadowColor
        shadowAlphaSpin.value = stylesVM.shadowAlpha

        borderCombo.currentIndex = stylesVM.borderStyle === 3 ? 1 : 0
        outlineSpin.value = Math.round(stylesVM.outlineWidth)
        shadowSpin.value = Math.round(stylesVM.shadowDepth)
        marginLSpin.value = stylesVM.marginL
        marginRSpin.value = stylesVM.marginR
        marginVSpin.value = stylesVM.marginV
        scaleXField.text = formatDecimal(stylesVM.scaleX, 2)
        scaleYField.text = formatDecimal(stylesVM.scaleY, 2)
        angleField.text = formatDecimal(stylesVM.angle, 2)
        spacingField.text = formatDecimal(stylesVM.spacing, 3)
        encodingCombo.currentIndex = encodingIndexForCode(stylesVM.encoding)
        loadingForm = false
    }

    Shortcut {
        sequence: StandardKey.Cancel
        context: Qt.WindowShortcut
        enabled: !catalogNameDialog.visible && !deleteDialog.visible && !conflictDialog.visible
                 && !chooseImport.visible && !importFile.visible
        onActivated: {
            if (stylesVM.editing) stylesVM.cancelEdit()
            else stylesWindow.close()
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        ColumnLayout {
            Layout.preferredWidth: 486
            Layout.minimumWidth: 446
            Layout.fillHeight: true
            spacing: 10

            RowLayout {
                Layout.fillWidth: true
                Label { text: i18n.t("Catalog"); color: themeVM.onSurface; font.bold: true }
                ComboBox {
                    id: catalogCombo
                    objectName: "styleCatalogCombo"
                    Layout.fillWidth: true
                    model: stylesVM.catalogs
                    currentIndex: stylesVM.catalogs.indexOf(stylesVM.catalog)
                    Accessible.name: i18n.t("Catalog")
                    enabled: !stylesVM.editing
                    onActivated: stylesVM.selectCatalog(currentText)
                }
                CompactIconButton {
                    text: i18n.t("New storage")
                    icon.source: "qrc:/icons/add.svg"
                    enabled: !stylesVM.editing
                    onClicked: {
                        catalogName.text = ""
                        stylesVM.clearError()
                        catalogNameDialog.open()
                    }
                }
                CompactIconButton {
                    text: i18n.t("Delete storage")
                    icon.source: "qrc:/icons/delete.svg"
                    enabled: !stylesVM.editing && stylesVM.catalogs.length > 1
                    onClicked: {
                        deleteDialog.isCatalog = true
                        deleteDialog.open()
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 10

                StylePane {
                    id: storagePane
                    storage: true
                    heading: i18n.t("Storage")
                    names: stylesVM.storageNames
                }
                StylePane {
                    id: scriptPane
                    storage: false
                    heading: i18n.t("Current Script")
                    names: stylesVM.styleNames
                }
            }

            Label {
                Layout.fillWidth: true
                text: i18n.t(stylesVM.lastError)
                color: themeVM.danger
                wrapMode: Text.Wrap
                visible: text.length > 0 && !catalogNameDialog.visible
            }
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: themeVM.outlineVariant
        }

        // ---- Right: form + preview --------------------------------------------
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    text: i18n.t("Style Editor")
                    color: themeVM.onSurface
                    font.bold: true
                }
                ToolDialogButton {
                    text: i18n.t("Cancel")
                    visible: stylesVM.editing
                    onClicked: stylesVM.cancelEdit()
                }
                ToolDialogButton {
                    objectName: "applyStyleEditButton"
                    text: i18n.t("Apply")
                    primary: true
                    visible: stylesVM.editing
                    onClicked: {
                        // Move focus out of the text fields before committing.
                        forceActiveFocus()
                        stylesVM.applyEdit()
                    }
                }
            }

            ScrollView {
                id: formScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                ColumnLayout {
                    width: formScroll.availableWidth
                    spacing: 6
                    enabled: stylesVM.editing || stylesVM.currentIndex >= 0

                    // Name + font -------------------------------------------------
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Name"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        TextField {
                            id: nameField
                            Layout.fillWidth: true
                            implicitHeight: stylesWindow.fieldHeight
                            font.pixelSize: 12
                            onEditingFinished: stylesVM.name = text
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Font"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        FontFamilyComboBox {
                            id: fontField
                            objectName: "stylesFontCombo"
                            editorObjectName: "stylesFontField"
                            Accessible.name: i18n.t("Font")
                            Layout.fillWidth: true
                            implicitHeight: stylesWindow.fieldHeight
                            font.pixelSize: 12
                            family: stylesVM.fontName
                            onFamilyCommitted: name => stylesVM.fontName = name
                        }
                        Label { text: i18n.t("Size"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: fontSizeSpin
                            objectName: "stylesFontSizeSpin"
                            from: 1
                            to: 500
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 100
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && Math.round(stylesVM.fontSize) !== value)
                                    stylesVM.fontSize = value
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        CompactIconButton {
                            id: boldCheck
                            text: i18n.t("Bold")
                            icon.source: "qrc:/icons/format_bold.svg"
                            checkable: true
                            onToggled: if (!stylesWindow.loadingForm && stylesVM.bold !== checked) stylesVM.bold = checked
                        }
                        CompactIconButton {
                            id: italicCheck
                            text: i18n.t("Italic")
                            icon.source: "qrc:/icons/format_italic.svg"
                            checkable: true
                            onToggled: if (!stylesWindow.loadingForm && stylesVM.italic !== checked) stylesVM.italic = checked
                        }
                        CompactIconButton {
                            id: underlineCheck
                            text: i18n.t("Underline")
                            icon.source: "qrc:/icons/format_underlined.svg"
                            checkable: true
                            onToggled: if (!stylesWindow.loadingForm && stylesVM.underline !== checked) stylesVM.underline = checked
                        }
                        CompactIconButton {
                            id: strikeoutCheck
                            text: i18n.t("Strikeout")
                            icon.source: "qrc:/icons/format_strikethrough.svg"
                            checkable: true
                            onToggled: if (!stylesWindow.loadingForm && stylesVM.strikeout !== checked) stylesVM.strikeout = checked
                        }
                        Item { Layout.fillWidth: true }
                    }

                    // Colors ------------------------------------------------------
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Primary"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        Rectangle {
                            objectName: "stylePrimarySwatch"
                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 24
                            radius: themeVM.radiusSmall
                            border.color: themeVM.outline
                            color: stylesWindow.safeColor(primaryHex.text)
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: stylesWindow.pickStyleColor(0)
                            }
                        }
                        TextField {
                            id: primaryHex
                            Layout.preferredWidth: 100
                            implicitHeight: stylesWindow.fieldHeight
                            font.family: "Consolas"
                            font.pixelSize: 12
                            onEditingFinished: stylesVM.primaryColor = text
                        }
                        Label { text: "A"; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: primaryAlphaSpin
                            from: 0
                            to: 255
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 96
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && stylesVM.primaryAlpha !== value)
                                    stylesVM.primaryAlpha = value
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Secondary"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        Rectangle {
                            objectName: "styleSecondarySwatch"
                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 24
                            radius: themeVM.radiusSmall
                            border.color: themeVM.outline
                            color: stylesWindow.safeColor(secondaryHex.text)
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: stylesWindow.pickStyleColor(1)
                            }
                        }
                        TextField {
                            id: secondaryHex
                            Layout.preferredWidth: 100
                            implicitHeight: stylesWindow.fieldHeight
                            font.family: "Consolas"
                            font.pixelSize: 12
                            onEditingFinished: stylesVM.secondaryColor = text
                        }
                        Label { text: "A"; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: secondaryAlphaSpin
                            from: 0
                            to: 255
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 96
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && stylesVM.secondaryAlpha !== value)
                                    stylesVM.secondaryAlpha = value
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Outline"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        Rectangle {
                            objectName: "styleOutlineSwatch"
                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 24
                            radius: themeVM.radiusSmall
                            border.color: themeVM.outline
                            color: stylesWindow.safeColor(outlineHex.text)
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: stylesWindow.pickStyleColor(2)
                            }
                        }
                        TextField {
                            id: outlineHex
                            Layout.preferredWidth: 100
                            implicitHeight: stylesWindow.fieldHeight
                            font.family: "Consolas"
                            font.pixelSize: 12
                            onEditingFinished: stylesVM.outlineColor = text
                        }
                        Label { text: "A"; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: outlineAlphaSpin
                            from: 0
                            to: 255
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 96
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && stylesVM.outlineAlpha !== value)
                                    stylesVM.outlineAlpha = value
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Shadow"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        Rectangle {
                            objectName: "styleShadowSwatch"
                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 24
                            radius: themeVM.radiusSmall
                            border.color: themeVM.outline
                            color: stylesWindow.safeColor(shadowHex.text)
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: stylesWindow.pickStyleColor(3)
                            }
                        }
                        TextField {
                            id: shadowHex
                            Layout.preferredWidth: 100
                            implicitHeight: stylesWindow.fieldHeight
                            font.family: "Consolas"
                            font.pixelSize: 12
                            onEditingFinished: stylesVM.shadowColor = text
                        }
                        Label { text: "A"; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: shadowAlphaSpin
                            from: 0
                            to: 255
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 96
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && stylesVM.shadowAlpha !== value)
                                    stylesVM.shadowAlpha = value
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    // Alignment + outline/shadow/border ---------------------------
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        ColumnLayout {
                            spacing: 4

                            Label { text: i18n.t("Alignment"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }

                            GridLayout {
                                columns: 3
                                rowSpacing: 2
                                columnSpacing: 2

                                Repeater {
                                    // ASS uses numeric keypad positions: 7 is top left, 1 is bottom left.
                                    model: [7, 8, 9, 4, 5, 6, 1, 2, 3]

                                    delegate: Button {
                                        id: alignmentButton
                                        required property int index
                                        required property int modelData
                                        readonly property bool selected: stylesVM.alignment === modelData
                                        readonly property string positionName: stylesWindow.alignmentNames[index]
                                        implicitWidth: 34
                                        implicitHeight: 28
                                        padding: 0
                                        topInset: 0
                                        bottomInset: 0
                                        text: String(modelData)
                                        hoverEnabled: true
                                        Accessible.name: positionName
                                        Accessible.checkable: true
                                        Accessible.checked: selected
                                        ToolTip {
                                            visible: alignmentButton.hovered || alignmentButton.visualFocus
                                            text: alignmentButton.positionName
                                            delay: 400
                                        }
                                        contentItem: Label {
                                            text: alignmentButton.text
                                            font.pixelSize: 12
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                            color: alignmentButton.selected ? themeVM.onPrimaryContainer : themeVM.onSurface
                                        }
                                        background: Rectangle {
                                            radius: themeVM.radiusSmall
                                            border.width: alignmentButton.visualFocus ? 2 : 1
                                            border.color: alignmentButton.visualFocus ? themeVM.onSurface : themeVM.outline
                                            color: alignmentButton.selected ? themeVM.primaryContainer
                                                   : (alignmentButton.down || alignmentButton.hovered
                                                      ? themeVM.surfaceContainerHigh : themeVM.surfaceContainer)
                                        }
                                        onClicked: stylesVM.alignment = modelData
                                    }
                                }
                            }
                        }

                        GridLayout {
                            columns: 2
                            rowSpacing: 4
                            columnSpacing: 8

                            Label { text: i18n.t("Border"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                            ComboBox {
                                id: borderCombo
                                implicitWidth: 170
                                implicitHeight: stylesWindow.fieldHeight
                                font.pixelSize: 12
                                model: [i18n.t("Outline + Shadow"), i18n.t("Opaque Box")]
                                onActivated: stylesVM.borderStyle = currentIndex === 1 ? 3 : 1
                            }

                            Label { text: i18n.t("Outline width"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                            SpinBox {
                                id: outlineSpin
                                from: 0
                                to: 50
                                editable: true
                                implicitHeight: stylesWindow.fieldHeight
                                implicitWidth: 96
                                font.pixelSize: 12
                                onValueChanged: {
                                    if (!stylesWindow.loadingForm && Math.round(stylesVM.outlineWidth) !== value)
                                        stylesVM.outlineWidth = value
                                }
                            }

                            Label { text: i18n.t("Shadow depth"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                            SpinBox {
                                id: shadowSpin
                                from: 0
                                to: 50
                                editable: true
                                implicitHeight: stylesWindow.fieldHeight
                                implicitWidth: 96
                                font.pixelSize: 12
                                onValueChanged: {
                                    if (!stylesWindow.loadingForm && Math.round(stylesVM.shadowDepth) !== value)
                                        stylesVM.shadowDepth = value
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }

                    // Margins -----------------------------------------------------
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Margins"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }

                        Label { text: i18n.t("L"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: marginLSpin
                            from: 0
                            to: 10000
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 96
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && stylesVM.marginL !== value)
                                    stylesVM.marginL = value
                            }
                        }
                        Label { text: i18n.t("R"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: marginRSpin
                            from: 0
                            to: 10000
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 96
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && stylesVM.marginR !== value)
                                    stylesVM.marginR = value
                            }
                        }
                        Label { text: i18n.t("V"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        SpinBox {
                            id: marginVSpin
                            from: 0
                            to: 10000
                            editable: true
                            implicitHeight: stylesWindow.fieldHeight
                            implicitWidth: 96
                            font.pixelSize: 12
                            onValueChanged: {
                                if (!stylesWindow.loadingForm && stylesVM.marginV !== value)
                                    stylesVM.marginV = value
                            }
                        }
                        Item { Layout.fillWidth: true }
                    }

                    // Scale / Rotation / Spacing ---------------------------------
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 4
                        rowSpacing: 6
                        columnSpacing: 6

                        Label { text: i18n.t("Scale X%"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        TextField {
                            id: scaleXField
                            objectName: "styleScaleXField"
                            Layout.fillWidth: true
                            implicitHeight: stylesWindow.fieldHeight
                            font.pixelSize: 12
                            validator: DoubleValidator { bottom: 0; top: 10000; decimals: 2; notation: DoubleValidator.StandardNotation; locale: "C" }
                            onEditingFinished: {
                                if (stylesWindow.loadingForm)
                                    return
                                const parsed = Number(text.trim())
                                if (isFinite(parsed))
                                    stylesVM.scaleX = parsed
                            }
                        }

                        Label { text: i18n.t("Scale Y%"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        TextField {
                            id: scaleYField
                            objectName: "styleScaleYField"
                            Layout.fillWidth: true
                            implicitHeight: stylesWindow.fieldHeight
                            font.pixelSize: 12
                            validator: DoubleValidator { bottom: 0; top: 10000; decimals: 2; notation: DoubleValidator.StandardNotation; locale: "C" }
                            onEditingFinished: {
                                if (stylesWindow.loadingForm)
                                    return
                                const parsed = Number(text.trim())
                                if (isFinite(parsed))
                                    stylesVM.scaleY = parsed
                            }
                        }

                        Label { text: i18n.t("Rotation"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        TextField {
                            id: angleField
                            objectName: "styleAngleField"
                            Layout.fillWidth: true
                            implicitHeight: stylesWindow.fieldHeight
                            font.pixelSize: 12
                            validator: DoubleValidator { bottom: -360; top: 360; decimals: 2; notation: DoubleValidator.StandardNotation; locale: "C" }
                            onEditingFinished: {
                                if (stylesWindow.loadingForm)
                                    return
                                const parsed = Number(text.trim())
                                if (isFinite(parsed))
                                    stylesVM.angle = parsed
                            }
                        }

                        Label { text: i18n.t("Spacing"); font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        TextField {
                            id: spacingField
                            objectName: "styleSpacingField"
                            Layout.fillWidth: true
                            implicitHeight: stylesWindow.fieldHeight
                            font.pixelSize: 12
                            validator: DoubleValidator { bottom: 0; top: 1000; decimals: 3; notation: DoubleValidator.StandardNotation; locale: "C" }
                            onEditingFinished: {
                                if (stylesWindow.loadingForm)
                                    return
                                const parsed = Number(text.trim())
                                if (isFinite(parsed))
                                    stylesVM.spacing = parsed
                            }
                        }
                    }

                    // Encoding ----------------------------------------------------
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Label { text: i18n.t("Encoding"); Layout.preferredWidth: 74; font.pixelSize: 11; color: themeVM.onSurfaceVariant }
                        ComboBox {
                            id: encodingCombo
                            objectName: "styleEncodingCombo"
                            Layout.fillWidth: true
                            implicitHeight: stylesWindow.fieldHeight
                            font.pixelSize: 12
                            model: stylesVM.encodingOptions.map(function(e) { return e.code + " - " + i18n.t(e.label) })
                            onModelChanged: currentIndex = stylesWindow.encodingIndexForCode(stylesVM.encoding)
                            onActivated: {
                                if (!stylesWindow.loadingForm && currentIndex >= 0 && currentIndex < stylesVM.encodingOptions.length)
                                    stylesVM.encoding = stylesVM.encodingOptions[currentIndex].code
                            }
                        }
                    }
                }
            }

            // ---- Live preview ---------------------------------------------------
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 68
                radius: themeVM.radiusCard
                color: themeVM.surfaceContainerLow
                border.color: themeVM.outlineVariant
                clip: true

                Text {
                    anchors.fill: parent
                    anchors.margins: 6
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: i18n.t("Preview Text")
                    font.family: stylesVM.fontName
                    font.pixelSize: Math.max(10, Math.min(48, stylesVM.fontSize / 2))
                    font.bold: stylesVM.bold
                    font.italic: stylesVM.italic
                    font.underline: stylesVM.underline
                    font.strikeout: stylesVM.strikeout
                    color: stylesWindow.safeColor(stylesVM.primaryColor)
                    style: Text.Outline
                    styleColor: stylesWindow.safeColor(stylesVM.outlineColor)
                }
            }
        }
    }

    component StylePane: ColumnLayout {
        id: pane
        required property bool storage
        required property string heading
        required property var names
        readonly property alias list: listing

        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.preferredWidth: 220
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: pane.heading
            color: themeVM.onSurface
            font.bold: true
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            border.color: themeVM.outlineVariant
            color: themeVM.surfaceContainerLow
            radius: themeVM.radiusCard

            StyleSelectionList {
                id: listing
                objectName: pane.storage ? "storageStyleList" : "scriptStyleList"
                anchors.fill: parent
                anchors.margins: 1
                Accessible.name: pane.heading
                model: pane.names
                enabled: !stylesVM.editing
                onModelChanged: resetSelection(pane.storage ? -1 : stylesVM.currentIndex)
                onRowChosen: row => { if (!pane.storage) stylesVM.currentIndex = row }
                onRowActivated: row => stylesVM.beginEdit(pane.storage, row)
            }
        }

        RowLayout {
            spacing: 2
            CompactIconButton {
                text: i18n.t("New style")
                icon.source: "qrc:/icons/add.svg"
                enabled: !stylesVM.editing && (!pane.storage || stylesVM.catalog.length > 0)
                onClicked: stylesVM.beginEdit(pane.storage, -1)
            }
            CompactIconButton {
                text: i18n.t("Edit style")
                icon.source: "qrc:/icons/edit.svg"
                enabled: !stylesVM.editing && listing.selectedRows.length === 1
                onClicked: stylesVM.beginEdit(pane.storage, listing.selectedRows[0])
            }
            CompactIconButton {
                text: i18n.t("Copy style")
                icon.source: "qrc:/icons/content_copy.svg"
                enabled: !stylesVM.editing && listing.selectedRows.length === 1
                onClicked: stylesVM.beginEdit(pane.storage, listing.selectedRows[0], true)
            }
            CompactIconButton {
                text: i18n.t("Delete style")
                icon.source: "qrc:/icons/delete.svg"
                enabled: !stylesVM.editing && listing.selectedRows.length > 0
                         && (pane.storage || listing.selectedRows.length < listing.count)
                onClicked: {
                    deleteDialog.isCatalog = false
                    deleteDialog.fromStorage = pane.storage
                    deleteDialog.rows = listing.selectedRows.slice()
                    deleteDialog.open()
                }
            }
            ToolDialogButton {
                text: i18n.t("Sort")
                enabled: !stylesVM.editing && listing.count > 1
                onClicked: stylesVM.sortStyles(pane.storage)
            }
        }

        ToolDialogButton {
            objectName: pane.storage ? "copyToCurrentScript" : "copyToStorage"
            Layout.fillWidth: true
            text: pane.storage ? i18n.t("Copy to current script") : i18n.t("Copy to storage")
            enabled: !stylesVM.editing && listing.selectedRows.length > 0
            onClicked: stylesVM.copyStyles(pane.storage, listing.selectedRows)
        }

        ToolDialogButton {
            id: importButton
            Layout.fillWidth: true
            text: i18n.t("Import styles...")
            visible: !pane.storage
            enabled: !stylesVM.editing
            onClicked: importFile.open()
        }
        Item { Layout.preferredHeight: importButton.implicitHeight; visible: pane.storage }
    }

    ThemedDialog {
        id: catalogNameDialog
        objectName: "newStyleCatalogDialog"
        anchors.centerIn: Overlay.overlay
        width: 360
        modal: true
        title: i18n.t("New storage")
        onOpened: catalogName.forceActiveFocus()
        onClosed: stylesVM.clearError()

        contentItem: ColumnLayout {
            TextField {
                id: catalogName
                Layout.fillWidth: true
                placeholderText: i18n.t("New storage name:")
                Accessible.name: placeholderText
                onAccepted: if (stylesVM.createCatalog(text)) catalogNameDialog.close()
            }
            Label {
                Layout.fillWidth: true
                text: i18n.t(stylesVM.lastError)
                color: themeVM.danger
                wrapMode: Text.Wrap
                visible: text.length > 0
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ToolDialogButton { text: i18n.t("Cancel"); onClicked: catalogNameDialog.close() }
                ToolDialogButton {
                    text: i18n.t("New")
                    primary: true
                    onClicked: if (stylesVM.createCatalog(catalogName.text)) catalogNameDialog.close()
                }
            }
        }
    }

    ThemedDialog {
        id: deleteDialog
        objectName: "deleteStylesDialog"
        property bool isCatalog: false
        property bool fromStorage: false
        property var rows: []
        anchors.centerIn: Overlay.overlay
        width: 360
        modal: true
        title: i18n.t("Confirm delete")
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: themeVM.onSurface
                text: deleteDialog.isCatalog
                      ? i18n.t("Delete storage \u201c%1\u201d?").arg(stylesVM.catalog)
                      : i18n.t("Delete the selected styles?")
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ToolDialogButton { text: i18n.t("Cancel"); onClicked: deleteDialog.close() }
                ToolDialogButton {
                    text: i18n.t("Delete")
                    primary: true
                    onClicked: {
                        if (deleteDialog.isCatalog) stylesVM.deleteCatalog()
                        else stylesVM.deleteStyles(deleteDialog.fromStorage, deleteDialog.rows)
                        deleteDialog.close()
                    }
                }
            }
        }
    }

    ThemedDialog {
        id: conflictDialog
        objectName: "styleConflictDialog"
        anchors.centerIn: Overlay.overlay
        width: 390
        modal: true
        title: i18n.t("Style name collision")
        closePolicy: Popup.NoAutoClose
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: themeVM.onSurface
                text: i18n.t("A style named \u201c%1\u201d already exists. Overwrite it?").arg(stylesVM.conflictName)
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ToolDialogButton { text: i18n.t("Cancel"); onClicked: stylesVM.cancelTransfer() }
                ToolDialogButton { text: i18n.t("Skip"); onClicked: stylesVM.resolveConflict(false) }
                ToolDialogButton { text: i18n.t("Overwrite"); primary: true; onClicked: stylesVM.resolveConflict(true) }
            }
        }
    }

    function openImportSelection(file) {
        if (!stylesVM.prepareImport(file))
            return
        importList.resetSelection(-1)
        chooseImport.open()
        importList.forceActiveFocus()
    }

    Native.FileDialog {
        id: importFile
        title: i18n.t("Open subtitle file")
        nameFilters: [i18n.t("Subtitle files") + " (*.ass *.ssa *.srt)"]
        onAccepted: stylesWindow.openImportSelection(selectedFile)
    }

    ThemedDialog {
        id: chooseImport
        objectName: "styleImportSelectionDialog"
        anchors.centerIn: Overlay.overlay
        width: 400
        height: 370
        modal: true
        title: i18n.t("Choose styles to import:")
        contentItem: ColumnLayout {
            StyleSelectionList {
                id: importList
                objectName: "styleImportList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: stylesVM.importNames
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                ToolDialogButton { text: i18n.t("Cancel"); onClicked: chooseImport.close() }
                ToolDialogButton {
                    objectName: "confirmStyleImportButton"
                    text: i18n.t("Import")
                    primary: true
                    enabled: importList.selectedRows.length > 0
                    onClicked: {
                        const selected = importList.selectedRows.slice()
                        chooseImport.close()
                        stylesVM.importStyles(selected)
                    }
                }
            }
        }
    }

    onVisibleChanged: {
        if (!visible) {
            stylesVM.cancelEdit()
            stylesVM.cancelTransfer()
        }
    }

    Connections {
        target: documentVM
        function onDocumentAboutToReload() {
            deleteDialog.close()
            chooseImport.close()
            if (importFile.visible) importFile.close()
        }
    }

    Connections {
        target: stylesVM
        function onReloadForm() { stylesWindow.loadStyleForm() }
        function onCurrentIndexChanged() {
            if (!scriptPane.list.selectedRows.includes(stylesVM.currentIndex)
                    && scriptPane.list.currentIndex !== stylesVM.currentIndex)
                scriptPane.list.resetSelection(stylesVM.currentIndex)
        }
        function onConflictChanged() {
            if (stylesVM.conflictName.length > 0) conflictDialog.open()
            else conflictDialog.close()
        }
    }

    Component.onCompleted: {
        loadStyleForm()
        scriptPane.list.resetSelection(stylesVM.currentIndex)
    }
}
