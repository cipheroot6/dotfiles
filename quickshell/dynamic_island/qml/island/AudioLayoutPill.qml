import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Services.Pipewire
import IslandBackend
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
    readonly property string mixerScript: decodeURIComponent(String(Qt.resolvedUrl("../../bin/get_volume_mixer.py")).replace(/^file:\/\//, ""))
    property string eeOutputDevice: ""
    property bool eeUseDefault: true
    property string _pendingSinkName: ""

    Timer {
        id: pendingSinkTimer
        interval: 3500
        onTriggered: pill._pendingSinkName = ""
    }

    FileView {
        id: eeConfigFile
        path: Quickshell.env("HOME") + "/.config/easyeffects/db/easyeffectsrc"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            const raw = String(text() || "");
            const um = raw.match(/^\s*useDefaultOutputDevice\s*=\s*(.+?)\s*$/m);
            const useDef = um ? (um[1].trim().toLowerCase() !== "false") : true;
            const m = raw.match(/^\s*outputDevice\s*=\s*(.+?)\s*$/m);
            const dev = m ? m[1].trim() : "";
            if (pill._pendingSinkName !== "") {
                if (dev === pill._pendingSinkName) {
                    pill.eeUseDefault = useDef;
                    pill.eeOutputDevice = dev;
                }
                return;
            }
            pill.eeUseDefault = useDef;
            pill.eeOutputDevice = useDef ? "" : dev;
        }
    }

    readonly property var audioSinks: {
        if (!Pipewire.ready || !Pipewire.nodes) return [];
        const all = Pipewire.nodes.values || [];
        const out = [];
        for (let i = 0; i < all.length; i++) {
            const n = all[i];
            if (n && n.isSink && !n.isStream && n.name !== "easyeffects_sink") out.push(n);
        }
        return out;
    }

    readonly property var activeSink: {
        const target = String(SysBackend.defaultSinkName || "");
        if (target !== "" && Pipewire.ready && Pipewire.nodes) {
            const all = Pipewire.nodes.values || [];
            for (let i = 0; i < all.length; i++) {
                const n = all[i];
                if (n && n.name === target) return n;
            }
        }
        return Pipewire.defaultAudioSink;
    }

    readonly property bool _isEasyeffectsActive: Boolean(
        String(SysBackend.defaultSinkName || "") === "easyeffects_sink"
        || (activeSink && activeSink.name === "easyeffects_sink")
    )

    readonly property var displaySink: {
        const want = _pendingSinkName !== "" ? _pendingSinkName : (_isEasyeffectsActive && !eeUseDefault ? eeOutputDevice : "");
        if (want !== "" && Pipewire.ready && Pipewire.nodes) {
            const all = Pipewire.nodes.values || [];
            for (let i = 0; i < all.length; i++) {
                const n = all[i];
                if (n && n.name === want) return n;
            }
        }
        // When EasyEffects follows the default hardware sink (or its saved device is gone),
        // never display the virtual easyeffects_sink (which stays at 100%).
        if (_isEasyeffectsActive && audioSinks.length > 0) {
            for (let i = 0; i < audioSinks.length; i++) {
                const n = audioSinks[i];
                if (n && String(n.name || "").indexOf("bluez_output.") === 0) return n;
            }
            return audioSinks[0];
        }
        return activeSink;
    }

    PwObjectTracker {
        objects: {
            const list = pill.audioSinks.slice();
            if (pill.activeSink && list.indexOf(pill.activeSink) === -1) {
                list.push(pill.activeSink);
            }
            return list;
        }
    }

    readonly property bool _pipewireMatchesDefault: Boolean(
        activeSink && (!SysBackend.defaultSinkName || activeSink.name === SysBackend.defaultSinkName)
    )
    readonly property bool isMuted: (displaySink && displaySink.audio)
        ? Boolean(displaySink.audio.muted)
        : Boolean(SysBackend.isMuted)
    readonly property int volPct: (displaySink && displaySink.audio)
        ? Math.round(Math.max(0, Math.min(1.0, displaySink.audio.volume)) * 100)
        : Math.max(0, Math.min(100, Number(SysBackend.currentVolume || 0)))

    readonly property string sinkMeta: {
        const sysName = String(SysBackend.defaultSinkName || "").toLowerCase();
        if (!displaySink && sysName === "") return "No Audio";
        const nm = displaySink ? String(displaySink.name || "").toLowerCase() : sysName;
        const rawDesc = displaySink ? String(
            (displaySink.properties && (displaySink.properties["device.alias"] || displaySink.properties["device.description"]))
            || displaySink.description
            || displaySink.nickname
            || ""
        ).trim() : "";
        const full = nm + " " + rawDesc.toLowerCase();
        if (/easyeffects/.test(full)) return "Speakers";
        if (/bluez|bluetooth/.test(nm)) {
            if (rawDesc !== "") return rawDesc.length > 16 ? rawDesc.slice(0, 15).trim() + "…" : rawDesc;
            return "Bluetooth";
        }
        if (/hdmi|displayport|monitor/.test(full)) return "HDMI";
        if (/headphone|headset/.test(full)) return "Phones";
        if (/usb|dac/.test(full)) return rawDesc !== "" ? (rawDesc.length > 16 ? rawDesc.slice(0, 15).trim() + "…" : rawDesc) : "DAC";
        return "Speakers";
    }

    readonly property string sinkIcon: {
        const sysName = String(SysBackend.defaultSinkName || "").toLowerCase();
        if (!displaySink && sysName === "") return "󰝟";
        if (isMuted) return "󰝟";
        const nm = displaySink ? String(displaySink.name || "").toLowerCase() : sysName;
        const props = (displaySink && displaySink.properties) ? displaySink.properties : {};
        const form = String(props["device.form_factor"] || "").toLowerCase();
        const iconName = String(props["device.icon-name"] || props["device.icon_name"] || "").toLowerCase();
        const desc = displaySink ? String(
            (props["device.alias"] || props["device.description"] || props["media.name"])
            || displaySink.description
            || displaySink.nickname
            || ""
        ).toLowerCase() : "";
        if (/bluez|bluetooth/.test(nm) || String(props["device.api"] || "").toLowerCase() === "bluez5") {
            if (/speaker/.test(form) || /speaker/.test(iconName) || /speaker|soundbar/.test(desc)) return "󰓃";
            if (/headset|headphone/.test(form) || /headset|headphone/.test(iconName) || /headset|headphone|bud|ear|pod|airdopes/.test(desc)) return "󰋋";
            return "󰂯";
        }
        if (/headset|headphone/.test(form) || /headset|headphone/.test(iconName) || /headset|headphone/.test(desc)) return "󰋋";
        if (/hdmi|displayport|monitor/.test(nm)) return "󰡁";
        if (/usb|dac/.test(nm)) return "󰓃";
        return volPct === 0 ? "󰕿" : (volPct < 45 ? "󰖀" : "󰕾");
    }

    function cycleSink() {
        const list = audioSinks;
        if (list.length < 2) return;
        const curName = displaySink ? displaySink.name : "";
        let idx = 0;
        for (let i = 0; i < list.length; i++) {
            if (list[i].name === curName) { idx = i; break; }
        }
        const next = list[(idx + 1) % list.length];
        if (!next) return;
        if (_isEasyeffectsActive) {
            _pendingSinkName = next.name;
            pendingSinkTimer.restart();
            eeUseDefault = false;
            eeOutputDevice = next.name;
            Quickshell.execDetached(["python3", mixerScript, "--set-sink", next.name]);
        } else {
            Pipewire.preferredDefaultAudioSink = next;
        }
    }

    function toggleMute() {
        const target = displaySink || activeSink;
        if (target && target.audio) {
            target.audio.muted = !target.audio.muted;
        }
    }

    function adjustVolume(delta) {
        const target = displaySink || activeSink;
        if (!target || !target.audio) return;
        const cur = Number(target.audio.volume || 0);
        const next = Math.max(0.0, Math.min(1.0, cur + delta));
        target.audio.volume = next;
        if (next > 0 && target.audio.muted) target.audio.muted = false;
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
                    text: pill.sinkMeta + " " + (pill.isMuted ? "Muted" : (pill.volPct + "%"))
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
