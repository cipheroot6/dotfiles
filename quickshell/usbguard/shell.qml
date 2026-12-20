import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Layouts

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cBase: "#8010121a"
    property color cMantle: "#40161924"
    property color cCrust: "#0d0f17"
    property color cSurface0: "#1affffff"
    property color cSurface1: "#28ffffff"
    property color cText: "#e6eaf2"
    property color cSubtext: "#9ca3b8"
    property color cWhite: "#ffffff"
    property color cDim: "#d4d4d8"

    FileView {
        id: centralThemeFile
        path: Quickshell.env("HOME") + "/.config/theme/generated/quickshell.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const th = JSON.parse(text());
                if (!th) return;
                if (th.overlayBg) root.cBase = th.overlayBg;
                if (th.mantleBg) root.cMantle = th.mantleBg;
                if (th.crust) root.cCrust = th.crust;
                if (th.surface) root.cSurface0 = th.surface;
                if (th.surfaceHover) root.cSurface1 = th.surfaceHover;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cSubtext = th.subtext;
                if (th.accent) root.cWhite = th.accent;
                if (th.dim) root.cDim = th.dim;
            } catch (e) {}
        }
    }

    readonly property string vidPid: Quickshell.env("USB_VIDPID") || "unknown"
    readonly property string devName: Quickshell.env("USB_NAME") || "USB Device"
    readonly property string devMfr: Quickshell.env("USB_MFR") || ""
    readonly property string unlockScript: Quickshell.env("HOME") + "/.config/quickshell/usbguard/unlock.sh"

    property bool busy: false
    property string errorText: ""
    property string pendingPw: ""

    function submit(mode) {
        if (busy) return;
        if (pwInput.text.length === 0) {
            errorText = "Enter your password";
            return;
        }
        busy = true;
        errorText = "";
        pendingPw = pwInput.text;
        unlockProc.command = [unlockScript, vidPid, mode];
        unlockProc.running = true;
    }

    Process {
        id: unlockProc
        stdinEnabled: true
        onStarted: {
            write(root.pendingPw + "\n");
            root.pendingPw = "";
        }
        stderr: StdioCollector {
            onStreamFinished: {
                if (text.trim().length > 0)
                    root.errorText = text.trim().split("\n").pop();
            }
        }
        onExited: function (code, status) {
            root.busy = false;
            if (code === 0) {
                Qt.quit();
            } else {
                if (root.errorText === "")
                    root.errorText = "Authentication failed";
                pwInput.text = "";
                pwInput.forceActiveFocus();
            }
        }
    }

    PanelWindow {
        id: win
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"
        WlrLayershell.namespace: "qs-overlay"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive

        // Dimmed backdrop (click to deny/close)
        Rectangle {
            anchors.fill: parent
            color: "#22000000"
            MouseArea {
                anchors.fill: parent
                onClicked: Qt.quit()
            }
        }

        // Centered monochrome glass card
        Rectangle {
            id: card
            anchors.centerIn: parent
            width: 440
            height: contentCol.implicitHeight + 48
            radius: 28
            color: root.cBase
            border.width: 1
            border.color: "#24e6eaf2"

            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            ColumnLayout {
                id: contentCol
                anchors.fill: parent
                anchors.margins: 24
                spacing: 14

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        width: 42
                        height: 42
                        radius: 12
                        color: root.cMantle
                        border.width: 1
                        border.color: "#24e6eaf2"
                        Text {
                            anchors.centerIn: parent
                            text: "󰕓"
                            color: root.cWhite
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 20
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: "USB Device Blocked"
                            color: root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 16
                            font.weight: Font.Bold
                        }
                        Text {
                            text: "Authenticate to authorize this port"
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 12
                        }
                    }
                }

                // Device info card
                Rectangle {
                    Layout.fillWidth: true
                    height: 62
                    radius: 16
                    color: root.cMantle
                    border.width: 1
                    border.color: "#1effffff"

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 2

                        Text {
                            Layout.fillWidth: true
                            text: (root.devMfr !== "" ? (root.devMfr + " · ") : "") + root.devName
                            color: root.cWhite
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            text: "ID: " + root.vidPid
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 11
                        }
                    }
                }

                // Password input
                Rectangle {
                    Layout.fillWidth: true
                    height: 44
                    radius: 12
                    color: root.cMantle
                    border.width: 1
                    border.color: pwInput.activeFocus ? "#88ffffff" : "#24e6eaf2"

                    TextInput {
                        id: pwInput
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        verticalAlignment: TextInput.AlignVCenter
                        echoMode: TextInput.Password
                        color: root.cText
                        font.family: "JetBrainsMono Nerd Font Propo"
                        font.pixelSize: 14
                        focus: true
                        clip: true

                        Keys.onReturnPressed: root.submit("once")
                        Keys.onEnterPressed: root.submit("once")
                        Keys.onEscapePressed: Qt.quit()

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "Enter sudo password..."
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 13
                            visible: pwInput.text.length === 0
                        }
                    }
                }

                // Error feedback
                Text {
                    Layout.fillWidth: true
                    visible: root.errorText !== ""
                    text: root.errorText
                    color: root.cWhite
                    font.family: "JetBrainsMono Nerd Font Propo"
                    font.pixelSize: 12
                }

                // Action buttons
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        height: 38
                        radius: 12
                        color: onceMouse.containsMouse ? root.cDim : root.cWhite
                        opacity: root.busy ? 0.5 : 1.0
                        Text {
                            anchors.centerIn: parent
                            text: root.busy ? "Checking..." : "Allow Once"
                            color: root.cCrust
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 12
                            font.weight: Font.Bold
                        }
                        MouseArea {
                            id: onceMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.submit("once")
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 38
                        radius: 12
                        color: alwaysMouse.containsMouse ? root.cSurface1 : root.cSurface0
                        opacity: root.busy ? 0.5 : 1.0
                        Text {
                            anchors.centerIn: parent
                            text: "Allow Always"
                            color: root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                        MouseArea {
                            id: alwaysMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.submit("always")
                        }
                    }

                    Rectangle {
                        width: 76
                        height: 38
                        radius: 12
                        color: denyMouse.containsMouse ? root.cSurface1 : root.cMantle
                        border.width: 1
                        border.color: "#24e6eaf2"
                        Text {
                            anchors.centerIn: parent
                            text: "Deny"
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: denyMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: Qt.quit()
                        }
                    }
                }
            }
        }
    }
}
