import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

ThemedDialog {
    id: progress
    objectName: "backgroundProgressDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    visible: backgroundProgressVM.visible
    closePolicy: Popup.NoAutoClose
    enter: null
    exit: null
    width: Math.max(0, Math.min(parent ? parent.width - 32 : 640, logView.visible ? 640 : 460))
    height: Math.max(0, Math.min(parent ? parent.height - 32 : 425, 160 + (logView.visible ? 225 : 0)))
    title: backgroundProgressVM.title.length > 0 ? i18n.t(backgroundProgressVM.title) : i18n.t("Working...")

    contentItem: ColumnLayout {
        spacing: 8
        Keys.onEscapePressed: backgroundProgressVM.cancel()

        Label {
            objectName: "backgroundProgressMessage"
            Layout.fillWidth: true
            visible: text.length > 0
            text: backgroundProgressVM.message.length > 0 ? i18n.t(backgroundProgressVM.message) : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        ProgressBar {
            objectName: "backgroundProgressBar"
            Layout.fillWidth: true
            Accessible.name: progress.title
            from: 0
            to: 1
            indeterminate: backgroundProgressVM.indeterminate
            value: backgroundProgressVM.progress
        }

        ScrollView {
            id: logView
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 225
            visible: logOutput.text.length > 0
            contentWidth: availableWidth
            clip: true
            TextArea {
                id: logOutput
                objectName: "backgroundProgressLog"
                text: backgroundProgressVM.log
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                font.family: "monospace"
                onTextChanged: cursorPosition = length
            }
        }
    }

    footer: ThemedDialogButtonBox {
        ToolDialogButton {
            objectName: "backgroundProgressCancelButton"
            text: backgroundProgressVM.cancelling ? i18n.t("Cancelling...") : i18n.t("Cancel")
            enabled: !backgroundProgressVM.cancelling
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: backgroundProgressVM.cancel()
        }
    }
}
