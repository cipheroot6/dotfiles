import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cGlass: "#c710121a"
    property color cGlassDeep: "#a6090b10"
    property color cSurface: "#1affffff"
    property color cSurfaceHover: "#28ffffff"
    property color cSurfaceActive: "#36ffffff"
    property color cBorder: "#24e6eaf2"
    property color cBorderStrong: "#66ffffff"
    property color cText: "#e6eaf2"
    property color cSubtext: "#9ca3b8"
    property color cMuted: "#6c7388"
    property color cAccent: "#ffffff"
    property color cOnAccent: "#0d1018"
    property color cDanger: "#f38ba8"
    property color cSuccess: "#a6e3a1"
    property color cWarn: "#f9e2af"
    property color cInfo: "#89dceb"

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
                if (th.panelBg) root.cGlass = th.panelBg;
                if (th.deepBg) root.cGlassDeep = th.deepBg;
                if (th.surface) root.cSurface = th.surface;
                if (th.surfaceHover) root.cSurfaceHover = th.surfaceHover;
                if (th.surfaceActive) root.cSurfaceActive = th.surfaceActive;
                if (th.border) root.cBorder = th.border;
                if (th.borderStrong) root.cBorderStrong = th.borderStrong;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cSubtext = th.subtext;
                if (th.muted) root.cMuted = th.muted;
                if (th.accent) root.cAccent = th.accent;
                if (th.onAccent) root.cOnAccent = th.onAccent;
                if (th.danger) root.cDanger = th.danger;
                if (th.success) root.cSuccess = th.success;
                if (th.warn) root.cWarn = th.warn;
                if (th.info) root.cInfo = th.info;
            } catch (e) {}
        }
    }

    // State
    property bool expanded: false
    property real slideProgress: expanded ? 1.0 : 0.0
    // 0 = Laptop, 1 = Phone
    property int activeTab: 0
    property bool dndEnabled: false
    property bool groupByApp: false
    property string searchQuery: ""
    property bool searchVisible: false
    property var expandedIds: ({})
    property string replyingNotifId: ""
    property string replyDraft: ""
    property string clockText: ""
    property string dateText: ""
    property bool audioMuted: false
    property string toastText: ""

    // Paths
    readonly property string stateDir: Quickshell.env("HOME") + "/.local/state/quickshell"
    readonly property string historyPath: stateDir + "/notifcenter-history.json"
    readonly property string dndPath: stateDir + "/notifcenter-dnd.json"
    readonly property string statusPath: stateDir + "/notifcenter-status.json"
    readonly property string kdeHelperPath: decodeURIComponent(String(Qt.resolvedUrl("kdeconnect_notifs.py")).replace(/^file:\/\//, ""))

    // Laptop notifications (newest first)
    // Each: { id, appName, appIcon, summary, body, urgency, timestamp, read }
    property var laptopNotifs: []
    property int maxLaptopHistory: 150

    // Phone (KDE Connect) state
    property bool phoneAvailable: true
    property bool phoneConnected: false
    property string phoneDeviceId: ""
    property string phoneDeviceName: ""
    property int phoneBattery: -1
    property bool phoneCharging: false
    property string phoneError: ""
    property var phoneNotifs: []
    property bool phoneLoading: false
    property bool phoneBooted: false
    property real lastNotifEventMs: 0
    property int lastNotifUrgency: 1
    property string lastNotifSource: ""

    // Computed counts
    readonly property int laptopUnreadCount: {
        let count = 0;
        for (let i = 0; i < laptopNotifs.length; i++) {
            if (laptopNotifs[i] && !laptopNotifs[i].read) count++;
        }
        return count;
    }
    readonly property int phoneCount: phoneNotifs.length
    readonly property int totalBadgeCount: laptopUnreadCount + phoneCount

    // Filtered lists
    readonly property var filteredLaptopNotifs: {
        const q = searchQuery.trim().toLowerCase();
        const out = [];
        for (let i = 0; i < laptopNotifs.length; i++) {
            const n = laptopNotifs[i];
            if (!n) continue;
            if (q.length > 0) {
                const hay = (String(n.appName || "") + " " + String(n.summary || "") + " " + String(n.body || "")).toLowerCase();
                if (hay.indexOf(q) === -1) continue;
            }
            out.push(n);
        }
        if (!groupByApp) return out;
        // Group by appName while preserving newest-first group order
        const order = [];
        const groups = {};
        for (let i = 0; i < out.length; i++) {
            const app = String(out[i].appName || "Notification");
            if (!groups[app]) {
                groups[app] = [];
                order.push(app);
            }
            groups[app].push(out[i]);
        }
        const grouped = [];
        for (let i = 0; i < order.length; i++) {
            const app = order[i];
            grouped.push({ isGroupHeader: true, appName: app, count: groups[app].length, id: "grp:" + app });
            for (let j = 0; j < groups[app].length; j++) {
                grouped.push(groups[app][j]);
            }
        }
        return grouped;
    }

    readonly property var filteredPhoneNotifs: {
        const q = searchQuery.trim().toLowerCase();
        const out = [];
        for (let i = 0; i < phoneNotifs.length; i++) {
            const n = phoneNotifs[i];
            if (!n) continue;
            if (q.length > 0) {
                const hay = (String(n.appName || "") + " " + String(n.title || "") + " " + String(n.text || "") + " " + String(n.ticker || "")).toLowerCase();
                if (hay.indexOf(q) === -1) continue;
            }
            out.push(n);
        }
        return out;
    }

    Behavior on slideProgress {
        NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
    }

    // ── Helpers ─────────────────────────────────────────────────────────────
    function showToast(msg) {
        toastText = msg;
        toastHideTimer.restart();
    }

    function updateClock() {
        const now = new Date();
        const hh = now.getHours();
        const mm = now.getMinutes();
        clockText = (hh < 10 ? "0" : "") + hh + ":" + (mm < 10 ? "0" : "") + mm;
        const days = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
        const months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
        dateText = days[now.getDay()] + ", " + months[now.getMonth()] + " " + now.getDate();
    }

    function formatRelTime(ts) {
        if (!ts) return "";
        const diffSec = Math.max(0, Math.floor((Date.now() - Number(ts)) / 1000));
        if (diffSec < 60) return "now";
        const mins = Math.floor(diffSec / 60);
        if (mins < 60) return mins + "m";
        const hrs = Math.floor(mins / 60);
        if (hrs < 24) return hrs + "h";
        const days = Math.floor(hrs / 24);
        if (days === 1) return "1d";
        if (days < 7) return days + "d";
        const d = new Date(Number(ts));
        return (d.getMonth() + 1) + "/" + d.getDate();
    }

    function appGlyph(appName) {
        const a = String(appName || "").toLowerCase();
        if (a.indexOf("whatsapp") !== -1) return "󰖣";
        if (a.indexOf("telegram") !== -1) return "";
        if (a.indexOf("discord") !== -1) return "󰙯";
        if (a.indexOf("signal") !== -1) return "󰭹";
        if (a.indexOf("slack") !== -1) return "󰒱";
        if (a.indexOf("mail") !== -1 || a.indexOf("gmail") !== -1 || a.indexOf("thunderbird") !== -1 || a.indexOf("hey") !== -1) return "󰇮";
        if (a.indexOf("spotify") !== -1 || a.indexOf("music") !== -1) return "󰓇";
        if (a.indexOf("firefox") !== -1 || a.indexOf("chrome") !== -1 || a.indexOf("brave") !== -1) return "󰈹";
        if (a.indexOf("battery") !== -1 || a.indexOf("power") !== -1) return "󰁹";
        if (a.indexOf("volume") !== -1 || a.indexOf("audio") !== -1) return "󰕾";
        if (a.indexOf("screenshot") !== -1 || a.indexOf("grim") !== -1) return "󰹑";
        if (a.indexOf("timer") !== -1 || a.indexOf("alarm") !== -1 || a.indexOf("pomodoro") !== -1) return "󰔛";
        if (a.indexOf("calendar") !== -1) return "󰃭";
        if (a.indexOf("kde") !== -1 || a.indexOf("phone") !== -1 || a.indexOf("sms") !== -1 || a.indexOf("message") !== -1) return "󰄜";
        return "󰂚";
    }

    function copyText(txt) {
        if (!txt || String(txt).length === 0) return;
        copyProc.command = ["sh", "-c", "printf '%s' \"$1\" | wl-copy", "sh", String(txt)];
        copyProc.running = false;
        copyProc.running = true;
        showToast("Copied to clipboard");
    }

    function toggleExpandedItem(id) {
        const next = Object.assign({}, expandedIds);
        next[id] = !next[id];
        expandedIds = next;
    }

    // ── Open / Close / Tab control ──────────────────────────────────────────
    function open(tabIdx) {
        if (typeof tabIdx === "number" && (tabIdx === 0 || tabIdx === 1)) {
            activeTab = tabIdx;
        }
        expanded = true;
        writeStatus();
        updateClock();
        refreshAudioMute();
        refreshPhoneNotifications();
        if (activeTab === 0) markAllLaptopRead();
    }

    function close() {
        expanded = false;
        writeStatus();
        replyingNotifId = "";
        replyDraft = "";
    }

    function toggle() {
        if (expanded) close();
        else open(activeTab);
    }

    function switchTab(idx) {
        activeTab = idx;
        replyingNotifId = "";
        replyDraft = "";
        if (idx === 0) {
            markAllLaptopRead();
        } else {
            refreshPhoneNotifications();
        }
    }

    // ── Persistence & Status Broadcast ──────────────────────────────────────
    function writeStatus() {
        const payload = JSON.stringify({
            laptop: laptopUnreadCount,
            laptopTotal: laptopNotifs.length,
            phone: phoneCount,
            total: totalBadgeCount,
            dnd: dndEnabled,
            expanded: expanded,
            connected: phoneConnected,
            deviceName: phoneDeviceName,
            battery: phoneBattery,
            charging: phoneCharging,
            lastEventMs: lastNotifEventMs,
            lastUrgency: lastNotifUrgency,
            lastSource: lastNotifSource
        });
        statusSaveProc.command = [
            "sh", "-c",
            "mkdir -p \"$1\" && printf '%s' \"$3\" > \"$2.tmp\" && mv -f \"$2.tmp\" \"$2\"",
            "sh", stateDir, statusPath, payload
        ];
        statusSaveProc.running = false;
        statusSaveProc.running = true;
    }

    function saveHistory() {
        const trimmed = laptopNotifs.slice(0, maxLaptopHistory);
        const payload = JSON.stringify(trimmed);
        historySaveProc.command = [
            "sh", "-c",
            "mkdir -p \"$1\" && printf '%s' \"$3\" > \"$2.tmp\" && mv -f \"$2.tmp\" \"$2\"",
            "sh", stateDir, historyPath, payload
        ];
        historySaveProc.running = false;
        historySaveProc.running = true;
        writeStatus();
    }

    function loadHistory() {
        historyLoadProc.command = ["sh", "-c", "cat \"$1\" 2>/dev/null || echo '[]'", "sh", historyPath];
        historyLoadProc.running = true;
    }

    function saveDnd() {
        const payload = JSON.stringify({ dnd: dndEnabled });
        dndSaveProc.command = [
            "sh", "-c",
            "mkdir -p \"$1\" && printf '%s' \"$3\" > \"$2.tmp\" && mv -f \"$2.tmp\" \"$2\"",
            "sh", stateDir, dndPath, payload
        ];
        dndSaveProc.running = false;
        dndSaveProc.running = true;
        // Best-effort sync with common notification daemons if present
        dndSyncProc.command = [
            "sh", "-c",
            "if command -v dunstctl >/dev/null 2>&1; then dunstctl set-paused \"$1\" 2>/dev/null || true; fi; " +
            "if command -v makoctl >/dev/null 2>&1; then if [ \"$1\" = \"true\" ]; then makoctl mode -a do-not-disturb 2>/dev/null || true; else makoctl mode -r do-not-disturb 2>/dev/null || true; fi; fi; " +
            "if command -v swaync-client >/dev/null 2>&1; then if [ \"$1\" = \"true\" ]; then swaync-client -dn 2>/dev/null || true; else swaync-client -df 2>/dev/null || true; fi; fi",
            "sh", dndEnabled ? "true" : "false"
        ];
        dndSyncProc.running = false;
        dndSyncProc.running = true;
        writeStatus();
    }

    function loadDnd() {
        dndLoadProc.command = ["sh", "-c", "cat \"$1\" 2>/dev/null || echo '{}'", "sh", dndPath];
        dndLoadProc.running = true;
    }

    function toggleDnd() {
        dndEnabled = !dndEnabled;
        saveDnd();
        showToast(dndEnabled ? "Do Not Disturb ON" : "Do Not Disturb OFF");
    }

    // ── Laptop Notification Actions ─────────────────────────────────────────
    function isKdeConnectNotif(appName, appIcon) {
        const a = String(appName || "").toLowerCase();
        const ic = String(appIcon || "").toLowerCase();
        return a.indexOf("kde connect") !== -1 || a.indexOf("kdeconnect") !== -1 || ic.indexOf("kdeconnect") !== -1;
    }

    function addLaptopNotification(appName, appIcon, summary, body, urgency) {
        const cleanApp = String(appName || "").trim() || "Notification";
        if (isKdeConnectNotif(cleanApp, appIcon)) return;
        const cleanSummary = String(summary || "").trim();
        const cleanBody = String(body || "").trim();
        if (!cleanSummary && !cleanBody) return;

        // Avoid exact duplicate within 1.5s
        const now = Date.now();
        if (laptopNotifs.length > 0) {
            const top = laptopNotifs[0];
            if (top && top.appName === cleanApp && top.summary === cleanSummary && top.body === cleanBody && (now - top.timestamp) < 1500) {
                return;
            }
        }

        const item = {
            id: "l-" + now + "-" + Math.floor(Math.random() * 10000),
            appName: cleanApp,
            appIcon: String(appIcon || ""),
            summary: cleanSummary || cleanApp,
            body: cleanBody,
            urgency: (typeof urgency === "number") ? urgency : 1,
            timestamp: now,
            read: expanded && activeTab === 0
        };
        const next = [item].concat(laptopNotifs);
        if (next.length > maxLaptopHistory) next.length = maxLaptopHistory;
        laptopNotifs = next;
        lastNotifEventMs = Math.max(lastNotifEventMs + 1, now);
        lastNotifUrgency = item.urgency;
        lastNotifSource = "laptop";
        saveHistory();
    }

    function markAllLaptopRead() {
        let changed = false;
        const next = laptopNotifs.map(n => {
            if (!n || n.read) return n;
            changed = true;
            return Object.assign({}, n, { read: true });
        });
        if (changed) {
            laptopNotifs = next;
            saveHistory();
        }
    }

    function dismissLaptopNotif(id) {
        laptopNotifs = laptopNotifs.filter(n => n && n.id !== id);
        saveHistory();
    }

    function clearLaptopNotifs() {
        laptopNotifs = [];
        expandedIds = ({});
        saveHistory();
        showToast("Cleared laptop notifications");
    }

    // ── Phone (KDE Connect) Actions ─────────────────────────────────────────
    function refreshPhoneNotifications() {
        if (phoneListProc.running) return;
        phoneLoading = true;
        phoneListProc.command = ["python3", kdeHelperPath, "list"];
        phoneListProc.running = true;
    }

    function dismissPhoneNotif(devId, notifId) {
        if (!devId || !notifId) return;
        // Optimistic UI removal
        phoneNotifs = phoneNotifs.filter(n => n && n.id !== notifId);
        writeStatus();
        phoneActionProc.command = ["python3", kdeHelperPath, "dismiss", devId, notifId];
        phoneActionProc.running = false;
        phoneActionProc.running = true;
        phoneDeferredRefreshTimer.restart();
    }

    function clearPhoneNotifs() {
        if (!phoneDeviceId) return;
        const devId = phoneDeviceId;
        phoneNotifs = [];
        writeStatus();
        phoneActionProc.command = ["python3", kdeHelperPath, "dismiss-all", devId];
        phoneActionProc.running = false;
        phoneActionProc.running = true;
        phoneDeferredRefreshTimer.restart();
        showToast("Cleared phone notifications");
    }

    function sendPhoneReply(devId, notifId, msg) {
        const clean = String(msg || "").trim();
        if (!devId || !notifId || !clean) return;
        phoneActionProc.command = ["python3", kdeHelperPath, "reply", devId, notifId, clean];
        phoneActionProc.running = false;
        phoneActionProc.running = true;
        replyingNotifId = "";
        replyDraft = "";
        showToast("Reply sent");
        phoneDeferredRefreshTimer.restart();
    }

    function triggerPhoneAction(devId, notifId, actionKey) {
        if (!devId || !notifId || !actionKey) return;
        phoneActionProc.command = ["python3", kdeHelperPath, "action", devId, notifId, actionKey];
        phoneActionProc.running = false;
        phoneActionProc.running = true;
        showToast("Action: " + actionKey);
        phoneDeferredRefreshTimer.restart();
    }

    function pingPhone() {
        if (!phoneDeviceId) return;
        phoneActionProc.command = ["python3", kdeHelperPath, "ping", phoneDeviceId];
        phoneActionProc.running = false;
        phoneActionProc.running = true;
        showToast("Pinged " + (phoneDeviceName || "phone"));
    }

    function ringPhone() {
        if (!phoneDeviceId) return;
        phoneActionProc.command = ["python3", kdeHelperPath, "ring", phoneDeviceId];
        phoneActionProc.running = false;
        phoneActionProc.running = true;
        showToast("Ringing " + (phoneDeviceName || "phone"));
    }

    // ── Quick Controls ──────────────────────────────────────────────────────
    function refreshAudioMute() {
        audioCheckProc.command = ["sh", "-c", "\"$HOME/.config/hypr/scripts/volume.sh\" get 2>/dev/null || true"];
        audioCheckProc.running = false;
        audioCheckProc.running = true;
    }

    function toggleAudioMute() {
        audioToggleProc.command = ["sh", "-c", "\"$HOME/.config/hypr/scripts/volume.sh\" mute 2>/dev/null && \"$HOME/.config/hypr/scripts/volume.sh\" get 2>/dev/null || true"];
        audioToggleProc.running = false;
        audioToggleProc.running = true;
    }

    function openKdeConnectApp() {
        Quickshell.execDetached(["sh", "-c", "kdeconnect-app >/dev/null 2>&1 || kdeconnect-settings >/dev/null 2>&1 &"]);
    }

    // ── D-Bus Monitor Parser (Non-conflicting with Dynamic Island!) ─────────
    QtObject {
        id: dbusParser
        property bool active: false
        property int stage: -1
        property string appName: ""
        property string appIcon: ""
        property string summary: ""
        property string body: ""
        property int urgency: 1

        function reset() {
            active = false;
            stage = -1;
            appName = "";
            appIcon = "";
            summary = "";
            body = "";
            urgency = 1;
        }

        function decodeStr(line) {
            const m = line.match(/^\s*string "(.*)"\s*$/);
            if (!m) return "";
            try {
                return JSON.parse("\"" + m[1] + "\"");
            } catch (e) {
                return m[1].replace(/\\"/g, "\"").replace(/\\\\/g, "\\");
            }
        }

        function commit() {
            root.addLaptopNotification(appName, appIcon, summary, body, urgency);
            reset();
        }

        function handleLine(rawLine) {
            const line = String(rawLine === undefined || rawLine === null ? "" : rawLine).trim();
            if (!line) return;

            if (line.indexOf("member=Notify") !== -1) {
                if (active && (summary || body)) commit();
                reset();
                active = true;
                stage = 0;
                return;
            }
            if (!active) return;

            switch (stage) {
            case 0:
                if (line.startsWith("string ")) {
                    appName = decodeStr(line);
                    stage = 1;
                }
                return;
            case 1:
                if (line.startsWith("uint32 ")) {
                    stage = 2;
                }
                return;
            case 2:
                if (line.startsWith("string ")) {
                    appIcon = decodeStr(line);
                    stage = 3;
                }
                return;
            case 3:
                if (line.startsWith("string ")) {
                    summary = decodeStr(line);
                    stage = 4;
                }
                return;
            case 4:
                if (line.startsWith("string ")) {
                    body = decodeStr(line);
                    stage = 5;
                }
                return;
            case 5:
                if (line.indexOf("string \"urgency\"") !== -1) {
                    stage = 6;
                } else if (line.startsWith("int32 ") || line.startsWith("method ")) {
                    commit();
                }
                return;
            case 6:
                if (line.indexOf("byte ") !== -1) {
                    const bm = line.match(/byte\s+(\d+)/);
                    if (bm) urgency = parseInt(bm[1], 10);
                    stage = 5;
                } else if (line.startsWith("int32 ") || line.startsWith("method ")) {
                    commit();
                }
                return;
            default:
                commit();
            }
        }
    }

    // ── IPC Handler (for bar icon & keybinds) ───────────────────────────────
    IpcHandler {
        target: "notifcenter"
        function toggle() { root.toggle(); }
        function open() { root.open(root.activeTab); }
        function openLaptop() { root.open(0); }
        function openPhone() { root.open(1); }
        function close() { root.close(); }
        function toggleDnd() { root.toggleDnd(); }
        function clearLaptop() { root.clearLaptopNotifs(); }
        function clearPhone() { root.clearPhoneNotifs(); }
        function refreshPhone() { root.refreshPhoneNotifications(); }
    }

    // ── Background Processes & Timers ───────────────────────────────────────
    Process { id: copyProc }
    Process { id: statusSaveProc }
    Process { id: historySaveProc }
    Process { id: dndSaveProc }
    Process { id: dndSyncProc }
    Process { id: phoneActionProc }

    Process {
        id: historyLoadProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    const parsed = JSON.parse(text);
                    if (Array.isArray(parsed)) {
                        const filtered = parsed.filter(n => n && !root.isKdeConnectNotif(n.appName, n.appIcon));
                        root.laptopNotifs = filtered;
                        if (filtered.length !== parsed.length) root.saveHistory();
                    }
                } catch (e) {}
                root.writeStatus();
            }
        }
    }

    Process {
        id: dndLoadProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    const parsed = JSON.parse(text);
                    if (parsed && typeof parsed.dnd === "boolean") {
                        root.dndEnabled = parsed.dnd;
                    }
                } catch (e) {}
                root.writeStatus();
            }
        }
    }

    Process {
        id: phoneListProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                root.phoneLoading = false;
                try {
                    const parsed = JSON.parse(text);
                    if (parsed) {
                        root.phoneAvailable = !!parsed.available;
                        root.phoneConnected = !!parsed.connected;
                        root.phoneDeviceId = String(parsed.deviceId || "");
                        root.phoneDeviceName = String(parsed.deviceName || "");
                        root.phoneBattery = (typeof parsed.battery === "number") ? parsed.battery : -1;
                        root.phoneCharging = !!parsed.charging;
                        root.phoneError = String(parsed.error || "");
                        const nextPhone = Array.isArray(parsed.notifications) ? parsed.notifications : [];
                        if (root.phoneBooted) {
                            const prevIds = ({});
                            for (let i = 0; i < root.phoneNotifs.length; i++) {
                                if (root.phoneNotifs[i] && root.phoneNotifs[i].id)
                                    prevIds[String(root.phoneNotifs[i].id)] = true;
                            }
                            let addedPhone = false;
                            for (let j = 0; j < nextPhone.length; j++) {
                                const pn = nextPhone[j];
                                if (pn && pn.id && !prevIds[String(pn.id)]) {
                                    addedPhone = true;
                                    break;
                                }
                            }
                            if (addedPhone) {
                                root.lastNotifEventMs = Math.max(root.lastNotifEventMs + 1, Date.now());
                                root.lastNotifUrgency = 1;
                                root.lastNotifSource = "phone";
                            }
                        } else {
                            root.phoneBooted = true;
                        }
                        root.phoneNotifs = nextPhone;
                        root.writeStatus();
                    }
                } catch (e) {
                    root.phoneError = "Failed to parse KDE Connect response";
                }
            }
        }
        onExited: root.phoneLoading = false
    }

    Process {
        id: audioCheckProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: root.audioMuted = text.indexOf("[MUTED]") !== -1
        }
    }

    Process {
        id: audioToggleProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                root.audioMuted = text.indexOf("[MUTED]") !== -1;
                root.showToast(root.audioMuted ? "Audio muted" : "Audio unmuted");
            }
        }
    }

    // Listen to desktop notifications without stealing NotificationServer bus name
    Timer {
        id: notifMonRestartTimer
        interval: 1500
        repeat: false
        onTriggered: notifMonitor.running = true
    }

    Process {
        id: notifMonitor
        running: true
        command: ["dbus-monitor", "--session", "type='method_call',interface='org.freedesktop.Notifications',member='Notify'"]
        onExited: notifMonRestartTimer.restart()
        stdout: SplitParser {
            splitMarker: "\n"
            onRead: function(data) { dbusParser.handleLine(data); }
        }
    }

    // Listen to KDE Connect notification signals for instant Phone tab updates
    Timer {
        id: kdeMonRestartTimer
        interval: 2500
        repeat: false
        onTriggered: kdeMonitor.running = true
    }

    Timer {
        id: phoneDeferredRefreshTimer
        interval: 600
        repeat: false
        onTriggered: root.refreshPhoneNotifications()
    }

    Process {
        id: kdeMonitor
        running: true
        command: [
            "dbus-monitor", "--session",
            "type='signal',interface='org.kde.kdeconnect.device.notifications'",
            "type='signal',interface='org.kde.kdeconnect.daemon',member='deviceListChanged'",
            "type='signal',interface='org.kde.kdeconnect.daemon',member='deviceVisibilityChanged'",
            "type='signal',interface='org.kde.kdeconnect.device',member='reachableChanged'"
        ]
        onExited: kdeMonRestartTimer.restart()
        stdout: SplitParser {
            splitMarker: "\n"
            onRead: function(data) {
                const s = String(data || "");
                if (s.indexOf("notificationPosted") !== -1 || s.indexOf("notificationRemoved") !== -1 || s.indexOf("notificationUpdated") !== -1 ||
                    s.indexOf("deviceListChanged") !== -1 || s.indexOf("deviceVisibilityChanged") !== -1 || s.indexOf("reachableChanged") !== -1) {
                    phoneDeferredRefreshTimer.restart();
                }
            }
        }
    }

    Timer {
        interval: 15000
        repeat: true
        running: root.expanded && root.activeTab === 1
        onTriggered: root.refreshPhoneNotifications()
    }

    Timer {
        interval: 60000
        repeat: true
        running: true
        onTriggered: {
            root.updateClock();
        }
    }

    Timer {
        id: toastHideTimer
        interval: 2000
        repeat: false
        onTriggered: root.toastText = ""
    }

    Component.onCompleted: {
        updateClock();
        loadHistory();
        loadDnd();
        refreshPhoneNotifications();
        refreshAudioMute();
    }

    // ── Slide-out Left Sidebar Panel ────────────────────────────────────────
    PanelWindow {
        id: win
        anchors {
            left: true
            top: true
            bottom: true
            right: true
        }
        visible: root.expanded || root.slideProgress > 0.005
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:notifcenter"
        WlrLayershell.keyboardFocus: root.expanded ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None
        WlrLayershell.exclusiveZone: 0

        // Transparent click-to-close backdrop (no dim/blur over the rest of the screen)
        Item {
            anchors.fill: parent

            MouseArea {
                anchors.fill: parent
                enabled: root.expanded
                onClicked: root.close()
            }
        }

        // Main Left Drawer (glass surface rendered by quickbar's unified frameBgWin)
        // Note: PanelWindow already respects bar/rail exclusiveZones (left:32, top:32, bottom:10)
        Rectangle {
            id: drawer
            readonly property int drawerWidth: 356
            width: drawerWidth
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: 6
            anchors.bottomMargin: 6
            x: -24 * (1.0 - root.slideProgress)
            opacity: Math.max(0.0, Math.min(1.0, root.slideProgress * 1.35))
            radius: 0
            color: "transparent"
            border.width: 0
            clip: true

            // Swallow clicks so backdrop doesn't close when clicking inside
            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            // Keyboard handling
            focus: root.expanded
            Keys.onEscapePressed: {
                if (root.replyingNotifId !== "") {
                    root.replyingNotifId = "";
                    root.replyDraft = "";
                } else if (root.searchVisible && root.searchQuery.length > 0) {
                    root.searchQuery = "";
                } else {
                    root.close();
                }
            }
            Keys.onTabPressed: root.switchTab(root.activeTab === 0 ? 1 : 0)

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12

                // ── HEADER ──────────────────────────────────────────────────
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    ColumnLayout {
                        spacing: 1
                        Text {
                            text: root.clockText
                            color: root.cText
                            font.pixelSize: 22
                            font.weight: Font.Bold
                        }
                        Text {
                            text: root.dateText + (root.dndEnabled ? "  ·  DND" : "")
                            color: root.dndEnabled ? root.cWarn : root.cSubtext
                            font.pixelSize: 11
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Search toggle
                    Rectangle {
                        width: 32; height: 32; radius: 10
                        color: root.searchVisible ? root.cSurfaceActive : (searchHover.hovered ? root.cSurfaceHover : root.cSurface)
                        border.width: 1
                        border.color: root.searchVisible ? root.cBorderStrong : root.cBorder
                        Text {
                            anchors.centerIn: parent
                            text: "󰍉"
                            color: root.cText
                            font.pixelSize: 15
                        }
                        HoverHandler { id: searchHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.searchVisible = !root.searchVisible;
                                if (root.searchVisible) searchInput.forceActiveFocus();
                                else root.searchQuery = "";
                            }
                        }
                    }

                    // DND toggle
                    Rectangle {
                        width: 32; height: 32; radius: 10
                        color: root.dndEnabled ? Qt.rgba(249/255, 226/255, 175/255, 0.22) : (dndHover.hovered ? root.cSurfaceHover : root.cSurface)
                        border.width: 1
                        border.color: root.dndEnabled ? root.cWarn : root.cBorder
                        Text {
                            anchors.centerIn: parent
                            text: root.dndEnabled ? "󰂛" : "󰂚"
                            color: root.dndEnabled ? root.cWarn : root.cText
                            font.pixelSize: 15
                        }
                        HoverHandler { id: dndHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.toggleDnd()
                        }
                    }

                    // Close button
                    Rectangle {
                        width: 32; height: 32; radius: 10
                        color: closeHover.hovered ? root.cSurfaceHover : root.cSurface
                        border.width: 1
                        border.color: root.cBorder
                        Text {
                            anchors.centerIn: parent
                            text: "✕"
                            color: root.cSubtext
                            font.pixelSize: 12
                        }
                        HoverHandler { id: closeHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.close()
                        }
                    }
                }

                // ── SEARCH BAR (collapsible) ────────────────────────────────
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.searchVisible ? 36 : 0
                    visible: root.searchVisible
                    radius: 10
                    color: root.cGlassDeep
                    border.width: 1
                    border.color: searchInput.activeFocus ? root.cAccent : root.cBorder

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 6

                        Text { text: "󰍉"; color: root.cSubtext; font.pixelSize: 13 }
                        TextInput {
                            id: searchInput
                            Layout.fillWidth: true
                            color: root.cText
                            font.pixelSize: 12
                            clip: true
                            text: root.searchQuery
                            onTextChanged: root.searchQuery = text
                            Text {
                                anchors.fill: parent
                                text: root.activeTab === 0 ? "Filter laptop notifications..." : "Filter phone notifications..."
                                color: root.cMuted
                                font.pixelSize: 12
                                visible: searchInput.text.length === 0
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                        Text {
                            text: "✕"
                            color: root.cSubtext
                            font.pixelSize: 11
                            visible: root.searchQuery.length > 0
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    searchInput.text = "";
                                    root.searchQuery = "";
                                }
                            }
                        }
                    }
                }

                // ── 2-TAB SWITCHER (Laptop | Phone) ─────────────────────────
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40
                    radius: 12
                    color: root.cGlassDeep
                    border.width: 1
                    border.color: root.cBorder

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        spacing: 4

                        // Laptop tab
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 9
                            color: root.activeTab === 0 ? root.cSurfaceActive : (lapTabHover.hovered ? root.cSurface : "transparent")
                            border.width: root.activeTab === 0 ? 1 : 0
                            border.color: root.cBorderStrong

                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 6
                                Text { text: "󰌢"; color: root.activeTab === 0 ? root.cText : root.cSubtext; font.pixelSize: 14 }
                                Text {
                                    text: "Laptop"
                                    color: root.activeTab === 0 ? root.cText : root.cSubtext
                                    font.pixelSize: 12
                                    font.weight: root.activeTab === 0 ? Font.DemiBold : Font.Normal
                                }
                                Rectangle {
                                    visible: root.laptopNotifs.length > 0
                                    width: Math.max(18, lapBadge.implicitWidth + 8)
                                    height: 17
                                    radius: 9
                                    color: root.laptopUnreadCount > 0 ? root.cAccent : root.cSurfaceHover
                                    Text {
                                        id: lapBadge
                                        anchors.centerIn: parent
                                        text: root.laptopUnreadCount > 0 ? String(root.laptopUnreadCount) : String(root.laptopNotifs.length)
                                        color: root.laptopUnreadCount > 0 ? root.cOnAccent : root.cText
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }
                                }
                            }
                            HoverHandler { id: lapTabHover }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.switchTab(0)
                            }
                        }

                        // Phone tab
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 9
                            color: root.activeTab === 1 ? root.cSurfaceActive : (phTabHover.hovered ? root.cSurface : "transparent")
                            border.width: root.activeTab === 1 ? 1 : 0
                            border.color: root.cBorderStrong

                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 6
                                Text { text: "󰄜"; color: root.activeTab === 1 ? root.cText : root.cSubtext; font.pixelSize: 14 }
                                Text {
                                    text: "Phone"
                                    color: root.activeTab === 1 ? root.cText : root.cSubtext
                                    font.pixelSize: 12
                                    font.weight: root.activeTab === 1 ? Font.DemiBold : Font.Normal
                                }
                                Rectangle {
                                    visible: root.phoneNotifs.length > 0
                                    width: Math.max(18, phBadge.implicitWidth + 8)
                                    height: 17
                                    radius: 9
                                    color: root.cInfo
                                    Text {
                                        id: phBadge
                                        anchors.centerIn: parent
                                        text: String(root.phoneNotifs.length)
                                        color: root.cOnAccent
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }
                                }
                            }
                            HoverHandler { id: phTabHover }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.switchTab(1)
                            }
                        }
                    }
                }

                // ── SUB-TOOLBAR (per tab) ───────────────────────────────────
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    // Laptop toolbar
                    Text {
                        visible: root.activeTab === 0
                        text: root.filteredLaptopNotifs.length + (root.groupByApp ? " items (grouped)" : " recent")
                        color: root.cSubtext
                        font.pixelSize: 11
                    }

                    // Phone toolbar
                    RowLayout {
                        visible: root.activeTab === 1
                        spacing: 6
                        Text {
                            text: root.phoneConnected ? (root.phoneDeviceName || "Phone") : "Disconnected"
                            color: root.phoneConnected ? root.cText : root.cMuted
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                        Text {
                            visible: root.phoneConnected && root.phoneBattery >= 0
                            text: (root.phoneCharging ? " " : "󰁹 ") + root.phoneBattery + "%"
                            color: root.phoneBattery <= 20 && !root.phoneCharging ? root.cDanger : root.cSubtext
                            font.pixelSize: 11
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Group toggle (Laptop)
                    Rectangle {
                        visible: root.activeTab === 0
                        height: 24; radius: 7
                        width: grpText.implicitWidth + 14
                        color: root.groupByApp ? root.cSurfaceActive : root.cSurface
                        border.width: 1
                        border.color: root.groupByApp ? root.cBorderStrong : root.cBorder
                        Text {
                            id: grpText
                            anchors.centerIn: parent
                            text: root.groupByApp ? "󰕮 Grouped" : "󰕬 Group"
                            color: root.cText
                            font.pixelSize: 10
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.groupByApp = !root.groupByApp
                        }
                    }

                    // Ping / Ring / Refresh (Phone)
                    Rectangle {
                        visible: root.activeTab === 1 && root.phoneConnected
                        height: 24; width: 26; radius: 7
                        color: pingHover.hovered ? root.cSurfaceHover : root.cSurface
                        border.width: 1; border.color: root.cBorder
                        Text { anchors.centerIn: parent; text: "󰂞"; color: root.cText; font.pixelSize: 12 }
                        HoverHandler { id: pingHover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.pingPhone() }
                    }
                    Rectangle {
                        visible: root.activeTab === 1 && root.phoneConnected
                        height: 24; width: 26; radius: 7
                        color: ringHover.hovered ? root.cSurfaceHover : root.cSurface
                        border.width: 1; border.color: root.cBorder
                        Text { anchors.centerIn: parent; text: "󰕾"; color: root.cText; font.pixelSize: 12 }
                        HoverHandler { id: ringHover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.ringPhone() }
                    }
                    Rectangle {
                        visible: root.activeTab === 1
                        height: 24; width: 26; radius: 7
                        color: refHover.hovered ? root.cSurfaceHover : root.cSurface
                        border.width: 1; border.color: root.cBorder
                        Text {
                            anchors.centerIn: parent
                            text: "󰑐"
                            color: root.phoneLoading ? root.cAccent : root.cText
                            font.pixelSize: 12
                        }
                        HoverHandler { id: refHover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.refreshPhoneNotifications() }
                    }

                    // Clear All button
                    Rectangle {
                        height: 24; radius: 7
                        width: clrText.implicitWidth + 14
                        visible: (root.activeTab === 0 && root.laptopNotifs.length > 0) || (root.activeTab === 1 && root.phoneNotifs.length > 0)
                        color: clrHover.hovered ? Qt.rgba(243/255, 139/255, 168/255, 0.25) : root.cSurface
                        border.width: 1
                        border.color: clrHover.hovered ? root.cDanger : root.cBorder
                        Text {
                            id: clrText
                            anchors.centerIn: parent
                            text: "Clear all"
                            color: clrHover.hovered ? root.cDanger : root.cSubtext
                            font.pixelSize: 10
                        }
                        HoverHandler { id: clrHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.activeTab === 0) root.clearLaptopNotifs();
                                else root.clearPhoneNotifs();
                            }
                        }
                    }
                }

                // ── CONTENT AREA ────────────────────────────────────────────
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // ── LAPTOP LIST ─────────────────────────────────────────
                    ListView {
                        id: laptopList
                        anchors.fill: parent
                        visible: root.activeTab === 0
                        clip: true
                        spacing: 8
                        model: root.filteredLaptopNotifs
                        boundsBehavior: Flickable.StopAtBounds

                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Item {
                            id: lapDelegate
                            required property var modelData
                            width: laptopList.width
                            height: modelData.isGroupHeader ? 26 : lapCard.implicitHeight

                            // Group header
                            RowLayout {
                                visible: !!lapDelegate.modelData.isGroupHeader
                                anchors.fill: parent
                                anchors.leftMargin: 4
                                anchors.rightMargin: 4
                                spacing: 6
                                Text {
                                    text: root.appGlyph(lapDelegate.modelData.appName)
                                    color: root.cAccent
                                    font.pixelSize: 12
                                }
                                Text {
                                    text: String(lapDelegate.modelData.appName || "")
                                    color: root.cSubtext
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                }
                                Text {
                                    text: "(" + lapDelegate.modelData.count + ")"
                                    color: root.cMuted
                                    font.pixelSize: 10
                                }
                                Rectangle { Layout.fillWidth: true; height: 1; color: root.cBorder }
                            }

                            // Notification card
                            Rectangle {
                                id: lapCard
                                visible: !lapDelegate.modelData.isGroupHeader
                                readonly property bool isExpanded: !!root.expandedIds[lapDelegate.modelData.id]
                                readonly property bool isCritical: lapDelegate.modelData.urgency === 2
                                width: parent.width
                                implicitHeight: lapCol.implicitHeight + 20
                                radius: 14
                                color: lapCardHover.hovered ? root.cSurfaceHover : root.cSurface
                                border.width: 1
                                border.color: isCritical ? Qt.rgba(243/255, 139/255, 168/255, 0.55) : root.cBorder

                                HoverHandler { id: lapCardHover }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.toggleExpandedItem(lapDelegate.modelData.id)
                                }

                                ColumnLayout {
                                    id: lapCol
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 11
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Rectangle {
                                            width: 6; height: 6; radius: 3
                                            color: lapCard.isCritical ? root.cDanger : (lapDelegate.modelData.urgency === 0 ? root.cMuted : root.cAccent)
                                        }
                                        Text {
                                            text: root.appGlyph(lapDelegate.modelData.appName)
                                            color: root.cSubtext
                                            font.pixelSize: 12
                                        }
                                        Text {
                                            text: String(lapDelegate.modelData.appName || "Notification")
                                            color: root.cSubtext
                                            font.pixelSize: 10
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                            Layout.maximumWidth: 160
                                        }
                                        Item { Layout.fillWidth: true }
                                        Text {
                                            text: root.formatRelTime(lapDelegate.modelData.timestamp)
                                            color: root.cMuted
                                            font.pixelSize: 10
                                        }
                                        // Copy button
                                        Text {
                                            text: "󰆏"
                                            color: lapCopyHover.hovered ? root.cText : root.cMuted
                                            font.pixelSize: 12
                                            HoverHandler { id: lapCopyHover }
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    const txt = (lapDelegate.modelData.summary || "") + (lapDelegate.modelData.body ? "\n" + lapDelegate.modelData.body : "");
                                                    root.copyText(txt);
                                                }
                                            }
                                        }
                                        // Dismiss button
                                        Text {
                                            text: "✕"
                                            color: lapDisHover.hovered ? root.cDanger : root.cMuted
                                            font.pixelSize: 11
                                            HoverHandler { id: lapDisHover }
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.dismissLaptopNotif(lapDelegate.modelData.id)
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: String(lapDelegate.modelData.summary || "")
                                        color: root.cText
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: lapCard.isExpanded ? 10 : 2
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        visible: String(lapDelegate.modelData.body || "").length > 0
                                        text: String(lapDelegate.modelData.body || "")
                                        color: root.cSubtext
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: lapCard.isExpanded ? 24 : 3
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        // Empty state
                        ColumnLayout {
                            anchors.centerIn: parent
                            visible: root.filteredLaptopNotifs.length === 0
                            spacing: 6
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: root.dndEnabled ? "󰂛" : "󰂚"
                                color: root.cMuted
                                font.pixelSize: 34
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: root.searchQuery.length > 0 ? "No matching notifications" : "All caught up"
                                color: root.cSubtext
                                font.pixelSize: 13
                                font.weight: Font.Medium
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: root.searchQuery.length > 0 ? "Try a different search term" : "Laptop notifications will appear here"
                                color: root.cMuted
                                font.pixelSize: 11
                            }
                        }
                    }

                    // ── PHONE (KDE CONNECT) LIST ────────────────────────────
                    ListView {
                        id: phoneList
                        anchors.fill: parent
                        visible: root.activeTab === 1
                        clip: true
                        spacing: 8
                        model: root.filteredPhoneNotifs
                        boundsBehavior: Flickable.StopAtBounds

                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            id: phCard
                            required property var modelData
                            readonly property bool isExpanded: !!root.expandedIds[modelData.id]
                            readonly property bool isReplying: root.replyingNotifId === modelData.id
                            readonly property var actionList: Array.isArray(modelData.actions) ? modelData.actions : []
                            width: phoneList.width
                            implicitHeight: phCol.implicitHeight + 20
                            radius: 14
                            color: phCardHover.hovered ? root.cSurfaceHover : root.cSurface
                            border.width: 1
                            border.color: isReplying ? root.cInfo : root.cBorder

                            HoverHandler { id: phCardHover }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.toggleExpandedItem(phCard.modelData.id)
                            }

                            ColumnLayout {
                                id: phCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 11
                                spacing: 5

                                // Top row: app name, silent indicator, copy, dismiss
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    Text {
                                        text: root.appGlyph(phCard.modelData.appName)
                                        color: root.cInfo
                                        font.pixelSize: 12
                                    }
                                    Text {
                                        text: String(phCard.modelData.appName || "Phone")
                                        color: root.cSubtext
                                        font.pixelSize: 10
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                        Layout.maximumWidth: 180
                                    }
                                    Text {
                                        visible: !!phCard.modelData.silent
                                        text: "silent"
                                        color: root.cMuted
                                        font.pixelSize: 9
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: "󰆏"
                                        color: phCopyHover.hovered ? root.cText : root.cMuted
                                        font.pixelSize: 12
                                        HoverHandler { id: phCopyHover }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                const txt = (phCard.modelData.title || "") + (phCard.modelData.text ? "\n" + phCard.modelData.text : "");
                                                root.copyText(txt);
                                            }
                                        }
                                    }
                                    Text {
                                        visible: phCard.modelData.dismissable !== false
                                        text: "✕"
                                        color: phDisHover.hovered ? root.cDanger : root.cMuted
                                        font.pixelSize: 11
                                        HoverHandler { id: phDisHover }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.dismissPhoneNotif(phCard.modelData.deviceId, phCard.modelData.id)
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: String(phCard.modelData.title || phCard.modelData.ticker || "")
                                    color: root.cText
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: phCard.isExpanded ? 10 : 2
                                    elide: Text.ElideRight
                                }

                                Text {
                                    Layout.fillWidth: true
                                    visible: String(phCard.modelData.text || "").length > 0
                                    text: String(phCard.modelData.text || "")
                                    color: root.cSubtext
                                    font.pixelSize: 12
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: phCard.isExpanded ? 30 : 4
                                    elide: Text.ElideRight
                                }

                                // Actions & Reply buttons row
                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    visible: !!phCard.modelData.hasReply || phCard.actionList.length > 0

                                    Rectangle {
                                        visible: !!phCard.modelData.hasReply
                                        height: 24; radius: 7
                                        width: repLbl.implicitWidth + 14
                                        color: phCard.isReplying ? Qt.rgba(137/255, 220/255, 235/255, 0.25) : root.cGlassDeep
                                        border.width: 1
                                        border.color: phCard.isReplying ? root.cInfo : root.cBorder
                                        Text {
                                            id: repLbl
                                            anchors.centerIn: parent
                                            text: "󰑚 Reply"
                                            color: phCard.isReplying ? root.cInfo : root.cText
                                            font.pixelSize: 10
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (phCard.isReplying) {
                                                    root.replyingNotifId = "";
                                                    root.replyDraft = "";
                                                } else {
                                                    root.replyingNotifId = phCard.modelData.id;
                                                    root.replyDraft = "";
                                                    replyInput.forceActiveFocus();
                                                }
                                            }
                                        }
                                    }

                                    Repeater {
                                        model: phCard.actionList
                                        delegate: Rectangle {
                                            required property var modelData
                                            height: 24; radius: 7
                                            width: actLbl.implicitWidth + 14
                                            color: actHover.hovered ? root.cSurfaceActive : root.cGlassDeep
                                            border.width: 1
                                            border.color: root.cBorder
                                            Text {
                                                id: actLbl
                                                anchors.centerIn: parent
                                                text: String(modelData)
                                                color: root.cText
                                                font.pixelSize: 10
                                            }
                                            HoverHandler { id: actHover }
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.triggerPhoneAction(phCard.modelData.deviceId, phCard.modelData.id, String(modelData))
                                            }
                                        }
                                    }
                                }

                                // Inline reply composer
                                Rectangle {
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 34
                                    visible: phCard.isReplying
                                    radius: 9
                                    color: root.cGlassDeep
                                    border.width: 1
                                    border.color: root.cInfo

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 9
                                        anchors.rightMargin: 6
                                        spacing: 6

                                        TextInput {
                                            id: replyInput
                                            Layout.fillWidth: true
                                            color: root.cText
                                            font.pixelSize: 11
                                            clip: true
                                            text: phCard.isReplying ? root.replyDraft : ""
                                            onTextChanged: { if (phCard.isReplying) root.replyDraft = text; }
                                            onAccepted: root.sendPhoneReply(phCard.modelData.deviceId, phCard.modelData.id, replyInput.text)
                                            Text {
                                                anchors.fill: parent
                                                text: "Type reply and press Enter..."
                                                color: root.cMuted
                                                font.pixelSize: 11
                                                visible: replyInput.text.length === 0
                                                verticalAlignment: Text.AlignVCenter
                                            }
                                        }
                                        Rectangle {
                                            width: 24; height: 22; radius: 6
                                            color: root.cInfo
                                            Text { anchors.centerIn: parent; text: "󰒊"; color: root.cOnAccent; font.pixelSize: 11 }
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.sendPhoneReply(phCard.modelData.deviceId, phCard.modelData.id, replyInput.text)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Phone empty / disconnected state
                        ColumnLayout {
                            anchors.centerIn: parent
                            visible: root.filteredPhoneNotifs.length === 0
                            spacing: 6
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: !root.phoneConnected ? "󰄝" : "󰄜"
                                color: root.cMuted
                                font.pixelSize: 34
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: !root.phoneAvailable ? "qdbus6 not found"
                                    : (!root.phoneConnected ? "Phone not connected"
                                    : (root.searchQuery.length > 0 ? "No matching notifications" : "No phone notifications"))
                                color: root.cSubtext
                                font.pixelSize: 13
                                font.weight: Font.Medium
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: !root.phoneAvailable ? "Install qt6-tools for KDE Connect D-Bus"
                                    : (!root.phoneConnected ? "Open KDE Connect on your phone to sync"
                                    : "Active phone notifications appear here live")
                                color: root.cMuted
                                font.pixelSize: 11
                                horizontalAlignment: Text.AlignHCenter
                            }
                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.topMargin: 4
                                visible: !root.phoneConnected && root.phoneAvailable
                                height: 28; radius: 9
                                width: openKdeTxt.implicitWidth + 20
                                color: root.cSurface
                                border.width: 1; border.color: root.cBorderStrong
                                Text {
                                    id: openKdeTxt
                                    anchors.centerIn: parent
                                    text: "Open KDE Connect"
                                    color: root.cText
                                    font.pixelSize: 11
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.openKdeConnectApp()
                                }
                            }
                        }
                    }

                    // Toast feedback pill
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottomMargin: 6
                        visible: root.toastText.length > 0
                        height: 28
                        width: toastLbl.implicitWidth + 22
                        radius: 14
                        color: "#ee1e1e2e"
                        border.width: 1
                        border.color: root.cBorderStrong
                        Text {
                            id: toastLbl
                            anchors.centerIn: parent
                            text: root.toastText
                            color: root.cText
                            font.pixelSize: 11
                        }
                    }
                }

                // ── FOOTER QUICK CONTROLS ───────────────────────────────────
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 42
                    radius: 12
                    color: root.cGlassDeep
                    border.width: 1
                    border.color: root.cBorder

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 5
                        spacing: 5

                        // DND quick chip
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 8
                            color: root.dndEnabled ? Qt.rgba(249/255, 226/255, 175/255, 0.2) : (fDndHover.hovered ? root.cSurfaceHover : root.cSurface)
                            border.width: root.dndEnabled ? 1 : 0
                            border.color: root.cWarn
                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 5
                                Text { text: root.dndEnabled ? "󰂛" : "󰂚"; color: root.dndEnabled ? root.cWarn : root.cText; font.pixelSize: 13 }
                                Text { text: "DND"; color: root.dndEnabled ? root.cWarn : root.cText; font.pixelSize: 11 }
                            }
                            HoverHandler { id: fDndHover }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.toggleDnd() }
                        }

                        // Mute quick chip
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 8
                            color: root.audioMuted ? Qt.rgba(243/255, 139/255, 168/255, 0.2) : (fMuteHover.hovered ? root.cSurfaceHover : root.cSurface)
                            border.width: root.audioMuted ? 1 : 0
                            border.color: root.cDanger
                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 5
                                Text { text: root.audioMuted ? "󰝟" : "󰕾"; color: root.audioMuted ? root.cDanger : root.cText; font.pixelSize: 13 }
                                Text { text: root.audioMuted ? "Muted" : "Audio"; color: root.audioMuted ? root.cDanger : root.cText; font.pixelSize: 11 }
                            }
                            HoverHandler { id: fMuteHover }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.toggleAudioMute() }
                        }

                        // KDE Connect quick chip
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 8
                            color: fKdeHover.hovered ? root.cSurfaceHover : root.cSurface
                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 5
                                Text { text: "󰄜"; color: root.phoneConnected ? root.cSuccess : root.cSubtext; font.pixelSize: 13 }
                                Text { text: "KDE"; color: root.cText; font.pixelSize: 11 }
                            }
                            HoverHandler { id: fKdeHover }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.openKdeConnectApp() }
                        }
                    }
                }
            }
        }
    }
}
