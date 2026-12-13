import QtQuick
import QtQuick.Controls.Material

ComboBox {
    id: control

    property string family
    property string editorObjectName
    property int overrideHighlightIndex: -1
    readonly property int activeHighlightIndex: overrideHighlightIndex >= 0
        ? overrideHighlightIndex
        : control.highlightedIndex
    signal familyCommitted(string name)

    editable: true
    selectTextByMouse: true
    model: preferencesVM.installedFontFamilies
    currentIndex: -1

    delegate: ItemDelegate {
        required property int index
        required property string modelData
        width: ListView.view.width
        height: 34
        text: modelData
        highlighted: control.activeHighlightIndex === index
        hoverEnabled: control.hoverEnabled
        onHoveredChanged: {
            if (hovered && control.overrideHighlightIndex >= 0)
                control.overrideHighlightIndex = -1
        }
    }

    popup: Popup {
        id: fontPopup
        y: control.height + 2
        width: control.width
        height: Math.min(control.count, 8) * 34 + 2 * padding
        padding: 4
        margins: 8

        onAboutToShow: control.syncPopupToEditText()
        onOpened: control.syncPopupToEditText()
        onClosed: control.overrideHighlightIndex = -1

        contentItem: ListView {
            id: fontListView
            objectName: "fontFamilyListView"
            clip: true
            model: control.delegateModel
            currentIndex: control.activeHighlightIndex
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        background: Rectangle {
            color: themeVM.surfaceContainer
            radius: themeVM.radiusCard
            border.color: themeVM.outlineVariant
        }
    }

    // Case-insensitive prefix match first, falling back to substring match.
    function findMatchIndex(query) {
        const trimmed = (query || "").trim()
        if (trimmed.length === 0)
            return family.length > 0 ? find(family, Qt.MatchExactly) : -1
        let idx = find(trimmed, Qt.MatchStartsWith)
        if (idx < 0)
            idx = find(trimmed, Qt.MatchContains)
        return idx
    }

    function scrollPopupToIndex(idx, mode) {
        if (!fontListView || idx < 0 || idx >= control.count)
            return
        fontListView.positionViewAtIndex(idx, mode)
    }

    function syncPopupToEditText() {
        const idx = findMatchIndex(control.editText)
        if (idx < 0) {
            overrideHighlightIndex = -1
            return
        }
        overrideHighlightIndex = (control.highlightedIndex === idx) ? -1 : idx
        scrollPopupToIndex(idx, ListView.Beginning)
    }

    function showFamily() {
        overrideHighlightIndex = -1
        currentIndex = find(family, Qt.MatchExactly)
        editText = family
    }

    function commitFamily(name) {
        if (name !== family)
            familyCommitted(name)
        showFamily()
    }

    onFamilyChanged: showFamily()
    onModelChanged: showFamily()
    Component.onCompleted: showFamily()
    onEditTextChanged: {
        if (fontPopup.visible)
            syncPopupToEditText()
    }
    onHighlightedIndexChanged: {
        overrideHighlightIndex = -1
        if (fontPopup.visible && highlightedIndex >= 0)
            scrollPopupToIndex(highlightedIndex, ListView.Contain)
    }
    onActivated: index => {
        overrideHighlightIndex = -1
        commitFamily(textAt(index))
    }
    onAccepted: {
        if (fontPopup.visible && activeHighlightIndex >= 0) {
            const chosen = textAt(activeHighlightIndex)
            overrideHighlightIndex = -1
            fontPopup.close()
            commitFamily(chosen)
            return
        }
        commitFamily(editText)
    }

    Keys.onPressed: function(event) {
        if (!fontPopup.visible) {
            if (event.key === Qt.Key_Down
                && (event.modifiers === Qt.NoModifier || event.modifiers === Qt.AltModifier)) {
                fontPopup.open()
                event.accepted = true
                return
            }
            return
        }

        if (overrideHighlightIndex >= 0 && event.modifiers === Qt.NoModifier) {
            if (event.key === Qt.Key_Down) {
                overrideHighlightIndex = Math.min(control.count - 1, overrideHighlightIndex + 1)
                scrollPopupToIndex(overrideHighlightIndex, ListView.Contain)
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Up) {
                overrideHighlightIndex = Math.max(0, overrideHighlightIndex - 1)
                scrollPopupToIndex(overrideHighlightIndex, ListView.Contain)
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                const chosen = textAt(overrideHighlightIndex)
                overrideHighlightIndex = -1
                fontPopup.close()
                commitFamily(chosen)
                event.accepted = true
                return
            }
        }
    }

    Binding {
        target: control.contentItem
        property: "objectName"
        value: control.editorObjectName
    }

    Connections {
        target: control.contentItem
        function onEditingFinished() {
            if (!control.popup.visible && !control.pressed)
                control.commitFamily(control.editText)
        }
    }
}
