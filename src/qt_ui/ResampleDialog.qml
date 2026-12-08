import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts

Window {
    id: root
    objectName: "resampleDialog"
    title: i18n.t("Resample Resolution")
    modality: Qt.ApplicationModal
    color: themeVM.surface
    width: Math.max(520, form.implicitWidth + 32)
    height: form.implicitHeight + 32
    minimumWidth: Math.max(520, form.implicitWidth + 32)
    minimumHeight: form.implicitHeight + 32

    Material.theme: themeVM.darkMode ? Material.Dark : Material.Light
    Material.accent: themeVM.primary
    Material.background: themeVM.surfaceContainer
    Material.foreground: themeVM.onSurface

    property bool loadingForm: false

    readonly property bool arChanged: {
        if (sourceWidth.value <= 0 || sourceHeight.value <= 0
                || destWidth.value <= 0 || destHeight.value <= 0)
            return false
        const sourceAr = sourceWidth.value / sourceHeight.value
        const destAr = destWidth.value / destHeight.value
        return Math.abs(sourceAr - destAr) / destAr > 0.01
    }

    readonly property int selectedArMode: {
        if (arAddBordersRadio.checked) return 1
        if (arRemoveBordersRadio.checked) return 2
        if (arManualRadio.checked) return 3
        return 0
    }

    readonly property bool marginsEnabled: arChanged && arManualRadio.checked

    function open() {
        loadingForm = true
        resampleVM.refreshSource()
        sourceWidth.value = resampleVM.scriptWidth
        sourceHeight.value = resampleVM.scriptHeight
        sourceMatrixCombo.currentIndex = resampleVM.scriptMatrixIndex

        if (resampleVM.videoWidth > 0 && resampleVM.videoHeight > 0) {
            destWidth.value = resampleVM.videoWidth
            destHeight.value = resampleVM.videoHeight
            destMatrixCombo.currentIndex = resampleVM.videoMatrixIndex
        } else {
            destWidth.value = resampleVM.scriptWidth
            destHeight.value = resampleVM.scriptHeight
            destMatrixCombo.currentIndex = resampleVM.scriptMatrixIndex
        }

        arStretchRadio.checked = true
        symmetricalCheck.checked = true
        marginLeft.value = 0
        marginRight.value = 0
        marginTop.value = 0
        marginBottom.value = 0
        errorLabel.visible = false
        loadingForm = false

        show()
        raise()
        requestActivate()
        destWidth.forceActiveFocus()
    }

    function confirm() {
        applyButton.forceActiveFocus()
        if (!applyButton.enabled)
            return
        if (resampleVM.applyFull(
                sourceWidth.value, sourceHeight.value,
                destWidth.value, destHeight.value,
                selectedArMode,
                marginLeft.value, marginRight.value,
                marginTop.value, marginBottom.value,
                sourceMatrixCombo.currentIndex, destMatrixCombo.currentIndex)) {
            close()
        } else {
            errorLabel.visible = true
        }
    }

    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        enabled: root.visible
        onActivated: root.close()
    }

    ColumnLayout {
        id: form
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10

        Rectangle {
            Layout.fillWidth: true
            implicitWidth: sourceInner.implicitWidth + 24
            implicitHeight: sourceInner.implicitHeight + 20
            color: themeVM.surfaceContainerLow
            border.color: themeVM.outlineVariant
            border.width: 1
            radius: themeVM.radiusCard

            ColumnLayout {
                id: sourceInner
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 10
                spacing: 8

                Label {
                    text: i18n.t("Source Resolution")
                    font.bold: true
                    color: themeVM.onSurface
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    SpinBox {
                        id: sourceWidth
                        objectName: "resampleSourceWidth"
                        Accessible.name: i18n.t("Source Resolution") + " X"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 130
                        implicitHeight: themeVM.controlHeight
                        from: 1
                        to: 999999
                        editable: true
                        onValueChanged: errorLabel.visible = false
                    }
                    Label {
                        text: "\u00d7"
                        color: themeVM.onSurface
                    }
                    SpinBox {
                        id: sourceHeight
                        objectName: "resampleSourceHeight"
                        Accessible.name: i18n.t("Source Resolution") + " Y"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 130
                        implicitHeight: themeVM.controlHeight
                        from: 1
                        to: 999999
                        editable: true
                        onValueChanged: errorLabel.visible = false
                    }
                    ToolDialogButton {
                        id: fromScriptButton
                        objectName: "resampleFromScript"
                        Layout.minimumWidth: 96
                        leftPadding: 12
                        rightPadding: 12
                        text: i18n.t("From script")
                        enabled: sourceWidth.value !== resampleVM.scriptWidth
                              || sourceHeight.value !== resampleVM.scriptHeight
                              || sourceMatrixCombo.currentIndex !== resampleVM.scriptMatrixIndex
                        onClicked: {
                            sourceWidth.value = resampleVM.scriptWidth
                            sourceHeight.value = resampleVM.scriptHeight
                            sourceMatrixCombo.currentIndex = resampleVM.scriptMatrixIndex
                            errorLabel.visible = false
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        text: i18n.t("YCbCr Matrix:")
                        color: themeVM.onSurface
                    }
                    ComboBox {
                        id: sourceMatrixCombo
                        objectName: "resampleSourceMatrix"
                        Accessible.name: i18n.t("Source Resolution") + " " + i18n.t("YCbCr Matrix:")
                        Layout.fillWidth: true
                        model: resampleVM.matrixNames
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitWidth: destInner.implicitWidth + 24
            implicitHeight: destInner.implicitHeight + 20
            color: themeVM.surfaceContainerLow
            border.color: themeVM.outlineVariant
            border.width: 1
            radius: themeVM.radiusCard

            ColumnLayout {
                id: destInner
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 10
                spacing: 8

                Label {
                    text: i18n.t("Destination Resolution")
                    font.bold: true
                    color: themeVM.onSurface
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    SpinBox {
                        id: destWidth
                        objectName: "resampleWidth"
                        Accessible.name: i18n.t("Destination Resolution") + " X"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 130
                        implicitHeight: themeVM.controlHeight
                        from: 1
                        to: 999999
                        editable: true
                        onValueChanged: errorLabel.visible = false
                    }
                    Label {
                        text: "\u00d7"
                        color: themeVM.onSurface
                    }
                    SpinBox {
                        id: destHeight
                        objectName: "resampleHeight"
                        Accessible.name: i18n.t("Destination Resolution") + " Y"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 130
                        implicitHeight: themeVM.controlHeight
                        from: 1
                        to: 999999
                        editable: true
                        onValueChanged: errorLabel.visible = false
                    }
                    ToolDialogButton {
                        id: fromVideoButton
                        objectName: "resampleFromVideo"
                        Layout.minimumWidth: 96
                        leftPadding: 12
                        rightPadding: 12
                        text: i18n.t("From video")
                        enabled: resampleVM.videoWidth > 0 && resampleVM.videoHeight > 0
                        onClicked: {
                            destWidth.value = resampleVM.videoWidth
                            destHeight.value = resampleVM.videoHeight
                            destMatrixCombo.currentIndex = resampleVM.videoMatrixIndex
                            errorLabel.visible = false
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        text: i18n.t("YCbCr Matrix:")
                        color: themeVM.onSurface
                    }
                    ComboBox {
                        id: destMatrixCombo
                        objectName: "resampleDestMatrix"
                        Accessible.name: i18n.t("Destination Resolution") + " " + i18n.t("YCbCr Matrix:")
                        Layout.fillWidth: true
                        model: resampleVM.matrixNames
                    }
                }
            }
        }

        Rectangle {
            objectName: "resampleArGroup"
            Layout.fillWidth: true
            implicitWidth: arInner.implicitWidth + 24
            implicitHeight: arInner.implicitHeight + 18
            color: themeVM.surfaceContainerLow
            border.color: themeVM.outlineVariant
            border.width: 1
            radius: themeVM.radiusCard
            enabled: root.arChanged
            opacity: enabled ? 1.0 : 0.6

            ColumnLayout {
                id: arInner
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 8
                spacing: 4

                Label {
                    text: i18n.t("Aspect Ratio Handling")
                    font.bold: true
                    color: themeVM.onSurface
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 2

                    RadioButton {
                        id: arStretchRadio
                        objectName: "resampleArStretch"
                        text: i18n.t("Stretch")
                        checked: true
                    }
                    RadioButton {
                        id: arAddBordersRadio
                        objectName: "resampleArAddBorders"
                        text: i18n.t("Add borders")
                    }
                    RadioButton {
                        id: arRemoveBordersRadio
                        objectName: "resampleArRemoveBorders"
                        text: i18n.t("Remove borders")
                    }
                    RadioButton {
                        id: arManualRadio
                        objectName: "resampleArManual"
                        text: i18n.t("Manual")
                    }
                }
            }
        }

        Rectangle {
            objectName: "resampleMarginGroup"
            Layout.fillWidth: true
            implicitWidth: marginInner.implicitWidth + 24
            implicitHeight: marginInner.implicitHeight + 20
            color: themeVM.surfaceContainerLow
            border.color: themeVM.outlineVariant
            border.width: 1
            radius: themeVM.radiusCard
            enabled: root.marginsEnabled
            opacity: enabled ? 1.0 : 0.6

            ColumnLayout {
                id: marginInner
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 10
                spacing: 6

                Label {
                    text: i18n.t("Margin offset")
                    font.bold: true
                    color: themeVM.onSurface
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 3
                    columnSpacing: 10
                    rowSpacing: 6

                    Item { Layout.fillWidth: true }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: i18n.t("Top")
                            color: themeVM.onSurfaceVariant
                            font.pixelSize: 11
                            Layout.alignment: Qt.AlignHCenter
                        }
                        SpinBox {
                            id: marginTop
                            objectName: "resampleMarginTop"
                            Accessible.name: i18n.t("Top")
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120
                            implicitHeight: themeVM.controlHeight
                            from: -9999
                            to: 9999
                            editable: true
                            onValueChanged: {
                                errorLabel.visible = false
                                if (!root.loadingForm && symmetricalCheck.checked && marginBottom.value !== value)
                                    marginBottom.value = value
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: i18n.t("Left")
                            color: themeVM.onSurfaceVariant
                            font.pixelSize: 11
                            Layout.alignment: Qt.AlignHCenter
                        }
                        SpinBox {
                            id: marginLeft
                            objectName: "resampleMarginLeft"
                            Accessible.name: i18n.t("Left")
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120
                            implicitHeight: themeVM.controlHeight
                            from: -9999
                            to: 9999
                            editable: true
                            onValueChanged: {
                                errorLabel.visible = false
                                if (!root.loadingForm && symmetricalCheck.checked && marginRight.value !== value)
                                    marginRight.value = value
                            }
                        }
                    }

                    CheckBox {
                        id: symmetricalCheck
                        objectName: "resampleSymmetrical"
                        Layout.alignment: Qt.AlignCenter
                        text: i18n.t("Symmetrical")
                        checked: true
                        onToggled: {
                            if (checked) {
                                marginRight.value = marginLeft.value
                                marginBottom.value = marginTop.value
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: i18n.t("Right")
                            color: themeVM.onSurfaceVariant
                            font.pixelSize: 11
                            Layout.alignment: Qt.AlignHCenter
                        }
                        SpinBox {
                            id: marginRight
                            objectName: "resampleMarginRight"
                            Accessible.name: i18n.t("Right")
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120
                            implicitHeight: themeVM.controlHeight
                            from: -9999
                            to: 9999
                            editable: true
                            enabled: root.marginsEnabled && !symmetricalCheck.checked
                            onValueChanged: errorLabel.visible = false
                        }
                    }

                    Item { Layout.fillWidth: true }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            text: i18n.t("Bottom")
                            color: themeVM.onSurfaceVariant
                            font.pixelSize: 11
                            Layout.alignment: Qt.AlignHCenter
                        }
                        SpinBox {
                            id: marginBottom
                            objectName: "resampleMarginBottom"
                            Accessible.name: i18n.t("Bottom")
                            Layout.fillWidth: true
                            Layout.minimumWidth: 120
                            implicitHeight: themeVM.controlHeight
                            from: -9999
                            to: 9999
                            editable: true
                            enabled: root.marginsEnabled && !symmetricalCheck.checked
                            onValueChanged: errorLabel.visible = false
                        }
                    }
                    Item { Layout.fillWidth: true }
                }
            }
        }

        Label {
            id: errorLabel
            objectName: "resampleErrorLabel"
            visible: false
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: i18n.t("Invalid resolution or margin offset.")
            color: themeVM.danger
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            ToolDialogButton {
                objectName: "resampleCancel"
                Layout.minimumWidth: 80
                leftPadding: 14
                rightPadding: 14
                text: i18n.t("Cancel")
                onClicked: root.close()
            }
            ToolDialogButton {
                id: applyButton
                objectName: "resampleApply"
                Layout.minimumWidth: 80
                leftPadding: 14
                rightPadding: 14
                text: i18n.t("OK")
                primary: true
                enabled: sourceWidth.value >= 1 && sourceHeight.value >= 1
                      && destWidth.value >= 1 && destHeight.value >= 1
                onClicked: root.confirm()
            }
        }
    }
}
