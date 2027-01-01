import Quickshell
import Quickshell.Bluetooth
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Services.Mpris
import Quickshell.Services.Pipewire
import Quickshell.Services.UPower
import Quickshell.Wayland
import QtQuick
import QtQuick.Layouts
import "qml/effects"
import "qml/popups"
import "qml/vault"

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cPillBg: "#7a10121a"
    property color cPillBorder: "#24e6eaf2"
    property color cText: "#e6eaf2"
    property color cMuted: "#9ca3b8"
    property color cDim: "#d4d4d8"
    property color cAccent: "#ffffff"
    property color cDanger: "#f38ba8"
    property color cSuccess: "#a6e3a1"
    property color cWarn: "#f9e2af"
    property color cInfo: "#89dceb"
    property string prevThemeJson: ""
    readonly property string wbDir: Quickshell.env("HOME") + "/.config/quickshell/quickbar/scripts"
    property string barFont: "JetBrainsMono Nerd Font Propo"
    readonly property int barIconSize: 13
    readonly property int barTextSize: 11

    FileView {
        id: centralThemeFile
        path: Quickshell.env("HOME") + "/.config/theme/generated/quickshell.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const raw = String(text() || "").trim();
                const th = JSON.parse(raw);
                if (!th) return;
                if (th.barBg) root.cPillBg = th.barBg;
                if (th.border) root.cPillBorder = th.border;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cMuted = th.subtext;
                if (th.dim) root.cDim = th.dim;
                if (th.accent) root.cAccent = th.accent;
                if (th.danger) root.cDanger = th.danger;
                if (th.success) root.cSuccess = th.success;
                if (th.warn) root.cWarn = th.warn;
                if (th.info) root.cInfo = th.info;
                if (th.fontUi) root.barFont = th.fontUi;

                if (root.prevThemeJson !== "" && raw !== root.prevThemeJson && root.plasmaEventsReady) {
                    // Theme reload: no flashy plasma burst
                }
                root.prevThemeJson = raw;
            } catch (e) {}
        }
    }

    // Module state
    property string activePanel: "" // "" | "mpris" | "weather" | "traffic" | "vpn" | "network" | "battery" | "phone" | "earbuds" | "mirror" | "calendar"
    property bool panelShown: false
    property real popupAnchorX: 140
    property real rightPopupAnchorY: 600
    function isRightPanel(name) {
        return name === "phone" || name === "earbuds" || name === "mirror" || name === "calendar";
    }
    function runPhoneCmd(args, label) {
        root.runCmd(
            "dev=$(qdbus org.kde.kdeconnect /modules/kdeconnect org.kde.kdeconnect.daemon.devices true true 2>/dev/null | head -n1); " +
            "if [ -z \"$dev\" ]; then dev=$(kdeconnect-cli -a --id-only 2>/dev/null | head -n1); fi; " +
            "if [ -n \"$dev\" ]; then kdeconnect-cli -d \"$dev\" " + args + (label ? " && notify-send -u low 'Phone' '" + label + "'" : "") + "; " +
            "else notify-send -u low 'KDE Connect' 'No phone connected'; fi"
        );
    }
    // Native MPRIS (0 subprocess spawns) — prefer local players over KDE Connect
    readonly property var activeMprisPlayer: {
        const list = Mpris.players.values || [];
        const real = list.filter(p => p && !(p.dbusName || "").includes("playerctld"));
        const local = real.filter(p => !(p.dbusName || "").includes("kdeconnect."));
        const remote = real.filter(p => (p.dbusName || "").includes("kdeconnect."));
        return local.find(p => p.isPlaying) ?? remote.find(p => p.isPlaying) ?? local[0] ?? remote[0] ?? null;
    }
    readonly property string mprisStatus: activeMprisPlayer ? (activeMprisPlayer.isPlaying ? "Playing" : "Paused") : "Stopped"
    readonly property string mprisText: {
        if (!activeMprisPlayer || !activeMprisPlayer.isPlaying || !activeMprisPlayer.trackTitle) return "";
        const raw = String(activeMprisPlayer.trackTitle).trim();
        const cleaned = raw.replace(/\s*\([^)]*\)/g, "").trim();
        return (cleaned !== "" ? cleaned : raw).slice(0, 35);
    }
    readonly property string mprisArtist: (activeMprisPlayer && activeMprisPlayer.trackArtist) ? String(activeMprisPlayer.trackArtist).trim() : ""
    readonly property string mprisAlbum: (activeMprisPlayer && activeMprisPlayer.trackAlbum) ? String(activeMprisPlayer.trackAlbum).trim() : ""

    property string weatherText: ""
    property string weatherTooltip: ""
    property string cavaText: ""
    property string trafficText: ""
    property string trafficTooltip: ""
    property real prevNetRx: -1
    property real prevNetTx: -1
    property real prevNetTimeMs: 0
    property string vpnText: ""
    property string netIcon: "󰤨"
    property string netSsid: ""
    property string netIp: ""
    property string netSignal: ""
    property string netIface: ""

    // Native UPower battery (0 subprocess spawns)
    readonly property var upBat: UPower.displayDevice
    readonly property bool hasUpBat: !!upBat && upBat.isPresent
    readonly property int batCap: hasUpBat ? Math.round(upBat.percentage > 1 ? upBat.percentage : upBat.percentage * 100) : 100
    readonly property string batStatus: {
        if (!hasUpBat) return "Full";
        if (upBat.state === UPowerDeviceState.Charging) return "Charging";
        if (upBat.state === UPowerDeviceState.FullyCharged) return "Full";
        if (upBat.state === UPowerDeviceState.Discharging) return "Discharging";
        if (acPlugged || batteryPowerStatus === "Not charging") return "Plugged In";
        return "Unknown";
    }
    property string batWatts: "—"
    property string batHealth: "—"
    property string batCycles: "—"
    property string batVoltage: "—"
    property string batTimeEst: "—"
    property string phoneBatText: ""
    property string phoneBatTooltip: ""

    // Native BlueZ Bluetooth connected device / earbuds battery (0 subprocess spawns)
    readonly property var btConnectedDevice: {
        const ad = Bluetooth.defaultAdapter;
        if (!ad || !ad.enabled || !ad.devices) return null;
        const devs = ad.devices.values || [];
        return devs.find(d => d && d.connected && d.batteryAvailable) ?? devs.find(d => d && d.connected) ?? null;
    }
    readonly property string earbudsText: {
        if (!btConnectedDevice) return "";
        if (!btConnectedDevice.batteryAvailable) return "󰥰";
        const raw = btConnectedDevice.battery;
        const pct = Math.round(raw > 1 ? raw : raw * 100);
        return "󰥰 " + pct + "%";
    }
    readonly property string earbudsTooltip: {
        if (!btConnectedDevice) return "";
        const name = btConnectedDevice.name || "Bluetooth";
        if (!btConnectedDevice.batteryAvailable) return name + ": Connected";
        const raw = btConnectedDevice.battery;
        const pct = Math.round(raw > 1 ? raw : raw * 100);
        return name + ": " + pct + "%";
    }

    property string phoneMirrorText: ""
    property string phoneMirrorTooltip: ""
    property string phoneStorageText: ""
    property string phoneStorageTooltip: ""
    property bool phoneStorageMounted: false
    property bool phoneCallActive: false
    property string phoneCallState: "" // "ringing" | "talking" | ""
    property string phoneCallCaller: ""
    property var _callParseArgs: []
    property bool _callParsing: false

    // Native PipeWire privacy checks (mic / screencast) — 0 subprocess spawns!
    PwObjectTracker {
        objects: Pipewire.ready && Pipewire.nodes ? Pipewire.nodes.values : []
    }
    readonly property bool pwMicActive: {
        if (!Pipewire.ready || !Pipewire.nodes) return false;
        const nodes = Pipewire.nodes.values || [];
        for (let i = 0; i < nodes.length; i++) {
            const n = nodes[i];
            if (!n || !n.properties) continue;
            const p = n.properties;
            const mc = String(p["media.class"] || "");
            const capSink = String(p["stream.capture.sink"] || "false");
            if (mc === "Stream/Input/Audio" && capSink !== "true" && n.isStream)
                return true;
        }
        return false;
    }
    readonly property bool pwRecActive: {
        if (!Pipewire.ready || !Pipewire.nodes) return false;
        const nodes = Pipewire.nodes.values || [];
        for (let i = 0; i < nodes.length; i++) {
            const n = nodes[i];
            if (!n || !n.properties) continue;
            const p = n.properties;
            const mc = String(p["media.class"] || "");
            if (mc !== "Stream/Input/Video" && mc !== "Stream/Output/Video" && mc !== "Video/Source") continue;
            const role = String(p["media.role"] || "").toLowerCase();
            const nm = String(p["node.name"] || "").toLowerCase();
            const desc = String(p["node.description"] || "").toLowerCase();
            const app = String(p["application.name"] || "").toLowerCase();
            const mname = String(p["media.name"] || "").toLowerCase();
            const bin = String(p["application.process.binary"] || "").toLowerCase();
            const hay = `${role} ${nm} ${desc} ${app} ${mname} ${bin}`;
            if (mc === "Video/Source" && /v4l2|libcamera|webcam/.test(hay)) continue;
            if (
                role.includes("screen") ||
                /xdph|xdpw|xdg-desktop-portal|portal|screencast|hyprland|wlr|mutter/.test(hay) ||
                /screencast|screen|wayland/.test(desc) ||
                /screencast|screen/.test(mname)
            )
                return true;
        }
        return false;
    }

    property bool shellRecActive: false
    property bool shellMicActive: false
    property bool camActive: false
    property bool remoteActive: false
    property bool inputActive: false
    property bool clipActive: false
    property bool privacyPreview: false
    property int masterTick: 0
    property double _lastKdeHealMs: 0

    property bool sharedRecActive: false
    property bool sharedRecPaused: false
    readonly property bool showRec: privacyPreview ? true : (shellRecActive || pwRecActive || sharedRecActive)

    FileView {
        id: sharedRecordingStateFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/recording-state.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                root.sharedRecActive = Boolean(parsed && parsed.active);
                root.sharedRecPaused = Boolean(parsed && parsed.paused);
            } catch (e) {
                root.sharedRecActive = false;
                root.sharedRecPaused = false;
            }
        }
    }
    readonly property bool showMic: privacyPreview ? true : (shellMicActive || pwMicActive)

    function refreshPrivacyChecks() {
        if (!masterProc.running) masterProc.running = true;
        if (!camCheckProc.running) camCheckProc.running = true;
        if (!inputPrivacyProc.running) inputPrivacyProc.running = true;
    }

    Timer {
        id: privacyPreviewTimer
        interval: 10000
        repeat: false
        onTriggered: {
            root.privacyPreview = false;
            root.refreshPrivacyChecks();
        }
    }

    IpcHandler {
        target: "privacy"
        function preview() {
            root.privacyPreview = true;
            root.camActive = true;
            root.remoteActive = true;
            root.inputActive = true;
            root.clipActive = true;
            privacyPreviewTimer.restart();
        }
        function clear() {
            privacyPreviewTimer.stop();
            root.privacyPreview = false;
            root.refreshPrivacyChecks();
        }
        function status(): string {
            return JSON.stringify({
                rec: root.showRec,
                shellRec: root.shellRecActive,
                pwRec: root.pwRecActive,
                mic: root.showMic,
                shellMic: root.shellMicActive,
                pwMic: root.pwMicActive,
                cam: root.camActive,
                remote: root.remoteActive,
                input: root.inputActive,
                clip: root.clipActive,
                preview: root.privacyPreview
            });
        }
    }
    property real cpuUsage: 0
    property real ramUsage: 0
    property real ramTotalGB: 0
    property real ramUsedGB: 0
    property real diskUsage: 0
    property real diskTotalGB: 0
    property real diskUsedGB: 0
    property real tempC: 0
    property string cpuFreq: "0.00 GHz"
    property string cpuProcesses: "0/0"
    property real fanRpm: -1
    property real fanMaxRpm: 0
    property real gpuUsage: -1
    property real gpuTemp: -1
    property real gpuFreqMHz: 0
    property real prevGpuRc6Ms: -1
    property real prevGpuTimeMs: 0
    property real currentFps: 0
    property real displayRefreshHz: 60
    property int _fpsFrameCount: 0
    property real _fpsElapsed: 0
    property real systemWatts: -1
    property real psysWatts: -1
    property real batteryWatts: -1
    property string batteryPowerStatus: ""
    property bool acPlugged: false
    readonly property real chargerWatts: {
        if (!acPlugged) return 0;
        const sysW = systemWatts >= 0 ? systemWatts : 0;
        const batW = batteryWatts >= 0 ? batteryWatts : 0;
        if (batteryPowerStatus === "Charging") return sysW + batW;
        if (batteryPowerStatus === "Discharging") return Math.max(0, sysW - batW);
        return sysW;
    }
    property string powerWatts: "0.0W"
    property real prevCpuTotal: 0
    property real prevCpuIdle: 0
    property real prevPsysEnergyUj: -1
    property real prevPsysTimeMs: 0
    property string powerSource: ""
    property bool railHovered: false
    property bool statsCardHovered: false
    property bool statsPanelOpen: false
    property bool quickTermOpen: false
    property bool railsReady: false

    // Notification center state (synced from notifcenter-status.json)
    property int notifCount: 0
    property bool notifDnd: false
    property bool notifExpanded: false
    // Dynamic Island unified-frame state (synced from island-frame.json)
    property bool islandOpen: false
    property real islandTargetW: 200
    property real islandTargetH: 32
    property real islandTargetCX: 960
    property real islandTargetR: 20
    property real islandTopOffset: 0
    // Todo List unified-frame state (synced from todo-frame.json)
    property bool todoOpen: false
    property real todoTargetW: 620
    property real todoTargetH: 300
    property real todoTargetCX: 960
    property real todoTopOffset: 40
    // Journal unified-frame state (synced from journal-frame.json)
    property bool journalOpen: false
    property real journalTargetW: 320
    property real journalTargetH: 56
    property real journalTargetCX: 960
    property real journalTopOffset: 40

    FileView {
        id: journalFrameFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/journal-frame.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                if (parsed && typeof parsed === "object") {
                    root.journalOpen = Boolean(parsed.open);
                    if (typeof parsed.w === "number" && parsed.w > 0) root.journalTargetW = parsed.w;
                    if (typeof parsed.h === "number" && parsed.h > 0) root.journalTargetH = parsed.h;
                    if (typeof parsed.cx === "number" && parsed.cx > 0) root.journalTargetCX = parsed.cx;
                    if (typeof parsed.topOffset === "number" && parsed.topOffset >= 0) root.journalTopOffset = parsed.topOffset;
                }
            } catch (e) {}
        }
    }

    FileView {
        id: todoFrameFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/todo-frame.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                if (parsed && typeof parsed === "object") {
                    root.todoOpen = Boolean(parsed.open);
                    if (typeof parsed.w === "number" && parsed.w > 0) root.todoTargetW = parsed.w;
                    if (typeof parsed.h === "number" && parsed.h > 0) root.todoTargetH = parsed.h;
                    if (typeof parsed.cx === "number" && parsed.cx > 0) root.todoTargetCX = parsed.cx;
                    if (typeof parsed.topOffset === "number" && parsed.topOffset >= 0) root.todoTopOffset = parsed.topOffset;
                }
            } catch (e) {}
        }
    }

    FileView {
        id: islandFrameFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/island-frame.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                if (parsed && typeof parsed === "object") {
                    root.islandOpen = Boolean(parsed.open);
                    if (typeof parsed.w === "number" && parsed.w > 0) root.islandTargetW = parsed.w;
                    if (typeof parsed.h === "number" && parsed.h > 0) root.islandTargetH = parsed.h;
                    if (typeof parsed.cx === "number" && parsed.cx > 0) root.islandTargetCX = parsed.cx;
                    if (typeof parsed.r === "number" && parsed.r >= 0) root.islandTargetR = parsed.r;
                    if (typeof parsed.topOffset === "number" && parsed.topOffset >= 0) root.islandTopOffset = parsed.topOffset;
                }
            } catch (e) {}
        }
    }
    property bool notifBtnHovered: false
    property bool archBtnHovered: false
    property bool notifStatusBooted: false
    property int prevNotifLaptopTotal: 0
    property int prevNotifPhone: 0
    property real prevNotifEventMs: 0

    // Event-driven plasma glow state & boot-guard baselines
    property bool plasmaEventsReady: false
    property bool prevAcPlugged: false
    property int prevBatCap: 100
    property string prevBtId: ""
    property bool prevVpnActive: false
    property string prevMprisTrack: ""
    property bool prevPhoneConnected: false
    property int prevPhonePct: -1
    property bool prevPrivacyRec: false
    property bool prevPrivacyMic: false
    property bool prevPrivacyCam: false
    property bool prevPrivacyRemote: false

    function plasmaOrigin(where) {
        const w = bar.width > 0 ? bar.width : 1920;
        const h = leftRail.height > 0 ? leftRail.height : 1080;
        switch (String(where || "bell")) {
        case "battery": return { x: Math.max(0, w - 36), y: 16 };
        case "vpn":     return { x: Math.max(0, w - 165), y: 16 };
        case "mpris":   return { x: 110, y: 16 };
        case "privacy": return { x: Math.max(0, w - 16), y: 48 };
        case "earbuds": return { x: Math.max(0, w - 16), y: Math.max(0, h - 96) };
        case "phone":   return { x: Math.max(0, w - 16), y: Math.max(0, h - 135) };
        case "top":      return { x: w * 0.5, y: 16 };
        case "pomodoro": return { x: w * 0.5, y: 16 };
        case "timer":
        case "alarm":    return { x: Math.max(0, w - 16), y: h * 0.5 };
        case "usb":     return { x: w * 0.5, y: Math.max(0, h - 6) };
        case "singularity": return { x: 16, y: Math.max(0, h - 66) };
        case "bell":
        default:        return { x: 16, y: Math.max(0, h - 28) };
        }
    }

    function firePlasma(tone, where, durationScale) {
        if (isBatterySaver) return;
        const pt = plasmaOrigin(where);
        const w = String(where || "");
        const isAlertPulse = (w === "alarm" || w === "timer" || w === "pomodoro");
        const baseScale = (typeof durationScale === "number" && durationScale > 0.25) ? durationScale : 1.0;
        const scale = isAlertPulse
            ? Math.max(baseScale, w === "pomodoro" ? 1.55 : 1.75)
            : baseScale;
        plasmaGlow.triggerEvent(tone || "normal", pt.x, pt.y, scale, isAlertPulse ? 1.0 : 0.0);
    }

    function triggerPlasmaGlow(urgencyLevel) {
        const isCrit = typeof urgencyLevel === "number" && urgencyLevel >= 2;
        firePlasma(isCrit ? "critical" : "normal", "bell", 1.0);
    }

    function clearPlasmaGlow() {
        plasmaGlow.clear();
    }

    function parsePhonePct(s) {
        const m = String(s || "").match(/(\d+)\s*%/);
        return m ? parseInt(m[1], 10) : -1;
    }

    Timer {
        id: plasmaEventsBootTimer
        interval: 2000
        running: true
        repeat: false
        onTriggered: {
            root.prevAcPlugged = root.acPlugged;
            root.prevBatCap = root.batCap;
            root.prevBtId = root.btConnectedDevice ? String(root.btConnectedDevice.address || root.btConnectedDevice.name || "connected") : "";
            root.prevVpnActive = root.vpnText !== "";
            root.prevMprisTrack = root.mprisText;
            root.prevPhoneConnected = root.phoneBatText !== "";
            root.prevPhonePct = root.parsePhonePct(root.phoneBatText);
            root.prevPrivacyRec = root.showRec;
            root.prevPrivacyMic = root.showMic;
            root.prevPrivacyCam = root.camActive;
            root.prevPrivacyRemote = root.remoteActive;
            root.plasmaEventsReady = true;
        }
    }

    // 1. Charger plugged/unplugged & battery thresholds (critical low battery only)
    onAcPluggedChanged: {
        prevAcPlugged = acPlugged;
    }

    property int batLowThreshold: 20
    property int batCritThreshold: 10
    property bool batLowRippleEnabled: true

    FileView {
        id: batterySettingsFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/battery-settings.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const p = JSON.parse(String(text() || "").trim() || "{}");
                if (typeof p.lowThreshold === "number") root.batLowThreshold = p.lowThreshold;
                if (typeof p.critThreshold === "number") root.batCritThreshold = p.critThreshold;
                if (typeof p.lowBatRipple === "boolean") root.batLowRippleEnabled = p.lowBatRipple;
            } catch (e) {}
        }
    }

    onBatCapChanged: {
        if (!plasmaEventsReady) { prevBatCap = batCap; return; }
        const discharging = !acPlugged || batStatus === "Discharging";
        const lowT = root.batLowThreshold;
        const critT = root.batCritThreshold;
        if (root.batLowRippleEnabled && discharging && ((prevBatCap > lowT && batCap <= lowT) || (prevBatCap > critT && batCap <= critT))) {
            firePlasma("critical", "battery", 1.0);
        }
        prevBatCap = batCap;
    }

    // 2. Bluetooth device connected / disconnected
    onBtConnectedDeviceChanged: {
        const curId = btConnectedDevice ? String(btConnectedDevice.address || btConnectedDevice.name || "connected") : "";
        if (!plasmaEventsReady) { prevBtId = curId; return; }
        if (curId !== "" && curId !== prevBtId) {
            firePlasma("info", "earbuds", 0.92);
        } else if (curId === "" && prevBtId !== "") {
            firePlasma("normal", "earbuds", 0.72);
        }
        prevBtId = curId;
    }

    // 3. Privacy indicators turning ON (screen capture, mic, camera, remote)
    onShowRecChanged: {
        if (!plasmaEventsReady) { prevPrivacyRec = showRec; return; }
        if (showRec && !prevPrivacyRec) firePlasma("critical", "privacy", 1.0);
        prevPrivacyRec = showRec;
    }
    onShowMicChanged: {
        if (!plasmaEventsReady) { prevPrivacyMic = showMic; return; }
        if (showMic && !prevPrivacyMic) firePlasma("critical", "privacy", 1.0);
        prevPrivacyMic = showMic;
    }
    onCamActiveChanged: {
        if (!plasmaEventsReady) { prevPrivacyCam = camActive; return; }
        if (camActive && !prevPrivacyCam) firePlasma("critical", "privacy", 1.0);
        prevPrivacyCam = camActive;
    }
    onRemoteActiveChanged: {
        if (!plasmaEventsReady) { prevPrivacyRemote = remoteActive; return; }
        if (remoteActive && !prevPrivacyRemote) firePlasma("critical", "privacy", 1.0);
        prevPrivacyRemote = remoteActive;
    }

    // 4. VPN connected / disconnected
    onVpnTextChanged: {
        const active = vpnText !== "";
        if (!plasmaEventsReady) { prevVpnActive = active; return; }
        if (active && !prevVpnActive) {
            firePlasma("success", "vpn", 0.92);
        } else if (!active && prevVpnActive) {
            firePlasma("normal", "vpn", 0.75);
        }
        prevVpnActive = active;
    }

    readonly property bool mprisIsRemote: !!(activeMprisPlayer && (activeMprisPlayer.dbusName || "").includes("kdeconnect."))
    // Rolling 1-hour exact power usage tracker (Wh) — piggybacks on existing 10s master poll
    readonly property string powerHistoryPath: Quickshell.env("HOME") + "/.local/state/quickshell/power-history.json"
    property var powerSamples: []
    property real powerLastSaveMs: 0
    property real powerLastSampleMs: 0
    property bool powerHistoryLoaded: false
    // Exact accumulators for battery.db so ZERO energy is lost between 30s flushes
    property real pendingDbWh: 0
    property real pendingDbBatWh: 0
    property real pendingDbAcWh: 0
    property int pendingDbSamples: 0
    property real pendingDbWSum: 0
    property real pendingDbWMax: 0

    FileView {
        id: powerHistorySeedFile
        path: root.powerHistoryPath
        preload: true
        printErrors: false
        onLoaded: {
            if (root.powerHistoryLoaded) return;
            root.powerHistoryLoaded = true;
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                const cutoff = Date.now() - 3600000;
                if (parsed && Array.isArray(parsed.samples)) {
                    root.powerSamples = parsed.samples.filter(s => s && typeof s.ts === "number" && s.ts >= cutoff && typeof s.w === "number" && s.w >= 0);
                }
            } catch (e) {}
        }
        onLoadFailed: { root.powerHistoryLoaded = true; }
    }

    function recordPowerSample(watts) {
        if (typeof watts !== "number" || isNaN(watts) || watts < 0 || watts > 250) return;
        const now = Date.now();
        const cutoff = now - 3600000;
        let dtSec = root.powerLastSampleMs > 0 ? (now - root.powerLastSampleMs) / 1000.0 : 10.0;
        if (dtSec <= 0.5) return;
        // Cap gap so suspend/restart doesn't fabricate energy usage
        if (dtSec > 60.0) dtSec = 10.0;
        root.powerLastSampleMs = now;

        const next = [];
        for (let i = 0; i < root.powerSamples.length; i++) {
            const s = root.powerSamples[i];
            if (s && s.ts >= cutoff) next.push(s);
        }
        next.push({ ts: now, w: Math.round(watts * 100) / 100, dt: Math.round(dtSec * 10) / 10 });
        root.powerSamples = next;

        // Accumulate EVERY single 10s sample into exact pending DB batch (no lost energy!)
        const sampleWh = watts * (dtSec / 3600.0);
        const isOnBattery = root.powerSource === "battery" || (!root.acPlugged || root.batteryPowerStatus === "Discharging");
        root.pendingDbWh += sampleWh;
        if (isOnBattery) root.pendingDbBatWh += sampleWh;
        else root.pendingDbAcWh += sampleWh;
        root.pendingDbSamples += 1;
        root.pendingDbWSum += watts;
        if (watts > root.pendingDbWMax) root.pendingDbWMax = watts;

        // Persist every ~30s (and immediately on first sample)
        if (now - root.powerLastSaveMs < 30000 && next.length > 1) return;
        root.powerLastSaveMs = now;

        let wh = 0.0;
        let totalSec = 0.0;
        const spark = [];
        const step = Math.max(1, Math.floor(next.length / 48));
        for (let i = 0; i < next.length; i++) {
            const dt = (typeof next[i].dt === "number" && next[i].dt > 0) ? next[i].dt : 10.0;
            wh += next[i].w * (dt / 3600.0);
            totalSec += dt;
            if (i % step === 0 || i === next.length - 1) spark.push(next[i].w);
        }
        const avgW = totalSec > 0 ? wh / (totalSec / 3600.0) : watts;
        const payload = JSON.stringify({
            wh: Math.round(wh * 100) / 100,
            avgW: Math.round(avgW * 100) / 100,
            mins: Math.round(totalSec / 60.0),
            updatedAt: now,
            spark: spark,
            samples: next
        });
        Quickshell.execDetached([
            "sh", "-c",
            "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1.tmp\" && mv -f \"$1.tmp\" \"$1\"",
            "sh",
            root.powerHistoryPath,
            payload
        ]);

        // Flush exact accumulated batch into battery.db for Digital Wellbeing Battery view
        if (root.pendingDbSamples > 0 && root.pendingDbWh > 0) {
            const loggerPath = Quickshell.env("HOME") + "/.config/quickshell/screentime/battery_logger.py";
            Quickshell.execDetached([
                "python3", loggerPath, "--batch",
                root.pendingDbWh.toFixed(6),
                root.pendingDbBatWh.toFixed(6),
                root.pendingDbAcWh.toFixed(6),
                String(root.pendingDbSamples),
                root.pendingDbWSum.toFixed(4),
                root.pendingDbWMax.toFixed(4),
                String(root.batCap || 0),
                String(parseInt(root.batHealth, 10) || 0)
            ]);
            root.pendingDbWh = 0;
            root.pendingDbBatWh = 0;
            root.pendingDbAcWh = 0;
            root.pendingDbSamples = 0;
            root.pendingDbWSum = 0;
            root.pendingDbWMax = 0;
        }

        // Log exact kernel network/disk byte deltas (piggybacks on existing 30s flush — zero extra timers)
        const sysLoggerPath = Quickshell.env("HOME") + "/.config/quickshell/screentime/sys_monitor_logger.py";
        Quickshell.execDetached(["python3", sysLoggerPath]);
    }

    property string powerProfileName: ""
    readonly property bool isBatterySaver: powerProfileName === "ultra-saver"
    onIsBatterySaverChanged: {
        if (isBatterySaver) clearPlasmaGlow();
    }

    FileView {
        id: sharedPowerProfileFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/power-profile.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                if (parsed && typeof parsed.profile === "string" && parsed.profile.length > 0)
                    root.powerProfileName = parsed.profile.trim().toLowerCase();
            } catch (e) {}
        }
    }
    property real remoteBpm: 0
    property string lastBpmKey: ""

    function maybeFetchRemoteBpm() {
        if (!mprisIsRemote || mprisText === "" || isBatterySaver) return;
        const key = mprisArtist + "::" + mprisText;
        if (key === lastBpmKey) return;
        lastBpmKey = key;
        remoteBpm = 0;
        if (bpmProc.running) bpmProc.running = false;
        bpmProc.command = ["python3", root.wbDir + "/fetch_bpm.py", root.mprisArtist, root.mprisText];
        bpmProc.running = true;
    }

    onMprisIsRemoteChanged: {
        if (mprisIsRemote) maybeFetchRemoteBpm();
        else lastBpmKey = "";
    }

    // 5. Track change (MPRIS — no plasma glow, handled by wave border)
    onMprisTextChanged: {
        if (mprisIsRemote && mprisText !== "") maybeFetchRemoteBpm();
        prevMprisTrack = mprisText;
    }

    // 6. Phone connected / low phone battery (KDE Connect — low battery only)
    onPhoneBatTextChanged: {
        const connected = phoneBatText !== "";
        const pct = parsePhonePct(phoneBatText);
        if (connected !== prevPhoneConnected && !phoneStorageProc.running) {
            phoneStorageProc.running = true;
        }
        if (!plasmaEventsReady) {
            prevPhoneConnected = connected;
            prevPhonePct = pct;
            return;
        }
        if (connected && pct >= 0 && prevPhonePct > 15 && pct <= 15) {
            firePlasma("critical", "phone", 1.0);
        }
        prevPhoneConnected = connected;
        prevPhonePct = pct;
    }

    IpcHandler {
        target: "plasma"
        function trigger() { root.triggerPlasmaGlow(1); }
        function critical() { root.triggerPlasmaGlow(2); }
        function preview() { root.triggerPlasmaGlow(1); }
        function clear() { root.clearPlasmaGlow(); }
        function fire(tone: string, where: string) { root.firePlasma(tone, where, 1.0); }
    }

    FileView {
        id: notifStatusFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/notifcenter-status.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(text());
                if (parsed && typeof parsed === "object") {
                    const nextTotal = Number(parsed.total || 0);
                    const nextLaptopTotal = Number(parsed.laptopTotal || 0);
                    const nextPhone = Number(parsed.phone || 0);
                    const nextDnd = Boolean(parsed.dnd);
                    const nextEventMs = Number(parsed.lastEventMs || 0);
                    const nextUrgency = (typeof parsed.lastUrgency === "number") ? parsed.lastUrgency : 1;

                    const hadNewEvent = root.notifStatusBooted && (
                        (nextEventMs > 0 && nextEventMs > root.prevNotifEventMs) ||
                        (nextEventMs === 0 && (nextLaptopTotal > root.prevNotifLaptopTotal || nextPhone > root.prevNotifPhone))
                    );

                    root.notifCount = nextTotal;
                    root.notifDnd = nextDnd;
                    root.notifExpanded = Boolean(parsed.expanded);
                    root.prevNotifLaptopTotal = nextLaptopTotal;
                    root.prevNotifPhone = nextPhone;
                    if (nextEventMs > root.prevNotifEventMs)
                        root.prevNotifEventMs = nextEventMs;

                    if (!root.notifStatusBooted) {
                        root.notifStatusBooted = true;
                    } else if (hadNewEvent && !nextDnd) {
                        root.triggerPlasmaGlow(nextUrgency);
                    }
                }
            } catch (e) {}
        }
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: root.railsReady = true
    }

    Timer {
        id: statsCloseTimer
        interval: 150
        repeat: false
        onTriggered: {
            if (!(root.railHovered && !root.notifBtnHovered && !root.archBtnHovered && !eventHorizon.orbHovered && !eventHorizon.isDragHovering && !eventHorizon.swallowActive && !eventHorizon.popupVisible) && !root.statsCardHovered)
                root.statsPanelOpen = false;
        }
    }

    function updateStatsHover() {
        const bhBusy = eventHorizon.orbHovered || eventHorizon.isDragHovering || eventHorizon.swallowActive || eventHorizon.popupVisible || root.archBtnHovered;
        if ((railHovered && !notifBtnHovered && !bhBusy) || statsCardHovered) {
            statsCloseTimer.stop();
            if (!statsPanelOpen && !masterProc.running)
                masterProc.running = true;
            statsPanelOpen = true;
        } else {
            statsCloseTimer.restart();
        }
    }

    function fmtRate(bytesPerSec) {
        const b = Math.max(0, bytesPerSec);
        if (b >= 1048576) return (b / 1048576).toFixed(1) + "M";
        if (b >= 1024) return (b / 1024).toFixed(0) + "K";
        return Math.round(b) + "B";
    }

    // Single coalesced master process: stats (shared with dynamic_island) + net + vpn + mirror + non-PW privacy
    Process {
        id: masterProc
        command: ["sh", "-c",
            "mkdir -p \"$HOME/.local/state/quickshell\"; " +
            "sf=\"$HOME/.local/state/quickshell/system-stats.txt\"; " +
            "out=$(" +
            "awk 'NR==1{print \"cpu\",$2,$3,$4,$5,$6,$7,$8,$9,$10} $1==\"MemTotal:\"{t=$2} $1==\"MemAvailable:\"{a=$2} END{print \"mem\",t,a}' /proc/stat /proc/meminfo; " +
            "df -kP / | awk 'NR==2{print \"disk\",$2,$4}'; " +
            "t=\"\"; " +
            "for d in /sys/class/hwmon/hwmon*; do " +
            "  case $(cat \"$d/name\" 2>/dev/null) in coretemp|k10temp|zenpower|acpitz) [ -r \"$d/temp1_input\" ] && t=\"$d/temp1_input\" && break;; esac; " +
            "done; " +
            "if [ -z \"$t\" ]; then " +
            "  for z in /sys/class/thermal/thermal_zone*; do " +
            "    case $(cat \"$z/type\" 2>/dev/null) in x86_pkg_temp|TCPU|acpitz) [ -r \"$z/temp\" ] && t=\"$z/temp\" && break;; esac; " +
            "  done; " +
            "fi; " +
            "[ -n \"$t\" ] && awk '{print \"temp\", $1/1000}' \"$t\"; " +
            "for f in /sys/class/hwmon/hwmon*/fan*_input; do " +
            "  [ -r \"$f\" ] || continue; rpm=$(cat \"$f\" 2>/dev/null); [ -n \"$rpm\" ] || continue; " +
            "  max_f=\"${f%_input}_max\"; max_rpm=0; [ -r \"$max_f\" ] && max_rpm=$(cat \"$max_f\" 2>/dev/null); " +
            "  echo \"fan $rpm ${max_rpm:-0}\"; break; " +
            "done; " +
            "if command -v nvidia-smi >/dev/null 2>&1; then " +
            "  nvidia-smi --query-gpu=utilization.gpu,temperature.gpu --format=csv,noheader,nounits 2>/dev/null | head -n1 | awk -F', *' '{if(NF>=2) printf \"gpu %s %s\\n\", $1, $2}'; " +
            "else " +
            "  gt=\"\"; " +
            "  for d in /sys/class/hwmon/hwmon*; do " +
            "    case $(cat \"$d/name\" 2>/dev/null) in amdgpu|xe|nouveau|i915) [ -r \"$d/temp1_input\" ] && gt=$(awk '{print $1/1000}' \"$d/temp1_input\") && break;; esac; " +
            "  done; " +
            "  [ -n \"$gt\" ] && echo \"gpu_temp $gt\"; " +
            "  gbusy=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -n1); " +
            "  if [ -n \"$gbusy\" ] && [ -r \"$gbusy\" ]; then echo \"gpu $(cat \"$gbusy\")\"; " +
            "  else " +
            "    rc6=$(ls /sys/class/drm/card*/gt/gt0/rc6_residency_ms 2>/dev/null | head -n1); " +
            "    if [ -n \"$rc6\" ] && [ -r \"$rc6\" ]; then " +
            "      cdir=${rc6%/gt/gt0/rc6_residency_ms}; gfreq=0; [ -r \"$cdir/gt_cur_freq_mhz\" ] && gfreq=$(cat \"$cdir/gt_cur_freq_mhz\" 2>/dev/null); " +
            "      echo \"gpu_rc6 $(cat \"$rc6\") $(date +%s%3N) ${gfreq:-0}\"; " +
            "    fi; " +
            "  fi; " +
            "fi; " +
            "psys=$(grep -l '^psys$' /sys/class/powercap/intel-rapl:*/name 2>/dev/null | head -n1); " +
            "if [ -n \"$psys\" ] && [ -r \"${psys%/*}/energy_uj\" ]; then " +
            "  echo \"psys $(cat \"${psys%/*}/energy_uj\") $(date +%s%3N) $(cat \"${psys%/*}/max_energy_range_uj\" 2>/dev/null || echo 0)\"; " +
            "fi; " +
            "for b in /sys/class/power_supply/BAT*; do " +
            "  [ -d \"$b\" ] || continue; " +
            "  st=$(cat \"$b/status\" 2>/dev/null); " +
            "  ac=$(grep -h '^1$' /sys/class/power_supply/AC*/online /sys/class/power_supply/ucsi-source-psy-*/online 2>/dev/null | head -n1); " +
            "  bw=\"0.00\"; " +
            "  if [ -r \"$b/power_now\" ]; then " +
            "    bw=$(awk '{w=$1/1000000; if(w<0)w=-w; printf \"%.2f\", w}' \"$b/power_now\"); " +
            "  elif [ -r \"$b/current_now\" ] && [ -r \"$b/voltage_now\" ]; then " +
            "    bw=$(awk 'NR==FNR{c=$1; next} {w=(c*$1)/1000000000000; if(w<0)w=-w; printf \"%.2f\", w}' \"$b/current_now\" \"$b/voltage_now\"); " +
            "  fi; " +
            "  echo \"bat $bw ${st:-Unknown} ${ac:-0}\"; break; " +
            "done; " +
            "awk '{print \"proc\", $4}' /proc/loadavg; " +
            "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-saver.active\" ]; then echo \"pwr ultra-saver\"; " +
            "elif [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-perf.active\" ]; then echo \"pwr performance\"; " +
            "elif command -v powerprofilesctl >/dev/null 2>&1; then echo \"pwr $(powerprofilesctl get 2>/dev/null)\"; " +
            "elif [ -r /sys/firmware/acpi/platform_profile ]; then echo \"pwr $(cat /sys/firmware/acpi/platform_profile 2>/dev/null)\"; fi; " +
            "cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq 2>/dev/null | awk '{s+=$1; c++} END{if(c>0) printf \"freq %.2f\\n\", s/c/1000000; else exit 1}' || awk '/cpu MHz/{s+=$4; c++} END{if(c>0) printf \"freq %.2f\\n\", s/c/1000}' /proc/cpuinfo" +
            "); " +
            "printf '%s\\n' \"$out\"; " +
            "printf '%s\\n' \"$out\" > \"$sf.tmp\" && mv -f \"$sf.tmp\" \"$sf\"; " +
            "rec=0; mic=0; cam=0; rem=0; inp=0; clp=0; " +
            "if pgrep -x 'wl-screenrec|wf-recorder|wayvnc|kooha|vokoscreenNG' >/dev/null 2>&1 || pgrep -f '(^|/)[g]pu-screen-recorder( |$)|(^|/)[s]implescreenrecorder( |$)|(^|/)[f]fmpeg .*(kmsgrab|x11grab|pipewire)' >/dev/null 2>&1; then rec=1; fi; " +
            "if [ \"$rec\" = \"0\" ] && command -v pw-cli >/dev/null 2>&1; then " +
            "  if pw-cli ls Node 2>/dev/null | awk '{l=tolower($0)} l~/^[[:space:]]*id [0-9]+,/{if(v&&s&&!c){f=1;exit} v=0;s=0;c=0} l~/media\\.class = \".*(stream\\/(input|output)\\/video|video\\/source)/{v=1} l~/media\\.role = \".*screen/{s=1} l~/(node\\.name|node\\.description|media\\.name|application\\.name) = \".*(xdph|xdpw|xdg-desktop-portal|screencast|hyprland-screencast|screen capture|screen share|wayland)/{s=1} l~/(node\\.name|node\\.description) = \".*(v4l2|libcamera|webcam)/{c=1} END{exit ((v&&s&&!c)||f)?0:1}'; then rec=1; fi; " +
            "fi; " +
            "if grep -ql 'state: RUNNING' /proc/asound/card*/pcm*c/sub*/status 2>/dev/null; then mic=1; fi; " +
            "if [ \"$(ss -tn state established '( sport = :22 )' 2>/dev/null | tail -n +2 | wc -l)\" -gt 0 ] || pgrep -x 'sshd-session|rustdesk|sunshine|wayvnc|x11vnc|teamviewer|anydesk|xrdp|krfb|vino-server|gnome-remote-de' >/dev/null 2>&1; then rem=1; fi; " +
            "if pgrep -a -x wl-paste 2>/dev/null | awk '{$1=\"\"; sub(/^ +/, \"\"); if ($0 ~ /(^|[[:space:]])--watch([[:space:]]|$)/ && $0 !~ /^(\\/usr\\/bin\\/)?wl-paste --watch echo clipboard-changed$/) {f=1; exit}} END{exit f?0:1}'; then clp=1; fi; " +
            "echo \"priv $rec $mic $cam $rem $inp $clp\"; " +
            "ipc_chk=\"$HOME/.config/quickshell/dynamic_island/bin/input_prompt_check.sh\"; " +
            "if [ -x \"$ipc_chk\" ]; then \"$ipc_chk\"; fi"
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const lines = text.trim().split(/\r?\n/);
                for (let i = 0; i < lines.length; i++) {
                    const p = lines[i].trim().split(/\s+/);
                    if (p.length < 2) continue;
                    if (p[0] === "cpu" && p.length >= 6) {
                        let total = 0;
                        for (let j = 1; j < p.length; j++) total += Number(p[j]) || 0;
                        const idle = (Number(p[4]) || 0) + (Number(p[5]) || 0);
                        if (root.prevCpuTotal > 0 && total > root.prevCpuTotal) {
                            const dt = total - root.prevCpuTotal;
                            const di = idle - root.prevCpuIdle;
                            root.cpuUsage = Math.max(0, Math.min(100, ((dt - di) / dt) * 100));
                        }
                        root.prevCpuTotal = total;
                        root.prevCpuIdle = idle;
                    } else if (p[0] === "mem" && p.length >= 3) {
                        const totalMem = Number(p[1]) || 0;
                        const availMem = Number(p[2]) || 0;
                        if (totalMem > 0) {
                            root.ramUsage = Math.max(0, Math.min(100, ((totalMem - availMem) / totalMem) * 100));
                            root.ramTotalGB = totalMem / 1024 / 1024;
                            root.ramUsedGB = (totalMem - availMem) / 1024 / 1024;
                        }
                    } else if (p[0] === "disk" && p.length >= 3) {
                        const totalDisk = Number(p[1]) || 0;
                        const availDisk = Number(p[2]) || 0;
                        if (totalDisk > 0) {
                            root.diskUsage = Math.max(0, Math.min(100, ((totalDisk - availDisk) / totalDisk) * 100));
                            root.diskTotalGB = totalDisk / 1024 / 1024;
                            root.diskUsedGB = (totalDisk - availDisk) / 1024 / 1024;
                        }
                    } else if (p[0] === "temp") {
                        const rawT = Number(p[1]);
                        if (!isNaN(rawT)) root.tempC = rawT;
                    } else if (p[0] === "proc") {
                        root.cpuProcesses = p[1];
                    } else if (p[0] === "freq") {
                        root.cpuFreq = p[1] + " GHz";
                    } else if (p[0] === "fan") {
                        const rpm = Number(p[1]);
                        root.fanRpm = isNaN(rpm) ? -1 : rpm;
                        if (p.length >= 3) {
                            const maxRpm = Number(p[2]);
                            root.fanMaxRpm = isNaN(maxRpm) ? 0 : maxRpm;
                        }
                    } else if (p[0] === "gpu") {
                        const gUsage = Number(p[1]);
                        if (!isNaN(gUsage)) root.gpuUsage = Math.max(0, Math.min(1, gUsage / 100));
                        if (p.length >= 3) {
                            const gTemp = Number(p[2]);
                            if (!isNaN(gTemp)) root.gpuTemp = gTemp;
                        }
                    } else if (p[0] === "gpu_rc6" && p.length >= 3) {
                        const rc6Ms = Number(p[1]);
                        const timeMs = Number(p[2]);
                        if (!isNaN(rc6Ms) && !isNaN(timeMs)) {
                            if (root.prevGpuRc6Ms >= 0 && rc6Ms >= root.prevGpuRc6Ms && timeMs > root.prevGpuTimeMs) {
                                const dt = timeMs - root.prevGpuTimeMs;
                                const dRc6 = rc6Ms - root.prevGpuRc6Ms;
                                root.gpuUsage = Math.max(0, Math.min(1, 1.0 - (dRc6 / dt)));
                            }
                            root.prevGpuRc6Ms = rc6Ms;
                            root.prevGpuTimeMs = timeMs;
                        }
                        if (p.length >= 4) {
                            const mhz = Number(p[3]);
                            if (!isNaN(mhz)) root.gpuFreqMHz = mhz;
                        }
                    } else if (p[0] === "gpu_temp") {
                        const gTemp = Number(p[1]);
                        if (!isNaN(gTemp)) root.gpuTemp = gTemp;
                    } else if (p[0] === "psys" && p.length >= 3) {
                        const energyUj = Number(p[1]);
                        const timeMs = Number(p[2]);
                        const maxRangeUj = p.length >= 4 ? Number(p[3]) : 0;
                        if (!isNaN(energyUj) && !isNaN(timeMs)) {
                            if (root.prevPsysEnergyUj >= 0 && timeMs > root.prevPsysTimeMs) {
                                let deltaUj = energyUj - root.prevPsysEnergyUj;
                                if (deltaUj < 0 && !isNaN(maxRangeUj) && maxRangeUj > 0)
                                    deltaUj += maxRangeUj;
                                if (deltaUj >= 0)
                                    root.psysWatts = (deltaUj / 1000000.0) / ((timeMs - root.prevPsysTimeMs) / 1000.0);
                            }
                            root.prevPsysEnergyUj = energyUj;
                            root.prevPsysTimeMs = timeMs;
                        }
                    } else if (p[0] === "bat" && p.length >= 4) {
                        const bw = Number(p[1]);
                        root.batteryWatts = isNaN(bw) ? -1 : bw;
                        root.acPlugged = p[p.length - 1] === "1";
                        root.batteryPowerStatus = p.slice(2, p.length - 1).join(" ");
                    } else if (p[0] === "pwr" && p.length >= 2) {
                        root.powerProfileName = p[1].toLowerCase();
                    } else if (p[0] === "neticon" && p.length >= 2) {
                        root.netIcon = p[1];
                    } else if (p[0] === "vpn") {
                        root.vpnText = lines[i].trim().slice(4).trim();
                    } else if (p[0] === "mirror") {
                        const rawM = lines[i].trim().slice(7).trim();
                        root.phoneMirrorText = root.parseJsonText(rawM);
                        root.phoneMirrorTooltip = root.parseJsonTooltip(rawM);
                    } else if (p[0] === "priv" && p.length >= 7 && !root.privacyPreview) {
                        root.shellRecActive = p[1] === "1";
                        if (!root.shellRecActive && root.sharedRecActive) {
                            root.sharedRecActive = false;
                            root.sharedRecPaused = false;
                            Quickshell.execDetached([
                                Quickshell.env("HOME") + "/.config/quickshell/screenshot/scripts/record.sh",
                                "status"
                            ]);
                        }
                        root.shellMicActive = p[2] === "1";
                        root.remoteActive = p[4] === "1";
                        root.clipActive = p[6] === "1";
                    }
                }
                // Prefer true whole-laptop battery draw when discharging; fall back to RAPL psys when plugged in
                // Note: on Latitude 7420, psys captures ~95-97% of BAT0 (~0.3-0.4 W low).
                const onBatteryDraw = (!root.acPlugged || root.batteryPowerStatus === "Discharging") && root.batteryWatts >= 0;
                if (onBatteryDraw) {
                    root.systemWatts = root.batteryWatts;
                    root.powerWatts = root.batteryWatts.toFixed(1) + "W";
                    root.powerSource = "battery";
                } else if (root.psysWatts >= 0) {
                    root.systemWatts = root.psysWatts;
                    root.powerWatts = root.psysWatts.toFixed(1) + "W";
                    root.powerSource = "psys";
                } else if (root.batteryWatts >= 0) {
                    root.systemWatts = root.batteryWatts;
                    root.powerWatts = root.batteryWatts.toFixed(1) + "W";
                    root.powerSource = "battery";
                }
                const onAcIdle = root.acPlugged && (root.batteryPowerStatus === "Not charging" || root.batteryPowerStatus === "Full");
                if (root.systemWatts >= 0 && !(onAcIdle && root.powerSource !== "psys"))
                    root.recordPowerSample(root.systemWatts);
            }
        }
    }

    Process {
        id: mirrorToggleProc
        command: [root.wbDir + "/mirror.sh", "--toggle"]
        onExited: if (!phoneMirrorProc.running) phoneMirrorProc.running = true
    }

    Process {
        id: phoneMirrorProc
        command: [root.wbDir + "/phone_mirror.sh"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const rawM = String(text || "").trim();
                if (rawM !== "") {
                    root.phoneMirrorText = root.parseJsonText(rawM);
                    root.phoneMirrorTooltip = root.parseJsonTooltip(rawM);
                }
            }
        }
    }

    // Event-driven Wi-Fi & VPN state via kernel netlink (ip monitor link) — 0 idle polling
    Timer {
        id: netMonRestartTimer
        interval: 3000
        repeat: false
        onTriggered: netMonitor.running = true
    }

    Timer {
        id: netVpnRefreshDebounce
        interval: 500
        repeat: false
        onTriggered: if (!netVpnRefreshProc.running) netVpnRefreshProc.running = true
    }

    Process {
        id: netVpnRefreshProc
        command: [
            "sh", "-c",
            "netup=0; for wf in /sys/class/net/wl*/operstate; do [ -r \"$wf\" ] && [ \"$(cat \"$wf\")\" = \"up\" ] && { netup=1; break; }; done; " +
            "if [ \"$netup\" = \"1\" ]; then echo 'neticon 󰤨'; else echo 'neticon 󰤭'; fi; " +
            "v=$(\"$HOME/.config/quickshell/quickbar/scripts/vpn.sh\" 2>/dev/null); echo \"vpn $v\""
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const lines = String(text || "").trim().split(/\r?\n/);
                for (let i = 0; i < lines.length; i++) {
                    const line = lines[i].trim();
                    if (line.indexOf("neticon ") === 0)
                        root.netIcon = line.slice(8).trim();
                    else if (line.indexOf("vpn ") === 0)
                        root.vpnText = line.slice(4).trim();
                }
            }
        }
    }

    Process {
        id: netMonitor
        running: true
        command: ["ip", "monitor", "link"]
        onExited: netMonRestartTimer.restart()
        stdout: SplitParser {
            splitMarker: "\n"
            onRead: function(line) {
                const s = String(line || "");
                if (s !== "") netVpnRefreshDebounce.restart();
            }
        }
    }

    // Event-driven camera privacy indicator via inotifywait on /dev/video* — 0 idle /proc scans
    Timer {
        id: camMonRestartTimer
        interval: 5000
        repeat: false
        onTriggered: camMonitor.running = true
    }

    Timer {
        id: camCheckDebounce
        interval: 150
        repeat: false
        onTriggered: if (!camCheckProc.running) camCheckProc.running = true
    }

    Process {
        id: camCheckProc
        command: ["sh", "-c", "ls /dev/video* >/dev/null 2>&1 && fuser /dev/video* >/dev/null 2>&1 && echo 1 || echo 0"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                if (!root.privacyPreview)
                    root.camActive = String(text || "").trim() === "1";
            }
        }
    }

    Process {
        id: camMonitor
        running: true
        command: ["sh", "-c", "ls /dev/video* >/dev/null 2>&1 || exit 0; exec inotifywait -m -q -e open,close /dev/video*"]
        onExited: camMonRestartTimer.restart()
        stdout: SplitParser {
            splitMarker: "\n"
            onRead: function(line) {
                if (String(line || "").trim() !== "") camCheckDebounce.restart();
            }
        }
    }

    Process {
        id: inputPrivacyProc
        command: ["sh", "-c",
            "inp=0; for pid in $(fuser /dev/input/event* 2>/dev/null | tr ' ' '\\n' | sort -u); do " +
            "comm=$(cat \"/proc/$pid/comm\" 2>/dev/null); " +
            "exe=$(readlink -f \"/proc/$pid/exe\" 2>/dev/null); " +
            "case \"$comm:$exe\" in " +
            "  :|Hyprland:/usr/bin/Hyprland|sway:/usr/bin/sway|niri:/usr/bin/niri|Xwayland:/usr/bin/Xwayland|seatd:/usr/bin/seatd|systemd-logind:/usr/lib/systemd/systemd-logind|systemd-logind:) ;; " +
            "  *) inp=1; break ;; " +
            "esac; " +
            "done; echo \"$inp\""
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                if (!root.privacyPreview)
                    root.inputActive = String(text || "").trim() === "1";
            }
        }
    }

    Process {
        id: phoneStorageOpenProc
        command: [root.wbDir + "/phone_storage.sh", "--open"]
        onExited: if (!phoneStorageProc.running) phoneStorageProc.running = true
    }

    Process {
        id: phoneStorageUnmountProc
        command: [root.wbDir + "/phone_storage.sh", "--unmount"]
        onExited: if (!phoneStorageProc.running) phoneStorageProc.running = true
    }

    // Unified event-driven KDE Connect listener (telephony, battery, sftp, reachability)
    // 0 polling timers, 0% idle CPU, instant updates (< 5ms)
    Timer {
        id: telephonyMonRestartTimer
        interval: 3000
        repeat: false
        onTriggered: kdeconnectMonitor.running = true
    }

    Timer {
        id: phoneBatRefreshDebounce
        interval: 300
        repeat: false
        onTriggered: if (!phoneBatProc.running) phoneBatProc.running = true
    }

    Timer {
        id: phoneStorageRefreshDebounce
        interval: 300
        repeat: false
        onTriggered: if (!phoneStorageProc.running) phoneStorageProc.running = true
    }

    Timer {
        id: phoneMirrorRefreshDebounce
        interval: 500
        repeat: false
        onTriggered: if (!phoneMirrorProc.running) phoneMirrorProc.running = true
    }

    Process {
        id: kdeconnectHealProc
        command: [Quickshell.env("HOME") + "/.local/bin/kdeconnect-heal.sh"]
    }

    Timer {
        id: kdeconnectHealDebounce
        interval: 1500
        repeat: false
        onTriggered: {
            root._lastKdeHealMs = Date.now();
            if (!kdeconnectHealProc.running) kdeconnectHealProc.running = true;
        }
    }

    Timer {
        id: telephonyClearTimer
        interval: 45000
        repeat: false
        onTriggered: {
            if (root.phoneCallState === "ringing") {
                root.phoneCallActive = false;
                root.phoneCallState = "";
                root.phoneCallCaller = "";
            }
        }
    }

    function handleTelephonyEvent(ev, number, contactName) {
        const e = String(ev || "").toLowerCase();
        const caller = String(contactName || "").trim() || String(number || "").trim() || "Incoming Call";
        if (e === "ringing") {
            root.phoneCallActive = true;
            root.phoneCallState = "ringing";
            root.phoneCallCaller = caller;
            telephonyClearTimer.restart();
            if (root.plasmaEventsReady) root.firePlasma("critical", "phone", 1.25);
        } else if (e === "talking") {
            root.phoneCallActive = true;
            root.phoneCallState = "talking";
            root.phoneCallCaller = caller;
            telephonyClearTimer.stop();
        } else {
            root.phoneCallActive = false;
            root.phoneCallState = "";
            root.phoneCallCaller = "";
            telephonyClearTimer.stop();
        }
    }

    Process {
        id: kdeconnectMonitor
        running: true
        command: [
            "dbus-monitor", "--session",
            "type='signal',interface='org.kde.kdeconnect.device.telephony',member='callReceived'",
            "type='signal',interface='org.kde.kdeconnect.device.battery',member='refreshed'",
            "type='signal',interface='org.kde.kdeconnect.device.sftp',member='mounted'",
            "type='signal',interface='org.kde.kdeconnect.device.sftp',member='unmounted'",
            "type='signal',interface='org.kde.kdeconnect.daemon',member='deviceListChanged'",
            "type='signal',interface='org.kde.kdeconnect.daemon',member='deviceVisibilityChanged'",
            "type='signal',interface='org.kde.kdeconnect.device',member='reachableChanged'"
        ]
        onExited: telephonyMonRestartTimer.restart()
        stdout: SplitParser {
            splitMarker: "\n"
            onRead: function(line) {
                const s = String(line || "");
                if (s.indexOf("member=callReceived") !== -1) {
                    root._callParsing = true;
                    root._callParseArgs = [];
                    return;
                }
                if (s.indexOf("member=refreshed") !== -1 && s.indexOf("device.battery") !== -1) {
                    phoneBatRefreshDebounce.restart();
                    return;
                }
                if ((s.indexOf("member=mounted") !== -1 || s.indexOf("member=unmounted") !== -1) && s.indexOf("device.sftp") !== -1) {
                    phoneStorageRefreshDebounce.restart();
                    return;
                }
                if (s.indexOf("member=deviceListChanged") !== -1 || s.indexOf("member=deviceVisibilityChanged") !== -1 || s.indexOf("member=reachableChanged") !== -1) {
                    phoneBatRefreshDebounce.restart();
                    phoneStorageRefreshDebounce.restart();
                    phoneMirrorRefreshDebounce.restart();
                    kdeconnectHealDebounce.restart();
                    return;
                }
                if (!root._callParsing) return;
                const m = s.match(/^\s*string\s+"(.*)"\s*$/);
                if (m) {
                    const next = root._callParseArgs.slice();
                    next.push(m[1]);
                    root._callParseArgs = next;
                    if (next.length >= 3) {
                        root._callParsing = false;
                        root.handleTelephonyEvent(next[0], next[1], next[2]);
                    }
                } else if (s.indexOf("signal ") === 0) {
                    root._callParsing = false;
                }
            }
        }
    }

    function closePanel() {
        panelShown = false;
        closePanelTimer.restart();
    }

    function togglePanel(name, anchorItem) {
        if (activePanel === name && panelShown) {
            closePanel();
            return;
        }
        closePanelTimer.stop();
        if (isRightPanel(name)) {
            if (anchorItem) {
                const pt = anchorItem.mapToItem(null, 0, anchorItem.height / 2);
                rightPopupAnchorY = pt.y;
            }
        } else if (anchorItem) {
            const pt = anchorItem.mapToItem(null, anchorItem.width / 2, 0);
            popupAnchorX = pt.x;
        }
        activePanel = name;
        panelShown = true;
        if (name === "battery") batDetailProc.running = true;
        if (name === "network" || name === "traffic") netDetailProc.running = true;
        if (name === "weather") weatherProc.running = true;
        if (name === "phone") {
            if (!phoneBatProc.running) phoneBatProc.running = true;
            if (!phoneStorageProc.running) phoneStorageProc.running = true;
            if (!phoneMirrorProc.running) phoneMirrorProc.running = true;
        }
        if (name === "mirror") {
            if (!phoneMirrorProc.running) phoneMirrorProc.running = true;
        }
        if (name === "vpn") {
            if (!netVpnRefreshProc.running) netVpnRefreshProc.running = true;
        }
    }

    Timer {
        id: closePanelTimer
        interval: 1000
        repeat: false
        onTriggered: {
            if (!root.panelShown && !topMetaball.isVisible && !rightMetaball.isVisible) root.activePanel = "";
        }
    }

    IpcHandler {
        target: "quickbar"
        function openPanel(name: string) {
            if (name === "mpris") root.togglePanel("mpris", mprisPill);
            else if (name === "weather") root.togglePanel("weather", weatherPill);
            else if (name === "battery") root.togglePanel("battery", batItem);
            else if (name === "network") root.togglePanel("network", netItem);
            else if (name === "traffic") root.togglePanel("traffic", trafficItem);
            else if (name === "vpn") root.togglePanel("vpn", vpnItem);
            else if (name === "calendar") root.togglePanel("calendar", clockCol);
        }
        function closePanel() {
            root.closePanel();
        }
        function stats(show: bool) {
            root.statsPanelOpen = show;
        }
    }

    readonly property string batIcon: {
        if (acPlugged || batStatus === "Charging" || batStatus === "Full" || batStatus === "Plugged In") return "󰚥";
        const icons = ["󰁺", "󰁻", "󰁼", "󰁽", "󰁾", "󰁿", "󰂀", "󰂁", "󰂂", "󰁹"];
        const idx = Math.max(0, Math.min(9, Math.floor(batCap / 10)));
        return icons[idx];
    }

    function stripMarkup(s) {
        return String(s || "").replace(/<[^>]*>/g, "").trim();
    }

    function parseJsonText(raw) {
        try {
            const obj = JSON.parse(String(raw || "").trim());
            if (!obj || obj.class === "hidden") return "";
            return stripMarkup(obj.text || "");
        } catch (e) {
            return "";
        }
    }

    function parseJsonTooltip(raw) {
        try {
            const obj = JSON.parse(String(raw || "").trim());
            if (!obj) return "";
            return stripMarkup(obj.tooltip || obj.text || "");
        } catch (e) {
            return "";
        }
    }

    function runCmd(cmd) {
        actionProc.running = false;
        actionProc.command = ["sh", "-c", "setsid -f sh -c \"$1\" </dev/null >/dev/null 2>&1", "_", cmd];
        actionProc.running = true;
    }

    Process { id: actionProc }

    // Streaming: original network traffic (traffic.py)
    Process {
        id: trafficProc
        command: [root.wbDir + "/traffic.py"]
        running: true
        stdout: SplitParser {
            onRead: (line) => {
                const t = root.parseJsonText(line);
                if (t !== "") root.trafficText = t;
                const tip = root.parseJsonTooltip(line);
                if (tip !== "") root.trafficTooltip = tip;
            }
        }
    }

    // Streaming: cava visualizer (only runs while local music is playing and not on battery saver)
    Process {
        id: cavaProc
        command: [root.wbDir + "/cava.sh"]
        running: root.mprisText !== "" && !root.mprisIsRemote && !root.isBatterySaver
        stdout: SplitParser {
            onRead: (line) => {
                const s = String(line || "").trim();
                if (s !== "" && s !== root.cavaText)
                    root.cavaText = s;
            }
        }
    }

    // One-shot BPM lookup for remote phone playback (cached in ~/.cache/quickshell/bpm-cache.json)
    Process {
        id: bpmProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const val = parseInt(String(text || "").trim(), 10);
                root.remoteBpm = (!isNaN(val) && val >= 40 && val <= 240) ? val : 0;
            }
        }
    }

    Process {
        id: weatherProc
        command: [root.wbDir + "/weather.sh"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                root.weatherText = root.parseJsonText(text);
                root.weatherTooltip = root.parseJsonTooltip(text);
            }
        }
    }

    Process {
        id: phoneBatProc
        command: [root.wbDir + "/phone_battery.sh"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                root.phoneBatText = root.parseJsonText(text);
                root.phoneBatTooltip = root.parseJsonTooltip(text);
            }
        }
    }

    Process {
        id: phoneStorageProc
        command: [root.wbDir + "/phone_storage.sh", "status"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const raw = String(text || "").trim();
                root.phoneStorageText = root.parseJsonText(raw);
                root.phoneStorageTooltip = root.parseJsonTooltip(raw);
                try {
                    const obj = JSON.parse(raw);
                    root.phoneStorageMounted = !!(obj && obj.class === "mounted");
                } catch (e) {
                    root.phoneStorageMounted = false;
                }
            }
        }
    }

    Process {
        id: batDetailProc
        command: ["sh", "-c",
            "B=/sys/class/power_supply/BAT0; " +
            "cap=$(cat $B/capacity 2>/dev/null || echo 0); " +
            "st=$(cat $B/status 2>/dev/null || echo Unknown); " +
            "cur=$(cat $B/current_now 2>/dev/null || echo 0); " +
            "volt=$(cat $B/voltage_now 2>/dev/null || echo 0); " +
            "cf=$(cat $B/charge_full 2>/dev/null || cat $B/energy_full 2>/dev/null || echo 0); " +
            "cfd=$(cat $B/charge_full_design 2>/dev/null || cat $B/energy_full_design 2>/dev/null || echo 0); " +
            "cn=$(cat $B/charge_now 2>/dev/null || cat $B/energy_now 2>/dev/null || echo 0); " +
            "cyc=$(cat $B/cycle_count 2>/dev/null || echo '—'); " +
            "w=$(awk -v c=$cur -v v=$volt 'BEGIN{printf \"%.2f W\", (c*v)/1e12}'); " +
            "vw=$(awk -v v=$volt 'BEGIN{printf \"%.2f V\", v/1e6}'); " +
            "hp=$(awk -v f=$cf -v d=$cfd 'BEGIN{if(d>0) printf \"%.1f%%\", (f/d)*100; else print \"—\"}'); " +
            "est='—'; " +
            "if [ \"$cur\" -gt 10000 ]; then " +
            "  if [ \"$st\" = Discharging ]; then est=$(awk -v n=$cn -v c=$cur 'BEGIN{h=n/c; printf \"%dh %dm left\", int(h), int((h-int(h))*60)}'); " +
            "  elif [ \"$st\" = Charging ]; then est=$(awk -v f=$cf -v n=$cn -v c=$cur 'BEGIN{h=(f-n)/c; if(h<0)h=0; printf \"%dh %dm to full\", int(h), int((h-int(h))*60)}'); fi; " +
            "fi; " +
            "printf '%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n' \"$cap\" \"$st\" \"$w\" \"$hp\" \"$cyc\" \"$vw\" \"$est\""
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const l = text.trim().split("\n");
                if (l.length >= 7) {
                    root.batWatts = l[2].trim();
                    root.batHealth = l[3].trim();
                    root.batCycles = l[4].trim();
                    root.batVoltage = l[5].trim();
                    root.batTimeEst = l[6].trim();
                }
            }
        }
    }

    Process {
        id: netDetailProc
        command: ["sh", "-c",
            "iface=$(ip route 2>/dev/null | awk '/default/{print $5; exit}'); " +
            "ip=$(ip -4 addr show dev \"$iface\" 2>/dev/null | awk '/inet /{print $2; exit}' | cut -d/ -f1); " +
            "ssid=$(nmcli -t -f active,ssid dev wifi 2>/dev/null | awk -F: '$1==\"yes\"{print $2; exit}'); " +
            "sig=$(nmcli -t -f active,signal dev wifi 2>/dev/null | awk -F: '$1==\"yes\"{print $2\"%\"; exit}'); " +
            "printf '%s\\n%s\\n%s\\n%s\\n' \"${iface:-—}\" \"${ip:-—}\" \"${ssid:-Disconnected}\" \"${sig:-—}\""
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const l = text.trim().split("\n");
                if (l.length >= 4) {
                    root.netIface = l[0].trim();
                    root.netIp = l[1].trim();
                    root.netSsid = l[2].trim();
                    root.netSignal = l[3].trim();
                }
            }
        }
    }

    // Single coalesced master timer (10s idle / 3s when stats card open)
    // Phone battery/storage/mirror/call are 100% event-driven via kdeconnectMonitor (only queried once at t === 0)
    Timer {
        interval: root.statsPanelOpen ? 3000 : 10000
        repeat: true
        running: true
        triggeredOnStart: true
        onTriggered: {
            const t = root.masterTick;
            root.masterTick = t + 1;
            if (!masterProc.running) masterProc.running = true;
            if (root.activePanel === "battery" && !batDetailProc.running) batDetailProc.running = true;
            if (t === 0) {
                if (!phoneBatProc.running) phoneBatProc.running = true;
                if (!phoneStorageProc.running) phoneStorageProc.running = true;
                if (!phoneMirrorProc.running) phoneMirrorProc.running = true;
                if (!netVpnRefreshProc.running) netVpnRefreshProc.running = true;
                if (!camCheckProc.running) camCheckProc.running = true;
            }
            if (t % 3 === 0 && !root.privacyPreview && !camCheckProc.running) camCheckProc.running = true;
            if (t % 2 === 0 && !root.privacyPreview && !inputPrivacyProc.running) inputPrivacyProc.running = true;
            if ((t % 60 === 0 || (root.weatherText === "" && t % 6 === 0)) && !weatherProc.running)
                weatherProc.running = true;
            const nowMs = Date.now();
            if (nowMs - root._lastKdeHealMs >= 10000 && !kdeconnectHealProc.running) {
                root._lastKdeHealMs = nowMs;
                kdeconnectHealProc.running = true;
            }
        }
    }

    // ── Single unified seamless frame background (1 blur surface, 0 seams!) ──
    PanelWindow {
        id: frameBgWin
        visible: true
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"
        mask: Region {}

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

        MetaballBridge {
            id: notifMetaball
            anchors.fill: parent
            edge: 1
            attached: true
            renderShader: false
            filletRadius: 24
            gap: 0
            open: root.notifExpanded
            targetWidth: 316
            targetHeight: Math.max(100, frameBgWin.height - 42)
            targetCenter: frameBgWin.height * 0.5
            anchorPos: frameBgWin.height * 0.5
            anchorHalfWidth: 42
            cardRadius: 20
        }

        MetaballBridge {
            id: islandFrameBridge
            anchors.fill: parent
            edge: 0
            attached: true
            renderShader: false
            filletRadius: 24
            gap: 0
            open: root.islandOpen
            targetWidth: root.islandTargetW + 16
            targetHeight: Math.max(20, root.islandTopOffset + root.islandTargetH + 8 - 32)
            targetCenter: root.islandTargetCX
            anchorPos: root.islandTargetCX
            anchorHalfWidth: 42
            cardRadius: 20
        }

        MetaballBridge {
            id: todoFrameBridge
            anchors.fill: parent
            edge: 0
            attached: true
            renderShader: false
            filletRadius: 24
            gap: 0
            open: root.journalOpen || root.todoOpen
            targetWidth: (root.journalOpen ? root.journalTargetW : root.todoTargetW) + 16
            targetHeight: Math.max(20, (root.journalOpen ? (root.journalTopOffset + root.journalTargetH) : (root.todoTopOffset + root.todoTargetH)) + 8 - 32)
            targetCenter: frameBgWin.width * 0.5
            anchorPos: frameBgWin.width * 0.5
            anchorHalfWidth: 52
            cardRadius: 20
        }

        ShaderEffect {
            anchors.fill: parent
            property real time: audioWave.clock
            property real intensity: audioWave.curIntensity
            property real bass: audioWave.curBass
            property real mid: audioWave.curMid
            property real treble: audioWave.curTreble
            property real energy: audioWave.curEnergy
            property real beat: audioWave.curBeat
            property real fillAlpha: root.cPillBg.a
            property vector2d itemSize: Qt.vector2d(Math.max(1, width), Math.max(1, height))
            property vector4d innerFrame: {
                const sideW = 32.0;
                const topH = 32.0;
                const botH = 10.0;
                const halfW = Math.max(1, (width - 2.0 * sideW) * 0.5);
                const halfH = Math.max(1, (height - topH - botH) * 0.5);
                return Qt.vector4d(sideW + halfW, topH + halfH, halfW, halfH);
            }
            property vector4d frameParams: Qt.vector4d(16.0, 32.0, 10.0, 32.0)
            property vector3d fillRgb: Qt.vector3d(root.cPillBg.r, root.cPillBg.g, root.cPillBg.b)
            property vector4d panelRect: {
                const winW = Math.max(1, width);
                const winH = Math.max(1, height);
                if (topMetaball.isVisible && (root.activePanel === "" || !root.isRightPanel(root.activePanel))) {
                    let left = topMetaball.cardCX - topMetaball.drawW * 0.5;
                    let right = topMetaball.cardCX + topMetaball.drawW * 0.5;
                    const top = 32.0 + topMetaball.cardCY - topMetaball.drawH * 0.5;
                    const bot = 32.0 + topMetaball.cardCY + topMetaball.drawH * 0.5;
                    if (left <= 34.0) left = 0.0;
                    if (right >= winW - 34.0) right = winW;
                    const hw = Math.max(0.5, (right - left) * 0.5);
                    const hh = Math.max(0.5, (bot - top) * 0.5);
                    return Qt.vector4d(left + hw, top + hh, hw, hh);
                }
                if (rightMetaball.isVisible && root.isRightPanel(root.activePanel)) {
                    const left = rightMetaball.cardCX - rightMetaball.drawW * 0.5;
                    const right = rightMetaball.cardCX + rightMetaball.drawW * 0.5;
                    let top = rightMetaball.cardCY - rightMetaball.drawH * 0.5;
                    let bot = rightMetaball.cardCY + rightMetaball.drawH * 0.5;
                    if (top <= 34.0) top = 0.0;
                    if (bot >= winH - 12.0) bot = winH;
                    const hw = Math.max(0.5, (right - left) * 0.5);
                    const hh = Math.max(0.5, (bot - top) * 0.5);
                    return Qt.vector4d(left + hw, top + hh, hw, hh);
                }
                return Qt.vector4d(0, 0, 0, 0);
            }
            property vector4d panelParams: {
                if (topMetaball.isVisible && (root.activePanel === "" || !root.isRightPanel(root.activePanel))) {
                    return Qt.vector4d(topMetaball.dynamicRadius, Math.max(10.0, topMetaball.curFillet * 1.15), 1.0, 0.0);
                }
                if (rightMetaball.isVisible && root.isRightPanel(root.activePanel)) {
                    return Qt.vector4d(rightMetaball.dynamicRadius, Math.max(10.0, rightMetaball.curFillet * 1.15), 1.0, 0.0);
                }
                return Qt.vector4d(20.0, 0.0, 0.0, 0.0);
            }
            property vector4d statsRect: {
                if (statsMetaball.isVisible) {
                    const statsWinY = (frameBgWin.height - statsPopup.height) * 0.5;
                    return Qt.vector4d(
                        32.0 + statsMetaball.cardCX,
                        statsWinY + statsMetaball.cardCY,
                        statsMetaball.drawW * 0.5,
                        statsMetaball.drawH * 0.5
                    );
                }
                return Qt.vector4d(0, 0, 0, 0);
            }
            property vector4d statsParams: statsMetaball.isVisible
                ? Qt.vector4d(statsMetaball.dynamicRadius, Math.max(10.0, statsMetaball.curFillet * 1.15), 1.0, 0.0)
                : Qt.vector4d(20.0, 0.0, 0.0, 0.0)
            property vector4d vaultRect: {
                if (eventHorizon.panelBridgeVisible) {
                    const winH = Math.max(1, height);
                    const vaultWinY = winH - 10.0 - eventHorizon.panelWinHeight;
                    let left = 32.0 + eventHorizon.panelBridgeCX - eventHorizon.panelBridgeW * 0.5;
                    const right = 32.0 + eventHorizon.panelBridgeCX + eventHorizon.panelBridgeW * 0.5;
                    const top = vaultWinY + eventHorizon.panelBridgeCY - eventHorizon.panelBridgeH * 0.5;
                    let bot = vaultWinY + eventHorizon.panelBridgeCY + eventHorizon.panelBridgeH * 0.5;
                    if (left <= 34.0) left = 0.0;
                    if (bot >= winH - 12.0) bot = winH;
                    const hw = Math.max(0.5, (right - left) * 0.5);
                    const hh = Math.max(0.5, (bot - top) * 0.5);
                    return Qt.vector4d(left + hw, top + hh, hw, hh);
                }
                return Qt.vector4d(0, 0, 0, 0);
            }
            property vector4d vaultParams: eventHorizon.panelBridgeVisible
                ? Qt.vector4d(eventHorizon.panelBridgeR, Math.max(10.0, eventHorizon.panelBridgeFillet * 1.15), 1.0, 0.0)
                : Qt.vector4d(20.0, 0.0, 0.0, 0.0)
            property vector4d notifRect: {
                if (notifMetaball.isVisible) {
                    const winH = Math.max(1, height);
                    const depth = Math.max(0.0, notifMetaball.attachedDepth);
                    const right = 32.0 + depth + 8.0 * notifMetaball.pClamped;
                    const left = 0.0;
                    const top = 0.0;
                    const bot = winH;
                    const hw = Math.max(0.5, (right - left) * 0.5);
                    const hh = Math.max(0.5, (bot - top) * 0.5);
                    return Qt.vector4d(left + hw, top + hh, hw, hh);
                }
                return Qt.vector4d(0, 0, 0, 0);
            }
            property vector4d notifParams: notifMetaball.isVisible
                ? Qt.vector4d(0.0, Math.max(10.0, notifMetaball.curFillet * 1.15), 1.0, 0.0)
                : Qt.vector4d(20.0, 0.0, 0.0, 0.0)
            property vector4d islandRect: {
                if (islandFrameBridge.isVisible) {
                    const left = islandFrameBridge.cardCX - islandFrameBridge.drawW * 0.5;
                    const right = islandFrameBridge.cardCX + islandFrameBridge.drawW * 0.5;
                    const top = 0.0;
                    const bot = 32.0 + Math.max(0.0, islandFrameBridge.attachedDepth);
                    const hw = Math.max(0.5, (right - left) * 0.5);
                    const hh = Math.max(0.5, (bot - top) * 0.5);
                    return Qt.vector4d(left + hw, top + hh, hw, hh);
                }
                return Qt.vector4d(0, 0, 0, 0);
            }
            property vector4d islandParams: islandFrameBridge.isVisible
                ? Qt.vector4d(20.0, Math.max(18.0, islandFrameBridge.curFillet * 1.15), 1.0, 0.0)
                : Qt.vector4d(20.0, 0.0, 0.0, 0.0)
            property vector4d todoRect: {
                if (todoFrameBridge.isVisible) {
                    const left = todoFrameBridge.cardCX - todoFrameBridge.drawW * 0.5;
                    const right = todoFrameBridge.cardCX + todoFrameBridge.drawW * 0.5;
                    const top = 0.0;
                    const bot = 32.0 + Math.max(0.0, todoFrameBridge.attachedDepth);
                    const hw = Math.max(0.5, (right - left) * 0.5);
                    const hh = Math.max(0.5, (bot - top) * 0.5);
                    return Qt.vector4d(left + hw, top + hh, hw, hh);
                }
                return Qt.vector4d(0, 0, 0, 0);
            }
            property vector4d todoParams: todoFrameBridge.isVisible
                ? Qt.vector4d(20.0, Math.max(18.0, todoFrameBridge.curFillet * 1.15), 1.0, 0.0)
                : Qt.vector4d(20.0, 0.0, 0.0, 0.0)
            fragmentShader: Qt.resolvedUrl("shaders/audio_wave_border.frag.qsb")
        }
    }

    PanelWindow {
        id: bar
        anchors {
            top: true
            left: true
            right: true
        }
        implicitHeight: 32
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar-ui"
        WlrLayershell.exclusiveZone: 32

        // Only sampled while the resources card is open (0% idle CPU / 0 wakeups when closed)
        FrameAnimation {
            id: fpsSampler
            running: root.statsPanelOpen
            onRunningChanged: {
                root._fpsFrameCount = 0;
                root._fpsElapsed = 0;
                if (running && bar.screen && bar.screen.refreshRate > 0)
                    root.displayRefreshHz = bar.screen.refreshRate;
            }
            onTriggered: {
                const dt = Math.max(0.0, Math.min(0.25, frameTime));
                root._fpsFrameCount += 1;
                root._fpsElapsed += dt;
                if (root._fpsElapsed >= 0.5) {
                    root.currentFps = Math.round(root._fpsFrameCount / root._fpsElapsed);
                    root._fpsFrameCount = 0;
                    root._fpsElapsed = 0;
                }
            }
        }

        // Transparent icon container (background + corners live in unified frameBgWin)
        Item {
            anchors.fill: parent
        }

        // Left items directly inside topBar (flush to left edge, never behind bar)
        Row {
            id: topLeftRow
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14

            // MPRIS
            Item {
                id: mprisPill
                visible: root.mprisText !== ""
                height: 24
                width: mprisLabel.implicitWidth

                Text {
                    id: mprisLabel
                    anchors.centerIn: parent
                    text: "󰎆 " + root.mprisText
                    color: root.activePanel === "mpris" ? root.cAccent : root.cText
                    font.pixelSize: root.barTextSize
                    font.weight: Font.DemiBold
                    font.family: root.barFont
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) root.runCmd("playerctl play-pause");
                        else root.togglePanel("mpris", mprisPill);
                    }
                }
            }

            // Weather (hidden when music is playing)
            Item {
                id: weatherPill
                visible: root.weatherText !== "" && root.mprisText === ""
                height: 24
                width: weatherLabel.implicitWidth

                Text {
                    id: weatherLabel
                    anchors.centerIn: parent
                    text: root.weatherText
                    color: root.activePanel === "weather" ? root.cAccent : root.cText
                    font.pixelSize: root.barTextSize
                    font.weight: Font.DemiBold
                    font.family: root.barFont
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.togglePanel("weather", weatherPill)
                }
            }
        }

        // Right items directly on the stripe (no pills)
        Row {
            id: rightRow
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12

                // Traffic
                Text {
                    id: trafficItem
                    visible: root.trafficText !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.trafficText
                    color: root.activePanel === "traffic" ? root.cAccent : root.cText
                    font.pixelSize: root.barTextSize
                    font.weight: Font.DemiBold
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("traffic", trafficItem)
                    }
                }

                // VPN
                Text {
                    id: vpnItem
                    visible: root.vpnText !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.vpnText
                    color: root.cAccent
                    font.pixelSize: root.barTextSize
                    font.weight: Font.Bold
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("vpn", vpnItem)
                    }
                }

                // Network
                Text {
                    id: netItem
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.netIcon
                    color: root.activePanel === "network" ? root.cAccent : root.cText
                    font.pixelSize: root.barIconSize
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("network", netItem)
                    }
                }

                // Battery
                Text {
                    id: batItem
                    readonly property bool isDischarging: !root.acPlugged || root.batteryPowerStatus === "Discharging"
                    readonly property bool isWarning: isDischarging && root.batCap <= 30 && root.batCap > 15
                    readonly property bool isCritical: isDischarging && root.batCap <= 15
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.batIcon + " " + root.batCap + "%"
                    color: {
                        if (isCritical) return "#f38ba8";
                        if (isWarning) return "#f9e2af";
                        return root.activePanel === "battery" ? root.cAccent : root.cText;
                    }
                    font.pixelSize: root.barTextSize
                    font.weight: Font.DemiBold
                    font.family: root.barFont

                    SequentialAnimation on opacity {
                        running: batItem.isCritical
                        loops: Animation.Infinite
                        onRunningChanged: if (!running) batItem.opacity = 1.0
                        PropertyAction { target: batItem; property: "opacity"; value: 1.0 }
                        PauseAnimation { duration: 500 }
                        PropertyAction { target: batItem; property: "opacity"; value: 0.0 }
                        PauseAnimation { duration: 500 }
                    }

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("battery", batItem)
                    }
                }
            }
        }

    // ── Click-to-open detail panel overlay (SDF liquid mercury metaball morph) ──
    PanelWindow {
        id: popupWin
        visible: (root.activePanel !== "" && !root.isRightPanel(root.activePanel)) || topMetaball.isVisible
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        margins {
            top: 32
        }
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:quickbar-popup"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: (root.activePanel === "weather" && weatherPopupCard.settingsOpen) ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

        readonly property real activeCardWidth: {
            if (root.activePanel === "mpris") return musicPopupCard.width;
            if (root.activePanel === "weather") return weatherPopupCard.width;
            if (root.activePanel === "battery") return batteryPopupCard.width;
            return panelCard.cardWidth;
        }
        readonly property real activeCardHeight: {
            if (root.activePanel === "mpris") return musicPopupCard.height;
            if (root.activePanel === "weather") return weatherPopupCard.height;
            if (root.activePanel === "battery") return batteryPopupCard.height;
            return panelCard.implicitHeight;
        }
        readonly property real activeCardX: {
            const winW = popupWin.width > 100 ? popupWin.width : bar.width;
            const leftEdge = 32;
            const rightEdge = Math.max(leftEdge, winW - 32);
            const rawX = root.popupAnchorX - activeCardWidth / 2;
            let x = Math.max(leftEdge, Math.min(rightEdge - activeCardWidth, rawX));
            // Merge cleanly with side rails when near a corner (no sliver gap!)
            if (x - leftEdge < 48) x = leftEdge;
            if (rightEdge - (x + activeCardWidth) < 48) x = rightEdge - activeCardWidth;
            return x;
        }

        // Click anywhere outside the card to collapse it
        MouseArea {
            anchors.fill: parent
            onClicked: root.closePanel()
        }

        // Spring controller driving frameBgWin's unified expanded bar surface
        MetaballBridge {
            id: topMetaball
            anchors.fill: parent
            edge: 0
            attached: true
            renderShader: false
            filletRadius: 24
            gap: 0
            open: root.panelShown && root.activePanel !== "" && !root.isRightPanel(root.activePanel)
            targetWidth: popupWin.activeCardWidth
            targetHeight: popupWin.activeCardHeight
            targetCenter: popupWin.activeCardX + popupWin.activeCardWidth / 2
            anchorPos: Math.max(
                popupWin.activeCardX + 36,
                Math.min(popupWin.activeCardX + popupWin.activeCardWidth - 36, root.popupAnchorX)
            )
            anchorHalfWidth: 38
            cardRadius: 20
            fillColor: root.cPillBg
            borderColor: "transparent"
            accentColor: root.cAccent
            onIsVisibleChanged: {
                if (!isVisible && !root.panelShown && !rightMetaball.isVisible) {
                    closePanelTimer.stop();
                    root.activePanel = "";
                }
            }
        }

        // Serpantinum-style Music + Equalizer popup when clicking song name
        MusicPopup {
            id: musicPopupCard
            visible: root.activePanel === "mpris"
            active: root.activePanel === "mpris" && root.panelShown
            externalSurface: true
            barFont: root.barFont
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the popup so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: {}
            }
        }

        // Serpantinum-style Orbital Weather + Clock popup when clicking weather module
        WeatherPopup {
            id: weatherPopupCard
            visible: root.activePanel === "weather"
            active: root.activePanel === "weather" && root.panelShown
            externalSurface: true
            barFont: root.barFont
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the popup so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: {}
            }
        }

        // Energy Station battery popup when clicking battery module
        BatteryPopup {
            id: batteryPopupCard
            visible: root.activePanel === "battery"
            active: root.activePanel === "battery" && root.panelShown
            externalSurface: true
            barFont: root.barFont
            systemWatts: root.systemWatts
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the popup so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: {}
            }
        }

        Rectangle {
            id: panelCard
            visible: root.activePanel !== "" && !root.isRightPanel(root.activePanel) && root.activePanel !== "mpris" && root.activePanel !== "weather" && root.activePanel !== "battery"
            readonly property real cardWidth: 280
            width: cardWidth
            implicitHeight: panelCol.implicitHeight + 28
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            radius: 18
            color: "transparent"
            border.width: 0
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the card so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            ColumnLayout {
                id: panelCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 14
                spacing: 8

                // Header (no × button — click outside or re-click item to close)
                Text {
                    Layout.fillWidth: true
                    text: {
                        const map = {
                            "mpris": "Now Playing",
                            "weather": "Weather",
                            "traffic": "Network Traffic",
                            "vpn": "VPN",
                            "network": "Network",
                            "battery": "Battery",
                            "phone": "Phone",
                            "earbuds": "Earbuds",
                            "mirror": "Phone Mirror"
                        };
                        return map[root.activePanel] || "";
                    }
                    color: root.cAccent
                    font.pixelSize: 13
                    font.weight: Font.Bold
                    font.family: root.barFont
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: "#1effffff" }

                // Battery details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    visible: root.activePanel === "battery"

                    Text { text: root.batIcon + "  " + root.batCap + "%  •  " + root.batStatus; color: root.cAccent; font.pixelSize: 15; font.weight: Font.Bold; font.family: root.barFont }
                    Rectangle {
                        Layout.fillWidth: true; height: 5; radius: 3; color: "#22ffffff"
                        Rectangle { width: parent.width * Math.max(0, Math.min(1, root.batCap / 100)); height: parent.height; radius: 3; color: root.cAccent }
                    }
                    RowLayout { Layout.fillWidth: true; Text { text: "Power draw"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: (root.acPlugged && (root.batteryPowerStatus === "Not charging" || root.batteryPowerStatus === "Full") && root.systemWatts >= 0) ? (root.systemWatts.toFixed(2) + " W") : root.batWatts; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Estimate"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batTimeEst; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Health"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batHealth; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Cycles"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batCycles; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Voltage"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batVoltage; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                }

                // Weather details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: root.activePanel === "weather"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.weatherText || "Unavailable"; color: root.cAccent; font.pixelSize: 13; font.weight: Font.DemiBold; font.family: root.barFont }
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: root.weatherTooltip !== ""; text: root.weatherTooltip; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont }
                }

                // MPRIS details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "mpris"
                    Text { Layout.fillWidth: true; elide: Text.ElideRight; text: root.mprisText || "Nothing playing"; color: root.cAccent; font.pixelSize: 13; font.weight: Font.Bold; font.family: root.barFont }
                    Text { Layout.fillWidth: true; elide: Text.ElideRight; visible: root.mprisArtist !== ""; text: root.mprisArtist; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont }
                    Text { Layout.fillWidth: true; elide: Text.ElideRight; visible: root.mprisAlbum !== ""; text: root.mprisAlbum; color: "#77e6eaf2"; font.pixelSize: 10; font.family: root.barFont }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Repeater {
                            model: [
                                { icon: "󰒮", cmd: "playerctl previous" },
                                { icon: root.mprisStatus === "Playing" ? "󰏤" : "󰐊", cmd: "playerctl play-pause" },
                                { icon: "󰒭", cmd: "playerctl next" }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true; height: 32; radius: 10
                                color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                                Text { anchors.centerIn: parent; text: modelData.icon; color: root.cAccent; font.pixelSize: 15; font.family: root.barFont }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.runCmd(modelData.cmd) }
                            }
                        }
                    }
                }

                // Traffic details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: root.activePanel === "traffic"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.trafficText || "—"; color: root.cAccent; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: root.barFont }
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: root.trafficTooltip !== ""; text: root.trafficTooltip; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont }
                }

                // Network details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    visible: root.activePanel === "network"
                    RowLayout { Layout.fillWidth: true; Text { text: "SSID"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netSsid; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Signal"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netSignal; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "IP"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netIp; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Interface"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netIface; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    Rectangle {
                        Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                        Text { anchors.centerIn: parent; text: "Open Network Editor"; color: root.cAccent; font.pixelSize: 11; font.family: root.barFont }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("nm-connection-editor"); root.closePanel(); } }
                    }
                }

                // VPN details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "vpn"
                    Text { text: root.vpnText !== "" ? ("Connected: " + root.vpnText) : "Disconnected"; color: root.cAccent; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: root.barFont }
                    Rectangle {
                        Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                        Text { anchors.centerIn: parent; text: "Toggle VPN"; color: root.cAccent; font.pixelSize: 11; font.family: root.barFont }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("$HOME/.config/hypr/scripts/vpn.sh"); root.closePanel(); } }
                    }
                }
            }
        }
    }

    // ── Right-rail detail panel overlay (SDF liquid mercury metaball oozing left from rightRail) ──
    PanelWindow {
        id: rightPopupWin
        visible: root.isRightPanel(root.activePanel) || rightMetaball.isVisible
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        margins {
            right: 32
        }
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:quickbar-right-popup"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: (root.activePanel === "calendar" && calendarPopupCard.needsKeyboard) ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None

        readonly property real activeCardWidth: root.activePanel === "calendar" ? calendarPopupCard.width : rightPanelCard.cardWidth
        readonly property real activeCardHeight: root.activePanel === "calendar" ? calendarPopupCard.height : rightPanelCard.implicitHeight
        readonly property real activeCardCenterY: {
            const winH = rightPopupWin.height > 100 ? rightPopupWin.height : rightRail.height;
            const topEdge = 32;
            const botEdge = Math.max(topEdge + activeCardHeight, winH - 10);
            const minCY = topEdge + activeCardHeight / 2;
            const maxCY = botEdge - activeCardHeight / 2;
            let cy = Math.max(minCY, Math.min(maxCY, root.rightPopupAnchorY));
            // Merge cleanly with top/bottom rails when near a corner (no sliver gap!)
            if (cy - minCY < 48) cy = minCY;
            if (maxCY - cy < 48) cy = maxCY;
            return cy;
        }

        // Click anywhere outside the card to collapse it
        MouseArea {
            anchors.fill: parent
            onClicked: root.closePanel()
        }

        // Spring controller driving frameBgWin's unified expanded bar surface
        MetaballBridge {
            id: rightMetaball
            anchors.fill: parent
            edge: 2
            attached: true
            renderShader: false
            filletRadius: 24
            gap: 0
            open: root.panelShown && root.isRightPanel(root.activePanel)
            targetWidth: rightPopupWin.activeCardWidth
            targetHeight: rightPopupWin.activeCardHeight
            targetCenter: rightPopupWin.activeCardCenterY
            anchorPos: {
                const top = rightPopupWin.activeCardCenterY - rightPopupWin.activeCardHeight / 2;
                const bot = rightPopupWin.activeCardCenterY + rightPopupWin.activeCardHeight / 2;
                return Math.max(top + 28, Math.min(bot - 28, root.rightPopupAnchorY));
            }
            anchorHalfWidth: 34
            cardRadius: 20
            fillColor: root.cPillBg
            borderColor: "transparent"
            accentColor: root.cAccent
            onIsVisibleChanged: {
                if (!isVisible && !root.panelShown && !topMetaball.isVisible) {
                    closePanelTimer.stop();
                    root.activePanel = "";
                }
            }
        }

        // Calendar popup oozing leftward from the right rail clock module
        CalendarPopup {
            id: calendarPopupCard
            visible: root.activePanel === "calendar"
            active: root.activePanel === "calendar" && root.panelShown
            externalSurface: true
            barFont: root.barFont
            x: rightMetaball.contentX + rightMetaball.contentOffsetX
            y: rightMetaball.contentY
            transformOrigin: Item.Right
            scale: rightMetaball.contentScale
            opacity: rightMetaball.contentOpacity

            // Absorb clicks inside the popup so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: {}
            }
        }

        Rectangle {
            id: rightPanelCard
            visible: (root.isRightPanel(root.activePanel) && root.activePanel !== "calendar") || (rightMetaball.isVisible && root.activePanel !== "calendar")
            readonly property real cardWidth: root.activePanel === "phone" ? 304 : 280
            width: cardWidth
            implicitHeight: rightPanelCol.implicitHeight + 28
            x: rightMetaball.contentX + rightMetaball.contentOffsetX
            y: rightMetaball.contentY
            radius: 18
            color: "transparent"
            border.width: 0
            transformOrigin: Item.Right
            scale: rightMetaball.contentScale
            opacity: rightMetaball.contentOpacity

            // Absorb clicks inside the card so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            ColumnLayout {
                id: rightPanelCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 14
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Text {
                        Layout.fillWidth: true
                        text: {
                            const map = {
                                "phone": "Phone",
                                "earbuds": "Earbuds",
                                "mirror": "Phone Mirror"
                            };
                            return map[root.activePanel] || "";
                        }
                        color: root.cAccent
                        font.pixelSize: 13
                        font.weight: Font.Bold
                        font.family: root.barFont
                    }

                    // Compact header refresh button for phone popup
                    Rectangle {
                        visible: root.activePanel === "phone"
                        width: 24; height: 24; radius: 8
                        color: phoneHdrRefreshMa.containsMouse ? "#28ffffff" : "#14ffffff"
                        border.width: 1; border.color: root.cPillBorder
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Text { anchors.centerIn: parent; text: "󰑐"; color: root.cAccent; font.pixelSize: 12; font.family: root.barFont }
                        MouseArea {
                            id: phoneHdrRefreshMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.runCmd("kdeconnect-cli --refresh");
                                if (!phoneBatProc.running) phoneBatProc.running = true;
                                if (!phoneStorageProc.running) phoneStorageProc.running = true;
                                if (!phoneMirrorProc.running) phoneMirrorProc.running = true;
                            }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: "#1effffff" }

                // Phone battery & quick controls
                ColumnLayout {
                    id: phonePopupCol
                    Layout.fillWidth: true
                    spacing: 8
                    visible: root.activePanel === "phone"

                    readonly property int pct: root.parsePhonePct(root.phoneBatText)
                    readonly property bool isCharging: {
                        const tip = String(root.phoneBatTooltip || "").toLowerCase();
                        return tip.indexOf("charging") !== -1 && tip.indexOf("discharging") === -1;
                    }
                    readonly property string deviceName: {
                        const m = String(root.phoneBatTooltip || "").match(/<b>([^<]+)<\/b>/);
                        return m ? m[1] : "Phone";
                    }
                    readonly property color batColor: {
                        if (pct >= 0 && !isCharging && pct <= 15) return root.cDanger;
                        if (pct >= 0 && !isCharging && pct <= 20) return root.cWarn;
                        if (isCharging) return root.cSuccess;
                        return root.cAccent;
                    }

                    // Active call banner
                    Rectangle {
                        visible: root.phoneCallActive
                        Layout.fillWidth: true
                        implicitHeight: callText.implicitHeight + 12
                        radius: 10
                        color: root.phoneCallState === "ringing" ? "#2af38ba8" : "#22a6e3a1"
                        border.width: 1
                        border.color: root.phoneCallState === "ringing" ? root.cDanger : root.cSuccess

                        Text {
                            id: callText
                            anchors.fill: parent
                            anchors.margins: 6
                            wrapMode: Text.WordWrap
                            text: (root.phoneCallState === "ringing" ? "󰏲 Ringing: " : "󰏲 In call: ") + root.phoneCallCaller
                            color: root.phoneCallState === "ringing" ? root.cDanger : root.cSuccess
                            font.pixelSize: 11
                            font.weight: Font.Bold
                            font.family: root.barFont
                        }
                    }

                    // Battery summary + progress bar
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: (phonePopupCol.isCharging ? "󰚥  " : "  ") + phonePopupCol.deviceName
                                color: root.cText
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                font.family: root.barFont
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: phonePopupCol.pct >= 0
                                    ? (phonePopupCol.pct + "%" + (phonePopupCol.isCharging ? "  Charging" : ""))
                                    : "Disconnected"
                                color: phonePopupCol.pct >= 0 ? phonePopupCol.batColor : root.cMuted
                                font.pixelSize: 11
                                font.weight: Font.Bold
                                font.family: root.barFont
                            }
                        }

                        Rectangle {
                            visible: phonePopupCol.pct >= 0
                            Layout.fillWidth: true
                            height: 5
                            radius: 3
                            color: "#22ffffff"

                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(1, phonePopupCol.pct / 100))
                                height: parent.height
                                radius: 3
                                color: phonePopupCol.batColor
                                Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                            }
                        }
                    }

                    // 2x4 Quick Actions Grid
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 6
                        rowSpacing: 6

                        Repeater {
                            model: [
                                { icon: "󰂞", label: "Find Phone",   action: "ring",      active: false },
                                { icon: "󰀨", label: "Send Ping",    action: "ping",      active: false },
                                { icon: "󰅌", label: "Send Clip",    action: "clip",      active: false },
                                { icon: "󰂚", label: "Notifs",       action: "notifs",    active: false },
                                { icon: "󰭹", label: "Messages",     action: "sms",       active: false },
                                { icon: "󰉋", label: root.phoneStorageMounted ? "Open Files" : "Mount Files", action: "storage", active: root.phoneStorageMounted },
                                { icon: "󰄜", label: "Mirror",       action: "mirror",    active: String(root.phoneMirrorTooltip || "").toLowerCase().indexOf("active") !== -1 && String(root.phoneMirrorTooltip || "").toLowerCase().indexOf("inactive") === -1 },
                                { icon: "󰒓", label: "KDE Connect",  action: "app",       active: false }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                height: 34
                                radius: 10
                                color: modelData.active
                                    ? (actionMa.containsMouse ? "#38a6e3a1" : "#24a6e3a1")
                                    : (actionMa.containsMouse ? "#28ffffff" : "#16ffffff")
                                border.width: 1
                                border.color: modelData.active ? root.cSuccess : root.cPillBorder
                                Behavior on color { ColorAnimation { duration: 120 } }

                                RowLayout {
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Text {
                                        text: modelData.icon
                                        color: modelData.active ? root.cSuccess : root.cAccent
                                        font.pixelSize: 13
                                        font.family: root.barFont
                                    }
                                    Text {
                                        text: modelData.label
                                        color: modelData.active ? root.cSuccess : root.cText
                                        font.pixelSize: 10
                                        font.weight: Font.DemiBold
                                        font.family: root.barFont
                                    }
                                }

                                MouseArea {
                                    id: actionMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        switch (modelData.action) {
                                            case "ring":
                                                root.runPhoneCmd("--ring", "Ringing phone...");
                                                break;
                                            case "ping":
                                                root.runPhoneCmd("--ping", "Ping sent");
                                                break;
                                            case "clip":
                                                root.runPhoneCmd("--send-clipboard", "Clipboard sent to phone");
                                                break;
                                            case "notifs":
                                                root.runCmd("dev=$(qdbus org.kde.kdeconnect /modules/kdeconnect org.kde.kdeconnect.daemon.devices true true 2>/dev/null | head -n1); if [ -n \"$dev\" ]; then out=$(kdeconnect-cli -d \"$dev\" --list-notifications 2>/dev/null | head -n 8); notify-send -u low 'Phone Notifications' \"${out:-No active notifications}\"; else notify-send -u low 'KDE Connect' 'No phone connected'; fi");
                                                root.closePanel();
                                                break;
                                            case "sms":
                                                root.runCmd("dev=$(qdbus org.kde.kdeconnect /modules/kdeconnect org.kde.kdeconnect.daemon.devices true true 2>/dev/null | head -n1); if [ -n \"$dev\" ]; then qdbus org.kde.kdeconnect \"/modules/kdeconnect/devices/$dev/sms\" org.kde.kdeconnect.device.sms.launchApp >/dev/null 2>&1 || kdeconnect-sms --device \"$dev\"; else kdeconnect-sms; fi");
                                                root.closePanel();
                                                break;
                                            case "storage":
                                                if (!phoneStorageOpenProc.running) phoneStorageOpenProc.running = true;
                                                root.closePanel();
                                                break;
                                            case "mirror":
                                                root.runCmd(root.wbDir + "/mirror.sh --toggle");
                                                root.closePanel();
                                                break;
                                            case "app":
                                                root.runCmd("kdeconnect-app");
                                                root.closePanel();
                                                break;
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Contextual unmount button when phone storage is mounted
                    Rectangle {
                        visible: root.phoneStorageMounted
                        Layout.fillWidth: true
                        height: 28
                        radius: 9
                        color: unmountMa.containsMouse ? "#30f38ba8" : "#18f38ba8"
                        border.width: 1
                        border.color: root.cDanger
                        Behavior on color { ColorAnimation { duration: 120 } }

                        Text {
                            anchors.centerIn: parent
                            text: "󰆴  Unmount Phone Storage"
                            color: root.cDanger
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            font.family: root.barFont
                        }

                        MouseArea {
                            id: unmountMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (!phoneStorageUnmountProc.running) phoneStorageUnmountProc.running = true;
                            }
                        }
                    }
                }

                // Earbuds details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "earbuds"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.earbudsTooltip || root.earbudsText || "Not connected"; color: root.cText; font.pixelSize: 11; font.family: root.barFont }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        Rectangle {
                            Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Bluetooth"; color: root.cAccent; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("omarchy-launch-bluetooth"); root.closePanel(); } }
                        }
                        Rectangle {
                            width: 82; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Disconnect"; color: root.cText; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd(root.wbDir + "/earbuds_battery.sh --disconnect"); root.closePanel(); } }
                        }
                    }
                }

                // Phone Mirror details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "mirror"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.phoneMirrorTooltip || root.phoneMirrorText || "Inactive"; color: root.cText; font.pixelSize: 11; font.family: root.barFont }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        Rectangle {
                            Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Toggle Mirror"; color: root.cAccent; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd(root.wbDir + "/mirror.sh --toggle"); root.closePanel(); } }
                        }
                        Rectangle {
                            width: 82; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Disconnect"; color: root.cText; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("pkill -x scrcpy; adb disconnect"); root.closePanel(); } }
                        }
                    }
                }
            }
        }
    }

    // ── Left vertical rail (stats + hover panel, continuous stripe) ──
    PanelWindow {
        id: leftRail
        visible: root.railsReady
        anchors {
            left: true
            top: true
            bottom: true
        }
        margins {
            top: 0
            bottom: 0
            left: 0
        }
        implicitWidth: 32
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar-ui"
        WlrLayershell.exclusiveZone: 32

        Item {
            anchors.fill: parent

            // Sleek Arch Linux emblem at top of leftRail (left-click locks session)
            Item {
                id: archBtn
                anchors.top: parent.top
                anchors.topMargin: 12
                anchors.horizontalCenter: parent.horizontalCenter
                width: 24
                height: 24

                Rectangle {
                    anchors.fill: parent
                    radius: 7
                    color: archMouse.containsMouse ? "#24ffffff" : "transparent"
                    Behavior on color { ColorAnimation { duration: 140 } }
                }

                Text {
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: -0.5
                    text: "󰣇"
                    color: archMouse.containsMouse ? root.cAccent : root.cText
                    font.pixelSize: root.barIconSize + 4
                    font.family: root.barFont
                    opacity: archMouse.containsMouse ? 1.0 : 0.90
                    Behavior on opacity { NumberAnimation { duration: 140 } }
                    Behavior on color { ColorAnimation { duration: 140 } }
                }

                MouseArea {
                    id: archMouse
                    anchors.fill: parent
                    anchors.margins: -3
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: {
                        root.archBtnHovered = true;
                        root.statsPanelOpen = false;
                        root.updateStatsHover();
                    }
                    onExited: {
                        root.archBtnHovered = false;
                        root.updateStatsHover();
                    }
                    onClicked: {
                        root.runCmd("$HOME/.config/quickshell/lockscreen/lock.sh");
                    }
                }
            }

            // Resource module — hover strictly scoped here so rest of leftRail stays calm
            Item {
                id: statHoverWrap
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -15
                width: parent.width
                height: statCol.implicitHeight + 16

                HoverHandler {
                    onHoveredChanged: {
                        root.railHovered = hovered;
                        root.updateStatsHover();
                    }
                }

                Column {
                    id: statCol
                    anchors.centerIn: parent
                    spacing: 14

                    Repeater {
                        model: [
                            { icon: "󰻠", value: Math.round(root.cpuUsage) + "%" },
                            { icon: "", value: Math.round(root.ramUsage) + "%" },
                            { icon: "󰋊", value: Math.round(root.diskUsage) + "%" },
                            { icon: "󰢮", value: root.gpuUsage >= 0 ? Math.round(root.gpuUsage * 100) + "%" : "—" },
                            { icon: "󰔏", value: Math.round(root.tempC) + "°" },
                            { icon: "󰈐", value: root.fanRpm >= 0 ? (Math.floor(root.fanRpm / 100) / 10).toFixed(1) : "—" },
                            { icon: "󱐋", value: root.powerWatts.replace("W", "") }
                        ]
                        delegate: Column {
                            required property var modelData
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 2

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.icon
                                color: root.cAccent
                                font.pixelSize: root.barIconSize
                                font.family: root.barFont
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: leftRail.width - 4
                                horizontalAlignment: Text.AlignHCenter
                                text: modelData.value
                                color: root.cText
                                font.pixelSize: root.barTextSize
                                fontSizeMode: Text.HorizontalFit
                                minimumPixelSize: 8
                                font.weight: Font.DemiBold
                                font.family: root.barFont
                            }
                        }
                    }
                }
            }

            // Lower-left magnetic Event Horizon capture strip (above notifBtn, no pixel-hunting!)
            DropArea {
                id: railEhDrop
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 40
                width: parent.width
                height: 190
                onEntered: (drag) => {
                    if (drag.hasUrls || drag.hasText || drag.hasHtml || (drag.source && drag.source.ehItemId)) {
                        drag.acceptProposedAction();
                        root.statsPanelOpen = false;
                        eventHorizon.handleDragEnter(drag, drag.x, eventHorizon.vortexH - 40 - railEhDrop.height + drag.y);
                    } else {
                        drag.accepted = false;
                    }
                }
                onPositionChanged: (drag) => {
                    if (drag.hasUrls || drag.hasText || drag.hasHtml || (drag.source && drag.source.ehItemId)) {
                        drag.acceptProposedAction();
                        eventHorizon.handleDragMove(drag, drag.x, eventHorizon.vortexH - 40 - railEhDrop.height + drag.y);
                    }
                }
                onExited: eventHorizon.handleDragExit()
                onDropped: (drop) => {
                    if (drop.hasUrls || drop.hasText || drop.hasHtml || (drop.source && drop.source.ehItemId)) {
                        drop.acceptProposedAction();
                        eventHorizon.handleDrop(drop, drop.x, eventHorizon.vortexH - 40 - railEhDrop.height + drop.y);
                    }
                }
            }

            // Quick-access terminal trigger (above Event Horizon orb)
            Item {
                id: quickTermBtn
                anchors.bottom: eventHorizonOrb.top
                anchors.bottomMargin: 10
                anchors.horizontalCenter: parent.horizontalCenter
                width: 24
                height: 24

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: (root.quickTermOpen || quickTermMa.containsMouse) ? "#24ffffff" : "transparent"
                    Behavior on color { ColorAnimation { duration: 120 } }
                }

                Text {
                    anchors.centerIn: parent
                    text: "󰆍"
                    color: (root.quickTermOpen || quickTermMa.containsMouse) ? root.cAccent : root.cText
                    font.pixelSize: root.barIconSize
                    font.family: root.barFont
                }

                MouseArea {
                    id: quickTermMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.statsPanelOpen = false;
                        root.runCmd(Quickshell.env("HOME") + "/.config/quickshell/quickbar/scripts/toggle-quickterm.sh");
                    }
                }
            }

            // Bottom Event Horizon Schwarzschild Black Hole object shelf (above notification bell)
            EventHorizonOrb {
                id: eventHorizonOrb
                anchors.bottom: notifBtn.top
                anchors.bottomMargin: 10
                anchors.horizontalCenter: parent.horizontalCenter
                itemCount: eventHorizon.itemCount
                vaultOpen: eventHorizon.open
                pinned: eventHorizon.pinned
                dragHovering: eventHorizon.isDragHovering
                swallowActive: eventHorizon.swallowActive
                vaporizeHover: eventHorizon.vaporizeHover
                pullDirX: eventHorizon.pullDirX
                pullDirY: eventHorizon.pullDirY
                moteColors: eventHorizon.moteColors
                accentColor: root.cAccent
                warmColor: root.cWarn
                coolColor: root.cInfo
                dangerColor: root.cDanger
                bgColor: root.cPillBg
                barFont: root.barFont

                onHoveredChanged: {
                    eventHorizon.orbHovered = hovered;
                    if (hovered) root.statsPanelOpen = false;
                    root.updateStatsHover();
                }
                onClicked: eventHorizon.togglePin()
                onRightClicked: eventHorizon.stashClipboard()
                onDragEntered: (drag, lx, ly) => {
                    root.statsPanelOpen = false;
                    eventHorizon.handleDragEnter(drag, lx, eventHorizon.vortexH - leftRail.height + ly);
                }
                onDragMoved: (drag, lx, ly) => {
                    eventHorizon.handleDragMove(drag, lx, eventHorizon.vortexH - leftRail.height + ly);
                }
                onDragExited: eventHorizon.handleDragExit()
                onDropped: (drop, lx, ly) => eventHorizon.handleDrop(drop, lx, eventHorizon.vortexH - leftRail.height + ly)
            }

            // Bottom notification center trigger
            Item {
                id: notifBtn
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                anchors.horizontalCenter: parent.horizontalCenter
                width: 24
                height: 24

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: notifMouse.containsMouse ? "#24ffffff" : "transparent"
                    Behavior on color { ColorAnimation { duration: 120 } }
                }

                Text {
                    anchors.centerIn: parent
                    text: root.notifDnd ? "󰂛" : "󰂚"
                    color: {
                        if (root.notifDnd) return root.cMuted;
                        if (plasmaGlow.isVisible) {
                            return plasmaGlow.activeTone === "critical" ? plasmaGlow.criticalColorA : plasmaGlow.curColorA;
                        }
                        return (notifMouse.containsMouse || root.notifCount > 0) ? root.cAccent : root.cText;
                    }
                    font.pixelSize: root.barIconSize
                    font.family: root.barFont
                }

                Rectangle {
                    visible: root.notifCount > 0 && !root.notifDnd
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.topMargin: 2
                    anchors.rightMargin: 2
                    width: 6
                    height: 6
                    radius: 3
                    color: root.cAccent
                }

                MouseArea {
                    id: notifMouse
                    anchors.fill: parent
                    anchors.margins: -3
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onEntered: {
                        root.notifBtnHovered = true;
                        root.updateStatsHover();
                    }
                    onExited: {
                        root.notifBtnHovered = false;
                        root.updateStatsHover();
                    }
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) {
                            root.runCmd('qs ipc -p "$HOME/.config/quickshell/notifcenter/shell.qml" call notifcenter toggleDnd');
                        } else {
                            root.runCmd('qs ipc -p "$HOME/.config/quickshell/notifcenter/shell.qml" call notifcenter toggle || (quickshell -p "$HOME/.config/quickshell/notifcenter/shell.qml" >/dev/null 2>&1 &)');
                        }
                    }
                }
            }
        }
    }

    // ── Right vertical rail (clock & date, continuous stripe) ──
    PanelWindow {
        id: rightRail
        visible: root.railsReady
        anchors {
            right: true
            top: true
            bottom: true
        }
        margins {
            top: 0
            bottom: 0
            right: 0
        }
        implicitWidth: 32
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar-ui"
        WlrLayershell.exclusiveZone: 32

        SystemClock {
            id: rightClock
            precision: SystemClock.Minutes
        }

        readonly property var nowDate: rightClock.date
        readonly property string dayText: String(nowDate.getDate())
        readonly property string weekdayText: ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"][nowDate.getDay()]
        readonly property string hourText: String(nowDate.getHours() % 12 || 12)
        readonly property string minText: String(nowDate.getMinutes()).padStart(2, "0")

        Item {
            anchors.fill: parent

            // Top-right vertical privacy indicators: screen capture, mic, camera, remote, input, clipboard
            Column {
                id: privacyCol
                anchors.top: parent.top
                anchors.topMargin: 22
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                visible: root.showRec || root.showMic || root.camActive || root.remoteActive || root.inputActive || root.clipActive

                // Screen capture / recording (any app)
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.showRec
                    text: "󰑋"
                    color: "#f38ba8"
                    font.pixelSize: 13
                    font.family: root.barFont

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: mouse => {
                            if (mouse.button === Qt.RightButton) {
                                root.runCmd("$HOME/.config/quickshell/screenshot/scripts/record.sh pause");
                            } else {
                                root.runCmd("if pgrep -f '^gpu-screen-recorder ' >/dev/null 2>&1; then $HOME/.config/quickshell/screenshot/scripts/record.sh stop; else pkill -INT -x wl-screenrec; pkill -INT -x wf-recorder; pkill -INT -x kooha; pkill -INT -f '(^|/)[s]implescreenrecorder( |$)'; fi");
                            }
                        }
                    }
                }

                // Microphone in use
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.showMic
                    text: "󰍬"
                    color: "#fab387"
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Camera in use
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.camActive
                    text: "󰄀"
                    color: "#a6e3a1"
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Active remote desktop / inbound SSH session
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.remoteActive
                    text: "󰒍"
                    color: root.cInfo
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Unexpected input device listener
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.inputActive
                    text: "󰌌"
                    color: "#f9e2af"
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Unexpected clipboard watcher
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.clipActive
                    text: "󰅌"
                    color: root.cAccent
                    font.pixelSize: 13
                    font.family: root.barFont
                }
            }

            Column {
                id: clockCol
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -15
                spacing: 0

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.hourText
                    color: root.cAccent
                    font.pixelSize: 22
                    font.weight: Font.Black
                    font.family: root.barFont
                    lineHeight: 0.92
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.minText
                    color: root.cText
                    font.pixelSize: 22
                    font.weight: Font.Black
                    font.family: root.barFont
                    lineHeight: 0.92
                }

                Item { width: 1; height: 8 }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.dayText
                    color: root.cAccent
                    font.pixelSize: 16
                    font.weight: Font.Bold
                    font.family: root.barFont
                    lineHeight: 0.95
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.weekdayText
                    color: root.cText
                    font.pixelSize: root.barTextSize
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 8
                    font.weight: Font.Bold
                    font.family: root.barFont
                }
            }

            MouseArea {
                id: clockMouse
                anchors.fill: clockCol
                anchors.margins: -4
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.togglePanel("calendar", clockCol)
            }

            // Bottom-right vertical stack: bluetooth/earbuds, phone battery, phone storage, mirror
            Column {
                id: rightBottomCol
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                // Earbuds / Bluetooth indicator (above phone battery)
                Item {
                    id: earbudsItem
                    visible: root.earbudsText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    height: earbudsCol.implicitHeight

                    readonly property var parts: root.earbudsText.trim().split(/\s+/)

                    Column {
                        id: earbudsCol
                        anchors.centerIn: parent
                        spacing: 1

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: earbudsItem.parts[0] || ""
                            color: root.activePanel === "earbuds" ? root.cAccent : root.cText
                            font.pixelSize: root.barIconSize
                            font.family: root.barFont
                        }

                        Text {
                            visible: earbudsItem.parts.length > 1
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: rightRail.width - 2
                            horizontalAlignment: Text.AlignHCenter
                            text: earbudsItem.parts.slice(1).join(" ")
                            color: root.activePanel === "earbuds" ? root.cAccent : root.cText
                            font.pixelSize: root.barTextSize
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 8
                            font.weight: Font.Bold
                            font.family: root.barFont
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) root.runCmd(root.wbDir + "/earbuds_battery.sh --disconnect");
                            else root.togglePanel("earbuds", earbudsItem);
                        }
                    }
                }

                // Live incoming / active phone call badge (event-driven via KDE Connect telephony)
                Text {
                    id: phoneCallItem
                    visible: root.phoneCallActive
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "󰏲"
                    color: root.phoneCallState === "ringing" ? root.cDanger : root.cSuccess
                    font.pixelSize: root.barIconSize + 1
                    font.family: root.barFont
                    SequentialAnimation on opacity {
                        running: root.phoneCallActive && root.phoneCallState === "ringing"
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.3; duration: 450; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 1.0; duration: 450; easing.type: Easing.InOutSine }
                    }
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("phone", phoneCallItem)
                    }
                }

                // Phone battery (icon above %)
                Item {
                    id: phoneItem
                    visible: root.phoneBatText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    height: phoneCol.implicitHeight

                    readonly property var parts: root.phoneBatText.trim().split(/\s+/)
                    readonly property int pct: root.parsePhonePct(root.phoneBatText)
                    readonly property bool isCharging: {
                        const tip = String(root.phoneBatTooltip || "").toLowerCase();
                        return tip.indexOf("charging") !== -1 && tip.indexOf("discharging") === -1;
                    }
                    readonly property bool isWarning: pct >= 0 && !isCharging && pct <= 20 && pct > 15
                    readonly property bool isCritical: pct >= 0 && !isCharging && pct <= 15
                    readonly property color displayColor: {
                        if (isCritical) return "#f38ba8";
                        if (isWarning) return "#f9e2af";
                        return root.activePanel === "phone" ? root.cAccent : root.cText;
                    }

                    Column {
                        id: phoneCol
                        anchors.centerIn: parent
                        spacing: 1

                        SequentialAnimation on opacity {
                            running: phoneItem.isCritical
                            loops: Animation.Infinite
                            onRunningChanged: if (!running) phoneCol.opacity = 1.0
                            PropertyAction { target: phoneCol; property: "opacity"; value: 1.0 }
                            PauseAnimation { duration: 500 }
                            PropertyAction { target: phoneCol; property: "opacity"; value: 0.0 }
                            PauseAnimation { duration: 500 }
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: phoneItem.isCharging ? "󰚥" : (phoneItem.parts[0] || "")
                            color: phoneItem.displayColor
                            font.pixelSize: root.barIconSize
                            font.family: root.barFont
                        }

                        Text {
                            visible: phoneItem.parts.length > 1
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: rightRail.width - 2
                            horizontalAlignment: Text.AlignHCenter
                            text: phoneItem.parts[phoneItem.parts.length - 1] || ""
                            color: phoneItem.displayColor
                            font.pixelSize: root.barTextSize
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 8
                            font.weight: Font.Bold
                            font.family: root.barFont
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) root.runCmd("kdeconnect-cli --refresh");
                            else root.togglePanel("phone", phoneItem);
                        }
                    }
                }

                // Phone storage mount via KDE Connect (SFTP)
                Text {
                    id: phoneStorageItem
                    visible: root.phoneStorageText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.phoneStorageText
                    color: root.phoneStorageMounted ? root.cSuccess : root.cText
                    opacity: phoneStorageOpenProc.running ? 0.5 : (phoneStorageMouse.containsMouse ? 1.0 : 0.90)
                    font.pixelSize: root.barIconSize
                    font.family: root.barFont
                    Behavior on color { ColorAnimation { duration: 140 } }
                    Behavior on opacity { NumberAnimation { duration: 140 } }
                    MouseArea {
                        id: phoneStorageMouse
                        anchors.fill: parent
                        anchors.margins: -4
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) {
                                if (root.phoneStorageMounted) {
                                    if (!phoneStorageUnmountProc.running)
                                        phoneStorageUnmountProc.running = true;
                                } else if (!phoneStorageProc.running) {
                                    phoneStorageProc.running = true;
                                }
                            } else if (!phoneStorageOpenProc.running) {
                                phoneStorageOpenProc.running = true;
                            }
                        }
                    }
                }

                // Phone SMS / Messages via KDE Connect
                Text {
                    id: phoneSmsItem
                    visible: root.phoneStorageText !== "" || root.phoneBatText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "󰭹"
                    color: phoneSmsMouse.containsMouse ? root.cAccent : root.cText
                    opacity: phoneSmsMouse.containsMouse ? 1.0 : 0.90
                    font.pixelSize: root.barIconSize
                    font.family: root.barFont
                    Behavior on color { ColorAnimation { duration: 140 } }
                    Behavior on opacity { NumberAnimation { duration: 140 } }
                    MouseArea {
                        id: phoneSmsMouse
                        anchors.fill: parent
                        anchors.margins: -4
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) {
                                root.runCmd("dev=$(qdbus org.kde.kdeconnect /modules/kdeconnect org.kde.kdeconnect.daemon.devices true true 2>/dev/null | head -n1); [ -n \"$dev\" ] && qdbus org.kde.kdeconnect \"/modules/kdeconnect/devices/$dev/sms\" org.kde.kdeconnect.device.sms.requestAllConversations >/dev/null 2>&1");
                            } else {
                                root.runCmd("dev=$(qdbus org.kde.kdeconnect /modules/kdeconnect org.kde.kdeconnect.daemon.devices true true 2>/dev/null | head -n1); if [ -n \"$dev\" ]; then qdbus org.kde.kdeconnect \"/modules/kdeconnect/devices/$dev/sms\" org.kde.kdeconnect.device.sms.launchApp >/dev/null 2>&1 || kdeconnect-sms --device \"$dev\"; else kdeconnect-sms; fi");
                            }
                        }
                    }
                }

                // Phone mirror
                Text {
                    id: mirrorItem
                    visible: root.phoneMirrorText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.phoneMirrorText
                    color: root.activePanel === "mirror" ? root.cAccent : root.cText
                    font.pixelSize: root.barIconSize
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton)
                                root.runCmd("pkill -x scrcpy; adb disconnect");
                            else if (!mirrorToggleProc.running)
                                mirrorToggleProc.running = true;
                        }
                    }
                }
            }
        }
    }

    // ── Event Horizon cross-workspace object shelf & vortex overlay ──
    EventHorizonVault {
        id: eventHorizon
        orbRef: eventHorizonOrb
        orbAnchorFromBottom: 66
        topBarHeight: 32
        bottomRailHeight: 10
        leftRailWidth: 32
        cPillBg: "#c410121a"
        cPillBorder: root.cPillBorder
        cText: root.cText
        cMuted: root.cMuted
        cAccent: root.cAccent
        cWarm: root.cWarn
        cCool: root.cInfo
        cDanger: root.cDanger
        cSuccess: root.cSuccess
        barFont: root.barFont
        onPopupVisibleChanged: root.updateStatsHover()
        onRippleRequested: (tone, scale) => {
            if (root.plasmaEventsReady) root.firePlasma(tone, "singularity", scale);
        }
    }

    // ── Hover resource detail panel (SDF liquid mercury metaball from leftRail) ──
    PanelWindow {
        id: statsPopup
        visible: root.statsPanelOpen || statsMetaball.isVisible
        anchors {
            left: true
        }
        margins {
            left: 32
        }
        implicitWidth: 404
        implicitHeight: 368
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:quickbar-stats"
        WlrLayershell.exclusiveZone: -1

        MetaballBridge {
            id: statsMetaball
            anchors.fill: parent
            edge: 1
            attached: true
            renderShader: false
            filletRadius: 24
            gap: 0
            open: root.statsPanelOpen
            targetWidth: 356
            targetHeight: 318
            targetCenter: height / 2
            anchorPos: height / 2
            anchorHalfWidth: 42
            cardRadius: 20
            fillColor: root.cPillBg
            borderColor: "transparent"
            accentColor: root.cAccent
        }

        Rectangle {
            id: statsCard
            width: 356
            height: 318
            x: statsMetaball.contentX + statsMetaball.contentOffsetX
            y: statsMetaball.contentY
            radius: 18
            color: "transparent"
            border.width: 0
            transformOrigin: Item.Left
            scale: statsMetaball.contentScale
            opacity: statsMetaball.contentOpacity

            HoverHandler {
                onHoveredChanged: {
                    root.statsCardHovered = hovered;
                    root.updateStatsHover();
                }
            }

            Column {
                anchors.centerIn: parent
                spacing: 14

                Grid {
                    columns: 2
                    columnSpacing: 20
                    rowSpacing: 14

                    // CPU Usage Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰻠"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#3498db"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: "CPU: " + Math.round(root.cpuUsage) + "%"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: "Freq: " + root.cpuFreq
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.cpuUsage / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#3498db"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // RAM Usage Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: ""
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#9b59b6"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: "RAM: " + Math.round(root.ramUsage) + "%"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: root.ramUsedGB.toFixed(1) + " / " + root.ramTotalGB.toFixed(1) + " GB"
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.ramUsage / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#9b59b6"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // Disk Usage Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰋊"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#f1c40f"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: "Disk: " + Math.round(root.diskUsage) + "%"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: (root.diskTotalGB - root.diskUsedGB).toFixed(0) + " GB free of " + root.diskTotalGB.toFixed(0) + " GB"
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.diskUsage / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#f1c40f"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // Temp Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰔏"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#e74c3c"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: root.tempC > 0 ? "Temp: " + Math.round(root.tempC) + "°C" : "Temp: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: "Proc: " + root.cpuProcesses
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.tempC / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#e74c3c"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // Fan Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰈐"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#1abc9c"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: root.fanRpm >= 0 ? "Fan: " + Math.round(root.fanRpm) + " RPM" : "Fan: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: {
                                        if (root.fanRpm < 0) return "No sensor";
                                        if (root.fanMaxRpm > 0) return Math.round(Math.min(100, Math.max(0, (root.fanRpm / root.fanMaxRpm) * 100))) + "% of " + Math.round(root.fanMaxRpm) + " RPM";
                                        return "Active speed";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: {
                                    if (root.fanRpm < 0) return 0;
                                    const maxVal = root.fanMaxRpm > 0 ? root.fanMaxRpm : 5000.0;
                                    return parent.width * Math.min(1.0, Math.max(0, root.fanRpm / maxVal));
                                }
                                height: parent.height
                                radius: 2
                                color: "#1abc9c"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // GPU Usage & Temp Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰢮"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#9b59b6"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: root.gpuUsage >= 0 ? "GPU: " + Math.round(root.gpuUsage * 100) + "%" : "GPU: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: {
                                        if (root.gpuUsage < 0 && root.gpuTemp < 0) return "No sensor";
                                        if (root.gpuFreqMHz > 0 && root.gpuTemp >= 0) return Math.round(root.gpuFreqMHz) + " MHz • " + Math.round(root.gpuTemp) + "°C";
                                        if (root.gpuTemp >= 0) return "Temp: " + Math.round(root.gpuTemp) + "°C";
                                        if (root.gpuFreqMHz > 0) return Math.round(root.gpuFreqMHz) + " MHz";
                                        return "Active";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: root.gpuUsage < 0 ? 0 : parent.width * Math.min(1.0, Math.max(0, root.gpuUsage))
                                height: parent.height
                                radius: 2
                                color: "#9b59b6"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }
                }

                // Equal-sized 3-column Power Stats Row (Laptop Draw, Battery, Charger In)
                Row {
                    spacing: 10

                    // 1. Laptop Draw (psys / battery fallback)
                    Item {
                        width: 100
                        height: 48

                        Row {
                            spacing: 6
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right

                            Text {
                                text: "󱐋"
                                font.family: root.barFont
                                font.pixelSize: 14
                                color: "#f1c40f"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                width: parent.width - 20
                                Text {
                                    width: parent.width
                                    text: root.systemWatts >= 0 ? "Draw: " + root.systemWatts.toFixed(1) + "W" : "Draw: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    color: "white"
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: parent.width
                                    text: root.systemWatts < 0 ? "No sensor" : (root.powerSource === "psys" ? "Laptop (psys)" : "Laptop draw")
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: root.systemWatts < 0 ? 0 : parent.width * Math.min(1.0, Math.max(0, root.systemWatts / 65.0))
                                height: parent.height
                                radius: 2
                                color: "#f1c40f"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // 2. Battery Draw
                    Item {
                        width: 100
                        height: 48

                        readonly property bool isCharging: root.acPlugged && root.batteryPowerStatus === "Charging"
                        readonly property bool isSupplying: !root.acPlugged || root.batteryPowerStatus === "Discharging"
                        readonly property color barColor: isCharging ? "#2ecc71" : (isSupplying ? "#e67e22" : "#95a5a6")

                        Row {
                            spacing: 6
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right

                            Text {
                                text: "󰂃"
                                font.family: root.barFont
                                font.pixelSize: 14
                                color: parent.parent.barColor
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                width: parent.width - 20
                                Text {
                                    width: parent.width
                                    text: {
                                        if (root.batteryWatts < 0) return "Batt: N/A";
                                        if (!root.acPlugged || root.batteryPowerStatus === "Discharging") return "Batt: -" + root.batteryWatts.toFixed(1) + "W";
                                        if (root.batteryPowerStatus === "Charging") return "Batt: +" + root.batteryWatts.toFixed(1) + "W";
                                        return "Batt: 0.0W";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    color: "white"
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: parent.width
                                    text: {
                                        if (root.batteryWatts < 0) return "No sensor";
                                        if (!root.acPlugged) return "Supplying";
                                        if (root.batteryPowerStatus === "Charging") return "Charging";
                                        if (root.batteryPowerStatus === "Discharging") return "Helping AC";
                                        return "Idle / full";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                readonly property real effectiveW: (!root.acPlugged || root.batteryPowerStatus === "Charging" || root.batteryPowerStatus === "Discharging") ? Math.max(0, root.batteryWatts) : 0
                                width: parent.width * Math.min(1.0, effectiveW / 65.0)
                                height: parent.height
                                radius: 2
                                color: parent.parent.barColor
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // 3. Charger In
                    Item {
                        width: 100
                        height: 48

                        Row {
                            spacing: 6
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right

                            Text {
                                text: "󰚥"
                                font.family: root.barFont
                                font.pixelSize: 14
                                color: "#3498db"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                width: parent.width - 20
                                Text {
                                    width: parent.width
                                    text: root.acPlugged ? "AC: ~" + root.chargerWatts.toFixed(1) + "W" : "AC: 0.0W"
                                    font.family: root.barFont
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    color: "white"
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: parent.width
                                    text: {
                                        if (!root.acPlugged) return "Unplugged";
                                        if (root.batteryPowerStatus === "Charging") return "+~10% loss";
                                        if (root.batteryPowerStatus === "Discharging") return "Maxed out";
                                        return "+~10% loss";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: root.acPlugged ? parent.width * Math.min(1.0, Math.max(0, root.chargerWatts / 65.0)) : 0
                                height: parent.height
                                radius: 2
                                color: "#3498db"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }
                }

                // Compositor / Display FPS strip (only sampled while popup is open -> 0% idle overhead)
                Item {
                    width: 320
                    height: 38

                    Row {
                        spacing: 8
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right

                        Text {
                            text: "󰍺"
                            font.family: root.barFont
                            font.pixelSize: 15
                            color: root.cInfo
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Text {
                            text: root.currentFps > 0 ? "FPS: " + root.currentFps : "FPS: —"
                            font.family: root.barFont
                            font.pixelSize: 12
                            font.weight: Font.Bold
                            color: "white"
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Text {
                            text: "•  " + Math.round(root.displayRefreshHz) + " Hz compositor"
                            font.family: root.barFont
                            font.pixelSize: 9
                            color: "#b6bac3"
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    Rectangle {
                        width: parent.width
                        height: 4
                        radius: 2
                        color: Qt.rgba(255, 255, 255, 0.16)
                        anchors.bottom: parent.bottom

                        Rectangle {
                            readonly property real ratio: root.displayRefreshHz > 0 ? (root.currentFps / root.displayRefreshHz) : 0
                            width: parent.width * Math.min(1.0, Math.max(0, ratio))
                            height: parent.height
                            radius: 2
                            color: root.currentFps >= root.displayRefreshHz * 0.85 ? "#a6e3a1" : (root.currentFps >= root.displayRefreshHz * 0.5 ? "#f9e2af" : "#f38ba8")
                            Behavior on width { NumberAnimation { duration: 200; easing.type: Easing.OutQuad } }
                        }
                    }
                }
            }
        }
    }

    PanelWindow {
        id: bottomRail
        visible: root.railsReady
        anchors {
            bottom: true
            left: true
            right: true
        }
        margins {
            left: 0
            right: 0
        }
        implicitHeight: 10
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar-ui"
        WlrLayershell.exclusiveZone: 10

        // Bottom-left magnetic Event Horizon capture strip (L-shape with leftRail!)
        DropArea {
            anchors.left: parent.left
            anchors.top: parent.top
            width: 190
            height: parent.height
            onEntered: (drag) => {
                if (drag.hasUrls || drag.hasText || drag.hasHtml || (drag.source && drag.source.ehItemId)) {
                    drag.acceptProposedAction();
                    root.statsPanelOpen = false;
                    eventHorizon.handleDragEnter(drag, drag.x, eventHorizon.vortexH + drag.y);
                } else {
                    drag.accepted = false;
                }
            }
            onPositionChanged: (drag) => {
                if (drag.hasUrls || drag.hasText || drag.hasHtml || (drag.source && drag.source.ehItemId)) {
                    drag.acceptProposedAction();
                    eventHorizon.handleDragMove(drag, drag.x, eventHorizon.vortexH + drag.y);
                }
            }
            onExited: eventHorizon.handleDragExit()
            onDropped: (drop) => {
                if (drop.hasUrls || drop.hasText || drop.hasHtml || (drop.source && drop.source.ehItemId)) {
                    drop.acceptProposedAction();
                    eventHorizon.handleDrop(drop, drop.x, eventHorizon.vortexH + drop.y);
                }
            }
        }
    }

    // Shared music-reactive wave state driving unified quickbar frame (0 FPS when idle or on battery saver)
    AudioWaveBorder {
        id: audioWave
        active: root.mprisText !== "" && !root.isBatterySaver
        cavaText: root.cavaText
        remoteMode: root.mprisIsRemote
        bpm: root.remoteBpm
    }

    // ── Click-through liquid plasma notification glow across the entire frame ──
    PanelWindow {
        id: plasmaWin
        visible: root.railsReady && !root.isBatterySaver && plasmaGlow.isVisible
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"
        mask: Region {}

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar-plasma"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

        LiquidPlasmaGlow {
            id: plasmaGlow
            anchors.fill: parent
            topThickness: 32
            bottomThickness: 10
            sideThickness: 32
            cornerRadius: 16.5
            originX: 16
            originY: Math.max(0, height - 28)
            normalColorA: root.cAccent
            normalColorB: root.cText
            normalColorC: Qt.rgba(root.cMuted.r * 0.80, root.cMuted.g * 0.82, root.cMuted.b * 0.90, 1.0)
            criticalColorA: root.cDanger
            criticalColorB: root.cWarn
            criticalColorC: root.cAccent
            successColorA: root.cSuccess
            successColorB: root.cText
            successColorC: root.cAccent
            infoColorA: root.cInfo
            infoColorB: root.cText
            infoColorC: root.cAccent
        }
    }

    // ── Invisible event-driven hot corners (replaces hypr/scripts/hot-corners.sh) ──
    // 0 polling timers, 0 idle subprocess spawns, 100% transparent (no blur rule).
    property var hotCornerLastMs: ({})

    function triggerHotCorner(cornerId, scr) {
        const now = Date.now();
        const last = hotCornerLastMs[cornerId] || 0;
        if (now - last < 1000) return;
        const next = Object.assign({}, hotCornerLastMs);
        next[cornerId] = now;
        hotCornerLastMs = next;

        if (cornerId === "top-left") {
            Quickshell.execDetached(["hyprctl", "dispatch", "hl.dsp.focus({ workspace = 1 })"]);
        } else if (cornerId === "top-right") {
            Quickshell.execDetached(["sh", "-c", "geom=$(slurp) && grim -g \"$geom\" - | wl-copy"]);
        } else if (cornerId === "bottom-left") {
            Quickshell.execDetached(["ghostty"]);
        } else if (cornerId === "bottom-right") {
            Quickshell.execDetached([Quickshell.env("HOME") + "/.local/bin/claude-sandboxed"]);
        }

        if (scr) {
            const cx = Math.round((scr.x || 0) + (scr.width || 0) / 2);
            const cy = Math.round((scr.y || 0) + (scr.height || 0) / 2);
            Quickshell.execDetached(["hyprctl", "dispatch", "hl.dsp.cursor.move({ x = " + cx + ", y = " + cy + " })"]);
        }
    }

    Variants {
        model: {
            const screens = Quickshell.screens || [];
            const defs = [
                { id: "top-left",     top: true,  bottom: false, left: true,  right: false },
                { id: "top-right",    top: true,  bottom: false, left: false, right: true  },
                { id: "bottom-left",  top: false, bottom: true,  left: true,  right: false },
                { id: "bottom-right", top: false, bottom: true,  left: false, right: true  }
            ];
            const out = [];
            for (let i = 0; i < screens.length; i++) {
                for (let j = 0; j < defs.length; j++) {
                    out.push(Object.assign({ screen: screens[i] }, defs[j]));
                }
            }
            return out;
        }

        delegate: PanelWindow {
            required property var modelData
            screen: modelData.screen
            anchors {
                top: modelData.top
                bottom: modelData.bottom
                left: modelData.left
                right: modelData.right
            }
            implicitWidth: 10
            implicitHeight: 10
            color: "transparent"

            WlrLayershell.layer: WlrLayer.Overlay
            WlrLayershell.namespace: "quickshell:hotcorners"
            WlrLayershell.exclusiveZone: -1
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.NoButton
                onEntered: root.triggerHotCorner(modelData.id, modelData.screen)
            }
        }
    }
}
