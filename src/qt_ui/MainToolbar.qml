import QtQuick
import QtQuick.Controls.Material

Rectangle {
    id: toolbarRoot
    objectName: "mainToolbar"

    readonly property bool toolbarVisible: preferencesVM.showToolbar
    readonly property int iconSize: preferencesVM.toolbarIconSize
    readonly property int buttonSize: iconSize + 10
    readonly property int barPaddingY: 4

    visible: toolbarVisible
    implicitHeight: toolbarVisible ? buttonSize + barPaddingY * 2 + 2 : 0
    height: implicitHeight
    color: themeVM.surfaceContainer
    clip: true

    Accessible.role: Accessible.ToolBar
    Accessible.name: i18n.t("Main toolbar")

    // Exact order of src/libresrc/default_toolbar.json "main" (28/28 commands).
    readonly property var toolbarItems: [
        { command: "subtitle/new", icon: "note_add", help: "New subtitles", hotkeyContext: "Default" },
        { command: "subtitle/open", icon: "folder_open", help: "Open a subtitles file", hotkeyContext: "Default" },
        { command: "subtitle/save", icon: "save", help: "Save the current subtitles", hotkeyContext: "Default" },
        { separator: true },
        { command: "video/jump", icon: "double_arrow", help: "Jump to frame or time", hotkeyContext: "Default" },
        { command: "video/zoom/in", icon: "zoom_in", help: "Zoom video in", hotkeyContext: "Video" },
        { command: "video/zoom/out", icon: "zoom_out", help: "Zoom video out", hotkeyContext: "Video" },
        { command: "video/jump/start", icon: "first_page", help: "Jump the video to the start frame of current subtitle", hotkeyContext: "Default" },
        { command: "video/jump/end", icon: "last_page", help: "Jump the video to the end frame of current subtitle", hotkeyContext: "Default" },
        { separator: true },
        { command: "time/snap/start_video", icon: "align_horizontal_left", help: "Set start of selected subtitles to current video frame", hotkeyContext: "Default" },
        { command: "time/snap/end_video", icon: "align_horizontal_right", help: "Set end of selected subtitles to current video frame", hotkeyContext: "Default" },
        { command: "subtitle/select/visible", icon: "visibility", help: "Select all dialogue lines that are visible on the current video frame", hotkeyContext: "Default" },
        { command: "time/snap/scene", icon: "movie", help: "Set start and end of subtitles to the keyframes around current video frame", hotkeyContext: "Default" },
        { command: "time/frame/current", icon: "start", help: "Shift selection so that the active line starts at current frame", hotkeyContext: "Default" },
        { command: "time/align", icon: "center_focus_strong", help: "Align subtitle to video by key points", hotkeyContext: "Subtitle Grid" },
        { separator: true },
        { command: "tool/style/manager", icon: "palette", help: "Open the styles manager", hotkeyContext: "Default" },
        { command: "subtitle/properties", icon: "tune", help: "Open script properties window", hotkeyContext: "Default" },
        { command: "subtitle/attachment", icon: "attach_file", help: "Open the attachment manager dialog", hotkeyContext: "Default" },
        { command: "tool/font_collector", icon: "font_download", help: "Open fonts collector", hotkeyContext: "Default" },
        { separator: true },
        { command: "am/meta", icon: "extension", help: "Open automation manager. Ctrl: Rescan autoload folder. Ctrl+Shift: Rescan autoload folder and reload all automation scripts", hotkeyContext: "Default" },
        { separator: true },
        { command: "time/shift", icon: "schedule", help: "Shift subtitles by time or frames", hotkeyContext: "Default" },
        { command: "tool/style/assistant", icon: "brush", help: "Open styling assistant", hotkeyContext: "Default" },
        { command: "tool/translation_assistant", icon: "translate", help: "Open translation assistant", hotkeyContext: "Default" },
        { command: "tool/resampleres", icon: "aspect_ratio", help: "Resample subtitles to maintain their current appearance at a different script resolution", hotkeyContext: "Default" },
        { command: "tool/time/postprocess", icon: "timer", help: "Post-process the subtitle timing to add lead-ins and lead-outs, snap timing to scene changes, etc.", hotkeyContext: "Default" },
        { command: "tool/time/kanji", icon: "lyrics", help: "Open the Kanji timer copier", hotkeyContext: "Default" },
        { command: "subtitle/spellcheck", icon: "spellcheck", help: "Open spell checker", hotkeyContext: "Default" },
        { separator: true },
        { command: "app/options", icon: "settings", help: "Configure Aegisub", hotkeyContext: "Default" },
        { command: "grid/tag/cycle_hiding", icon: "code_off", help: "Cycle through tag hiding modes", hotkeyContext: "Default" }
    ]

    function isCommandEnabled(commandId) {
        switch (commandId) {
        case "subtitle/save":
            return documentVM.dirty
        case "video/jump":
        case "subtitle/select/visible":
            return videoVM.hasVideo
        case "video/zoom/in":
        case "video/zoom/out":
            return videoVM.hasVideo && !videoVM.detached
        case "video/jump/start":
        case "video/jump/end":
        case "time/align":
            return videoVM.hasVideo && gridModel.activeRow >= 0
        case "time/snap/start_video":
        case "time/snap/end_video":
        case "time/frame/current":
            return videoVM.hasVideo && gridModel.selectionCount > 0
        case "time/snap/scene":
            return videoVM.hasVideo && videoVM.keyframeCount > 0 && gridModel.selectionCount > 0
        default:
            return true
        }
    }

    function tooltipFor(helpText, commandId, hotkeyContext) {
        hotkeyVM.revision
        const base = i18n.t(helpText)
        const keys = hotkeyVM.tooltipShortcut(commandId, hotkeyContext || "Default")
        return keys.length > 0 ? base + " (" + keys + ")" : base
    }

    // Top hairline separating the toolbar from mainMenuBar.
    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: themeVM.outlineVariant
    }

    Flickable {
        id: barFlick
        objectName: "mainToolbarFlickable"
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.bottomMargin: 1
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        clip: true
        contentWidth: buttonRow.implicitWidth
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width

        WheelHandler {
            enabled: barFlick.contentWidth > barFlick.width
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: function(event) {
                const delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                const maxX = Math.max(0, barFlick.contentWidth - barFlick.width)
                barFlick.contentX = Math.max(0, Math.min(maxX, barFlick.contentX - delta * 0.5))
                event.accepted = true
            }
        }

        Row {
            id: buttonRow
            objectName: "mainToolbarRow"
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Repeater {
                model: toolbarRoot.toolbarItems
                delegate: Loader {
                    required property var modelData
                    required property int index
                    sourceComponent: modelData.separator ? separatorComponent : buttonComponent
                    onLoaded: {
                        if (item && !modelData.separator) {
                            item.entry = modelData
                        } else if (item) {
                            item.separatorIndex = index
                        }
                    }
                }
            }
        }
    }

    // Subtle edge indicators when content overflows horizontally.
    Rectangle {
        visible: barFlick.contentX > 1
        anchors.top: barFlick.top
        anchors.bottom: barFlick.bottom
        anchors.left: parent.left
        width: 8
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: themeVM.surfaceContainer }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }
    Rectangle {
        visible: barFlick.contentWidth > barFlick.width && barFlick.contentX < barFlick.contentWidth - barFlick.width - 1
        anchors.top: barFlick.top
        anchors.bottom: barFlick.bottom
        anchors.right: parent.right
        width: 8
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 1.0; color: themeVM.surfaceContainer }
        }
    }

    // Bottom hairline separating the toolbar from the workspace.
    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        color: themeVM.outlineVariant
    }

    Component {
        id: separatorComponent
        Item {
            property int separatorIndex: 0
            objectName: "mainToolbarSeparator/" + separatorIndex
            width: 9
            height: toolbarRoot.buttonSize

            Rectangle {
                anchors.centerIn: parent
                width: 1
                height: Math.max(14, toolbarRoot.iconSize)
                color: themeVM.outlineVariant
            }
        }
    }

    Component {
        id: buttonComponent
        Item {
            id: slot
            property var entry: ({ command: "", icon: "", help: "", hotkeyContext: "Default" })
            width: toolbarRoot.buttonSize
            height: toolbarRoot.buttonSize

            HoverHandler {
                id: slotHover
            }

            Button {
                id: btn
                objectName: "toolbarButton/" + slot.entry.command
                anchors.fill: parent
                flat: true
                display: AbstractButton.IconOnly
                focusPolicy: Qt.NoFocus
                padding: 0
                leftPadding: 0
                rightPadding: 0
                topPadding: 0
                bottomPadding: 0
                leftInset: 0
                rightInset: 0
                topInset: 0
                bottomInset: 0

                readonly property string commandId: slot.entry.command
                readonly property string tooltipText: slot.entry.command.length > 0
                    ? toolbarRoot.tooltipFor(slot.entry.help, slot.entry.command, slot.entry.hotkeyContext)
                    : ""

                enabled: slot.entry.command.length > 0 && toolbarRoot.isCommandEnabled(slot.entry.command)
                icon.source: slot.entry.icon.length > 0 ? "qrc:/icons/" + slot.entry.icon + ".svg" : ""
                icon.width: toolbarRoot.iconSize
                icon.height: toolbarRoot.iconSize
                icon.color: enabled ? themeVM.onSurface : themeVM.onSurfaceVariant
                contentItem.opacity: enabled ? 1.0 : 0.38
                Accessible.name: tooltipText

                onClicked: {
                    if (slot.entry.command.length > 0)
                        hotkeyVM.dispatch(slot.entry.command)
                }

                background: Rectangle {
                    radius: themeVM.radiusSmall
                    color: btn.down && btn.enabled ? themeVM.surfaceContainerHighest
                         : btn.hovered && btn.enabled ? themeVM.surfaceContainerHigh
                         : "transparent"
                }
            }

            ToolTip {
                visible: slotHover.hovered && btn.tooltipText.length > 0
                text: btn.tooltipText
                delay: 450
                contentItem: Text {
                    text: btn.tooltipText
                    font.pixelSize: 12
                    color: themeVM.onSurface
                }
                background: Rectangle {
                    radius: themeVM.radiusSmall
                    color: themeVM.surfaceContainerHighest
                    border.color: themeVM.outlineVariant
                    border.width: 1
                }
            }
        }
    }
}
