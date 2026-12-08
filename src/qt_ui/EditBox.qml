import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import Aegisub 1.0

// Edit box for the selected line: a compact metadata toolbar, a time/margin
// toolbar and the body text editor. Fields are filled by loadSelection()
// instead of being bound, so typing never fights a binding and external changes
// (undo, row switch) can be pushed in explicitly.
Rectangle {
    id: editBox
    objectName: "editBox"
    readonly property string hotkeyContext: "Subtitle Edit Box"
    color: themeVM.surfaceContainerLow
    radius: themeVM.radiusCard

    AssSyntaxHighlighter {
        objectName: "assSyntaxHighlighter"
        spellService: spellingVM
        templateLine: editBoxVM.spellTemplateLine
        underlineDrawingEndpoints: preferencesVM.underlineDrawingEndpoints
        colors: preferencesVM.syntaxColors
        target: preferencesVM.syntaxHighlighting ? textArea.textDocument : null
        primary: themeVM.primary
        darkMode: themeVM.darkMode
    }
    // The Show Original reference pane gets the same tag highlighting; it is
    // target-less while the pane is collapsed so no work happens in the
    // background.
    AssSyntaxHighlighter {
        objectName: "originalSyntaxHighlighter"
        underlineDrawingEndpoints: preferencesVM.underlineDrawingEndpoints
        colors: preferencesVM.syntaxColors
        target: editBoxVM.showOriginal && preferencesVM.syntaxHighlighting
                ? originalArea.textDocument : null
        primary: themeVM.primary
        darkMode: themeVM.darkMode
    }
    implicitHeight: 185

    property bool editorReady: false
    property int pendingFontSelStart: 0
    property int pendingFontSelEnd: 0
    readonly property bool fontDialogOpen: fontDialog.visible
    readonly property int fieldHeight: themeVM.controlHeight
    readonly property int labelSize: 11
    readonly property int marginWidth: 46
    readonly property bool compactFields: width < 940
    readonly property int timeFieldWidth: compactFields ? 88 : 104
    readonly property int timeFieldPadding: compactFields ? 4 : 8

    function openColorPickerForKind(kind) {
        if (gridModel.activeRow < 0)
            return
        const selStart = textArea.selectionStart
        const selEnd = textArea.selectionEnd
        const state = editBoxVM.formattingStateAt(selStart)
        const hex = state["color" + kind + "Hex"] || "#FFFFFF"
        const opacity = state["color" + kind + "Opacity"] !== undefined
            ? state["color" + kind + "Opacity"] : 255
        mainWindow.openColorPicker(hex, 2, opacity, function(newHex, newOpacity) {
            editBoxVM.setColorTag(kind, newHex, newOpacity, selStart, selEnd)
        })
    }

    function openFontPicker() {
        if (gridModel.activeRow < 0)
            return
        preferencesVM.refreshInstalledFontFamilies()
        pendingFontSelStart = textArea.selectionStart
        pendingFontSelEnd = textArea.selectionEnd
        const state = editBoxVM.formattingStateAt(pendingFontSelStart)
        fontDialogCombo.family = state.fontName || "Arial"
        fontDialogSizeSpin.value = Math.max(1, Math.min(500, Math.round(state.fontSize || 20)))
        fontDialog.open()
    }

    function marginText(value, mixed) {
        return mixed ? "" : String(value)
    }

    // Rewrites the time fields from the view model. While typing, only the
    // fields the caret is NOT in are refreshed (the view model normalizes what
    // it parses, which would move the caret); `force` is used for external
    // changes (undo/redo, row switch), where the stale text must go away even
    // if the field happens to have focus.
    function syncTimeFields(force) {
        if ((force || !startField.activeFocus) && startField.text !== editBoxVM.startTime)
            startField.text = editBoxVM.startTime
        if ((force || !endField.activeFocus) && endField.text !== editBoxVM.endTime)
            endField.text = editBoxVM.endTime
        if ((force || !durationField.activeFocus) && durationField.text !== editBoxVM.duration)
            durationField.text = editBoxVM.duration
    }

    function syncMarginFields(force) {
        const values = [
            [marginLField, editBoxVM.marginL, editBoxVM.marginLMixed],
            [marginRField, editBoxVM.marginR, editBoxVM.marginRMixed],
            [marginVField, editBoxVM.marginV, editBoxVM.marginVMixed]
        ]
        for (let i = 0; i < values.length; ++i) {
            const field = values[i][0]
            const text = marginText(values[i][1], values[i][2])
            if ((force || !field.activeFocus) && field.text !== text)
                field.text = text
        }
    }

    function syncFrameRadios() {
        timeModeRadio.checked = !editBoxVM.byFrame
        frameModeRadio.checked = editBoxVM.byFrame
    }

    function loadSelection() {
        // External change: every field is rewritten, including the focused one.
        syncTimeFields(true)
        syncMarginFields(true)
        syncFrameRadios()

        if (commentCheck.checked !== editBoxVM.comment)
            commentCheck.checked = editBoxVM.comment
        if (layerSpin.value !== editBoxVM.layer)
            layerSpin.value = editBoxVM.layer
        if (showOriginalCheck.checked !== editBoxVM.showOriginal)
            showOriginalCheck.checked = editBoxVM.showOriginal

        if (actorField.text !== (editBoxVM.actorMixed ? "" : editBoxVM.actor))
            actorField.text = editBoxVM.actorMixed ? "" : editBoxVM.actor
        if (effectField.text !== (editBoxVM.effectMixed ? "" : editBoxVM.effect))
            effectField.text = editBoxVM.effectMixed ? "" : editBoxVM.effect

        var styleIndex = editBoxVM.availableStyles.indexOf(editBoxVM.style)
        if (styleIndex >= 0 && styleCombo.currentIndex !== styleIndex)
            styleCombo.currentIndex = styleIndex

        if (textArea.text !== editBoxVM.text)
            textArea.text = editBoxVM.text

        editBoxVM.editorCursorPosition = textArea.cursorPosition
        editBoxVM.setEditorSelection(textArea.selectionStart, textArea.selectionEnd)
    }

    function commitMargin(margin, value) {
        if (value.length === 0)
            return
        const parsed = Number(value)
        if (!isFinite(parsed))
            return
        const clamped = Math.max(0, Math.min(9999, Math.round(parsed)))
        if (margin === 0) editBoxVM.marginL = clamped
        else if (margin === 1) editBoxVM.marginR = clamped
        else editBoxVM.marginV = clamped
    }

    function openSpellingMenu(position, point) {
        bodyMenu.hit = spellingVM.wordAt(textArea.text, position, editBoxVM.spellTemplateLine)
        bodyMenu.sourceText = textArea.text
        bodyMenu.sourceRow = gridModel.activeRow
        bodyMenu.popup(point.x, point.y)
    }

    Connections {
        target: spellCheckerVM
        function onHighlightRequested(start, end) { textArea.select(start, end) }
    }

    readonly property var calltip: {
        if (!editBoxVM.callTipsEnabled || !textArea.activeFocus)
            return ({ visible: false })
        editBoxVM.spellTemplateLine
        return editBoxVM.calltipAt(textArea.text, textArea.cursorPosition)
    }

    function escapeHtml(s) {
        return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    function formatCalltipHtml(tip) {
        if (!tip || !tip.visible || !tip.text) return ""
        const t = String(tip.text)
        const s = Math.max(0, Math.min(t.length, Number(tip.highlightStart || 0)))
        const e = Math.max(s, Math.min(t.length, Number(tip.highlightEnd || 0)))
        if (s >= e) return escapeHtml(t)
        return escapeHtml(t.substring(0, s))
            + "<b style='color:" + themeVM.primary + "'>" + escapeHtml(t.substring(s, e)) + "</b>"
            + escapeHtml(t.substring(e))
    }

    function handleTimeKeyPress(field, event, setter) {
        if (!editBoxVM.timeEditOverwrite || editBoxVM.byFrame) return
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return
        if (event.key === Qt.Key_Backspace) {
            field.cursorPosition = Math.max(0, field.cursorPosition - 1)
            event.accepted = true
            return
        }
        if (event.key === Qt.Key_Delete) {
            event.accepted = true
            return
        }
        const ch = event.text || ""
        if (ch === ":" || ch === ";" || ch === "." || ch === ",") {
            const pos = field.cursorPosition
            if (pos < field.text.length) {
                const cur = field.text[pos]
                if (cur === ":" || cur === "." || cur === ",")
                    field.cursorPosition = pos + 1
            }
            event.accepted = true
            return
        }
        if (ch.length === 1 && ch >= "0" && ch <= "9") {
            let pos = field.selectionStart !== field.selectionEnd ? field.selectionStart : field.cursorPosition
            if (pos >= field.text.length) {
                event.accepted = true
                return
            }
            const cur = field.text[pos]
            if (cur === ":" || cur === "." || cur === ",")
                ++pos
            if (pos >= field.text.length) {
                event.accepted = true
                return
            }
            const replaced = field.text.substring(0, pos) + ch + field.text.substring(pos + 1)
            const normalized = editBoxVM.normalizeTimeText(replaced)
            field.text = normalized
            setter(normalized)
            field.cursorPosition = Math.min(pos + 1, normalized.length)
            event.accepted = true
        }
    }

    // Shift+Enter: insert a literal ASS hard line break ("\N" in the file).
    function insertLineBreak() {
        const start = textArea.selectionStart
        const end = textArea.selectionEnd
        const marker = preferencesVM.optionValues["Subtitle/Edit Box/Soft Line Break"] ? "\\n" : "\\N"
        textArea.remove(start, end)
        textArea.insert(start, marker)
        textArea.cursorPosition = start + marker.length
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 4

        // ---- Row 1: metadata ------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            spacing: editBox.compactFields ? 4 : 6

            CheckBox {
                id: commentCheck
                objectName: "editBoxComment"
                text: i18n.t("Comment")
                font.pixelSize: 12
                implicitHeight: editBox.fieldHeight
                topPadding: 0
                bottomPadding: 0
                enabled: gridModel.activeRow >= 0
                // Lets Main.qml keep Delete/Insert/Ctrl+D away from text editing.
                property bool isEditBoxField: true
                onToggled: if (editBoxVM.comment !== checked) editBoxVM.comment = checked
            }

            Label {
                text: i18n.t("Layer")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            SpinBox {
                id: layerSpin
                objectName: "editBoxLayer"
                from: 0
                to: 9999
                editable: true
                implicitHeight: editBox.fieldHeight
                implicitWidth: editBox.compactFields ? 70 : 84
                font.pixelSize: 12
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                onValueChanged: if (editBoxVM.layer !== value) editBoxVM.layer = value
            }

            Label {
                text: i18n.t("Style")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            ComboBox {
                id: styleCombo
                objectName: "editBoxStyle"
                model: editBoxVM.availableStyles
                implicitHeight: editBox.fieldHeight
                implicitWidth: editBox.compactFields ? 96 : 118
                font.pixelSize: 12
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                onActivated: editBoxVM.style = currentText
            }

            // Opens the styles manager on this line's style (same action as the
            // wx "Edit" button next to the style combo).
            CompactIconButton {
                objectName: "editBoxEditStyleButton"
                implicitWidth: 28
                implicitHeight: 28
                icon.source: "qrc:/icons/edit.svg"
                icon.width: 16
                icon.height: 16
                actionDescription: i18n.t("Edit Style")
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                onClicked: editBoxVM.editActiveStyle()
            }

            Label {
                objectName: "editBoxStyleMixed"
                visible: editBoxVM.styleMixed
                text: "<multiple>"
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            Label {
                text: i18n.t("Actor")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            TextField {
                id: actorField
                objectName: "editBoxActor"
                Layout.preferredWidth: 92
                Layout.minimumWidth: 64
                implicitHeight: editBox.fieldHeight
                topInset: 0
                bottomInset: 0
                leftInset: 0
                rightInset: 0
                leftPadding: 8
                rightPadding: 8
                font.pixelSize: 12
                enabled: gridModel.activeRow >= 0
                placeholderText: editBoxVM.actorMixed ? "<multiple>" : ""
                property bool isEditBoxField: true
                onTextEdited: editBoxVM.actor = text
            }

            Label {
                text: i18n.t("Effect")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            TextField {
                id: effectField
                objectName: "editBoxEffect"
                Layout.fillWidth: true
                Layout.minimumWidth: 70
                implicitHeight: editBox.fieldHeight
                topInset: 0
                bottomInset: 0
                leftInset: 0
                rightInset: 0
                leftPadding: 8
                rightPadding: 8
                font.pixelSize: 12
                enabled: gridModel.activeRow >= 0
                placeholderText: editBoxVM.effectMixed ? "<multiple>" : ""
                property bool isEditBoxField: true
                onTextEdited: editBoxVM.effect = text
            }

            Label {
                text: gridModel.activeRow >= 0
                      ? "#" + (gridModel.activeRow + 1)
                      : i18n.t("No line selected")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            Label {
                text: textArea.text.length + " " + i18n.t("chars")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }
        }

        // ---- Row 2: times, frame mode, margins and Show Original ------------
        RowLayout {
            Layout.fillWidth: true
            spacing: editBox.compactFields ? 4 : 6

            Label {
                text: i18n.t("Start")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            TextField {
                id: startField
                objectName: "editBoxStartField"
                Layout.preferredWidth: editBox.timeFieldWidth
                implicitHeight: editBox.fieldHeight
                topInset: 0
                bottomInset: 0
                leftInset: 0
                rightInset: 0
                leftPadding: editBox.timeFieldPadding
                rightPadding: editBox.timeFieldPadding
                font.family: "Consolas"
                font.pixelSize: 13
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                Keys.onPressed: function(event) { editBox.handleTimeKeyPress(startField, event, function(v) { editBoxVM.startTime = v }) }
                onTextEdited: editBoxVM.startTime = text
                onEditingFinished: loadSelection()
            }

            Label {
                text: i18n.t("End")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            TextField {
                id: endField
                objectName: "editBoxEndField"
                Layout.preferredWidth: editBox.timeFieldWidth
                implicitHeight: editBox.fieldHeight
                topInset: 0
                bottomInset: 0
                leftInset: 0
                rightInset: 0
                leftPadding: editBox.timeFieldPadding
                rightPadding: editBox.timeFieldPadding
                font.family: "Consolas"
                font.pixelSize: 13
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                Keys.onPressed: function(event) { editBox.handleTimeKeyPress(endField, event, function(v) { editBoxVM.endTime = v }) }
                onTextEdited: editBoxVM.endTime = text
                onEditingFinished: loadSelection()
            }

            Label {
                text: i18n.t("Duration")
                font.pixelSize: editBox.labelSize
                color: themeVM.onSurfaceVariant
            }

            TextField {
                id: durationField
                objectName: "editBoxDurationField"
                Layout.preferredWidth: editBox.timeFieldWidth
                implicitHeight: editBox.fieldHeight
                topInset: 0
                bottomInset: 0
                leftInset: 0
                rightInset: 0
                leftPadding: editBox.timeFieldPadding
                rightPadding: editBox.timeFieldPadding
                font.family: "Consolas"
                font.pixelSize: 13
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                Keys.onPressed: function(event) { editBox.handleTimeKeyPress(durationField, event, function(v) { editBoxVM.duration = v }) }
                onTextEdited: editBoxVM.duration = text
                onEditingFinished: loadSelection()
            }

            // Compact Time / Frame radios. Frame is only selectable while the
            // effective timebase (video provider or external timecodes) exists.
            RadioButton {
                id: timeModeRadio
                objectName: "editBoxTimeMode"
                text: i18n.t("Time")
                font.pixelSize: 11
                spacing: 4
                leftPadding: 0
                rightPadding: 4
                topPadding: 0
                bottomPadding: 0
                implicitHeight: editBox.fieldHeight
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                onToggled: if (checked && editBoxVM.byFrame) editBoxVM.byFrame = false
            }

            RadioButton {
                id: frameModeRadio
                objectName: "editBoxFrameMode"
                text: i18n.t("Frame")
                font.pixelSize: 11
                spacing: 4
                leftPadding: 0
                rightPadding: 4
                topPadding: 0
                bottomPadding: 0
                implicitHeight: editBox.fieldHeight
                enabled: gridModel.activeRow >= 0 && editBoxVM.frameModeAvailable
                property bool isEditBoxField: true
                onToggled: if (checked && !editBoxVM.byFrame) editBoxVM.byFrame = true
            }

            RowLayout {
                spacing: 2
                Label {
                    text: "L"
                    font.pixelSize: editBox.labelSize
                    color: themeVM.onSurfaceVariant
                }
                TextField {
                    id: marginLField
                    objectName: "editBoxMarginL"
                    Layout.preferredWidth: editBox.marginWidth
                    Layout.minimumWidth: editBox.marginWidth
                    implicitHeight: editBox.fieldHeight
                    topInset: 0
                    bottomInset: 0
                    leftInset: 0
                    rightInset: 0
                    leftPadding: 2
                    rightPadding: 2
                    horizontalAlignment: TextInput.AlignHCenter
                    font.family: "Consolas"
                    font.pixelSize: 12
                    enabled: gridModel.activeRow >= 0
                    placeholderText: editBoxVM.marginLMixed ? "<multiple>" : ""
                    property bool isEditBoxField: true
                    onTextEdited: editBox.commitMargin(0, text)
                    onEditingFinished: loadSelection()
                }
            }

            RowLayout {
                spacing: 2
                Label {
                    text: "R"
                    font.pixelSize: editBox.labelSize
                    color: themeVM.onSurfaceVariant
                }
                TextField {
                    id: marginRField
                    objectName: "editBoxMarginR"
                    Layout.preferredWidth: editBox.marginWidth
                    Layout.minimumWidth: editBox.marginWidth
                    implicitHeight: editBox.fieldHeight
                    topInset: 0
                    bottomInset: 0
                    leftInset: 0
                    rightInset: 0
                    leftPadding: 2
                    rightPadding: 2
                    horizontalAlignment: TextInput.AlignHCenter
                    font.family: "Consolas"
                    font.pixelSize: 12
                    enabled: gridModel.activeRow >= 0
                    placeholderText: editBoxVM.marginRMixed ? "<multiple>" : ""
                    property bool isEditBoxField: true
                    onTextEdited: editBox.commitMargin(1, text)
                    onEditingFinished: loadSelection()
                }
            }

            RowLayout {
                spacing: 2
                Label {
                    text: "V"
                    font.pixelSize: editBox.labelSize
                    color: themeVM.onSurfaceVariant
                }
                TextField {
                    id: marginVField
                    objectName: "editBoxMarginV"
                    Layout.preferredWidth: editBox.marginWidth
                    Layout.minimumWidth: editBox.marginWidth
                    implicitHeight: editBox.fieldHeight
                    topInset: 0
                    bottomInset: 0
                    leftInset: 0
                    rightInset: 0
                    leftPadding: 2
                    rightPadding: 2
                    horizontalAlignment: TextInput.AlignHCenter
                    font.family: "Consolas"
                    font.pixelSize: 12
                    enabled: gridModel.activeRow >= 0
                    placeholderText: editBoxVM.marginVMixed ? "<multiple>" : ""
                    property bool isEditBoxField: true
                    onTextEdited: editBox.commitMargin(2, text)
                    onEditingFinished: loadSelection()
                }
            }

            CheckBox {
                id: showOriginalCheck
                objectName: "editBoxShowOriginal"
                text: i18n.t("Show Original")
                font.pixelSize: 12
                implicitHeight: editBox.fieldHeight
                topPadding: 0
                bottomPadding: 0
                leftPadding: 0
                rightPadding: 4
                enabled: gridModel.activeRow >= 0
                property bool isEditBoxField: true
                onToggled: if (editBoxVM.showOriginal !== checked)
                               editBoxVM.showOriginal = checked
            }

            Item { Layout.fillWidth: true }
        }

        // ---- Row 3: ASS formatting shortcuts + character counter ----------
        RowLayout {
            id: formattingBar
            objectName: "editBoxFormattingBar"
            Layout.fillWidth: true
            spacing: 4

            readonly property bool canFormat: gridModel.activeRow >= 0
            readonly property var fmtState: {
                editBoxVM.formattingRevision
                return editBoxVM.formattingStateAt(textArea.selectionStart)
            }

            component FormatColorButton: Button {
                id: cbtn
                property int colorKind: 0
                property string tagLabel: "1c"
                property string swatchHex: "#FFFFFF"
                property string commandId: ""
                property string helpLabel: ""
                property bool isEditBoxField: true
                flat: true
                focusPolicy: Qt.NoFocus
                implicitWidth: 40
                implicitHeight: 26
                padding: 0
                leftPadding: 4
                rightPadding: 4
                topPadding: 0
                bottomPadding: 0
                leftInset: 0
                rightInset: 0
                topInset: 0
                bottomInset: 0
                enabled: formattingBar.canFormat
                readonly property string tooltipText: {
                    hotkeyVM.revision
                    const base = i18n.t(helpLabel)
                    const keys = commandId.length > 0
                        ? hotkeyVM.tooltipShortcut(commandId, "Subtitle Edit Box") : ""
                    return keys.length > 0 ? base + " (" + keys + ")" : base
                }
                Accessible.name: tooltipText
                ToolTip {
                    visible: cbtn.enabled && (cbtn.hovered || cbtn.visualFocus)
                    text: cbtn.tooltipText
                    delay: 450
                }
                contentItem: Row {
                    spacing: 4
                    anchors.centerIn: parent
                    Rectangle {
                        width: 11
                        height: 11
                        radius: 2
                        anchors.verticalCenter: parent.verticalCenter
                        color: cbtn.swatchHex
                        border.width: 1
                        border.color: themeVM.outline
                    }
                    Label {
                        text: cbtn.tagLabel
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: cbtn.enabled ? themeVM.onSurface : themeVM.onSurfaceVariant
                        opacity: cbtn.enabled ? 1 : 0.5
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
                background: Rectangle {
                    radius: themeVM.radiusSmall
                    color: cbtn.down ? themeVM.surfaceContainerHighest
                         : cbtn.hovered && cbtn.enabled ? themeVM.surfaceContainerHigh : "transparent"
                    border.color: cbtn.visualFocus ? themeVM.primary : "transparent"
                }
                onClicked: editBox.openColorPickerForKind(colorKind)
            }

            CompactIconButton {
                objectName: "editBoxBoldButton"
                implicitWidth: 26
                implicitHeight: 26
                icon.source: "qrc:/icons/format_bold.svg"
                icon.width: 16
                icon.height: 16
                focusPolicy: Qt.NoFocus
                checkable: true
                checked: formattingBar.fmtState.bold === true
                enabled: formattingBar.canFormat
                actionDescription: i18n.t("Toggle Bold")
                property bool isEditBoxField: true
                onClicked: editBoxVM.toggleFormattingTag("\\b", textArea.selectionStart, textArea.selectionEnd)
            }
            CompactIconButton {
                objectName: "editBoxItalicButton"
                implicitWidth: 26
                implicitHeight: 26
                icon.source: "qrc:/icons/format_italic.svg"
                icon.width: 16
                icon.height: 16
                focusPolicy: Qt.NoFocus
                checkable: true
                checked: formattingBar.fmtState.italic === true
                enabled: formattingBar.canFormat
                actionDescription: i18n.t("Toggle Italics")
                property bool isEditBoxField: true
                onClicked: editBoxVM.toggleFormattingTag("\\i", textArea.selectionStart, textArea.selectionEnd)
            }
            CompactIconButton {
                objectName: "editBoxUnderlineButton"
                implicitWidth: 26
                implicitHeight: 26
                icon.source: "qrc:/icons/format_underlined.svg"
                icon.width: 16
                icon.height: 16
                focusPolicy: Qt.NoFocus
                checkable: true
                checked: formattingBar.fmtState.underline === true
                enabled: formattingBar.canFormat
                actionDescription: i18n.t("Toggle Underline")
                property bool isEditBoxField: true
                onClicked: editBoxVM.toggleFormattingTag("\\u", textArea.selectionStart, textArea.selectionEnd)
            }
            CompactIconButton {
                objectName: "editBoxStrikeoutButton"
                implicitWidth: 26
                implicitHeight: 26
                icon.source: "qrc:/icons/format_strikethrough.svg"
                icon.width: 16
                icon.height: 16
                focusPolicy: Qt.NoFocus
                checkable: true
                checked: formattingBar.fmtState.strikeout === true
                enabled: formattingBar.canFormat
                actionDescription: i18n.t("Toggle Strikeout")
                property bool isEditBoxField: true
                onClicked: editBoxVM.toggleFormattingTag("\\s", textArea.selectionStart, textArea.selectionEnd)
            }
            CompactIconButton {
                objectName: "editBoxFontButton"
                implicitWidth: 26
                implicitHeight: 26
                icon.source: "qrc:/icons/font_download.svg"
                icon.width: 16
                icon.height: 16
                focusPolicy: Qt.NoFocus
                enabled: formattingBar.canFormat
                actionDescription: i18n.t("Font Face")
                property bool isEditBoxField: true
                onClicked: editBox.openFontPicker()
            }

            Rectangle {
                width: 1
                height: 16
                color: themeVM.outlineVariant
            }

            FormatColorButton {
                objectName: "editBoxPrimaryColorButton"
                colorKind: 0
                tagLabel: "1c"
                swatchHex: formattingBar.fmtState.color0Hex || "#FFFFFF"
                commandId: "edit/color/primary"
                helpLabel: "Primary Color"
            }
            FormatColorButton {
                objectName: "editBoxSecondaryColorButton"
                colorKind: 1
                tagLabel: "2c"
                swatchHex: formattingBar.fmtState.color1Hex || "#FF0000"
                commandId: "edit/color/secondary"
                helpLabel: "Secondary Color"
            }
            FormatColorButton {
                objectName: "editBoxOutlineColorButton"
                colorKind: 2
                tagLabel: "3c"
                swatchHex: formattingBar.fmtState.color2Hex || "#000000"
                commandId: "edit/color/outline"
                helpLabel: "Outline Color"
            }
            FormatColorButton {
                objectName: "editBoxShadowColorButton"
                colorKind: 3
                tagLabel: "4c"
                swatchHex: formattingBar.fmtState.color3Hex || "#000000"
                commandId: "edit/color/shadow"
                helpLabel: "Shadow Color"
            }

            Item { Layout.fillWidth: true }

            Label {
                id: characterCount
                objectName: "editBoxCharacterCount"
                visible: gridModel.activeRow >= 0
                font.pixelSize: editBox.labelSize
                // Refer to the real settings properties so edits invalidate the binding.
                readonly property int count: {
                    const ignoreWhitespace = preferencesVM.ignoreWhitespace
                    const ignorePunctuation = preferencesVM.ignorePunctuation
                    return editBoxVM.longestVisibleLineLength(textArea.text)
                }
                readonly property int limit: preferencesVM.characterLimit
                text: limit > 0 ? count + " / " + limit : String(count)
                color: limit > 0 && count > limit ? themeVM.danger : themeVM.onSurfaceVariant
                Accessible.name: i18n.t("Characters in longest line")
            }
        }

        // ---- Body: the panel lives on the ScrollView so the TextArea can keep
        // its own (zero-inset) geometry: text then always stays inside the
        // background. With Show Original enabled the reference pane sits next
        // to the editor so the compact height does not change. ----------------
        // The body is a plain Item with anchored ScrollViews: a RowLayout here
        // made the ColumnLayout's implicit-size pass oscillate (Qt logs a
        // "Layout polish loop" warning) because both panes' ScrollView sizes
        // derive from their TextArea content.
        Item {
            id: bodyArea
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 42

            ScrollView {
                id: originalScroll
                objectName: "editBoxOriginalPane"
                visible: editBoxVM.showOriginal
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: visible ? Math.min(380, Math.round(parent.width * 0.45)) : 0
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                background: Rectangle {
                    color: preferencesVM.syntaxColors["Background"] || themeVM.surfaceContainerLow
                    radius: themeVM.radiusSmall
                    border.width: 1
                    border.color: themeVM.outlineVariant
                }

                TextArea {
                    id: originalArea
                    objectName: "editBoxOriginalText"
                    width: originalScroll.availableWidth
                    height: implicitHeight
                    readOnly: true
                    selectByMouse: true
                    topInset: 0
                    bottomInset: 0
                    leftInset: 0
                    rightInset: 0
                    leftPadding: 10
                    rightPadding: 10
                    topPadding: 6
                    bottomPadding: 6
                    font.family: preferencesVM.editFontFace || Qt.application.font.family
                    font.pointSize: preferencesVM.editFontSize
                    textFormat: TextEdit.PlainText
                    color: preferencesVM.syntaxHighlighting
                           ? (preferencesVM.syntaxColors["Normal"] || themeVM.onSurface)
                           : themeVM.onSurfaceVariant
                    wrapMode: TextArea.Wrap
                    text: editBoxVM.originalText
                    Accessible.name: i18n.t("Show Original")
                    background: null
                }
            }

            ScrollView {
                id: textScroll
                anchors.left: originalScroll.visible ? originalScroll.right : parent.left
                anchors.leftMargin: originalScroll.visible ? 6 : 0
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                background: Rectangle {
                    objectName: "editBoxTextBackground"
                    color: preferencesVM.syntaxColors["Background"] || themeVM.surfaceContainerHighest
                    radius: themeVM.radiusSmall
                }

                TextArea {
                    id: textArea
                    // Read by main.cpp's key filter: the TextArea swallows Enter
                    // itself, so Enter/Shift+Enter are forwarded from C++.
                    objectName: "editBoxTextArea"
                    width: textScroll.availableWidth
                    height: implicitHeight
                    topInset: 0
                    bottomInset: 0
                    leftInset: 0
                    rightInset: 0
                    leftPadding: 10
                    rightPadding: 10
                    topPadding: 6
                    bottomPadding: 6
                    font.family: preferencesVM.editFontFace || Qt.application.font.family
                    font.pointSize: preferencesVM.editFontSize
                    textFormat: TextEdit.PlainText
                    color: preferencesVM.syntaxHighlighting
                           ? (preferencesVM.syntaxColors["Normal"] || themeVM.onSurface)
                           : themeVM.onSurface
                    wrapMode: TextArea.Wrap
                    enabled: gridModel.activeRow >= 0
                    // Lets Main.qml keep Delete/Insert/Ctrl+D away from text editing.
                    property bool isEditBoxField: true
                    placeholderText: i18n.t("No line selected")
                    onTextChanged: if (editBox.editorReady && editBoxVM.text !== text) editBoxVM.text = text
                    onCursorPositionChanged: editBoxVM.editorCursorPosition = cursorPosition
                    onSelectionStartChanged: editBoxVM.setEditorSelection(selectionStart, selectionEnd)
                    onSelectionEndChanged: editBoxVM.setEditorSelection(selectionStart, selectionEnd)

                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: function(point) {
                            textArea.forceActiveFocus()
                            editBox.openSpellingMenu(textArea.positionAt(point.position.x, point.position.y),
                                                     point.position)
                        }
                    }

                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_Menu
                                || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier)) {
                            const caret = textArea.positionToRectangle(textArea.cursorPosition)
                            editBox.openSpellingMenu(textArea.cursorPosition, Qt.point(caret.x, caret.y + caret.height))
                            event.accepted = true
                        }
                    }

                    ThemedMenu {
                        id: bodyMenu
                        objectName: "editBoxContextMenu"
                        property var hit: ({})
                        property string sourceText
                        property int sourceRow: -1
                        delegate: MenuItem {
                            visible: subMenu !== correctSuggestions
                                     || (!!bodyMenu.hit.correct && bodyMenu.hit.suggestions.length > 0)
                            height: visible ? implicitHeight : 0
                        }

                        function applySuggestion(value) {
                            if (sourceRow === gridModel.activeRow && sourceText === textArea.text
                                    && editBoxVM.replaceSpelling(hit.start, hit.length, hit.word, value))
                                textArea.select(hit.start, hit.start + value.length)
                        }

                        function changeDictionary(ok) {
                            if (!ok && spellingVM.error().length)
                                mainWindow.showError(spellingVM.error())
                        }

                        MenuItem {
                            text: i18n.t("Remove from dictionary")
                            visible: !!bodyMenu.hit.canRemove
                            height: visible ? implicitHeight : 0
                            onTriggered: bodyMenu.changeDictionary(spellingVM.remove(bodyMenu.hit.word))
                        }
                        Instantiator {
                            model: bodyMenu.hit.word && !bodyMenu.hit.correct ? bodyMenu.hit.suggestions : []
                            delegate: MenuItem {
                                required property string modelData
                                text: modelData
                                onTriggered: bodyMenu.applySuggestion(modelData)
                            }
                            onObjectAdded: (index, item) => bodyMenu.insertItem(index + 1, item)
                            onObjectRemoved: (index, item) => bodyMenu.removeItem(item)
                        }
                        MenuItem {
                            visible: !!bodyMenu.hit.word && !bodyMenu.hit.suggestions.length
                            height: visible ? implicitHeight : 0
                            enabled: false
                            text: bodyMenu.hit.correct ? i18n.t("No spell checker suggestions")
                                                       : i18n.t("No correction suggestions")
                        }
                        ThemedMenu {
                            id: correctSuggestions
                            objectName: "editBoxCorrectSuggestions"
                            title: i18n.t("Spell checker suggestions for \"%s\"").replace("%s", bodyMenu.hit.word || "")
                            Instantiator {
                                model: bodyMenu.hit.correct ? bodyMenu.hit.suggestions : []
                                delegate: MenuItem {
                                    required property string modelData
                                    text: modelData
                                    onTriggered: bodyMenu.applySuggestion(modelData)
                                }
                                onObjectAdded: (index, item) => correctSuggestions.insertItem(index, item)
                                onObjectRemoved: (index, item) => correctSuggestions.removeItem(item)
                            }
                        }
                        MenuItem {
                            text: i18n.t("Add to dictionary")
                            visible: !!bodyMenu.hit.word && !bodyMenu.hit.correct
                            height: visible ? implicitHeight : 0
                            enabled: !!bodyMenu.hit.canAdd
                            onTriggered: bodyMenu.changeDictionary(spellingVM.add(bodyMenu.hit.word))
                        }
                        ThemedMenu {
                            id: dictionaryLanguages
                            objectName: "editBoxSpellLanguages"
                            title: i18n.t("Spell checker language")
                            MenuItem {
                                text: i18n.t("Disable")
                                checkable: true
                                checked: spellingVM.language === ""
                                onTriggered: bodyMenu.changeDictionary(spellingVM.setLanguage(""))
                            }
                            Instantiator {
                                model: spellingVM.languages
                                delegate: MenuItem {
                                    required property int index
                                    required property string modelData
                                    text: spellingVM.labels[index]
                                    checkable: true
                                    checked: spellingVM.language === modelData
                                    onTriggered: bodyMenu.changeDictionary(spellingVM.setLanguage(modelData))
                                }
                                onObjectAdded: (index, item) => dictionaryLanguages.insertItem(index + 1, item)
                                onObjectRemoved: (index, item) => dictionaryLanguages.removeItem(item)
                            }
                        }
                        MenuSeparator {}
                        MenuItem { text: i18n.t("Cut"); enabled: textArea.selectedText.length > 0; onTriggered: textArea.cut() }
                        MenuItem { text: i18n.t("Copy"); enabled: textArea.selectedText.length > 0; onTriggered: textArea.copy() }
                        MenuItem { text: i18n.t("Paste"); enabled: textArea.canPaste; onTriggered: textArea.paste() }
                        MenuItem { text: i18n.t("Select All"); onTriggered: textArea.selectAll() }
                        MenuSeparator {}
                        MenuItem { text: i18n.t("Split at cursor (preserve times)"); onTriggered: editBoxVM.splitAtCursor(textArea.selectionStart, 0) }
                        MenuItem { text: i18n.t("Split at cursor (estimate times)"); enabled: videoVM.hasVideo; onTriggered: editBoxVM.splitAtCursor(textArea.selectionStart, 1) }
                        MenuItem { text: i18n.t("Split at cursor (at video frame)"); enabled: videoVM.hasVideo; onTriggered: editBoxVM.splitAtCursor(textArea.selectionStart, 2) }
                    }
                    background: null
                }
            }

            Rectangle {
                id: calltipBox
                objectName: "editBoxCalltip"
                z: 50
                visible: !!editBox.calltip.visible
                readonly property string calltipText: editBox.calltip.text || ""
                readonly property int highlightStart: editBox.calltip.highlightStart || 0
                readonly property int highlightEnd: editBox.calltip.highlightEnd || 0
                readonly property rect tagRect: visible
                    ? textArea.positionToRectangle(Math.max(0, Math.min(textArea.text.length, Number(editBox.calltip.tagPosition || 0))))
                    : Qt.rect(0, 0, 0, 0)
                readonly property point mappedTagPos: visible ? textArea.mapToItem(bodyArea, tagRect.x, tagRect.y) : Qt.point(0, 0)
                width: Math.min(bodyArea.width - 8, calltipLabel.implicitWidth + 16)
                height: calltipLabel.implicitHeight + 8
                x: Math.max(4, Math.min(bodyArea.width - width - 4, mappedTagPos.x))
                y: mappedTagPos.y - height - 4 >= 0
                    ? mappedTagPos.y - height - 4
                    : Math.min(bodyArea.height - height - 4, mappedTagPos.y + tagRect.height + 4)
                radius: themeVM.radiusSmall
                color: themeVM.surfaceContainerHigh
                border.width: 1
                border.color: themeVM.outlineVariant

                Label {
                    id: calltipLabel
                    objectName: "editBoxCalltipLabel"
                    anchors.centerIn: parent
                    width: Math.min(bodyArea.width - 24, implicitWidth)
                    textFormat: Text.RichText
                    text: editBox.formatCalltipHtml(editBox.calltip)
                    font.family: "Consolas"
                    font.pixelSize: 12
                    color: themeVM.onSurface
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    ThemedDialog {
        id: fontDialog
        objectName: "editBoxFontDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(380, parent && parent.width > 0 ? parent.width - 16 : 380)
        title: i18n.t("Select Font")
        standardButtons: Dialog.Ok | Dialog.Cancel

        contentItem: ColumnLayout {
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: i18n.t("Font")
                    font.pixelSize: 12
                    color: themeVM.onSurfaceVariant
                }
                FontFamilyComboBox {
                    id: fontDialogCombo
                    objectName: "editBoxFontCombo"
                    editorObjectName: "editBoxFontField"
                    Layout.fillWidth: true
                    implicitHeight: editBox.fieldHeight
                    font.pixelSize: 12
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Label {
                    text: i18n.t("Font Size")
                    font.pixelSize: 12
                    color: themeVM.onSurfaceVariant
                }
                SpinBox {
                    id: fontDialogSizeSpin
                    objectName: "editBoxFontSizeSpin"
                    from: 1
                    to: 500
                    editable: true
                    implicitHeight: editBox.fieldHeight
                    implicitWidth: 100
                    font.pixelSize: 12
                }
                Item { Layout.fillWidth: true }
            }
        }

        onAccepted: {
            const chosenFamily = fontDialogCombo.editText.trim().length > 0
                ? fontDialogCombo.editText.trim()
                : fontDialogCombo.family
            editBoxVM.applyFontTags(chosenFamily, fontDialogSizeSpin.value,
                                    editBox.pendingFontSelStart, editBox.pendingFontSelEnd)
        }
        onRejected: textArea.forceActiveFocus()
    }

    // Reload the editors when the selection changes or the model is reset
    // (new/open document). Editing the fields must not fight the user's
    // cursor, so we do not bind them to the view model properties.
    Connections {
        target: gridModel
        function onActiveRowChanged() { loadSelection() }
        function onModelReset() { loadSelection() }
    }

    // External changes (undo/redo, another editor's commit) refill every field;
    // time edits made here refresh only the derived fields, never the one the
    // caret is in.
    Connections {
        target: editBoxVM
        function onExternalReload() { loadSelection() }
        function onStartTimeChanged() { syncTimeFields() }
        function onEndTimeChanged() { syncTimeFields() }
        function onDurationChanged() { syncTimeFields() }
        function onMarginLChanged() { syncMarginFields() }
        function onMarginRChanged() { syncMarginFields() }
        function onMarginVChanged() { syncMarginFields() }
        function onByFrameChanged() { syncFrameRadios(); syncTimeFields(true) }
        function onFrameModeAvailableChanged() { syncFrameRadios() }
        function onShowOriginalChanged() { showOriginalCheck.checked = editBoxVM.showOriginal }
        function onAvailableStylesChanged() { loadSelection() }
        function onLineBreakRequested() { insertLineBreak() }
        function onColorTagInserted(text, cursorPosition) {
            textArea.text = text
            textArea.cursorPosition = cursorPosition
            textArea.forceActiveFocus()
        }
        function onTextFormattingApplied(text, selStart, selEnd) {
            textArea.text = text
            textArea.select(selStart, selEnd)
            textArea.forceActiveFocus()
        }
        function onTextSelectionRequested(anchor, cursor) {
            textArea.select(anchor, cursor)
        }
        function onBodyEditorFocusRequested() {
            textArea.forceActiveFocus()
            textArea.selectAll()
        }
    }

    Component.onCompleted: {
        loadSelection()
        editorReady = true
    }
}
