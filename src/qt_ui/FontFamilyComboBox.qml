import QtQuick
import QtQuick.Controls.Material

ComboBox {
    id: control

    property string family
    property string editorObjectName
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
        highlighted: control.highlightedIndex === index
        hoverEnabled: control.hoverEnabled
    }

    popup: Popup {
        y: control.height + 2
        width: control.width
        height: Math.min(control.count, 8) * 34 + 2 * padding
        padding: 4
        margins: 8

        contentItem: ListView {
            clip: true
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        background: Rectangle {
            color: themeVM.surfaceContainer
            radius: themeVM.radiusCard
            border.color: themeVM.outlineVariant
        }
    }

    function showFamily() {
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
    onActivated: index => commitFamily(textAt(index))
    onAccepted: commitFamily(editText)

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
