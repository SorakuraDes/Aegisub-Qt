import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

// Video -> Show Video Details (read-only). Mirrors and extends
// src/dialog_video_details.cpp: file name/path, pixel and display resolution,
// DAR + mode, frame rate with CFR/VFR and external timecodes markers, frame
// count, duration, keyframe count + source, ColorSpace/RealColorSpace and the
// decoder/provider type. Copy writes VideoViewModel::videoDetailsText() to the
// system clipboard.
ThemedDialog {
    id: root
    objectName: "videoDetailsDialog"
    title: i18n.t("Video Details")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 640
    height: 560
    padding: 16
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        color: themeVM.surfaceContainer
        radius: themeVM.radiusDialog
        border.width: 1
        border.color: themeVM.outline
    }

    property var detailsModel: []
    property bool copied: false
    property string summaryText: ""
    property int detailRowCount: 0

    function refresh() {
        copied = false
        detailsModel = [
            { "label": i18n.t("File name"), "value": videoVM.videoName },
            { "label": i18n.t("Path"), "value": videoVM.filePath.length > 0
                    ? videoVM.filePath : i18n.t("(Dummy video)") },
            { "label": i18n.t("Provider"), "value": videoVM.providerName },
            { "label": i18n.t("Resolution"), "value": videoVM.videoWidth + " x " + videoVM.videoHeight },
            { "label": i18n.t("Display size"), "value": videoVM.displayWidth + " x " + videoVM.displayHeight },
            { "label": i18n.t("Aspect ratio"), "value": videoVM.aspectRatioText },
            { "label": i18n.t("Frame rate"), "value": videoVM.frameRateText },
            { "label": i18n.t("Frames"), "value": String(videoVM.frameCount) },
            { "label": i18n.t("Duration"), "value": videoVM.videoDurationText },
            { "label": i18n.t("Keyframes"), "value": videoVM.keyframeSourceText },
            { "label": i18n.t("Color space"), "value": videoVM.colorSpace },
            { "label": i18n.t("Real color space"), "value": videoVM.realColorSpace },
            { "label": i18n.t("Timecodes"), "value": videoVM.hasExternalTimecodes
                    ? videoVM.timecodesFilePath : i18n.t("Built-in") },
            { "label": i18n.t("Keyframes file"), "value": videoVM.hasExternalKeyframes
                    ? videoVM.keyframesFilePath : i18n.t("Built-in") }
        ]
        detailRowCount = detailsModel.length
        summaryText = videoVM.videoDetailsText
    }

    onOpened: refresh()

    contentItem: ColumnLayout {
        spacing: 10

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                width: parent.width
                spacing: 7

                Repeater {
                    model: root.detailsModel
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            Layout.preferredWidth: 130
                            Layout.alignment: Qt.AlignTop
                            text: modelData.label
                            color: themeVM.onSurfaceVariant
                            font.pixelSize: 11
                        }
                        Label {
                            objectName: "videoDetailsValue/" + modelData.label
                            Layout.fillWidth: true
                            text: modelData.value
                            color: themeVM.onSurface
                            font.pixelSize: 12
                            wrapMode: Text.WrapAnywhere
                        }
                    }
                }
            }
        }

        Label {
            visible: root.copied
            text: i18n.t("Copied to clipboard")
            color: themeVM.primary
            font.pixelSize: 11
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: themeVM.outlineVariant
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            ToolDialogButton {
                objectName: "videoDetailsCopyButton"
                text: i18n.t("Copy")
                onClicked: {
                    if (videoVM.copyVideoDetails())
                        root.copied = true
                }
            }
            ToolDialogButton {
                objectName: "videoDetailsCloseButton"
                text: i18n.t("Close")
                primary: true
                onClicked: root.close()
            }
        }
    }
}
