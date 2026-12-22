import QtQuick
import Quickshell
import Quickshell.Io
import IslandBackend
import "../core"

Item {
    id: root

    property bool active: false
    property bool dismissed: false
    property string promptSource: ""
    property string promptKind: ""
    property string promptCmd: ""
    property string promptText: ""
    property int promptTs: 0
    property int lastDismissedTs: 0
    property bool suppressed: false

    // Live theme synced from ~/.config/theme/generated/quickshell.json (Clear Frosted Glass)
    property color themePanelBg: "#6e10121a"
    property color themeDeepBg: "#88090b10"
    property color themeSurface: "#24ffffff"
    property color themeSurfaceHover: "#33ffffff"
    property color themeBorder: "#33e6eaf2"
    property color themeBorderStrong: "#66ffffff"
    property color themeText: "#e6eaf2"
    property color themeSubtext: "#9ca3b8"
    property color themeMuted: "#6c7388"
    property color themeAccent: "#ffffff"
    property color themeWarn: "#f9e2af"
    property color themeInfo: "#89dceb"
    property string themeFontUi: UserConfig.textFontFamily

    readonly property bool shown: active && !dismissed && !suppressed
    readonly property color badgeColor: {
        switch (promptKind) {
        case "sudo": return themeWarn;
        case "passphrase": return themeInfo;
        case "yn": return themeAccent;
        default: return themeAccent;
        }
    }
    readonly property string iconGlyph: {
        switch (promptKind) {
        case "sudo": return "󰌾";
        case "passphrase": return "󰢁";
        case "yn": return "󰋖";
        default: return "󰆍";
        }
    }
    readonly property string tagLabel: {
        switch (promptKind) {
        case "sudo": return "SUDO";
        case "passphrase": return "AUTH";
        case "yn": return "Y/N";
        default: return "INPUT";
        }
    }
    readonly property string titleText: promptCmd !== "" ? promptCmd : (promptKind === "sudo" ? "sudo" : "Terminal")
    readonly property string subtitleText: {
        if (promptText !== "")
            return promptText;
        switch (promptKind) {
        case "sudo": return "Password required";
        case "passphrase": return "Passphrase required";
        case "yn": return "Confirm to continue";
        default: return "Waiting for input";
        }
    }

    function applyState(obj) {
        if (!obj || typeof obj !== "object")
            return;
        const nextActive = !!obj.active;
        const nextTs = Number(obj.ts) || 0;
        if (!nextActive) {
            root.active = false;
            root.dismissed = false;
            root.promptSource = "";
            root.promptKind = "";
            root.promptCmd = "";
            root.promptText = "";
            root.promptTs = 0;
            return;
        }
        const isNewAlert = !root.active || (nextTs > 0 && nextTs !== root.lastDismissedTs);
        root.promptSource = String(obj.source || "");
        root.promptKind = String(obj.kind || "prompt");
        root.promptCmd = String(obj.cmd || "");
        root.promptText = String(obj.text || "");
        root.promptTs = nextTs;
        root.active = true;
        if (isNewAlert && nextTs !== root.lastDismissedTs)
            root.dismissed = false;
    }

    function setManualPrompt(source, kind, cmd, text) {
        root.applyState({
            active: true,
            source: source || "ipc",
            kind: kind || "prompt",
            cmd: cmd || "",
            text: text || "",
            ts: Math.floor(Date.now() / 1000)
        });
    }

    function dismiss() {
        root.lastDismissedTs = root.promptTs;
        root.dismissed = true;
    }

    function clear() {
        root.active = false;
        root.dismissed = false;
        root.promptSource = "";
        root.promptKind = "";
        root.promptCmd = "";
        root.promptText = "";
        root.promptTs = 0;
        clearStateProc.running = true;
    }

    function focusTerminalAndDismiss() {
        focusProc.running = true;
        root.dismiss();
    }

    implicitWidth: pillRect.width
    implicitHeight: pillRect.height
    visible: opacity > 0.01
    opacity: shown ? 1 : 0
    scale: shown ? (pillHover.hovered ? 1.015 : 1.0) : 0.92
    transform: Translate {
        y: root.shown ? 0 : -8
        Behavior on y {
            NumberAnimation {
                duration: root.shown ? 320 : 180
                easing.type: Easing.OutQuint
            }
        }
    }

    Behavior on opacity {
        NumberAnimation {
            duration: root.shown ? 260 : 160
            easing.type: Easing.OutCubic
        }
    }

    Behavior on scale {
        NumberAnimation {
            duration: 240
            easing.type: Easing.OutQuint
        }
    }

    FileView {
        id: themeFile
        path: (typeof Quickshell !== "undefined" ? Quickshell.env("HOME") : "") + "/.config/theme/generated/quickshell.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const th = JSON.parse(String(text() || "{}"));
                if (!th)
                    return;
                if (th.panelBg)
                    root.themePanelBg = Qt.rgba(Qt.color(th.panelBg).r, Qt.color(th.panelBg).g, Qt.color(th.panelBg).b, Math.max(0.58, Qt.color(th.panelBg).a));
                if (th.deepBg) root.themeDeepBg = th.deepBg;
                if (th.surface) root.themeSurface = th.surface;
                if (th.surfaceHover) root.themeSurfaceHover = th.surfaceHover;
                if (th.border) root.themeBorder = th.border;
                if (th.borderStrong) root.themeBorderStrong = th.borderStrong;
                if (th.text) root.themeText = th.text;
                if (th.subtext) root.themeSubtext = th.subtext;
                if (th.muted) root.themeMuted = th.muted;
                if (th.accent) root.themeAccent = th.accent;
                if (th.warn) root.themeWarn = th.warn;
                if (th.info) root.themeInfo = th.info;
                if (th.fontUi) root.themeFontUi = th.fontUi;
            } catch (err) {
                // Ignore transient theme writes.
            }
        }
    }

    FileView {
        id: stateFile
        path: (typeof Quickshell !== "undefined" ? Quickshell.env("HOME") : "") + "/.local/state/quickshell/input-prompt.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            const raw = text().trim();
            if (!raw)
                return;
            try {
                root.applyState(JSON.parse(raw));
            } catch (err) {
                // Ignore transient partial writes.
            }
        }
    }

    Process {
        id: focusProc
        command: ["sh", "-c", "hyprctl dispatch focuswindow 'class:com.mitchellh.ghostty' >/dev/null 2>&1 || hyprctl dispatch focuswindow 'class:kitty' >/dev/null 2>&1 || true"]
    }

    Process {
        id: clearStateProc
        command: ["sh", "-c", "f=\"${XDG_STATE_HOME:-$HOME/.local/state}/quickshell/input-prompt.json\"; mkdir -p \"$(dirname \"$f\")\"; printf '{\"active\":false,\"source\":\"\",\"kind\":\"\",\"cmd\":\"\",\"text\":\"\",\"pid\":0,\"ts\":%s}\\n' \"$(date +%s)\" > \"$f.tmp\" && mv -f \"$f.tmp\" \"$f\""]
    }

    Rectangle {
        id: pillRect

        anchors.centerIn: parent
        width: Math.max(220, Math.min(360, rowContent.implicitWidth + 50))
        height: 44
        radius: height / 2
        color: root.themePanelBg
        border.width: 1
        border.color: pillHover.hovered
            ? Qt.rgba(root.badgeColor.r, root.badgeColor.g, root.badgeColor.b, 0.52)
            : root.themeBorder
        clip: true

        Behavior on border.color {
            ColorAnimation { duration: 180 }
        }

        // Subtle frosted glass gradient sheen
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.rgba(1, 1, 1, pillHover.hovered ? 0.11 : 0.07) }
                GradientStop { position: 0.45; color: Qt.rgba(1, 1, 1, 0.02) }
                GradientStop { position: 1.0; color: Qt.rgba(0, 0, 0, 0.10) }
            }
        }

        // Crisp top specular hairline
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: parent.radius * 0.7
            anchors.rightMargin: parent.radius * 0.7
            height: 1
            color: Qt.rgba(1, 1, 1, pillHover.hovered ? 0.24 : 0.14)
        }

        HoverHandler {
            id: pillHover
        }

        Row {
            id: rowContent

            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 8
            spacing: 10

            // Icon badge circle
            Rectangle {
                width: 28
                height: 28
                radius: 14
                anchors.verticalCenter: parent.verticalCenter
                color: Qt.rgba(root.badgeColor.r, root.badgeColor.g, root.badgeColor.b, 0.14)
                border.width: 1
                border.color: Qt.rgba(root.badgeColor.r, root.badgeColor.g, root.badgeColor.b, 0.28)

                Text {
                    anchors.centerIn: parent
                    text: root.iconGlyph
                    color: root.badgeColor
                    font.family: UserConfig.iconFontFamily
                    font.pixelSize: 13
                }

                // Subtle active dot on badge corner
                Rectangle {
                    width: 7
                    height: 7
                    radius: 3.5
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.topMargin: -1
                    anchors.rightMargin: -1
                    color: root.badgeColor
                    border.width: 1
                    border.color: root.themePanelBg

                    SequentialAnimation on opacity {
                        running: root.shown
                        loops: Animation.Infinite
                        NumberAnimation { from: 1.0; to: 0.35; duration: 950; easing.type: Easing.InOutSine }
                        NumberAnimation { from: 0.35; to: 1.0; duration: 950; easing.type: Easing.InOutSine }
                    }
                }
            }

            // Text stack
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1

                Row {
                    spacing: 6

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.titleText
                        color: root.themeText
                        font.family: root.themeFontUi
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, 175)
                    }

                    // Micro tag pill (SUDO / AUTH / Y/N / INPUT)
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: tagText.implicitWidth + 8
                        height: 14
                        radius: 7
                        color: Qt.rgba(root.badgeColor.r, root.badgeColor.g, root.badgeColor.b, 0.14)
                        border.width: 1
                        border.color: Qt.rgba(root.badgeColor.r, root.badgeColor.g, root.badgeColor.b, 0.26)

                        Text {
                            id: tagText
                            anchors.centerIn: parent
                            text: root.tagLabel
                            color: root.badgeColor
                            font.family: root.themeFontUi
                            font.pixelSize: 8
                            font.weight: Font.Bold
                            font.letterSpacing: 0.4
                        }
                    }
                }

                Text {
                    text: root.subtitleText
                    color: root.themeSubtext
                    font.family: root.themeFontUi
                    font.pixelSize: 10
                    elide: Text.ElideRight
                    width: Math.min(implicitWidth, 232)
                }
            }
        }

        // Dismiss button pinned flush to the right edge (mirrors left icon badge margin)
        Rectangle {
            id: closeBtn
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            z: 3
            width: 28
            height: 28
            radius: 14
            color: closeMouse.containsMouse ? root.themeSurfaceHover : "transparent"
            opacity: pillHover.hovered || closeMouse.containsMouse ? 1.0 : 0.65

            Behavior on opacity { NumberAnimation { duration: 150 } }
            Behavior on color { ColorAnimation { duration: 140 } }

            Text {
                anchors.centerIn: parent
                text: "󰅖"
                color: closeMouse.containsMouse ? root.themeText : root.themeSubtext
                font.family: UserConfig.iconFontFamily
                font.pixelSize: 12
            }

            MouseArea {
                id: closeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.dismiss()
            }
        }

        MouseArea {
            anchors.fill: parent
            z: 1
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            onClicked: (mouse) => {
                if (mouse.button === Qt.RightButton)
                    root.dismiss();
                else
                    root.focusTerminalAndDismiss();
            }
        }
    }
}
