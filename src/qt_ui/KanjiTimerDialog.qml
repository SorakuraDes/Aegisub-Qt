import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

Window {
    id: root
    objectName: "kanjiTimerDialog"
    title: i18n.t("Kanji timing")
    modality: Qt.WindowModal
    width: Math.max(720, minimumWidth)
    height: Math.max(520, minimumHeight)
    minimumWidth: Math.ceil(mainLayout.implicitWidth + 32)
    minimumHeight: Math.ceil(mainLayout.implicitHeight + 32)
    color: themeVM.surface
    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.background: themeVM.surfaceContainer
    Material.foreground: themeVM.onSurface

    function openDialog() {
        kanjiTimerVM.open()
        visible = true
        if (nativeWindowRaise) raise()
        requestActivate()
        matchDisplay.forceActiveFocus()
    }

    onClosing: function(close) {
        kanjiTimerVM.cancel()
    }

    Connections {
        target: kanjiTimerVM
        function onPairReset() {
            matchDisplay.forceActiveFocus()
            matchFlick.contentX = Math.max(0, matchFlick.contentWidth - matchFlick.width)
        }
        function onMatchStateChanged() {
            Qt.callLater(function() {
                if (matchFlick.contentWidth > matchFlick.width) {
                    const targetX = Math.max(0, activeSelectionAnchor.x + activeSelectionAnchor.width - matchFlick.width + 24)
                    matchFlick.contentX = Math.min(matchFlick.contentWidth - matchFlick.width, targetX)
                } else {
                    matchFlick.contentX = 0
                }
            })
        }
    }

    Shortcut {
        sequence: StandardKey.Cancel
        enabled: !sourceStyleCombo.popup.visible && !destStyleCombo.popup.visible
        onActivated: root.close()
    }

    component TokenBox: Rectangle {
        id: tokenBoxRoot
        property string tokenText: ""
        property bool highlighted: false
        property bool matched: false
        property bool emptyToken: tokenText.length === 0
        implicitWidth: emptyToken ? 10 : Math.max(22, tokenLabel.implicitWidth + 10)
        implicitHeight: 28
        radius: themeVM.radiusSmall
        color: tokenBoxRoot.highlighted ? themeVM.primaryContainer
             : tokenBoxRoot.matched ? themeVM.surfaceContainerHigh
             : themeVM.surfaceContainerLow
        border.width: 1
        border.color: tokenBoxRoot.highlighted ? themeVM.primary : themeVM.outlineVariant

        Label {
            id: tokenLabel
            anchors.centerIn: parent
            text: tokenBoxRoot.tokenText
            textFormat: Text.PlainText
            font.pixelSize: 13
            font.weight: tokenBoxRoot.highlighted ? Font.Medium : Font.Normal
            color: tokenBoxRoot.highlighted ? themeVM.onPrimaryContainer : themeVM.onSurface
        }
    }

    ColumnLayout {
        id: mainLayout
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        ThemedGroupBox {
            id: textGroupBox
            Layout.fillWidth: true
            title: i18n.t("Text")

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Label {
                        objectName: "kanjiTimerPairInfoLabel"
                        Layout.fillWidth: true
                        text: kanjiTimerVM.activePair
                            ? i18n.t("Source: ") + "#" + (kanjiTimerVM.currentSourceRow + 1)
                              + "   |   " + i18n.t("Dest: ") + "#" + (kanjiTimerVM.currentDestRow + 1)
                            : i18n.t("Press Start! to begin matching.")
                        font.pixelSize: 12
                        color: themeVM.onSurfaceVariant
                        elide: Text.ElideRight
                    }
                    Label {
                        objectName: "kanjiTimerQueuedLabel"
                        text: i18n.t("Queued lines:") + " " + kanjiTimerVM.queuedLineCount
                        font.pixelSize: 12
                        color: kanjiTimerVM.queuedLineCount > 0 ? themeVM.primary : themeVM.onSurfaceVariant
                    }
                }

                Rectangle {
                    id: matchDisplay
                    objectName: "kanjiTimerMatchDisplay"
                    Layout.fillWidth: true
                    implicitHeight: 74
                    focus: true
                    radius: themeVM.radiusCard
                    color: themeVM.surface
                    border.width: activeFocus ? 2 : 1
                    border.color: activeFocus ? themeVM.primary : themeVM.outlineVariant

                    Keys.onPressed: function(event) {
                        if (event.key === Qt.Key_Right) {
                            kanjiTimerVM.increaseDestMatch()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Left) {
                            kanjiTimerVM.decreaseDestMatch()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Up) {
                            kanjiTimerVM.increaseSourceMatch()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Down) {
                            kanjiTimerVM.decreaseSourceMatch()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            if (kanjiTimerVM.remainingSourceCount === 0 && kanjiTimerVM.remainingDestCount === 0)
                                kanjiTimerVM.acceptLine()
                            else
                                kanjiTimerVM.link()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Backspace) {
                            kanjiTimerVM.unlink()
                            event.accepted = true
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: matchDisplay.forceActiveFocus()
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 6

                        ColumnLayout {
                            spacing: 6
                            Layout.alignment: Qt.AlignVCenter

                            Label {
                                text: i18n.t("Source: ")
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: matchDisplay.activeFocus ? themeVM.onSurface : themeVM.onSurfaceVariant
                                Layout.preferredHeight: 28
                                verticalAlignment: Text.AlignVCenter
                            }
                            Label {
                                text: i18n.t("Dest: ")
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: matchDisplay.activeFocus ? themeVM.onSurface : themeVM.onSurfaceVariant
                                Layout.preferredHeight: 28
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        Flickable {
                            id: matchFlick
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            contentWidth: Math.max(width, tokensRow.implicitWidth)
                            contentHeight: height
                            flickableDirection: Flickable.HorizontalFlick
                            boundsBehavior: Flickable.StopAtBounds

                            Row {
                                id: tokensRow
                                height: parent.height
                                spacing: 6

                                // Already-matched aligned columns
                                Repeater {
                                    model: kanjiTimerVM.matchedGroups
                                    delegate: Column {
                                        required property var modelData
                                        spacing: 6
                                        width: Math.max(matchedSrcBox.implicitWidth, matchedDstBox.implicitWidth)

                                        TokenBox {
                                            id: matchedSrcBox
                                            width: parent.width
                                            tokenText: modelData.srcText
                                            matched: true
                                        }
                                        TokenBox {
                                            id: matchedDstBox
                                            width: parent.width
                                            tokenText: modelData.dstText
                                            matched: true
                                        }
                                    }
                                }

                                // Gap between matched and unmatched parts
                                Item {
                                    width: kanjiTimerVM.matchedGroups.length > 0 ? 6 : 0
                                    height: 1
                                }

                                // Active / remaining column
                                Column {
                                    id: activeSelectionAnchor
                                    spacing: 6

                                    Row {
                                        spacing: 2
                                        height: 28
                                        Repeater {
                                            model: kanjiTimerVM.unmatchedSource
                                            delegate: TokenBox {
                                                required property var modelData
                                                required property int index
                                                tokenText: modelData.text
                                                highlighted: index < kanjiTimerVM.sourceSelLength
                                            }
                                        }
                                    }

                                    Row {
                                        spacing: 2
                                        height: 28
                                        TokenBox {
                                            visible: kanjiTimerVM.activePair && kanjiTimerVM.selectedDestText.length > 0
                                            tokenText: kanjiTimerVM.selectedDestText
                                            highlighted: true
                                        }
                                        TokenBox {
                                            visible: kanjiTimerVM.activePair && kanjiTimerVM.remainingDestText.length > 0
                                            tokenText: kanjiTimerVM.remainingDestText
                                            highlighted: false
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    CheckBox {
                        id: interpolateCheck
                        objectName: "kanjiTimerInterpolateCheck"
                        text: i18n.t("Attempt to interpolate kanji.")
                        checked: kanjiTimerVM.interpolate
                        onToggled: {
                            kanjiTimerVM.interpolate = checked
                            matchDisplay.forceActiveFocus()
                        }
                    }

                    Label {
                        objectName: "kanjiTimerStatusLabel"
                        Layout.fillWidth: true
                        visible: kanjiTimerVM.statusMessage.length > 0
                        text: i18n.t(kanjiTimerVM.statusMessage)
                        color: themeVM.danger
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignRight
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                ThemedGroupBox {
                    Layout.fillWidth: true
                    title: i18n.t("Styles")

                    GridLayout {
                        anchors.fill: parent
                        columns: 2
                        columnSpacing: 10
                        rowSpacing: 8

                        Label {
                            text: i18n.t("Source: ")
                            color: themeVM.onSurface
                        }
                        ComboBox {
                            id: sourceStyleCombo
                            objectName: "kanjiTimerSourceCombo"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 180
                            model: kanjiTimerVM.styles
                            currentIndex: model.indexOf(kanjiTimerVM.sourceStyle)
                            displayText: currentIndex >= 0 ? currentText : i18n.t("Select style...")
                            onActivated: function(index) {
                                kanjiTimerVM.sourceStyle = textAt(index)
                            }
                        }

                        Label {
                            text: i18n.t("Dest: ")
                            color: themeVM.onSurface
                        }
                        ComboBox {
                            id: destStyleCombo
                            objectName: "kanjiTimerDestCombo"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 180
                            model: kanjiTimerVM.styles
                            currentIndex: model.indexOf(kanjiTimerVM.destStyle)
                            displayText: currentIndex >= 0 ? currentText : i18n.t("Select style...")
                            onActivated: function(index) {
                                kanjiTimerVM.destStyle = textAt(index)
                            }
                        }
                    }
                }

                ThemedGroupBox {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    title: i18n.t("Shortcut Keys")

                    ColumnLayout {
                        anchors.fill: parent
                        Label {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            text: i18n.t("When the destination textbox has focus, use the following keys:\n\nRight Arrow: Increase dest. selection length\nLeft Arrow: Decrease dest. selection length\nUp Arrow: Increase source selection length\nDown Arrow: Decrease source selection length\nEnter: Link, accept line when done\nBackspace: Unlink last")
                            wrapMode: Text.WordWrap
                            font.pixelSize: 12
                            color: themeVM.onSurface
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            ThemedGroupBox {
                Layout.fillHeight: true
                Layout.preferredWidth: 200
                title: i18n.t("Commands")

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 6

                    Item { Layout.fillHeight: true }

                    ToolDialogButton {
                        objectName: "kanjiTimerStartButton"
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: i18n.t("Start!")
                        onClicked: {
                            kanjiTimerVM.start()
                            matchDisplay.forceActiveFocus()
                        }
                    }
                    ToolDialogButton {
                        objectName: "kanjiTimerLinkButton"
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: i18n.t("Link")
                        enabled: kanjiTimerVM.activePair
                        onClicked: {
                            kanjiTimerVM.link()
                            matchDisplay.forceActiveFocus()
                        }
                    }
                    ToolDialogButton {
                        objectName: "kanjiTimerUnlinkButton"
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: i18n.t("Unlink")
                        enabled: kanjiTimerVM.activePair && kanjiTimerVM.matchedGroups.length > 0
                        onClicked: {
                            kanjiTimerVM.unlink()
                            matchDisplay.forceActiveFocus()
                        }
                    }
                    ToolDialogButton {
                        objectName: "kanjiTimerSkipSourceButton"
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: i18n.t("Skip Source Line")
                        enabled: kanjiTimerVM.activePair
                        onClicked: {
                            kanjiTimerVM.skipSource()
                            matchDisplay.forceActiveFocus()
                        }
                    }
                    ToolDialogButton {
                        objectName: "kanjiTimerSkipDestButton"
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: i18n.t("Skip Dest Line")
                        enabled: kanjiTimerVM.activePair
                        onClicked: {
                            kanjiTimerVM.skipDest()
                            matchDisplay.forceActiveFocus()
                        }
                    }
                    ToolDialogButton {
                        objectName: "kanjiTimerGoBackButton"
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: i18n.t("Go Back a Line")
                        enabled: kanjiTimerVM.activePair || kanjiTimerVM.queuedLineCount > 0
                        onClicked: {
                            kanjiTimerVM.goBack()
                            matchDisplay.forceActiveFocus()
                        }
                    }
                    ToolDialogButton {
                        objectName: "kanjiTimerAcceptButton"
                        Layout.fillWidth: true
                        focusPolicy: Qt.NoFocus
                        text: i18n.t("Accept Line")
                        enabled: kanjiTimerVM.activePair
                        onClicked: {
                            kanjiTimerVM.acceptLine()
                            matchDisplay.forceActiveFocus()
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Item { Layout.fillWidth: true }

            ToolDialogButton {
                objectName: "kanjiTimerOkButton"
                text: i18n.t("OK")
                primary: true
                onClicked: {
                    kanjiTimerVM.apply()
                    root.visible = false
                }
            }
            ToolDialogButton {
                objectName: "kanjiTimerCancelButton"
                text: i18n.t("Cancel")
                onClicked: root.close()
            }
        }
    }
}
