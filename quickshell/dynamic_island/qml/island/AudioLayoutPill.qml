import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Services.Pipewire
import "../core"

Item {
    id: pill

    // ── Public styling props ────────────────────────────────────────────────
    property string iconFontFamily: UserConfig.iconFontFamily
    property string textFontFamily: UserConfig.bodyFontFamily
    property int textPixelSize: UserConfig.bodyFontSize
    property int iconPixelSize: UserConfig.bodyFontSize + 1
    property bool showCondition: true
    property real transitionProgress: 0.0
    property bool petEnabled: false
    property real minimumWidth: 160

    // Live monochrome theme synced from ~/.config/theme/generated/quickshell.json
    property color themeText: "#e6eaf2"
    property color themeDim: "#d4d4d8"
    property color themeMuted: "#9ca3b8"
    property color themeAccent: "#ffffff"
    property color themeBorder: "#33e6eaf2"
    property color themeSurface: "#24ffffff"

    FileView {
        id: themeFile
        path: Quickshell.env("HOME") + "/.config/theme/generated/quickshell.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const th = JSON.parse(String(text() || "{}"));
                if (!th) return;
                if (th.text) pill.themeText = th.text;
                if (th.dim) pill.themeDim = th.dim;
                if (th.subtext) pill.themeMuted = th.subtext;
                if (th.accent) pill.themeAccent = th.accent;
                if (th.border) pill.themeBorder = th.border;
                if (th.surface) pill.themeSurface = th.surface;
            } catch (e) {}
        }
    }

    readonly property real preferredWidth: Math.max(minimumWidth, (petEnabled ? 58 : 18) + row.implicitWidth + 20)
    readonly property real clampedProgress: Math.max(0, Math.min(1, Math.abs(transitionProgress)))

    visible: showCondition && opacity > 0.01
    opacity: 1.0 - clampedProgress

    // ── Native PipeWire Active Audio Output (0 FPS event-driven) ────────────
    readonly property var audioSinks: {
        if (!Pipewire.ready || !Pipewire.nodes) return [];
        const all = Pipewire.nodes.values || [];
        const out = [];
        for (let i = 0; i < all.length; i++) {
            const n = all[i];
            if (n && n.isSink && !n.isStream && n.audio) out.push(n);
        }
        return out;
    }

    PwObjectTracker {
        objects: pill.audioSinks
    }

    readonly property var activeSink: Pipewire.defaultAudioSink
    readonly property bool isMuted: activeSink && activeSink.audio ? Boolean(activeSink.audio.muted) : false
    readonly property int volPct: activeSink && activeSink.audio ? Math.round(Math.max(0, Math.min(1.5, activeSink.audio.volume)) * 100) : 0

    readonly property string sinkMeta: {
        if (!activeSink) return "No Audio";
        const nm = String(activeSink.name || "").toLowerCase();
        const rawDesc = String(
            (activeSink.properties && (activeSink.properties["device.alias"] || activeSink.properties["device.description"]))
            || activeSink.description
            || activeSink.nickname
            || ""
        ).trim();
        const full = nm + " " + rawDesc.toLowerCase();
        if (/easyeffects/.test(full)) return "EQ";
        if (/bluez|bluetooth/.test(nm) && rawDesc !== "") {
            return rawDesc.length > 16 ? rawDesc.slice(0, 15).trim() + "…" : rawDesc;
        }
        if (/hdmi|displayport|monitor/.test(full)) return "HDMI";
        if (/headphone|headset/.test(full)) return "Phones";
        if (/usb|dac/.test(full)) return rawDesc !== "" ? (rawDesc.length > 16 ? rawDesc.slice(0, 15).trim() + "…" : rawDesc) : "DAC";
        return "Speakers";
    }

    readonly property string sinkIcon: {
        if (!activeSink) return "󰝟";
        if (isMuted) return "󰝟";
        const nm = String(activeSink.name || "").toLowerCase();
        const props = activeSink.properties || {};
        const form = String(props["device.form_factor"] || "").toLowerCase();
        const iconName = String(props["device.icon-name"] || props["device.icon_name"] || "").toLowerCase();
        if (/bluez|bluetooth/.test(nm)) {
            if (/speaker/.test(form) || /speaker/.test(iconName)) return "󰓃";
            if (/headset|headphone/.test(form) || /headset|headphone/.test(iconName)) return "󰋋";
            return "󰂯";
        }
        if (/headset|headphone/.test(form) || /headset|headphone/.test(iconName)) return "󰋋";
        if (/hdmi|displayport|monitor/.test(nm)) return "󰡁";
        if (/easyeffects|usb|dac/.test(nm)) return "󰓃";
        return volPct === 0 ? "󰕿" : (volPct < 45 ? "󰖀" : "󰕾");
    }

    function cycleSink() {
        const list = audioSinks;
        if (list.length < 2) return;
        const curName = activeSink ? activeSink.name : "";
        let idx = 0;
        for (let i = 0; i < list.length; i++) {
            if (list[i].name === curName) { idx = i; break; }
        }
        const next = list[(idx + 1) % list.length];
        if (next) Pipewire.preferredDefaultAudioSink = next;
    }

    function toggleMute() {
        if (activeSink && activeSink.audio) {
            activeSink.audio.muted = !activeSink.audio.muted;
        }
    }

    function adjustVolume(delta) {
        if (!activeSink || !activeSink.audio) return;
        const cur = Number(activeSink.audio.volume || 0);
        const next = Math.max(0.0, Math.min(1.0, cur + delta));
        activeSink.audio.volume = next;
        if (next > 0 && activeSink.audio.muted) activeSink.audio.muted = false;
    }

    // ── Event-Driven Hyprland Layout / Submap Indicator (0 FPS idle) ────────
    property string activeSubmap: ""
    property string layoutName: "dwindle"
    readonly property var layoutOrder: ["dwindle", "master", "scrolling", "monocle"]
    readonly property string layoutLabel: {
        const l = String(layoutName || "dwindle").toLowerCase();
        if (l === "scrolling") return "scroll";
        return l;
    }
    readonly property bool isHighlighted: activeSubmap !== "" || layoutName === "scrolling" || layoutName === "monocle"

    // Live file watch updated instantaneously by SUPER+L in hypr/bindings.lua (0 polling!)
    FileView {
        id: layoutStateFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/hypr-layout.txt"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            const v = String(text() || "").trim().toLowerCase();
            if (v) pill.layoutName = v;
        }
    }

    function syncLayoutFromHypr() {
        if (!layoutProc.running) layoutProc.running = true;
    }

    function cycleHyprLayout() {
        let idx = layoutOrder.indexOf(layoutName);
        const next = layoutOrder[(idx >= 0 ? idx + 1 : 0) % layoutOrder.length];
        layoutName = next;
        Quickshell.execDetached(["sh", "-c", "mkdir -p \"$HOME/.local/state/quickshell\" && printf '%s' \"$1\" > \"$HOME/.local/state/quickshell/hypr-layout.txt\"", "_", next]);
        Quickshell.execDetached(["hyprctl", "eval", 'hl.config({ general = { layout = "' + next + '" } })']);
    }

    Process {
        id: layoutProc
        command: ["hyprctl", "getoption", "general:layout", "-j"]
        stdout: StdioCollector {
            onStreamFinished: {
                const raw = String(text || "").trim();
                if (!raw) return;
                try {
                    const obj = JSON.parse(raw);
                    if (obj && obj.str) pill.layoutName = String(obj.str).trim().toLowerCase();
                } catch (e) {}
            }
        }
    }

    Connections {
        target: Hyprland
        function onFocusedWorkspaceChanged() {
            pill.syncLayoutFromHypr();
        }
        function onRawEvent(event) {
            if (!event) return;
            const n = String(event.name || "");
            if (n === "submap") {
                pill.activeSubmap = String(event.data || "").trim().toUpperCase();
            } else if (n === "configreloaded" || n === "workspacev2" || n === "workspace") {
                pill.syncLayoutFromHypr();
            }
        }
    }

    Component.onCompleted: syncLayoutFromHypr()

    // ── Pill Content (Pure Monochrome Frosted Glass, 0 FPS Idle) ────────────
    Row {
        id: row
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: pill.petEnabled ? 18 : 0
        spacing: 9

        // Audio output segment (Left-click = cycle output, Middle-click = mute, Scroll = volume, Right-click passes through to Control Center!)
        Item {
            id: audioSeg
            height: 24
            width: audioRow.implicitWidth
            anchors.verticalCenter: parent.verticalCenter

            Row {
                id: audioRow
                anchors.centerIn: parent
                spacing: 5

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: pill.sinkIcon
                    color: pill.isMuted ? pill.themeMuted : pill.themeText
                    opacity: pill.isMuted ? 0.65 : 1.0
                    font.family: pill.iconFontFamily
                    font.pixelSize: pill.iconPixelSize
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: pill.isMuted ? "Muted" : (pill.sinkMeta + " " + pill.volPct + "%")
                    color: pill.isMuted ? pill.themeMuted : pill.themeText
                    opacity: pill.isMuted ? 0.65 : 1.0
                    font.family: pill.textFontFamily
                    font.pixelSize: pill.textPixelSize - 1
                    font.weight: Font.DemiBold
                }
            }

            MouseArea {
                anchors.fill: parent
                anchors.margins: -4
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                cursorShape: Qt.PointingHandCursor
                onClicked: (mouse) => {
                    if (mouse.button === Qt.MiddleButton) pill.toggleMute();
                    else pill.cycleSink();
                }
                onWheel: (wheel) => {
                    pill.adjustVolume(wheel.angleDelta.y > 0 ? 0.05 : -0.05);
                }
            }
        }

        // Hairline divider
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: 11
            color: pill.themeBorder
        }

        // Hyprland layout / submap — simple subtle plain text (Left-click = cycle, Right-click = Control Center)
        Item {
            id: layoutSeg
            height: 24
            width: layoutTxt.implicitWidth
            anchors.verticalCenter: parent.verticalCenter

            Text {
                id: layoutTxt
                anchors.centerIn: parent
                text: pill.activeSubmap !== "" ? pill.activeSubmap.toLowerCase() : pill.layoutLabel
                color: pill.themeAccent
                font.family: pill.textFontFamily
                font.pixelSize: Math.max(10, pill.textPixelSize - 1)
                font.weight: Font.Normal
            }

            MouseArea {
                id: layoutMouse
                anchors.fill: parent
                anchors.margins: -3
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.PointingHandCursor
                onClicked: pill.cycleHyprLayout()
            }
        }
    }
}
