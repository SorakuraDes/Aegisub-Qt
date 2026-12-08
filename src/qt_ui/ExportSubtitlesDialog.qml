import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs

ThemedDialog {
    id: dialog
    objectName: "exportSubtitlesDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: i18n.t("Export")
    width: Math.max(0, Math.min(620, parent ? parent.width - 32 : 620))
    height: Math.max(0, Math.min(transformFramerateChecked ? 630 : 480, parent ? parent.height - 32 : 480))

    background: Rectangle {
        radius: themeVM.radiusDialog
        color: themeVM.surfaceContainer
        border.color: themeVM.outlineVariant
        border.width: 1
    }

    readonly property var selectedFilter: filterList.currentItem
    property bool transformFramerateChecked: false

    function validFpsText(text) {
        const trimmed = String(text).trim()
        if (!trimmed.length)
            return false
        const num = Number(trimmed)
        return Number.isFinite(num) && num > 0 && num <= 1000
    }

    function syncBuiltinPanelState() {
        let tfChecked = false
        for (let i = 0; i < filterModel.count; ++i) {
            const row = filterModel.get(i)
            if (row.filterId === -2 && row.isChecked) {
                tfChecked = true
                break
            }
        }
        transformFramerateChecked = tfChecked
    }

    function resetTransformFramerateDefaults() {
        const initial = automationVM.transformFramerateInitialInput
        tfInputFps.text = initial
        tfOutputFps.text = initial
        if (automationVM.transformFramerateOutputIsVfr)
            tfOutputVfr.checked = true
        else
            tfOutputCfr.checked = true
        tfReverse.checked = false
    }

    function transformFramerateOptions() {
        return {
            inputFps: tfInputFps.text.trim(),
            outputVfr: tfOutputVfr.checked && tfOutputVfr.enabled,
            outputFps: tfOutputFps.text.trim(),
            reverse: tfReverse.checked
        }
    }

    ListModel { id: filterModel }

    onAboutToShow: {
        filterModel.clear()
        refreshFilters()
        resetTransformFramerateDefaults()
        filterList.currentIndex = filterModel.count ? 0 : -1
        const saved = encoding.find(automationVM.exportEncoding, Qt.MatchExactly)
        const utf8 = encoding.find("Unicode (UTF-8)", Qt.MatchExactly)
        encoding.currentIndex = saved >= 0 ? saved : utf8 >= 0 ? utf8 : 0
    }
    onOpened: filterList.forceActiveFocus()

    Connections {
        target: automationVM
        function onExportFiltersChanged() {
            if (dialog.visible)
                dialog.refreshFilters()
        }
    }

    function refreshFilters() {
        const previousIndex = filterList.currentIndex
        const currentId = previousIndex >= 0 && previousIndex < filterModel.count
                        ? filterModel.get(previousIndex).filterId : null
        const available = new Map()
        const filters = automationVM.exportFilters
        for (let i = 0; i < filters.length; ++i) {
            const filter = filters[i]
            available.set(filter.id, {filterId: filter.id, filterName: filter.name,
                                      description: filter.description || "", hasConfig: !!filter.hasConfig,
                                      isChecked: !!filter.checked})
        }

        // Keep surviving rows in the user's order with their current check states.
        for (let i = filterModel.count - 1; i >= 0; --i) {
            const previous = filterModel.get(i)
            const updated = available.get(previous.filterId)
            if (updated) {
                available.delete(previous.filterId)
                updated.isChecked = previous.isChecked
                filterModel.set(i, updated)
            } else {
                filterModel.remove(i)
            }
        }
        for (let i = 0; i < filters.length; ++i) {
            const added = available.get(filters[i].id)
            if (added)
                filterModel.append(added)
        }

        for (let i = 0; i < filterModel.count; ++i) {
            if (filterModel.get(i).filterId === currentId) {
                filterList.currentIndex = i
                syncBuiltinPanelState()
                return
            }
        }
        filterList.currentIndex = Math.min(Math.max(0, previousIndex), filterModel.count - 1)
        syncBuiltinPanelState()
    }

    function moveFilter(direction) {
        const from = filterList.currentIndex
        const to = from + direction
        if (from < 0 || to < 0 || to >= filterModel.count)
            return
        filterModel.move(from, to, 1)
        filterList.currentIndex = to
        filterList.positionViewAtIndex(to, ListView.Contain)
    }

    function setAll(checked) {
        for (let i = 0; i < filterModel.count; ++i)
            filterModel.setProperty(i, "isChecked", checked)
        syncBuiltinPanelState()
    }

    function orderedIds() {
        const ids = []
        for (let i = 0; i < filterModel.count; ++i) {
            const filter = filterModel.get(i)
            if (filter.isChecked)
                ids.push(filter.filterId)
        }
        return ids
    }

    contentItem: ColumnLayout {
        spacing: 6
        Label { text: i18n.t("Filters"); font.bold: true }
        ListView {
            id: filterList
            objectName: "exportFilterList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 48
            clip: true
            model: filterModel
            keyNavigationEnabled: true
            Accessible.name: i18n.t("Filters")
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: filterRow
                required property int index
                required property int filterId
                required property string filterName
                required property string description
                required property bool hasConfig
                required property bool isChecked
                width: filterList.width
                padding: 0
                highlighted: ListView.isCurrentItem
                Accessible.name: filterName
                onClicked: filterList.currentIndex = index
                Keys.onSpacePressed: {
                    filterModel.setProperty(index, "isChecked", !isChecked)
                    dialog.syncBuiltinPanelState()
                }
                contentItem: RowLayout {
                    CheckBox {
                        objectName: "exportFilter_" + filterRow.filterId
                        checked: filterRow.isChecked
                        Accessible.name: filterRow.filterName
                        onToggled: {
                            filterList.currentIndex = filterRow.index
                            filterModel.setProperty(filterRow.index, "isChecked", checked)
                            dialog.syncBuiltinPanelState()
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.rightMargin: 12
                        text: filterRow.filterName
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                }
            }
            Label {
                anchors.centerIn: parent
                visible: filterList.count === 0
                text: i18n.t("Empty")
                color: themeVM.onSurfaceVariant
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 4
            ToolDialogButton {
                objectName: "exportMoveUpButton"
                text: i18n.t("Move Up")
                enabled: filterList.currentIndex > 0
                onClicked: dialog.moveFilter(-1)
            }
            ToolDialogButton {
                objectName: "exportMoveDownButton"
                text: i18n.t("Move Down")
                enabled: filterList.currentIndex >= 0 && filterList.currentIndex + 1 < filterModel.count
                onClicked: dialog.moveFilter(1)
            }
            ToolDialogButton {
                objectName: "exportSelectAllButton"
                text: i18n.t("Select All")
                enabled: filterModel.count > 0
                onClicked: dialog.setAll(true)
            }
            ToolDialogButton {
                objectName: "exportSelectNoneButton"
                text: i18n.t("Select None")
                enabled: filterModel.count > 0
                onClicked: dialog.setAll(false)
            }
            ToolDialogButton {
                objectName: "exportConfigureButton"
                text: i18n.t("Configure...")
                enabled: !automationVM.busy && !!dialog.selectedFilter && dialog.selectedFilter.hasConfig
                onClicked: automationVM.configureExportFilter(dialog.selectedFilter.filterId)
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: dialog.transformFramerateChecked ? 64 : 80
            contentWidth: availableWidth
            clip: true
            TextArea {
                objectName: "exportFilterDescription"
                readOnly: true
                selectByMouse: true
                text: dialog.selectedFilter ? dialog.selectedFilter.description : ""
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
            }
        }

        Rectangle {
            id: transformFrameratePanel
            objectName: "transformFrameratePanel"
            visible: dialog.transformFramerateChecked
            Layout.fillWidth: true
            implicitHeight: tfInner.implicitHeight + 20
            color: themeVM.surfaceContainerLow
            border.color: themeVM.outlineVariant
            border.width: 1
            radius: themeVM.radiusCard

            ColumnLayout {
                id: tfInner
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 10
                spacing: 6

                Label {
                    text: i18n.t("Transform Framerate")
                    font.bold: true
                    color: themeVM.onSurface
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 6

                    Label {
                        text: i18n.t("Input framerate: ")
                        color: themeVM.onSurface
                        Layout.alignment: Qt.AlignVCenter
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        TextField {
                            id: tfInputFps
                            objectName: "tfInputFpsField"
                            Accessible.name: i18n.t("Input framerate: ")
                            Layout.preferredWidth: 110
                            implicitHeight: themeVM.controlHeight
                            selectByMouse: true
                            validator: DoubleValidator { bottom: 0.0001; top: 1000.0; decimals: 6; locale: "C" }
                        }

                        ToolDialogButton {
                            id: tfFromVideo
                            objectName: "tfFromVideoButton"
                            text: i18n.t("From video")
                            enabled: automationVM.transformFramerateHasVideo
                            onClicked: tfInputFps.text = automationVM.transformFramerateVideoFpsText
                        }

                        Item { Layout.fillWidth: true }
                    }

                    Label {
                        text: i18n.t("Output: ")
                        color: themeVM.onSurface
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 8
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        RadioButton {
                            id: tfOutputVfr
                            objectName: "tfOutputVfrRadio"
                            text: i18n.t("Variable")
                            enabled: automationVM.transformFramerateOutputIsVfr
                            onEnabledChanged: {
                                if (!enabled && checked)
                                    tfOutputCfr.checked = true
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            RadioButton {
                                id: tfOutputCfr
                                objectName: "tfOutputCfrRadio"
                                text: i18n.t("Constant: ")
                                checked: true
                            }

                            TextField {
                                id: tfOutputFps
                                objectName: "tfOutputFpsField"
                                Accessible.name: i18n.t("Constant: ")
                                Layout.preferredWidth: 110
                                implicitHeight: themeVM.controlHeight
                                selectByMouse: true
                                enabled: tfOutputCfr.checked
                                validator: DoubleValidator { bottom: 0.0001; top: 1000.0; decimals: 6; locale: "C" }
                            }

                            Item { Layout.fillWidth: true }
                        }
                    }

                    CheckBox {
                        id: tfReverse
                        objectName: "tfReverseCheck"
                        Layout.columnSpan: 2
                        text: i18n.t("Reverse transformation")
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Label { text: i18n.t("Text encoding:") }
            ComboBox {
                id: encoding
                objectName: "exportEncodingCombo"
                Layout.fillWidth: true
                Accessible.name: i18n.t("Text encoding:")
                model: automationVM.exportEncodings
            }
        }
    }

    footer: ThemedDialogButtonBox {
        ToolDialogButton {
            objectName: "exportSaveButton"
            text: i18n.t("Export...")
            primary: true
            enabled: !automationVM.busy && encoding.currentIndex >= 0
                && (!dialog.transformFramerateChecked
                    || (dialog.validFpsText(tfInputFps.text)
                        && (tfOutputVfr.checked || dialog.validFpsText(tfOutputFps.text))))
            DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
            onClicked: target.open()
        }
        ToolDialogButton {
            objectName: "exportCancelButton"
            text: i18n.t("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
        }
    }

    Dialogs.FileDialog {
        id: target
        objectName: "exportTargetFileDialog"
        title: i18n.t("Export subtitles file")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: [i18n.t("Advanced SubStation Alpha") + " (*.ass)",
                      i18n.t("SubRip") + " (*.srt)"]
        defaultSuffix: selectedNameFilter.index === 1 ? "srt" : "ass"
        onAccepted: {
            const selectedEncoding = encoding.currentText
            const ids = dialog.orderedIds()
            const tfOpts = dialog.transformFramerateOptions()
            const output = selectedFile
            dialog.close()
            automationVM.exportSubtitles(output, selectedEncoding, ids, tfOpts)
        }
    }
}
