pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "."

Rectangle {
    id: root

    required property var screenshot

    readonly property int buttonSize: Theme.fontSizeIconSmall * 2
    readonly property real edgeMargin: Theme.barReservedHeight + Theme.spacing * 2
    readonly property real bottomY: parent.height - height - edgeMargin
    readonly property real topY: edgeMargin
    readonly property bool atTop: mode === "color" ? colorAtTop : covers(bottomY) && !covers(topY)
    readonly property string mode: screenshot.mode
    readonly property bool selecting: screenshot.selectionWidth > 0 && screenshot.selectionHeight > 0
    readonly property string size: screenshot.realWidth + " × " + screenshot.realHeight

    property bool shown: false

    property bool colorAtTop: false
    property string cursorZone: ""
    property string leftZone: ""
    property real leftZoneAt: 0
    readonly property int travelTime: Theme.animDurationLong * 3

    function zoneAt(x: real, y: real): string {
        const margin = Theme.spacing;
        if (x < root.x - margin || x > root.x + root.width + margin)
            return "";
        if (y >= root.topY - margin && y <= root.topY + root.height + margin)
            return "top";
        if (y >= root.bottomY - margin && y <= root.bottomY + root.height + margin)
            return "bottom";
        return "";
    }

    function dodge() {
        const zone = zoneAt(root.screenshot.pickX, root.screenshot.pickY);
        if (zone === root.cursorZone)
            return;
        const here = root.colorAtTop ? "top" : "bottom";
        if (zone === here) {
            const followed = root.leftZone !== "" && root.leftZone !== here && Date.now() - root.leftZoneAt < root.travelTime;
            if (!followed)
                root.colorAtTop = !root.colorAtTop;
        }
        if (root.cursorZone !== "") {
            root.leftZone = root.cursorZone;
            root.leftZoneAt = Date.now();
        }
        root.cursorZone = zone;
    }

    Connections {
        target: root.screenshot
        enabled: root.mode === "color"

        function onPickXChanged() {
            root.dodge();
        }
        function onPickYChanged() {
            root.dodge();
        }
    }

    function covers(cardY: real): bool {
        const s = root.screenshot;
        if (!root.selecting)
            return false;
        return root.x < s.selectionX + s.selectionWidth && root.x + root.width > s.selectionX && cardY < s.selectionY + s.selectionHeight && cardY + root.height > s.selectionY;
    }

    Component.onCompleted: shown = true

    x: Math.round((parent.width - width) / 2)
    y: atTop ? topY : bottomY
    implicitWidth: content.implicitWidth + Theme.padding * 4
    implicitHeight: content.implicitHeight + Theme.padding * 4
    radius: Theme.radiusLarge
    color: Theme.backgroundColor
    border.width: 1
    border.color: Theme.surface2Color

    scale: shown ? 1 : Theme.animPopupFromScale
    opacity: shown ? 1 : 0

    Behavior on y {
        NumberAnimation {
            duration: Theme.animDuration
            easing.type: Easing.OutCubic
        }
    }
    Behavior on scale {
        NumberAnimation {
            duration: Theme.animDuration
            easing.type: Theme.animPopupEasing
        }
    }
    Behavior on opacity {
        NumberAnimation {
            duration: Theme.animDurationShort
        }
    }

    MouseArea {
        anchors.fill: parent
    }

    component Divider: Rectangle {
        Layout.preferredWidth: 1
        Layout.preferredHeight: root.buttonSize * 2 / 3
        color: Theme.surface2Color
    }

    ColumnLayout {
        id: content

        anchors.centerIn: parent
        spacing: Theme.padding * 2

        RowLayout {
            spacing: Theme.spacing

            ModeSwitch {
                Layout.fillWidth: false
                implicitHeight: root.buttonSize
                options: [
                    { label: "Photo", icon: "\u{f012c}" },
                    { label: "Video", icon: "\u{f03d7}" }
                ]
                currentIndex: root.screenshot.captureType === "record" ? 1 : 0
                onSelected: index => root.screenshot.setCaptureType(index === 1 ? "record" : "screenshot")
            }

            Divider {}

            ModeSwitch {
                Layout.fillWidth: false
                implicitHeight: root.buttonSize
                options: root.screenshot.modes.map(mode => ({
                            label: root.screenshot.modeLabels[mode],
                            icon: root.screenshot.modeIcons[mode]
                        }))
                currentIndex: root.screenshot.modes.indexOf(root.mode)
                onSelected: index => root.screenshot.setMode(root.screenshot.modes[index])
            }

            Divider {}

            Rectangle {
                visible: root.mode === "color"
                Layout.preferredWidth: Theme.fontSizeSmall
                Layout.preferredHeight: Theme.fontSizeSmall
                radius: Theme.radiusSmall / 2
                color: root.screenshot.pickedColor
                border.width: 1
                border.color: Theme.surface2Color
            }

            ActionBtn {
                visible: root.mode === "workspace"
                icon: "\u{f0141}"
                size: root.buttonSize
                enabled: root.screenshot.workspacesFromIpc.length > 1
                opacity: enabled ? 1 : 0.4
                onClicked: root.screenshot.cycleWorkspace(-1)
            }

            ColumnLayout {
                Layout.minimumWidth: Theme.fontSizeSmall * 9
                Layout.maximumWidth: Theme.fontSizeSmall * 18
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    text: {
                        switch (root.mode) {
                        case "window":
                            return root.selecting ? root.screenshot.selectedWindowClass || root.screenshot.selectedWindowTitle : "No window";
                        case "screen":
                            return root.screenshot.hyprlandMonitor?.name ?? "Screen";
                        case "workspace":
                            return root.screenshot.selectedWorkspace ? ("WS " + root.screenshot.selectedWorkspace.name) : "No workspace";
                        case "color":
                            return root.screenshot.pickX >= 0 ? root.screenshot.pickedText : "No color";
                        default:
                            return root.selecting ? root.size : "No region";
                        }
                    }
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    font.family: Theme.font
                    font.pixelSize: Theme.fontSizeSmall
                    font.bold: true
                    color: root.selecting || root.mode === "color" ? Theme.textColor : Theme.subtextColor
                }

                Text {
                    Layout.fillWidth: true
                    visible: (root.mode === "window" || root.mode === "screen" || root.mode === "workspace") && root.selecting
                    text: root.mode === "workspace" ? (root.screenshot.selectedWindowClass || root.size) : root.size
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                    font.family: Theme.font
                    font.pixelSize: Theme.fontSizeSmall
                    color: Theme.subtextColor
                }
            }

            ActionBtn {
                visible: root.mode === "workspace"
                icon: "\u{f0142}"
                size: root.buttonSize
                enabled: root.screenshot.workspacesFromIpc.length > 1
                opacity: enabled ? 1 : 0.4
                onClicked: root.screenshot.cycleWorkspace(1)
            }

            Divider {}

            ActionBtn {
                icon: root.screenshot.captureType === "record" ? "\u{f044a}" : (root.mode === "color" ? "\u{f018f}" : "\u{f012c}")
                text: root.screenshot.captureType === "record" ? (root.screenshot.replayMode ? "Replay" : "Record") : (root.mode === "color" ? "Copy" : "Capture")
                size: root.buttonSize
                enabled: root.screenshot.canConfirm
                opacity: enabled ? 1 : 0.4
                baseColor: root.screenshot.captureType === "record" ? Theme.errorColor : Theme.accentColor
                hoverColor: Qt.lighter(root.screenshot.captureType === "record" ? Theme.errorColor : Theme.accentColor, 1.1)
                textColor: Theme.textReverseColor
                onClicked: root.screenshot.confirmSelection()
            }

            ActionBtn {
                visible: root.screenshot.captureType === "screenshot"
                icon: "\u{f03eb}"
                text: "Edit"
                size: root.buttonSize
                enabled: root.screenshot.canConfirm && root.mode !== "color"
                opacity: enabled ? 1 : 0.4
                onClicked: root.screenshot.editSelection()
            }

            ActionBtn {
                visible: root.screenshot.captureType === "screenshot" && root.screenshot.ocrAvailable && root.mode !== "color"
                icon: "\u{f113a}"
                text: "Text"
                size: root.buttonSize
                enabled: root.screenshot.canConfirm
                opacity: enabled ? 1 : 0.4
                onClicked: root.screenshot.copyText()
            }

            // Recording-only controls
            ActionBtn {
                visible: root.screenshot.captureType === "record"
                icon: root.screenshot.recordAudio === "none" ? "\u{f036d}" : (root.screenshot.recordAudio === "input" ? "\u{f036c}" : "\u{f057e}")
                text: ({
                        output: "Sys",
                        input: "Mic",
                        both: "Both",
                        none: "Mute"
                    })[root.screenshot.recordAudio] || "Audio"
                size: root.buttonSize
                onClicked: root.screenshot.cycleAudio()
            }

            ActionBtn {
                visible: root.screenshot.captureType === "record"
                icon: "\u{f012e}"
                text: root.screenshot.recordCountdown > 0 ? root.screenshot.recordCountdown + "s" : "0s"
                size: root.buttonSize
                onClicked: root.screenshot.cycleCountdown()
            }

            ActionBtn {
                visible: root.screenshot.captureType === "record"
                icon: root.screenshot.recordCursor ? "\u{f0378}" : "\u{f0d2b}"
                text: root.screenshot.recordCursor ? "Cursor" : "NoCur"
                size: root.buttonSize
                onClicked: root.screenshot.toggleCursor()
            }

            ActionBtn {
                visible: root.screenshot.captureType === "record"
                icon: "\u{f0219}"
                text: root.screenshot.recordContainer.toUpperCase()
                size: root.buttonSize
                onClicked: root.screenshot.cycleContainer()
            }

            ActionBtn {
                visible: root.screenshot.captureType === "record" && root.mode === "region"
                icon: "\u{f004d}"
                text: root.screenshot.recordAspectRatio === "free" ? "Free" : root.screenshot.recordAspectRatio
                size: root.buttonSize
                onClicked: root.screenshot.cycleAspectRatio()
            }

            ActionBtn {
                visible: root.mode === "region"
                icon: "\u{f054c}"
                size: root.buttonSize
                enabled: root.screenshot.hasSelection
                opacity: enabled ? 1 : 0.4
                onClicked: root.screenshot.resetSelection()
            }

            ActionBtn {
                icon: "\u{f0156}"
                size: root.buttonSize
                baseColor: Qt.alpha(Theme.errorColor, 0)
                hoverColor: Qt.alpha(Theme.errorColor, 0.2)
                textColor: Theme.subtextColor
                hoverTextColor: Theme.errorColor
                onClicked: root.screenshot.cancelCapture()
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            visible: Theme.screenshotHints
            spacing: Theme.spacing * 2

            Repeater {
                model: {
                    const hints = [];
                    if (root.mode === "region" && !root.screenshot.hasSelection)
                        hints.push(["drag", "select"]);
                    if (root.mode === "window")
                        hints.push(["click", "pick"]);
                    if (root.mode === "color") {
                        hints.push(["click", "copy"], ["←↑↓→", "move"], ["shift", "×10"]);
                    } else if (root.screenshot.captureType === "record") {
                        if (root.screenshot.canConfirm)
                            hints.push(["⏎", "record"]);
                        hints.push(["A", "audio"], ["D", "delay"], ["M", "cursor"], ["F", "format"]);
                        if (root.mode === "region")
                            hints.push(["G", "ratio"]);
                    } else if (root.screenshot.canConfirm) {
                        hints.push(["⏎", "capture"], ["E", "edit"]);
                        if (root.screenshot.ocrAvailable)
                            hints.push(["T", "text"]);
                    }
                    if (root.mode === "region" && root.screenshot.hasSelection)
                        hints.push(["←↑↓→", "move"], ["ctrl", "resize"], ["shift", "×10"]);
                    else if (root.mode === "workspace")
                        hints.push(["←→", "workspace"], ["R W S K", "mode"]);
                    else
                        hints.push([root.screenshot.captureType === "record" ? "R W S K" : "R W S K C", "mode"]);
                    hints.push(["tab", "photo/video"], ["esc", "cancel"]);
                    return hints;
                }

                KeyHint {
                    required property var modelData

                    keys: modelData[0]
                    label: modelData[1]
                }
            }
        }
    }
}
