import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

// Dummy video options (Video -> Use Dummy Video...), aligned with
// src/dialog_dummy_video.cpp: resolution presets + width/height, frame rate
// (decimal or "num/den"), frame count with a live H:MM:SS.CC duration, a colour
// swatch that opens ColorPickerDialog and the checkerboard checkbox. OK opens
// the DummyVideoProvider with exactly these parameters through
// VideoViewModel::openDummyVideoOptions(), which also persists the last choice
// under Video/Dummy/* and Colour/Video Dummy/Last Colour.
ThemedDialog {
    id: root
    objectName: "dummyVideoDialog"
    title: i18n.t("Dummy video options")
    modal: true
    anchors.centerIn: Overlay.overlay
    width: 500
    padding: 16
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        color: themeVM.surfaceContainer
        radius: themeVM.radiusDialog
        border.width: 1
        border.color: themeVM.outline
    }

    /// Set by Main.qml: the shared ColorPickerDialog instance.
    property var colorPicker: null
    property string chosenColor: "#1F1F1F"
    property bool loading: false

    readonly property var resolutions: [
        { "name": "640x480 (SD fullscreen)", "width": 640, "height": 480 },
        { "name": "704x480 (SD anamorphic)", "width": 704, "height": 480 },
        { "name": "640x360 (SD widescreen)", "width": 640, "height": 360 },
        { "name": "704x396 (SD widescreen)", "width": 704, "height": 396 },
        { "name": "640x352 (SD widescreen MOD16)", "width": 640, "height": 352 },
        { "name": "704x400 (SD widescreen MOD16)", "width": 704, "height": 400 },
        { "name": "1024x576 (SuperPAL widescreen)", "width": 1024, "height": 576 },
        { "name": "1280x720 (HD 720p)", "width": 1280, "height": 720 },
        { "name": "1920x1080 (FHD 1080p)", "width": 1920, "height": 1080 },
        { "name": "2560x1440 (QHD 1440p)", "width": 2560, "height": 1440 },
        { "name": "3840x2160 (4K UHD 2160p)", "width": 3840, "height": 2160 }
    ]

    function updateDuration() {
        durationLabel.text = i18n.t("Resulting duration") + ": "
            + videoVM.dummyDurationText(fpsField.text, lengthSpin.value)
    }

    function selectResolution(width, height) {
        for (let i = 0; i < resolutions.length; ++i) {
            if (resolutions[i].width === width && resolutions[i].height === height) {
                resolutionCombo.currentIndex = i
                return
            }
        }
        resolutionCombo.currentIndex = -1
    }

    function setChosenColor(hex) {
        chosenColor = hex
    }

    function openDialog() {
        loading = true
        const defaults = videoVM.dummyVideoDefaults()
        widthSpin.value = defaults["width"]
        heightSpin.value = defaults["height"]
        fpsField.text = defaults["fpsString"]
        lengthSpin.value = defaults["length"]
        chosenColor = defaults["color"]
        patternCheck.checked = defaults["pattern"]
        selectResolution(defaults["width"], defaults["height"])
        loading = false
        errorLabel.visible = false
        updateDuration()
        open()
        fpsField.forceActiveFocus()
        fpsField.selectAll()
    }

    function pickColor() {
        if (colorPicker === null)
            return
        colorPicker.openForColor(chosenColor, 0, 255, function(hex, alpha) {
            root.setChosenColor(hex)
        })
    }

    function confirm() {
        const ok = videoVM.openDummyVideoOptions(widthSpin.value, heightSpin.value,
                                                fpsField.text, lengthSpin.value,
                                                chosenColor, patternCheck.checked)
        if (ok) {
            close()
        } else {
            errorLabel.text = videoVM.lastError
            errorLabel.visible = true
        }
    }

    contentItem: ColumnLayout {
        spacing: 10

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 10
            rowSpacing: 8

            Label {
                text: i18n.t("Video resolution")
                color: themeVM.onSurfaceVariant
                font.pixelSize: 12
                Layout.preferredWidth: 130
            }
            ComboBox {
                id: resolutionCombo
                objectName: "dummyResolutionCombo"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                font.pixelSize: 12
                model: root.resolutions.map(item => item.name)
                displayText: currentIndex >= 0 ? currentText : i18n.t("Custom")
                onActivated: {
                    if (currentIndex >= 0) {
                        widthSpin.value = root.resolutions[currentIndex].width
                        heightSpin.value = root.resolutions[currentIndex].height
                    }
                }
            }

            Item {}
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                SpinBox {
                    id: widthSpin
                    objectName: "dummyWidth"
                    Layout.fillWidth: true
                    implicitHeight: themeVM.controlHeight
                    from: 1
                    to: 100000
                    editable: true
                    onValueModified: {
                        root.selectResolution(value, heightSpin.value)
                        root.updateDuration()
                    }
                }
                Label { text: "x"; color: themeVM.onSurfaceVariant }
                SpinBox {
                    id: heightSpin
                    objectName: "dummyHeight"
                    Layout.fillWidth: true
                    implicitHeight: themeVM.controlHeight
                    from: 1
                    to: 100000
                    editable: true
                    onValueModified: {
                        root.selectResolution(widthSpin.value, value)
                        root.updateDuration()
                    }
                }
            }

            Label {
                text: i18n.t("Color")
                color: themeVM.onSurfaceVariant
                font.pixelSize: 12
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Rectangle {
                    objectName: "dummyColorSwatch"
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 26
                    radius: themeVM.radiusSmall
                    color: root.chosenColor
                    border.width: 1
                    border.color: themeVM.outline
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.pickColor()
                    }
                }
                TextField {
                    objectName: "dummyColorHex"
                    Layout.preferredWidth: 110
                    implicitHeight: themeVM.controlHeight
                    text: root.chosenColor
                    font.family: "Consolas"
                    font.pixelSize: 12
                    onEditingFinished: {
                        if (colorPickerVM.isValidHex(text))
                            root.setChosenColor(colorPickerVM.normalizeHex(text))
                        text = root.chosenColor
                    }
                }
                CheckBox {
                    id: patternCheck
                    objectName: "dummyPattern"
                    text: i18n.t("Checkerboard pattern")
                    font.pixelSize: 12
                }
            }

            Label {
                text: i18n.t("Frame rate (fps)")
                color: themeVM.onSurfaceVariant
                font.pixelSize: 12
            }
            TextField {
                id: fpsField
                objectName: "dummyFps"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                selectByMouse: true
                font.pixelSize: 12
                inputMethodHints: Qt.ImhFormattedNumbersOnly
                validator: RegularExpressionValidator {
                    regularExpression: /[0-9]+(?:\.[0-9]+)?(?:\/[0-9]+)?/
                }
                onTextEdited: {
                    root.updateDuration()
                    errorLabel.visible = false
                }
            }

            Label {
                text: i18n.t("Duration (frames)")
                color: themeVM.onSurfaceVariant
                font.pixelSize: 12
            }
            SpinBox {
                id: lengthSpin
                objectName: "dummyLength"
                Layout.fillWidth: true
                implicitHeight: themeVM.controlHeight
                from: 2
                to: 36000000
                editable: true
                onValueModified: root.updateDuration()
            }

            Item {}
            Label {
                id: durationLabel
                objectName: "dummyDurationLabel"
                color: themeVM.onSurface
                font.pixelSize: 12
            }
        }

        Label {
            id: errorLabel
            visible: false
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: themeVM.danger
            font.pixelSize: 12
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
                objectName: "dummyOkButton"
                text: i18n.t("OK")
                primary: true
                onClicked: root.confirm()
            }
            ToolDialogButton {
                objectName: "dummyCancelButton"
                text: i18n.t("Cancel")
                onClicked: root.close()
            }
        }
    }
}
