import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Quickshell.Services.Polkit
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

    property bool busy: false
    property string errorText: ""

    PolkitAgent {
        id: agent
        onAuthenticationRequestStarted: {
            root.busy = false;
            root.errorText = "";
            pwInput.text = "";
            pwInput.forceActiveFocus();
        }
        onIsActiveChanged: {
            if (!isActive) {
                root.busy = false;
                root.errorText = "";
                pwInput.text = "";
            }
        }
    }

    Connections {
        target: agent.flow
        ignoreUnknownSignals: true
        function onAuthenticationFailed() {
            root.busy = false;
            root.errorText = (agent.flow && agent.flow.supplementaryMessage)
                ? agent.flow.supplementaryMessage
                : "Authentication failed";
            pwInput.text = "";
            pwInput.forceActiveFocus();
        }
        function onAuthenticationSucceeded() {
            root.busy = false;
            root.errorText = "";
            pwInput.text = "";
        }
        function onIsResponseRequiredChanged() {
            if (agent.flow && agent.flow.isResponseRequired) {
                root.busy = false;
                pwInput.forceActiveFocus();
            }
        }
    }

    function submit() {
        if (!agent.flow || root.busy) return;
        if (agent.flow.isResponseRequired && pwInput.text.length === 0) {
            root.errorText = "Enter your password";
            return;
        }
        root.busy = true;
        root.errorText = "";
        agent.flow.submit(pwInput.text);
        pwInput.text = "";
    }

    function cancel() {
        if (agent.flow)
            agent.flow.cancelAuthenticationRequest();
        root.busy = false;
        root.errorText = "";
        pwInput.text = "";
    }

    PanelWindow {
        id: win
        visible: agent.isActive
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"
        WlrLayershell.namespace: "qs-overlay"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: agent.isActive ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

        // Dimmed backdrop (click to cancel)
        Rectangle {
            anchors.fill: parent
            color: "#22000000"
            MouseArea {
                anchors.fill: parent
                onClicked: root.cancel()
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
                            text: "󰌾"
                            color: root.cWhite
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 20
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: "Authentication Required"
                            color: root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 16
                            font.weight: Font.Bold
                        }
                        Text {
                            text: (agent.flow && agent.flow.selectedIdentity)
                                ? ("Identity: " + agent.flow.selectedIdentity.displayName)
                                : "Authorize this privileged action"
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }

                // Action info card
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: infoCol.implicitHeight + 24
                    radius: 16
                    color: root.cMantle
                    border.width: 1
                    border.color: "#1effffff"

                    ColumnLayout {
                        id: infoCol
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 4

                        Text {
                            Layout.fillWidth: true
                            text: (agent.flow && agent.flow.message) ? agent.flow.message : "An application is requesting elevated privileges."
                            color: root.cWhite
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            wrapMode: Text.WordWrap
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: agent.flow && agent.flow.actionId !== ""
                            text: agent.flow ? ("Action: " + agent.flow.actionId) : ""
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 11
                            elide: Text.ElideRight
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
                    visible: !agent.flow || agent.flow.isResponseRequired

                    TextInput {
                        id: pwInput
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        verticalAlignment: TextInput.AlignVCenter
                        echoMode: (agent.flow && agent.flow.responseVisible) ? TextInput.Normal : TextInput.Password
                        color: root.cText
                        font.family: "JetBrainsMono Nerd Font Propo"
                        font.pixelSize: 14
                        focus: true
                        clip: true

                        Keys.onReturnPressed: root.submit()
                        Keys.onEnterPressed: root.submit()
                        Keys.onEscapePressed: root.cancel()

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: (agent.flow && agent.flow.inputPrompt && agent.flow.inputPrompt.trim() !== "")
                                ? agent.flow.inputPrompt.trim()
                                : "Enter password..."
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 13
                            visible: pwInput.text.length === 0
                        }
                    }
                }

                // Error / supplementary feedback
                Text {
                    Layout.fillWidth: true
                    visible: root.errorText !== "" || (agent.flow && agent.flow.supplementaryMessage !== "" && agent.flow.supplementaryIsError)
                    text: root.errorText !== "" ? root.errorText : (agent.flow ? agent.flow.supplementaryMessage : "")
                    color: root.cWhite
                    font.family: "JetBrainsMono Nerd Font Propo"
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                // Action buttons
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        height: 38
                        radius: 12
                        color: authMouse.containsMouse ? root.cDim : root.cWhite
                        opacity: root.busy ? 0.5 : 1.0
                        Text {
                            anchors.centerIn: parent
                            text: root.busy ? "Checking..." : "Authenticate"
                            color: root.cCrust
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 12
                            font.weight: Font.Bold
                        }
                        MouseArea {
                            id: authMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.submit()
                        }
                    }

                    Rectangle {
                        width: 92
                        height: 38
                        radius: 12
                        color: cancelMouse.containsMouse ? root.cSurface1 : root.cMantle
                        border.width: 1
                        border.color: "#24e6eaf2"
                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: cancelMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.cancel()
                        }
                    }
                }
            }
        }
    }
}
