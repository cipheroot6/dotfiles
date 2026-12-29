pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Wayland
import Quickshell.Hyprland
import "."

PanelWindow {
    id: root

    required property var screenshot

    visible: true

    anchors {
        top: true
        bottom: true
        left: true
        right: true
    }

    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "qs_screenshot"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive
    color: "transparent"

    property var hyprMonitor: Hyprland.monitorFor(root.screen)
    property bool isActiveMonitor: screen === root.screenshot.activeScreen

    Image {
        id: frozenImage
        anchors.fill: parent
        source: root.screenshot.captureTimestamp ? "file://" + root.screenshot.tempPathForScreen(root.screen.name) : ""
        fillMode: Image.PreserveAspectCrop
        z: 0
        cache: false
    }

    ShaderEffect {
        anchors.fill: parent
        z: 1
        visible: root.isActiveMonitor

        property vector4d selectionRect: Qt.vector4d(root.screenshot.selectionX, root.screenshot.selectionY, root.screenshot.selectionWidth, root.screenshot.selectionHeight)
        property color dimColor: Theme.scrimColor
        property color outlineColor: Theme.accentColor
        property real dimOpacity: root.screenshot.mode === "color" ? 0 : Theme.screenshotDim
        property vector2d screenSize: Qt.vector2d(width, height)
        property real borderRadius: root.screenshot.selectionRadius
        property real outlineThickness: root.screenshot.hyprBorderSize

        fragmentShader: Qt.resolvedUrl("../shaders/dimming.frag.qsb")
    }

    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(Theme.scrimColor, Theme.screenshotDim)
        visible: !root.isActiveMonitor
        z: 1
    }

    RegionSelector {
        id: regionSelector
        anchors.fill: parent
        visible: root.isActiveMonitor && root.screenshot.mode === "region"
        screenshot: root.screenshot
        guideMouseX: root.screenshot.cursorFromIpc.x - root.screen.x
        guideMouseY: root.screenshot.cursorFromIpc.y - root.screen.y
        z: 7
    }

    ColorPicker {
        anchors.fill: parent
        visible: root.isActiveMonitor && root.screenshot.mode === "color"
        screenshot: root.screenshot
        frozen: frozenImage
        source: frozenImage.source.toString()
        z: 7
    }

    WindowSelector {
        anchors.fill: parent
        visible: root.isActiveMonitor && root.screenshot.mode === "window"
        screenshot: root.screenshot
        monitorScreen: root.screen
        z: 3
    }

    MouseArea {
        id: mainMouse
        anchors.fill: parent
        z: 5
        hoverEnabled: true

        cursorShape: {
            if (root.screenshot.mode === "window")
                return Qt.PointingHandCursor;
            if (root.screenshot.mode === "screen")
                return Qt.ArrowCursor;
            return Qt.CrossCursor;
        }

        property real startX: 0
        property real startY: 0
        property bool dragging: false

        onEntered: {
            root.screenshot.activeScreen = root.screen;
            root.screenshot.hyprlandMonitor = root.hyprMonitor;

            if (root.screenshot.mode === "screen")
                root.screenshot.setMode("screen");
        }

        onPositionChanged: mouse => {
            regionSelector.guideMouseX = mouse.x;
            regionSelector.guideMouseY = mouse.y;
            if (root.screenshot.mode === "color")
                root.screenshot.setPick(mouse.x, mouse.y);
            if (root.screenshot.mode === "window" && !root.screenshot.hasSelection)
                root.screenshot.checkWindowAt(mouse.x, mouse.y, root.screen.name);

            if (root.screenshot.activeScreen !== root.screen) {
                root.screenshot.activeScreen = root.screen;
                root.screenshot.hyprlandMonitor = root.hyprMonitor;
                if (root.screenshot.mode === "screen")
                    root.screenshot.setMode("screen");
            }

            if (dragging)
                root.screenshot.setRegion(startX, startY, mouse.x, mouse.y);
        }

        onPressed: mouse => {
            if (root.screenshot.mode === "region") {
                root.screenshot.resetSelection();
                startX = mouse.x;
                startY = mouse.y;
                root.screenshot.setRegion(mouse.x, mouse.y, mouse.x, mouse.y);
                dragging = true;
            } else if (root.screenshot.mode === "window") {
                root.screenshot.checkWindowAt(mouse.x, mouse.y, root.screen.name);
                root.screenshot.hasSelection = root.screenshot.selectionWidth > 0;
            } else if (root.screenshot.mode === "color") {
                root.screenshot.setPick(mouse.x, mouse.y);
            }
        }

        onReleased: {
            if (root.screenshot.mode === "color") {
                root.screenshot.confirmSelection();
                return;
            }
            if (!dragging)
                return;
            dragging = false;
            if (root.screenshot.selectionWidth > Theme.spacing && root.screenshot.selectionHeight > Theme.spacing)
                root.screenshot.hasSelection = true;
            else
                root.screenshot.resetSelection();
        }

        onDoubleClicked: {
            if (root.screenshot.mode === "window" && root.screenshot.canConfirm)
                root.screenshot.confirmSelection();
        }
    }

    Shortcut {
        sequence: "Escape"
        onActivated: root.screenshot.cancelCapture()
    }

    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: root.screenshot.canConfirm
        onActivated: root.screenshot.confirmSelection()
    }

    Instantiator {
        model: {
            const keys = [];
            for (const [key, dx, dy] of [["Left", -1, 0], ["Right", 1, 0], ["Up", 0, -1], ["Down", 0, 1]])
                for (const [prefix, step, resize] of [["", 1, false], ["Shift+", 10, false], ["Ctrl+", 1, true], ["Ctrl+Shift+", 10, true]])
                    keys.push({
                        sequence: prefix + key,
                        dx: dx * step,
                        dy: dy * step,
                        resize: resize
                    });
            return keys;
        }

        delegate: Shortcut {
            required property var modelData

            sequence: modelData.sequence
            enabled: root.isActiveMonitor && ((root.screenshot.mode === "region" && root.screenshot.hasSelection) || root.screenshot.mode === "color")
            autoRepeat: true
            onActivated: root.screenshot.nudge(modelData.dx, modelData.dy, modelData.resize)
        }
    }

    Shortcut {
        sequence: "e"
        enabled: root.screenshot.captureType === "screenshot" && root.screenshot.canConfirm
        onActivated: root.screenshot.editSelection()
    }

    Shortcut {
        sequence: "t"
        enabled: root.screenshot.captureType === "screenshot" && root.screenshot.canConfirm
        onActivated: root.screenshot.copyText()
    }

    Shortcut {
        sequence: "Tab"
        onActivated: root.screenshot.setCaptureType(root.screenshot.captureType === "screenshot" ? "record" : "screenshot")
    }

    Shortcut {
        sequence: "a"
        enabled: root.screenshot.captureType === "record"
        onActivated: root.screenshot.cycleAudio()
    }

    Shortcut {
        sequence: "d"
        enabled: root.screenshot.captureType === "record"
        onActivated: root.screenshot.cycleCountdown()
    }

    Shortcut {
        sequence: "m"
        enabled: root.screenshot.captureType === "record"
        onActivated: root.screenshot.toggleCursor()
    }

    Shortcut {
        sequence: "f"
        enabled: root.screenshot.captureType === "record"
        onActivated: root.screenshot.cycleContainer()
    }

    Shortcut {
        sequence: "g"
        enabled: root.screenshot.captureType === "record" && root.screenshot.mode === "region"
        onActivated: root.screenshot.cycleAspectRatio()
    }

    Shortcut {
        sequence: "r"
        onActivated: root.screenshot.setMode("region")
    }

    Shortcut {
        sequence: "w"
        onActivated: root.screenshot.setMode("window")
    }

    Shortcut {
        sequence: "s"
        onActivated: root.screenshot.setMode("screen")
    }

    Shortcut {
        sequence: "k"
        onActivated: root.screenshot.setMode("workspace")
    }

    Shortcut {
        sequence: "Left"
        enabled: root.isActiveMonitor && root.screenshot.mode === "workspace"
        onActivated: root.screenshot.cycleWorkspace(-1)
    }

    Shortcut {
        sequence: "Right"
        enabled: root.isActiveMonitor && root.screenshot.mode === "workspace"
        onActivated: root.screenshot.cycleWorkspace(1)
    }

    Shortcut {
        sequence: "c"
        enabled: root.screenshot.captureType === "screenshot"
        onActivated: root.screenshot.setMode("color")
    }

    Connections {
        target: root.screenshot

        function onModeChanged() {
            if (root.isActiveMonitor && root.screenshot.mode === "color" && regionSelector.guideMouseX >= 0)
                root.screenshot.setPick(regionSelector.guideMouseX, regionSelector.guideMouseY);
        }
    }

    ControlBar {
        visible: root.isActiveMonitor
        screenshot: root.screenshot
        z: 10
    }

    Rectangle {
        visible: root.isActiveMonitor && root.screenshot.mode === "region" && root.screenshot.selectionWidth > width + Theme.spacing * 2 && root.screenshot.selectionHeight > height + Theme.spacing * 2
        z: 6

        x: root.screenshot.selectionX + root.screenshot.selectionWidth / 2 - width / 2
        y: root.screenshot.selectionY + root.screenshot.selectionHeight / 2 - height / 2

        width: dimLabel.implicitWidth + Theme.spacing * 2
        height: dimLabel.implicitHeight + Theme.spacing
        radius: Theme.radiusSmall
        color: Qt.rgba(0.05, 0.06, 0.09, 0.85)
        border.width: 1
        border.color: Theme.surface2Color

        Text {
            id: dimLabel
            anchors.centerIn: parent
            text: root.screenshot.realWidth + " × " + root.screenshot.realHeight
            font.family: Theme.font
            font.pixelSize: Theme.fontSizeSmall
            font.bold: true
            color: Theme.textColor
        }
    }
}
