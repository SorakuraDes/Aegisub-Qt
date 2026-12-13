import QtQuick
import QtQuick.Controls.Material

// Shared ASS timestamp editor aligned with original Aegisub TimeEdit
// (src/timeedit_ctrl.cpp). In overwrite mode (controlled by the
// "Subtitle/Time Edit/Insert Mode" preference), ':' and '.' separators are
// preserved, typing digits automatically skips over punctuation, Backspace and
// Delete never remove separators, and pasted time strings are normalized.
TextField {
    id: field

    property bool timeOverwriteMode: editBoxVM.timeEditOverwrite
    property bool byFrame: false
    property var normalizeFn: function(v) { return editBoxVM.normalizeTimeText(v) }
    property var parsePasteFn: function(raw) { return editBoxVM.parsePasteTime(raw) }
    property var readClipboardFn: function() { return editBoxVM.clipboardText() }
    property var writeClipboardFn: function(v) { editBoxVM.setClipboardText(v) }

    signal timeEdited(string normalizedText)

    selectByMouse: true

    function copyTime() {
        writeClipboardFn(text)
    }

    function pasteTime() {
        if (byFrame) {
            paste()
            return
        }
        const pasted = parsePasteFn(readClipboardFn())
        if (pasted.length === 0)
            return
        deselect()
        text = pasted
        selectAll()
        timeEdited(pasted)
    }

    onTextEdited: timeEdited(text)

    Keys.onPressed: function(event) {
        if (byFrame)
            return

        const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        const alt = (event.modifiers & Qt.AltModifier) !== 0
        const meta = (event.modifiers & Qt.MetaModifier) !== 0
        const shift = (event.modifiers & Qt.ShiftModifier) !== 0

        if (event.matches(StandardKey.Paste)
            || (ctrl && !alt && !meta && event.key === Qt.Key_V)
            || (shift && !ctrl && !alt && !meta && event.key === Qt.Key_Insert)) {
            pasteTime()
            event.accepted = true
            return
        }

        if (event.matches(StandardKey.Copy)
            || (ctrl && !alt && !meta && event.key === Qt.Key_C)) {
            copyTime()
            event.accepted = true
            return
        }

        if (timeOverwriteMode
            && (event.matches(StandardKey.Cut)
                || (ctrl && !alt && !meta && event.key === Qt.Key_X))) {
            copyTime()
            event.accepted = true
            return
        }

        if (!timeOverwriteMode)
            return

        if (ctrl || alt || meta)
            return

        if (event.key === Qt.Key_Backspace) {
            const hadSelection = selectionStart !== selectionEnd
            const target = hadSelection ? selectionStart : Math.max(0, cursorPosition - 1)
            deselect()
            cursorPosition = target
            event.accepted = true
            return
        }

        if (event.key === Qt.Key_Delete) {
            event.accepted = true
            return
        }

        const ch = event.text || ""
        if (ch === ":" || ch === ";" || ch === "." || ch === ",") {
            let pos = selectionStart !== selectionEnd ? selectionStart : cursorPosition
            if (pos < text.length) {
                const cur = text[pos]
                if (cur === ":" || cur === "." || cur === ",")
                    ++pos
            }
            deselect()
            cursorPosition = pos
            event.accepted = true
            return
        }

        if (ch.length === 1 && ch >= "0" && ch <= "9") {
            let current = text
            let pos = selectionStart !== selectionEnd ? selectionStart : cursorPosition
            if (current.length === 0 || current.indexOf(":") < 0 || current.indexOf(".") < 0) {
                current = normalizeFn(current)
                text = current
                pos = 0
            }
            if (pos >= current.length) {
                event.accepted = true
                return
            }
            while (pos < current.length && (current[pos] === ":" || current[pos] === "." || current[pos] === ","))
                ++pos
            if (pos >= current.length) {
                event.accepted = true
                return
            }
            const replaced = current.substring(0, pos) + ch + current.substring(pos + 1)
            const normalized = normalizeFn(replaced)
            deselect()
            text = normalized
            cursorPosition = Math.min(pos + 1, normalized.length)
            timeEdited(normalized)
            event.accepted = true
            return
        }

        if (ch.length > 0 && ch.charCodeAt(0) >= 0x20) {
            event.accepted = true
            return
        }
    }
}
