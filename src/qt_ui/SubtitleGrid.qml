import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: grid
    objectName: "subtitleGrid"
    readonly property string hotkeyContext: "Subtitle Grid"
    color: themeVM.surface
    radius: themeVM.radiusCard

    readonly property real gridFontSize: Math.max(3, preferencesVM.gridFontSize)
    readonly property string gridFontFamily: preferencesVM.gridFontFace || "Tahoma"
    readonly property var gridColors: preferencesVM.gridColors
    readonly property int cpsWarning: preferencesVM.cpsWarningThreshold
    readonly property int cpsError: Math.max(cpsWarning, preferencesVM.cpsErrorThreshold)
    readonly property int colCps: Math.max(42, Math.ceil(gridMetrics.advanceWidth("999") + 12))

    function cpsFraction(cps) {
        return cps > cpsWarning ? Math.min(1, (cps - cpsWarning + 1) / (cpsError - cpsWarning + 1)) : 0
    }
    readonly property int rowHeight: Math.max(26, Math.ceil(gridMetrics.height + 6))
    readonly property int colFold: 20
    readonly property int foldCountWidth: 32
    readonly property int colRow: Math.max(42, Math.ceil(gridMetrics.advanceWidth("0000") + 4))
                                  + foldCountWidth + 3

    // Values supplied by the model's foldRole role.
    readonly property int openFoldStart: 1
    readonly property int closedFoldStart: 2
    readonly property int foldEnd: 4

    // Values matching SubtitleGridModel::SortField.
    readonly property int sortStart: 0
    readonly property int sortEnd: 1
    readonly property int sortStyle: 2
    readonly property int sortActor: 3
    readonly property int sortEffect: 4
    readonly property int sortLayer: 5
    readonly property int sortText: 6
    readonly property int colTime: Math.max(92, Math.ceil(gridMetrics.advanceWidth("0:00:00.00") + 4))
    readonly property int colLayer: 52
    readonly property int colStyle: 110
    readonly property int colActor: 110
    readonly property int colEffect: 90

    Binding {
        target: gridModel
        property: "hideOverridesChar"
        value: preferencesVM.hideOverridesChar
    }
    FontMetrics {
        id: gridMetrics
        font.family: grid.gridFontFamily
        font.pointSize: grid.gridFontSize
    }

    // Row context menu. Declared here (not in the delegate) so a single menu
    // instance is reused. Selection actions preserve an existing multi-selection;
    // insertion is anchored to the document row that opened the menu.
    component GridMenuItem: ShortcutMenuItem {
        property string commandId
        property string hotkeyContext: "Default"
        shortcutText: {
            hotkeyVM.revision
            return hotkeyVM.menuShortcut(commandId, hotkeyContext)
        }
        onTriggered: hotkeyVM.dispatch(commandId)
    }

    ContentWidthMenu {
        id: rowMenu
        objectName: "subtitleGridRowMenu"
        property int contextDocRow: -1

        // The original grid_context order, with the commands that are not
        // implemented in the Qt frontend omitted. Used by the Stage 20 test.
        function contextCommandIds() {
            const ids = []
            const items = rowMenu.contentData
            for (let i = 0; i < items.length; ++i) {
                if (items[i] && items[i].commandId)
                    ids.push(items[i].commandId)
            }
            return ids
        }
        function triggerContextCommand(id) {
            const items = rowMenu.contentData
            for (let i = 0; i < items.length; ++i) {
                if (items[i] && items[i].commandId === id) {
                    items[i].triggered()
                    return true
                }
            }
            return false
        }

        GridMenuItem { text: i18n.t("Insert (before)"); commandId: "subtitle/insert/before" }
        GridMenuItem { text: i18n.t("Insert (after)"); commandId: "subtitle/insert/after" }
        GridMenuItem { text: i18n.t("Insert at video time (before)"); commandId: "subtitle/insert/before/videotime"; enabled: videoVM.hasVideo }
        GridMenuItem { text: i18n.t("Insert at video time (after)"); commandId: "subtitle/insert/after/videotime"; enabled: videoVM.hasVideo }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Duplicate Lines"); commandId: "edit/line/duplicate"; enabled: gridModel.selectionCount > 0 }
        GridMenuItem { text: i18n.t("Split lines before current frame"); commandId: "edit/line/split/before"; enabled: videoVM.hasVideo && gridModel.selectionCount > 0 }
        GridMenuItem { text: i18n.t("Split lines after current frame"); commandId: "edit/line/split/after"; enabled: videoVM.hasVideo && gridModel.selectionCount > 0 }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Swap Lines"); commandId: "grid/swap"; enabled: gridModel.selectionCount === 2 }
        GridMenuItem { text: i18n.t("Join (concatenate)"); commandId: "edit/line/join/concatenate"; enabled: gridModel.selectionCount >= 2 }
        GridMenuItem { text: i18n.t("Join (keep first)"); commandId: "edit/line/join/keep_first"; enabled: gridModel.selectionCount >= 2 }
        GridMenuItem { text: i18n.t("Join (as Karaoke)"); commandId: "edit/line/join/as_karaoke"; enabled: gridModel.selectionCount >= 2 }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Make times continuous (change start)"); commandId: "time/continuous/start"; enabled: gridModel.selectionCount >= 2 }
        GridMenuItem { text: i18n.t("Make times continuous (change end)"); commandId: "time/continuous/end"; enabled: gridModel.selectionCount >= 2 }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Recombine Lines"); commandId: "edit/line/recombine"; enabled: gridModel.selectionCount >= 2 }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Create audio clip"); commandId: "audio/save/clip"; enabled: audioVM.hasAudio && gridModel.selectionCount > 0 }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Create new Fold"); commandId: "grid/fold/create"; hotkeyContext: "Subtitle Grid"; enabled: gridModel.selectionCount >= 2 }
        GridMenuItem { text: i18n.t("Toggle Folds"); commandId: "grid/fold/toggle"; hotkeyContext: "Subtitle Grid"; enabled: gridModel.selectionHasFolds }
        GridMenuItem { text: i18n.t("Clear Folds"); commandId: "grid/fold/clear"; hotkeyContext: "Subtitle Grid"; enabled: gridModel.selectionHasFolds }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Cut Lines"); commandId: "edit/line/cut"; enabled: gridModel.selectionCount > 0 }
        GridMenuItem { text: i18n.t("Copy Lines"); commandId: "edit/line/copy"; enabled: gridModel.selectionCount > 0 }
        GridMenuItem { text: i18n.t("Paste Lines"); commandId: "edit/line/paste" }
        GridMenuItem { text: i18n.t("Paste Lines Over..."); commandId: "edit/line/paste/over"; enabled: gridModel.selectionCount > 0 }
        MenuSeparator {}
        GridMenuItem { text: i18n.t("Delete Lines"); commandId: "edit/line/delete"; enabled: gridModel.selectionCount > 0 }
    }

    // Opens the row context menu at window coordinates (screenshots/tests).
    function openContextMenu(x, y) {
        rowMenu.popup(x, y)
    }

    // Subtitle/Grid/Focus Allow: the original grid only grabs keyboard focus
    // when this option is enabled (default true).
    function takeGridFocus() {
        if (preferencesVM.optionValues["Subtitle/Grid/Focus Allow"] !== false)
            listView.forceActiveFocus()
    }

    // The search dialog reports a document row, not a ListView index.
    Connections {
        target: searchVM
        function onLocateRow(row) {
            listView.locateDocRow(row)
        }
    }

    component SortableHeaderCell: Item {
        id: headerCell
        property string labelText: ""
        property int sortField: -1
        property int horizontalAlign: Text.AlignLeft
        readonly property bool sortable: sortField >= 0
        readonly property bool isSorted: sortable && gridModel.lastSortField === sortField
        readonly property bool hovered: headerMouse.containsMouse

        implicitHeight: headerLabel.implicitHeight
        implicitWidth: headerLabel.implicitWidth

        Rectangle {
            anchors.fill: parent
            anchors.margins: -2
            radius: themeVM.radiusSmall
            visible: headerCell.sortable && (headerCell.hovered || headerCell.isSorted)
            color: headerCell.isSorted
                ? Qt.rgba(themeVM.primary.r, themeVM.primary.g, themeVM.primary.b, 0.12)
                : Qt.rgba(themeVM.onSurface.r, themeVM.onSurface.g, themeVM.onSurface.b, 0.06)
        }

        Label {
            id: headerLabel
            anchors.fill: parent
            text: headerCell.labelText
            font.pixelSize: 11
            font.bold: true
            horizontalAlignment: headerCell.horizontalAlign
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            color: headerCell.isSorted
                ? themeVM.primary
                : (grid.gridColors["Standard"] || themeVM.onSurfaceVariant)
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: -2
            height: 2
            visible: headerCell.isSorted
            color: themeVM.primary
        }

        MouseArea {
            id: headerMouse
            anchors.fill: parent
            enabled: headerCell.sortable
            hoverEnabled: headerCell.sortable
            cursorShape: headerCell.sortable ? Qt.PointingHandCursor : Qt.ArrowCursor
            acceptedButtons: Qt.LeftButton
            onClicked: {
                grid.takeGridFocus()
                gridModel.sortAllLines(headerCell.sortField)
            }
        }
        ToolTip.visible: headerCell.sortable && headerMouse.containsMouse
        ToolTip.delay: 450
        ToolTip.text: i18n.t("Sort") + ": " + headerCell.labelText
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 4

        // Header
        Rectangle {
            objectName: "subtitleGridHeader"
            Layout.fillWidth: true
            Layout.preferredHeight: headerRow.implicitHeight + 4
            color: grid.gridColors["Header"] || "transparent"

            RowLayout {
                id: headerRow
                anchors.fill: parent
                anchors.topMargin: 2
                anchors.bottomMargin: 2
                spacing: 8

                Item {
                    Layout.minimumWidth: grid.colFold
                    Layout.maximumWidth: grid.colFold
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderRowNumber"
                    labelText: "#"
                    Layout.minimumWidth: grid.colRow
                    Layout.maximumWidth: grid.colRow
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderStart"
                    labelText: i18n.t("Start")
                    sortField: grid.sortStart
                    Layout.preferredWidth: grid.colTime
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderEnd"
                    labelText: i18n.t("End")
                    sortField: grid.sortEnd
                    Layout.preferredWidth: grid.colTime
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderLayer"
                    labelText: i18n.t("Layer")
                    sortField: grid.sortLayer
                    Layout.preferredWidth: grid.colLayer
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderStyle"
                    labelText: i18n.t("Style")
                    sortField: grid.sortStyle
                    Layout.preferredWidth: grid.colStyle
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderActor"
                    labelText: i18n.t("Actor")
                    sortField: grid.sortActor
                    Layout.preferredWidth: grid.colActor
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderEffect"
                    labelText: i18n.t("Effect")
                    sortField: grid.sortEffect
                    Layout.preferredWidth: grid.colEffect
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderCps"
                    labelText: i18n.t("CPS")
                    horizontalAlign: Text.AlignHCenter
                    Layout.minimumWidth: grid.colCps
                    Layout.maximumWidth: grid.colCps
                }
                SortableHeaderCell {
                    objectName: "subtitleGridHeaderText"
                    labelText: i18n.t("Text")
                    sortField: grid.sortText
                    Layout.fillWidth: true
                }
            }
        }

        Rectangle {
            objectName: "subtitleGridHeaderLine"
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: grid.gridColors["Lines"] || themeVM.outlineVariant
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: listView
                objectName: "subtitleGridList"
                anchors.fill: parent
            Keys.onPressed: function(event) {
                if (event.modifiers === Qt.ShiftModifier && (event.key === Qt.Key_Up || event.key === Qt.Key_Down)) {
                    gridModel.extendSelectionByVisibleRow(event.key === Qt.Key_Up ? -1 : 1)
                    event.accepted = true
                }
            }
            property bool restoringScroll: false
            property int savedVisibleRow: 0

            function restoreScroll() {
                if (count > 0)
                    positionViewAtIndex(Math.min(savedVisibleRow, count - 1), ListView.Beginning)
                restoringScroll = false
            }
            function locateDocRow(docRow) {
                if (restoringScroll || docRow < 0)
                    return
                const visibleRow = gridModel.visibleRowForDocRow(docRow)
                if (visibleRow >= 0) {
                    forceLayout()
                    positionViewAtIndex(visibleRow, ListView.Contain)
                }
            }
            function locateActiveRow() {
                locateDocRow(gridModel.activeRow)
            }
            Connections {
                target: gridModel
                function onActiveRowChanged() {
                    if (!listView.restoringScroll && !gridMouseArea.dragging)
                        Qt.callLater(listView.locateActiveRow)
                }
                function onModelReset() {
                    gridMouseArea.stopDrag()
                }
            }
            onContentYChanged: {
                if (!restoringScroll)
                    documentVM.setGridScrollPosition(Math.floor(Math.max(0, contentY - originY) / grid.rowHeight))
            }
            Connections {
                target: documentVM
                function onDocumentAboutToReload() {
                    listView.restoringScroll = true
                    // Discard pooled delegates from the old document before clearing model.
                    listView.reuseItems = false
                    listView.model = null
                }
                function onDocumentReloaded() {
                    // Native scroll_position already stores a visible index.
                    listView.savedVisibleRow = documentVM.gridScrollPosition()
                    listView.reuseItems = true
                    listView.model = gridModel
                    Qt.callLater(listView.restoreScroll)
                }
            }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: gridModel
            reuseItems: true
            ScrollBar.vertical: ScrollBar { z: 2 }

            MouseArea {
                id: gridMouseArea
                objectName: "subtitleGridMouseArea"
                anchors.fill: parent
                z: 1
                preventStealing: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton

                property bool dragging: false
                property real lastMouseY: 0
                property int autoScrollDirection: 0
                property int autoScrollStep: 4

                function visibleRowAtY(y) {
                    if (listView.count <= 0)
                        return -1
                    const raw = Math.floor((y + listView.contentY - listView.originY) / grid.rowHeight)
                    return Math.max(0, Math.min(listView.count - 1, raw))
                }

                function hitVisibleRowAtY(y) {
                    if (listView.count <= 0)
                        return -1
                    const raw = Math.floor((y + listView.contentY - listView.originY) / grid.rowHeight)
                    if (raw < 0 || raw >= listView.count)
                        return -1
                    return raw
                }

                function updateAutoScroll(y) {
                    if (!dragging || listView.count <= 0 || listView.contentHeight <= listView.height) {
                        autoScrollDirection = 0
                        autoScrollTimer.stop()
                        return
                    }
                    const edgeMargin = Math.min(grid.rowHeight, Math.max(8, listView.height * 0.15))
                    if (y < edgeMargin) {
                        autoScrollDirection = -1
                        autoScrollStep = Math.max(2, Math.min(24, Math.round((edgeMargin - y) * 0.35 + 4)))
                        if (!autoScrollTimer.running)
                            autoScrollTimer.start()
                    } else if (y > listView.height - edgeMargin) {
                        autoScrollDirection = 1
                        autoScrollStep = Math.max(2, Math.min(24, Math.round((y - (listView.height - edgeMargin)) * 0.35 + 4)))
                        if (!autoScrollTimer.running)
                            autoScrollTimer.start()
                    } else {
                        autoScrollDirection = 0
                        autoScrollTimer.stop()
                    }
                }

                function stopDrag() {
                    autoScrollDirection = 0
                    autoScrollTimer.stop()
                    if (dragging) {
                        dragging = false
                        gridModel.endDragSelection()
                    }
                }

                onVisibleChanged: if (!visible) stopDrag()

                onPressed: function(mouse) {
                    if (mouse.button === Qt.RightButton) {
                        grid.takeGridFocus()
                        stopDrag()
                        return
                    }
                    if (mouse.button !== Qt.LeftButton) {
                        mouse.accepted = false
                        return
                    }
                    const vis = hitVisibleRowAtY(mouse.y)
                    if (vis < 0) {
                        grid.takeGridFocus()
                        mouse.accepted = false
                        return
                    }
                    const rowItem = listView.itemAtIndex(vis)
                    if (rowItem && rowItem.foldButton && rowItem.foldButton.visible) {
                        const pt = gridMouseArea.mapToItem(rowItem.foldButton, mouse.x, mouse.y)
                        if (pt.x >= 0 && pt.x <= rowItem.foldButton.width
                            && pt.y >= 0 && pt.y <= rowItem.foldButton.height) {
                            mouse.accepted = false
                            return
                        }
                    }
                    grid.takeGridFocus()
                    lastMouseY = mouse.y
                    dragging = true
                    gridModel.beginDragSelection(vis,
                                                 !!(mouse.modifiers & Qt.ControlModifier),
                                                 !!(mouse.modifiers & Qt.ShiftModifier))
                }

                onPositionChanged: function(mouse) {
                    if (!dragging || !(mouse.buttons & Qt.LeftButton))
                        return
                    lastMouseY = mouse.y
                    const vis = visibleRowAtY(mouse.y)
                    if (vis >= 0)
                        gridModel.updateDragSelection(vis)
                    updateAutoScroll(mouse.y)
                }

                onReleased: function(mouse) {
                    if (mouse.button === Qt.LeftButton && dragging) {
                        lastMouseY = mouse.y
                        const vis = visibleRowAtY(mouse.y)
                        stopDrag()
                        if (vis >= 0) {
                            listView.forceLayout()
                            listView.positionViewAtIndex(vis, ListView.Contain)
                        }
                    }
                }

                onCanceled: stopDrag()

                onClicked: function(mouse) {
                    if (mouse.button !== Qt.RightButton)
                        return
                    grid.takeGridFocus()
                    const vis = hitVisibleRowAtY(mouse.y)
                    if (vis < 0)
                        return
                    const docRow = gridModel.docRowForVisibleRow(vis)
                    if (docRow < 0)
                        return
                    const pos = listView.mapToItem(grid, mouse.x, mouse.y)
                    rowMenu.contextDocRow = docRow
                    if (!gridModel.isRowSelected(docRow))
                        gridModel.selectSingle(docRow)
                    rowMenu.popup(pos.x, pos.y)
                }

                onDoubleClicked: function(mouse) {
                    stopDrag()
                    if (mouse.button !== Qt.LeftButton)
                        return
                    if (mouse.modifiers & (Qt.ShiftModifier | Qt.ControlModifier | Qt.AltModifier))
                        return
                    const vis = hitVisibleRowAtY(mouse.y)
                    if (vis < 0)
                        return
                    const docRow = gridModel.docRowForVisibleRow(vis)
                    if (docRow < 0)
                        return
                    gridModel.selectSingle(docRow)
                    if (videoVM.hasVideo)
                        videoVM.seekToActiveLine()
                    if (audioVM.hasAudio && (audioVM.activeEndMs > audioVM.activeStartMs || audioVM.activeStartMs > 0))
                        audioVM.centerOnActiveLine()
                }
            }

            Timer {
                id: autoScrollTimer
                objectName: "subtitleGridAutoScrollTimer"
                interval: 16
                repeat: true
                onTriggered: {
                    if (!gridMouseArea.dragging || !gridMouseArea.pressed || gridMouseArea.autoScrollDirection === 0) {
                        gridMouseArea.stopDrag()
                        return
                    }
                    const minY = listView.originY
                    const maxY = Math.max(minY, listView.originY + listView.contentHeight - listView.height)
                    const nextY = Math.max(minY, Math.min(maxY, listView.contentY + gridMouseArea.autoScrollDirection * gridMouseArea.autoScrollStep))
                    if (nextY !== listView.contentY)
                        listView.contentY = nextY
                    const vis = gridMouseArea.visibleRowAtY(gridMouseArea.lastMouseY)
                    if (vis >= 0)
                        gridModel.updateDragSelection(vis)
                }
            }

            delegate: Rectangle {
                id: rowDelegate
                objectName: "subtitleGridRow"
                width: listView.width
                height: grid.rowHeight
                readonly property Item foldButton: foldMarker
                readonly property int docRow: model.docRow
                readonly property bool isActive: model.isActive
                readonly property bool isSelected: model.isSelected
                readonly property bool inFrame: !!model.inFrame
                readonly property bool isCollision: !!model.isCollision
                readonly property bool foldClosed: model.foldRole === grid.closedFoldStart
                readonly property bool foldStart: model.foldRole === grid.openFoldStart || foldClosed
                readonly property bool foldEnd: model.foldRole === grid.foldEnd
                readonly property color baseAltBackground: index % 2 === 0 ? themeVM.surfaceContainerLow : themeVM.rowAlt
                readonly property color defaultBackground: isActive ? themeVM.rowActive
                                                           : isSelected ? themeVM.rowSelected
                                                           : inFrame ? Qt.tint(baseAltBackground, Qt.rgba(themeVM.primary.r, themeVM.primary.g, themeVM.primary.b, 0.14))
                                                           : baseAltBackground
                readonly property var foregroundOverride: isCollision
                                                          ? (grid.gridColors["Collision"] || themeVM.danger)
                                                          : grid.gridColors[isSelected ? "Selection" : "Standard"]
                color: (isSelected && model.isComment
                            ? (grid.gridColors["Background/Selected Comment"] || grid.gridColors["Background/Selection"])
                        : isSelected ? grid.gridColors["Background/Selection"]
                        : model.isComment ? grid.gridColors["Background/Comment"]
                        : inFrame ? grid.gridColors["Background/Inframe"]
                        : grid.gridColors["Background/Background"])
                       || defaultBackground

                Rectangle {
                    objectName: "subtitleGridLeftColumn"
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: grid.colFold + grid.colRow + 8
                    visible: grid.gridColors["Left Column"] !== undefined
                    color: grid.gridColors["Left Column"] || "transparent"
                }

                Rectangle {
                    objectName: "subtitleGridRowLine"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    visible: grid.gridColors["Lines"] !== undefined
                    color: grid.gridColors["Lines"] || "transparent"
                }

                Rectangle {
                    anchors.fill: parent
                    z: 1
                    visible: rowDelegate.isActive && grid.gridColors["Active Border"] !== undefined
                    color: "transparent"
                    border.color: grid.gridColors["Active Border"] || "transparent"
                }

                RowLayout {
                    anchors.fill: parent
                    spacing: 8

                    Item {
                        id: foldGutter
                        Layout.minimumWidth: grid.colFold
                        Layout.maximumWidth: grid.colFold
                        Layout.fillHeight: true

                        // Deeply nested folds share the last lane so the marker
                        // always fits inside the fixed-width gutter.
                        readonly property int laneLimit: 2
                        readonly property int laneSpacing: 3
                        readonly property int markerX: 6 + Math.min(model.foldDepth, laneLimit) * laneSpacing
                        readonly property int guideCount: Math.min(model.foldDepth, laneLimit + 1)

                        Repeater {
                            model: foldGutter.guideCount

                            Item {
                                required property int index
                                readonly property bool endsHere: rowDelegate.foldEnd
                                                                   && index === foldGutter.guideCount - 1
                                x: 6 + index * foldGutter.laneSpacing
                                width: 1
                                height: foldGutter.height

                                Rectangle {
                                    width: 1
                                    height: parent.endsHere ? Math.floor(parent.height / 2) + 1 : parent.height
                                    color: themeVM.outline
                                }
                                Rectangle {
                                    visible: parent.endsHere
                                    y: Math.floor(parent.height / 2)
                                    width: foldGutter.laneSpacing
                                    height: 1
                                    color: themeVM.outline
                                }
                            }
                        }
                        Rectangle {
                            visible: rowDelegate.foldStart && !rowDelegate.foldClosed
                            x: foldGutter.markerX
                            y: Math.floor(parent.height / 2)
                            width: 1
                            height: parent.height - y
                            color: themeVM.outline
                        }
                        Button {
                            id: foldMarker
                            objectName: "subtitleGridFoldMarker"
                            visible: rowDelegate.foldStart
                            x: foldGutter.markerX - 6
                            anchors.verticalCenter: parent.verticalCenter
                            width: 13
                            height: 14
                            padding: 0
                            topInset: 0
                            bottomInset: 0
                            leftInset: 0
                            rightInset: 0
                            focusPolicy: Qt.NoFocus
                            hoverEnabled: true
                            text: rowDelegate.foldClosed ? "+" : "\u2212"
                            Accessible.name: rowDelegate.foldClosed ? i18n.t("Open Fold") : i18n.t("Close Fold")
                            ToolTip.text: Accessible.name
                            ToolTip.visible: hovered
                            ToolTip.delay: 450
                            background: Rectangle {
                                radius: themeVM.radiusSmall
                                border.color: foldMarker.hovered ? themeVM.primary : themeVM.outline
                                color: grid.gridColors[rowDelegate.foldClosed ? "Background/Closed Fold" : "Background/Open Fold"]
                                       || (foldMarker.down ? themeVM.surfaceContainerHighest
                                           : foldMarker.hovered || rowDelegate.foldClosed ? themeVM.primaryContainer
                                           : themeVM.surfaceContainer)
                            }
                            contentItem: Text {
                                text: foldMarker.text
                                color: foldMarker.hovered || rowDelegate.foldClosed ? themeVM.onPrimaryContainer
                                       : themeVM.onSurface
                                font.pixelSize: 12
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: {
                                grid.takeGridFocus()
                                gridModel.toggleFoldAtDocRow(rowDelegate.docRow)
                            }
                        }
                    }
                    RowLayout {
                        Layout.minimumWidth: grid.colRow
                        Layout.maximumWidth: grid.colRow
                        spacing: 3

                        Label {
                            objectName: "subtitleGridRowNumber"
                            text: rowDelegate.docRow + 1
                            Layout.fillWidth: true
                            font.family: grid.gridFontFamily
                            font.pointSize: grid.gridFontSize
                            color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.primary)
                        }
                        Label {
                            objectName: "subtitleGridFoldHiddenCount"
                            visible: rowDelegate.foldClosed && model.foldedHiddenCount > 0
                            text: "+" + model.foldedHiddenCount
                            Layout.preferredWidth: grid.foldCountWidth
                            Layout.maximumWidth: grid.foldCountWidth
                            font.pixelSize: 10
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 7
                            horizontalAlignment: Text.AlignRight
                            color: themeVM.primary
                        }
                    }
                    Label {
                        text: model.startTime
                        Layout.preferredWidth: grid.colTime
                        font.family: grid.gridFontFamily
                        font.pointSize: grid.gridFontSize
                        color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.onSurface)
                    }
                    Label {
                        text: model.endTime
                        Layout.preferredWidth: grid.colTime
                        font.family: grid.gridFontFamily
                        font.pointSize: grid.gridFontSize
                        color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.onSurface)
                    }
                    Label {
                        text: model.layer
                        Layout.preferredWidth: grid.colLayer
                        font.family: grid.gridFontFamily
                        font.pointSize: grid.gridFontSize
                        color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.onSurface)
                    }
                    Label {
                        text: model.styleName
                        Layout.preferredWidth: grid.colStyle
                        font.family: grid.gridFontFamily
                        font.pointSize: grid.gridFontSize
                        color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.onSurface)
                        elide: Text.ElideRight
                    }
                    Label {
                        text: model.actor
                        Layout.preferredWidth: grid.colActor
                        font.family: grid.gridFontFamily
                        font.pointSize: grid.gridFontSize
                        color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.onSurfaceVariant)
                        elide: Text.ElideRight
                    }
                    Label {
                        text: model.effect
                        Layout.preferredWidth: grid.colEffect
                        font.family: grid.gridFontFamily
                        font.pointSize: grid.gridFontSize
                        color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.onSurfaceVariant)
                        elide: Text.ElideRight
                    }
                    Item {
                        Layout.minimumWidth: grid.colCps
                        Layout.maximumWidth: grid.colCps
                        Layout.fillHeight: true
                        readonly property int cps: model.cps
                        readonly property real warningFraction: grid.cpsFraction(cps)
                        readonly property color warningColor: grid.gridColors["CPS Error"] || themeVM.danger
                        readonly property color normalText: rowDelegate.foregroundOverride
                                                            || (model.isComment ? themeVM.rowComment : themeVM.onSurface)

                        Rectangle {
                            objectName: "subtitleGridCpsBackground"
                            anchors.fill: parent
                            opacity: parent.warningFraction
                            color: parent.warningColor
                        }
                        Label {
                            objectName: "subtitleGridCps"
                            anchors.centerIn: parent
                            text: parent.cps < 0 ? "" : String(parent.cps)
                            font.family: grid.gridFontFamily
                            font.pointSize: grid.gridFontSize
                            // Original CPS text fades to black as the warning saturates.
                            color: Qt.rgba(parent.normalText.r * (1 - parent.warningFraction),
                                           parent.normalText.g * (1 - parent.warningFraction),
                                           parent.normalText.b * (1 - parent.warningFraction), 1)
                        }
                    }
                    Label {
                        objectName: "subtitleGridText"
                        text: model.displayText
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        font.family: grid.gridFontFamily
                        font.pointSize: grid.gridFontSize
                        color: rowDelegate.foregroundOverride || (model.isComment ? themeVM.rowComment : themeVM.onSurface)
                        elide: Text.ElideRight
                    }
                }
            }
            }

            Item {
                anchors.fill: parent
                z: 1
                WheelHandler {
                    id: gridWheelHandler
                    onWheel: function(event) {
                        if (listView.count <= 0 || listView.contentHeight <= listView.height) {
                            event.accepted = false
                            return
                        }
                        let dy = 0
                        if (event.pixelDelta.y !== 0) {
                            dy = -event.pixelDelta.y
                        } else if (event.angleDelta.y !== 0) {
                            dy = -(event.angleDelta.y / 120.0) * grid.rowHeight * 3
                        } else {
                            event.accepted = false
                            return
                        }
                        const minY = listView.originY
                        const maxY = Math.max(minY, listView.originY + listView.contentHeight - listView.height)
                        const nextY = Math.max(minY, Math.min(maxY, listView.contentY + dy))
                        listView.cancelFlick()
                        listView.contentY = nextY
                        event.accepted = true
                    }
                }
            }
        }
    }
}
