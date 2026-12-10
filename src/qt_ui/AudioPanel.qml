import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import Aegisub 1.0

Item {
    id: root
    readonly property string hotkeyContext: "Audio"
    readonly property var audioColors: preferencesVM.audioColors
    readonly property bool compactTransport: width < 450
    component AudioTool: CompactIconButton {
        implicitWidth: 28
        implicitHeight: 28
        Layout.alignment: Qt.AlignVCenter
        enabled: audioVM.hasAudio
    }
    // Custom Material 3 vertical slider: Qt 6.6's built-in Material Slider
    // pins the vertical track to leftPadding instead of centering under the thumb.
    component VerticalAudioSlider: Slider {
        id: vslider
        Layout.alignment: Qt.AlignHCenter
        Layout.fillHeight: true
        Layout.minimumHeight: 32
        implicitWidth: 26
        orientation: Qt.Vertical
        padding: 0
        topPadding: 8
        bottomPadding: 8
        leftInset: 0
        rightInset: 0
        topInset: 0
        bottomInset: 0
        from: 0
        to: 100
        stepSize: 1
        background: Item {
            implicitWidth: 26
            implicitHeight: 100
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: vslider.topPadding
                width: 4
                height: vslider.availableHeight
                radius: 2
                color: vslider.enabled ? themeVM.outlineVariant : themeVM.surfaceContainerHighest
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: Math.max(0, Math.min(parent.height, parent.height * vslider.position))
                    radius: 2
                    color: vslider.enabled ? themeVM.primary : themeVM.outline
                }
            }
        }
        handle: Rectangle {
            x: vslider.leftPadding + (vslider.availableWidth - width) / 2
            y: vslider.topPadding + vslider.visualPosition * (vslider.availableHeight - height)
            implicitWidth: 14
            implicitHeight: 14
            width: 14
            height: 14
            radius: 7
            color: vslider.enabled ? themeVM.primary : themeVM.outline
            border.width: vslider.pressed ? 2 : 1
            border.color: themeVM.surfaceContainer
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 1
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 1
            AudioWaveform {
                objectName: "audioWaveform"
                Accessible.role: Accessible.Graphic
                Accessible.name: i18n.t("Audio waveform")
                Layout.fillWidth: true
                Layout.fillHeight: true
                viewModel: audioVM
                karaokeViewModel: karaokeVM
                colors: ({ background: themeVM.surface, surface: themeVM.surfaceContainerHigh,
                    foreground: themeVM.onSurface, muted: themeVM.onSurfaceVariant,
                    primary: themeVM.primary, secondary: themeVM.secondary,
                    outline: themeVM.outlineVariant,
                    start: root.audioColors["Line boundary Start"] || themeVM.danger,
                    end: root.audioColors["Line boundary End"] || themeVM.endLine,
                    inactive: root.audioColors["Line Boundary Inactive Line"] || "",
                    playhead: root.audioColors["Play Cursor"] || themeVM.onSurface,
                    keyframe: root.audioColors["Keyframe"] || themeVM.kfLine,
                    syllable: root.audioColors["Syllable Boundaries"] || themeVM.primary,
                    seconds: root.audioColors["Seconds Line"] || "" })
            }
            // Vertical zoom / spectrum intensity + volume strip (mirrors src/audio_box.cpp).
            Rectangle {
                objectName: "audioVerticalControlsStrip"
                Layout.preferredWidth: 64
                Layout.minimumWidth: 64
                Layout.maximumWidth: 64
                Layout.fillHeight: true
                color: themeVM.surfaceContainer
                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: 4
                    anchors.bottomMargin: 4
                    anchors.leftMargin: 2
                    anchors.rightMargin: 2
                    spacing: 2
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 0
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 0
                            CompactIconButton {
                                Layout.alignment: Qt.AlignHCenter
                                implicitWidth: 20
                                implicitHeight: 16
                                icon.width: 14
                                icon.height: 14
                                icon.source: "qrc:/icons/tune.svg"
                                icon.color: themeVM.onSurfaceVariant
                                focusPolicy: Qt.NoFocus
                                enabled: audioVM.hasAudio
                                text: i18n.t("Vertical zoom")
                                actionDescription: i18n.t("Vertical zoom") + ": " + audioVM.verticalZoom + "%"
                                onClicked: audioVM.verticalZoom = 50
                            }
                            VerticalAudioSlider {
                                id: verticalZoomSlider
                                objectName: "audioVerticalZoomSlider"
                                value: audioVM.verticalZoom
                                enabled: audioVM.hasAudio
                                Accessible.name: i18n.t("Vertical zoom")
                                ToolTip.visible: hovered || pressed
                                ToolTip.delay: 400
                                ToolTip.text: i18n.t("Vertical zoom") + ": " + audioVM.verticalZoom + "%"
                                onMoved: audioVM.verticalZoom = Math.round(value)
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 0
                            CompactIconButton {
                                Layout.alignment: Qt.AlignHCenter
                                implicitWidth: 20
                                implicitHeight: 16
                                icon.width: 14
                                icon.height: 14
                                icon.source: "qrc:/icons/volume_up.svg"
                                icon.color: themeVM.onSurfaceVariant
                                focusPolicy: Qt.NoFocus
                                enabled: audioVM.hasAudio && !audioVM.linkVerticalZoom
                                text: i18n.t("Audio Volume")
                                actionDescription: i18n.t("Audio Volume") + ": " + audioVM.volumePercent + "%"
                                onClicked: audioVM.volumePercent = 50
                            }
                            VerticalAudioSlider {
                                id: volumeSlider
                                objectName: "audioVolumeSlider"
                                value: audioVM.volumePercent
                                enabled: audioVM.hasAudio && !audioVM.linkVerticalZoom
                                Accessible.name: i18n.t("Audio Volume")
                                ToolTip.visible: hovered || pressed
                                ToolTip.delay: 400
                                ToolTip.text: i18n.t("Audio Volume") + ": " + audioVM.volumePercent + "%"
                                onMoved: audioVM.volumePercent = Math.round(value)
                            }
                        }
                    }
                    CompactIconButton {
                        objectName: "audioVerticalLinkToggle"
                        Layout.alignment: Qt.AlignHCenter
                        implicitWidth: 28
                        implicitHeight: 24
                        icon.source: "qrc:/icons/link.svg"
                        text: i18n.t("Link vertical zoom and volume sliders")
                        actionDescription: {
                            hotkeyVM.revision
                            const base = i18n.t("Link vertical zoom and volume sliders")
                            const keys = hotkeyVM.tooltipShortcut("audio/opt/vertical_link", "Audio")
                            return keys.length > 0 ? base + " (" + keys + ")" : base
                        }
                        checkable: true
                        checked: audioVM.linkVerticalZoom
                        enabled: true
                        onToggled: audioVM.linkVerticalZoom = checked
                    }
                }
            }
        }
        // Karaoke split bar: only expanded in karaoke mode. The syllable text is
        // rendered with the Audio/Karaoke font options; clicking a character
        // boundary inserts a split and clicking a separator merges.
        Rectangle {
            objectName: "karaokeStrip"
            visible: karaokeVM.karaokeMode
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? 38 : 0
            Layout.minimumHeight: visible ? 38 : 0
            Layout.maximumHeight: visible ? 38 : 0
            color: themeVM.surfaceContainerHigh
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 3
                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: syllableRow.implicitWidth
                    contentHeight: height
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Row {
                        id: syllableRow
                        height: parent.height
                        Repeater {
                            model: karaokeVM.syllables
                            delegate: Row {
                                height: syllableRow.height
                                Item {
                                    width: syllableText.implicitWidth + 8
                                    height: parent.height
                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: 2
                                        radius: themeVM.radiusSmall
                                        color: themeVM.primaryContainer
                                        visible: modelData.index === karaokeVM.activeSyllableIndex
                                    }
                                    Text {
                                        id: syllableText
                                        anchors.centerIn: parent
                                        text: modelData.text
                                        font.family: karaokeVM.fontFace
                                        font.pointSize: karaokeVM.fontSize
                                        color: themeVM.onSurface
                                        textFormat: Text.PlainText
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: {
                                            const pos = syllableText.positionAt(
                                                mouse.x - syllableText.x,
                                                mouse.y - syllableText.y)
                                            karaokeVM.splitSyllableAtChar(modelData.index, pos)
                                        }
                                    }
                                }
                                Item {
                                    width: visible ? 9 : 0
                                    height: parent.height
                                    visible: index < karaokeVM.syllables.length - 1
                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 1
                                        height: 22
                                        color: themeVM.primary
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: karaokeVM.joinSyllable(index)
                                    }
                                }
                            }
                        }
                    }
                }
                ToolDialogButton {
                    objectName: "karaokeAcceptButton"
                    text: "✓"
                    implicitWidth: 30
                    implicitHeight: 26
                    font.pixelSize: 14
                    leftPadding: 0
                    rightPadding: 0
                    enabled: karaokeVM.hasPendingSplit
                    Accessible.name: i18n.t("Commit splits")
                    onClicked: karaokeVM.acceptSplit()
                }
                ToolDialogButton {
                    objectName: "karaokeCancelButton"
                    text: "×"
                    implicitWidth: 30
                    implicitHeight: 26
                    font.pixelSize: 14
                    leftPadding: 0
                    rightPadding: 0
                    enabled: karaokeVM.canCancelSplit
                    Accessible.name: i18n.t("Discard all uncommitted splits")
                    onClicked: karaokeVM.cancelSplit()
                }
                Rectangle {
                    width: 1
                    height: 20
                    color: themeVM.outlineVariant
                }
                ToolDialogButton {
                    objectName: "karaokeTagK"
                    text: "\\k"
                    implicitWidth: 32
                    implicitHeight: 26
                    font.pixelSize: 10
                    leftPadding: 0
                    rightPadding: 0
                    primary: karaokeVM.tagType === 0
                    enabled: karaokeVM.syllableCount > 0
                    onClicked: karaokeVM.tagType = 0
                }
                ToolDialogButton {
                    objectName: "karaokeTagKF"
                    text: "\\kf"
                    implicitWidth: 32
                    implicitHeight: 26
                    font.pixelSize: 10
                    leftPadding: 0
                    rightPadding: 0
                    primary: karaokeVM.tagType === 1
                    enabled: karaokeVM.syllableCount > 0
                    onClicked: karaokeVM.tagType = 1
                }
                ToolDialogButton {
                    objectName: "karaokeTagKO"
                    text: "\\ko"
                    implicitWidth: 32
                    implicitHeight: 26
                    font.pixelSize: 10
                    leftPadding: 0
                    rightPadding: 0
                    primary: karaokeVM.tagType === 2
                    enabled: karaokeVM.syllableCount > 0
                    onClicked: karaokeVM.tagType = 2
                }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.minimumHeight: root.compactTransport ? 64 : 36
            Layout.preferredHeight: Layout.minimumHeight
            Layout.maximumHeight: Layout.minimumHeight
            objectName: "audioTransportStrip"
            color: themeVM.surfaceContainer
            GridLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                anchors.topMargin: 0
                anchors.bottomMargin: 0
                columns: root.compactTransport ? 1 : 2
                rowSpacing: 0
                columnSpacing: 4
                RowLayout {
                    spacing: 2
                    AudioTool {
                        objectName: "audioPlayLineButton"
                        implicitWidth: root.compactTransport ? 28 : Math.max(58, implicitContentWidth + 8)
                        display: root.compactTransport ? AbstractButton.IconOnly : AbstractButton.TextBesideIcon
                        font.pixelSize: 11
                        spacing: 3
                        icon.source: "qrc:/icons/play_arrow.svg"
                        text: i18n.language === "en_US" ? "Line" : i18n.t("Current line")
                        actionDescription: i18n.t("Play current line")
                        onClicked: audioVM.playSelection()
                    }
                    AudioTool {
                        icon.source: "qrc:/icons/stop.svg"
                        text: i18n.t("Stop")
                        enabled: audioVM.hasAudio && audioVM.isPlaying
                        onClicked: audioVM.stop()
                    }
                    AudioTool {
                        icon.source: "qrc:/icons/zoom_out.svg"
                        text: i18n.t("Zoom Out")
                        onClicked: audioVM.zoomBy(0.8)
                    }
                    AudioTool {
                        icon.source: "qrc:/icons/zoom_in.svg"
                        text: i18n.t("Zoom In")
                        onClicked: audioVM.zoomBy(1.25)
                    }
                    ButtonGroup { id: displayModes }
                    AudioTool {
                        icon.source: "qrc:/icons/graphic_eq.svg"
                        text: i18n.t("Wave")
                        checkable: true
                        checked: !audioVM.spectrumMode
                        ButtonGroup.group: displayModes
                        onClicked: audioVM.spectrumMode = false
                    }
                    AudioTool {
                        icon.source: "qrc:/icons/equalizer.svg"
                        text: i18n.t("Spec")
                        checkable: true
                        checked: audioVM.spectrumMode
                        ButtonGroup.group: displayModes
                        onClicked: audioVM.spectrumMode = true
                    }
                    AudioTool {
                        icon.source: "qrc:/icons/follow_playhead.svg"
                        text: i18n.t("Follow Playhead")
                        checkable: true
                        checked: audioVM.followPlayhead
                        onToggled: audioVM.followPlayhead = checked
                    }
                    AudioTool {
                        objectName: "audioAutoCommitToggle"
                        icon.source: "qrc:/icons/autorenew.svg"
                        text: i18n.t("Automatically commit all changes")
                        actionDescription: {
                            hotkeyVM.revision
                            const base = i18n.t("Automatically commit all changes")
                            const keys = hotkeyVM.tooltipShortcut("audio/opt/autocommit", "Audio")
                            return keys.length > 0 ? base + " (" + keys + ")" : base
                        }
                        checkable: true
                        checked: audioVM.autoCommit
                        enabled: true
                        onToggled: audioVM.autoCommit = checked
                    }
                    AudioTool {
                        objectName: "audioAutoNextToggle"
                        icon.source: "qrc:/icons/skip_next.svg"
                        text: i18n.t("Auto go to next line on commit")
                        actionDescription: {
                            hotkeyVM.revision
                            const base = i18n.t("Automatically go to next line on commit")
                            const keys = hotkeyVM.tooltipShortcut("audio/opt/autonext", "Audio")
                            return keys.length > 0 ? base + " (" + keys + ")" : base
                        }
                        checkable: true
                        checked: audioVM.nextLineOnCommit
                        enabled: true
                        onToggled: audioVM.nextLineOnCommit = checked
                    }
                    AudioTool {
                        objectName: "audioKaraokeToggle"
                        icon.source: "qrc:/icons/music_note.svg"
                        text: i18n.t("Karaoke")
                        checkable: true
                        checked: karaokeVM.karaokeMode
                        enabled: audioVM.hasAudio && gridModel.activeRow >= 0
                        onToggled: karaokeVM.karaokeMode = checked
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                        spacing: 2
                    CheckBox {
                        objectName: "audioSnapKeyframes"
                        Layout.alignment: Qt.AlignVCenter
                        implicitHeight: 28
                        text: i18n.t("Snap KF")
                        font.pixelSize: 10
                        spacing: 2
                        padding: 0
                        topPadding: 0
                        bottomPadding: 0
                        topInset: 0
                        bottomInset: 0
                        checked: audioVM.snapToKeyframes
                        enabled: audioVM.keyframeCount > 0
                        onToggled: audioVM.snapToKeyframes = checked
                    }
                    Label {
                        Layout.alignment: Qt.AlignVCenter
                        Layout.leftMargin: 4
                        text: audioVM.formatTime(audioVM.activeStartMs) + " \u2192 " + audioVM.formatTime(audioVM.activeEndMs)
                        font.pixelSize: 10
                        font.family: "Consolas"
                        color: themeVM.onSurface
                        visible: root.width > 700
                    }
                    Label {
                        Layout.alignment: Qt.AlignVCenter
                        objectName: "audioTrackLabel"
                        text: audioVM.trackLabel
                        font.pixelSize: 10
                        color: themeVM.secondary
                        elide: Text.ElideRight
                        Layout.maximumWidth: 120
                        visible: audioVM.trackLabel.length > 0 && root.width > 620
                    }
                    Label {
                        Layout.alignment: Qt.AlignVCenter
                        Layout.leftMargin: root.width > 420 ? 8 : 0
                        text: root.width > 420 ? audioVM.playerStatus : ""
                        font.pixelSize: 10
                        color: themeVM.onSurfaceVariant
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                    }
                }
            }
        }
    }
}
