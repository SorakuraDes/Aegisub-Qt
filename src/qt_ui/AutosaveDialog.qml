import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

ThemedDialog {
    id: root
    objectName: "autosaveDialog"
    title: i18n.t("Open autosave file")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 738
    height: 460
    padding: 16
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        color: themeVM.surfaceContainer
        radius: themeVM.radiusDialog
        border.width: 1
        border.color: themeVM.outline
    }

    signal openRequested(string path)

    property var files: []
    property int selectedIndex: -1
    property int selectedVersion: -1
    readonly property var versions: files[selectedIndex] ? files[selectedIndex].versions : []
    readonly property string selectedPath: versions[selectedVersion] ? versions[selectedVersion].path : ""

    function openDialog() {
        files = documentVM.autosaveGroups()
        selectedIndex = files.length ? 0 : -1
        selectedVersion = versions.length ? 0 : -1
        open()
    }

    function openSelected() {
        if (!selectedPath.length)
            return
        const path = selectedPath
        close()
        openRequested(path)
    }

    function versionLabel(version) {
        if (version.source === "backup")
            return i18n.t("%1 [ORIGINAL BACKUP]").arg(version.modified)
        if (version.source === "recovered")
            return i18n.t("%1 [RECOVERED]").arg(version.modified)
        return version.modified
    }

    onOpened: if (files.length) scriptList.focusList()
    onSelectedIndexChanged: selectedVersion = versions.length ? 0 : -1

    Shortcut {
        sequence: "Return"
        context: Qt.WindowShortcut
        enabled: root.visible && root.selectedPath.length > 0
        onActivated: root.openSelected()
    }

    component RecoveryList: ColumnLayout {
        id: column
        required property string heading
        required property var items
        required property int selectedRow
        required property bool versionList
        signal selectRow(int row)

        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: column.heading
            color: themeVM.onSurface
            font.bold: true
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: themeVM.surfaceContainerLow
            radius: themeVM.radiusCard
            border.color: themeVM.outlineVariant

            ListView {
                id: list
                objectName: column.versionList ? "autosaveVersionList" : "autosaveList"
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                model: column.items
                currentIndex: column.selectedRow
                onCurrentIndexChanged: {
                    if (activeFocus && currentIndex >= 0)
                        column.selectRow(currentIndex)
                }
                Accessible.role: Accessible.List
                Accessible.name: column.heading
                ScrollBar.vertical: ScrollBar {}

                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    width: list.width
                    height: 34
                    readonly property bool selected: index === column.selectedRow
                    readonly property string caption: column.versionList
                        ? root.versionLabel(modelData) : modelData.name
                    color: selected ? themeVM.primaryContainer
                                    : (index % 2 ? themeVM.surfaceContainer : themeVM.surfaceContainerLow)
                    border.color: list.activeFocus && selected ? themeVM.primary : "transparent"
                    Accessible.role: Accessible.ListItem
                    Accessible.name: caption
                    Accessible.selected: selected

                    Label {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 12
                        verticalAlignment: Text.AlignVCenter
                        text: caption
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: selected ? themeVM.onPrimaryContainer : themeVM.onSurface
                    }
                    MouseArea {
                        id: hover
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            column.selectRow(index)
                            list.forceActiveFocus(Qt.MouseFocusReason)
                        }
                        onDoubleClicked: if (column.versionList) root.openSelected()
                    }
                    ToolTip.visible: column.versionList && hover.containsMouse
                    ToolTip.delay: 600
                    ToolTip.text: column.versionList ? modelData.fileName : ""
                }
            }

            Label {
                objectName: column.versionList ? "" : "autosaveEmptyLabel"
                anchors.centerIn: parent
                visible: !column.versionList && root.files.length === 0
                width: parent.width - 24
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: i18n.t("No recovery files found.")
                color: themeVM.onSurfaceVariant
            }
        }

        function focusList() { list.forceActiveFocus(Qt.TabFocusReason) }
    }

    contentItem: ColumnLayout {
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12
            RecoveryList {
                id: scriptList
                heading: i18n.t("Files")
                items: root.files
                selectedRow: root.selectedIndex
                versionList: false
                Layout.preferredWidth: 265
                onSelectRow: row => root.selectedIndex = row
            }
            RecoveryList {
                heading: i18n.t("Versions")
                items: root.versions
                selectedRow: root.selectedVersion
                versionList: true
                Layout.preferredWidth: 420
                onSelectRow: row => root.selectedVersion = row
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: i18n.t("Recovery files open as editable copies. Use Save As to keep your changes.")
            color: themeVM.onSurfaceVariant
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            ToolDialogButton {
                objectName: "autosaveOpenButton"
                text: i18n.t("Open")
                primary: true
                enabled: root.selectedPath.length > 0
                onClicked: root.openSelected()
            }
            ToolDialogButton {
                objectName: "autosaveCancelButton"
                text: i18n.t("Cancel")
                onClicked: root.close()
            }
        }
    }
}
