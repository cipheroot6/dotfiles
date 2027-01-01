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
    property string fontUi: "JetBrainsMono Nerd Font Propo"

    // Refined glass hierarchy derived from theme (avoids harsh boxy borders)
    readonly property color cWell: Qt.rgba(0.04, 0.05, 0.09, 0.30)
    readonly property color cCard: Qt.rgba(1, 1, 1, 0.055)
    readonly property color cCardHover: Qt.rgba(1, 1, 1, 0.105)
    readonly property color cCardBorder: Qt.rgba(1, 1, 1, 0.075)
    readonly property color cCardBorderHover: Qt.rgba(1, 1, 1, 0.18)
    readonly property color cHairline: Qt.rgba(1, 1, 1, 0.08)
    readonly property color cChip: Qt.rgba(1, 1, 1, 0.07)
    readonly property color cChipHover: Qt.rgba(1, 1, 1, 0.14)
    readonly property color cChipActive: Qt.rgba(1, 1, 1, 0.18)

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
                if (th.fontUi) root.fontUi = th.fontUi;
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
    property var expandedGroups: ({})
    property string replyingNotifId: ""
    property string replyDraft: ""
    property string clockText: ""
    property string dateText: ""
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
            const items = groups[app];
            const isOpen = !!expandedGroups[app];
            if (items.length === 1) {
                grouped.push(items[0]);
            } else {
                const newest = items[0];
                const preview = (newest.summary && newest.summary.trim().toLowerCase() !== app.trim().toLowerCase())
                    ? newest.summary
                    : (newest.body || newest.summary || "");
                grouped.push({
                    isGroupHeader: true,
                    appName: app,
                    count: items.length,
                    expanded: isOpen,
                    preview: preview,
                    timestamp: newest.timestamp,
                    urgency: items.some(x => x.urgency === 2) ? 2 : 1,
                    id: "grp:" + app
                });
                if (isOpen) {
                    for (let j = 0; j < items.length; j++) {
                        grouped.push(Object.assign({}, items[j], { inGroup: true }));
                    }
                }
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
        if (a.indexOf("network") !== -1 || a.indexOf("wifi") !== -1 || a.indexOf("wi-fi") !== -1 || a.indexOf("nm-") !== -1) return "󰖩";
        if (a.indexOf("bluetooth") !== -1) return "󰂯";
        if (a.indexOf("antigravity") !== -1 || a.indexOf("claude") !== -1 || a.indexOf("ai") !== -1) return "󰧑";
        if (a.indexOf("code") !== -1 || a.indexOf("neovim") !== -1 || a.indexOf("terminal") !== -1 || a.indexOf("ghostty") !== -1 || a.indexOf("kitty") !== -1) return "󰅩";
        if (a.indexOf("download") !== -1 || a.indexOf("update") !== -1) return "󰇚";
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

    function toggleGroup(appName) {
        const next = Object.assign({}, expandedGroups);
        next[appName] = !next[appName];
        expandedGroups = next;
    }

    function dismissLaptopGroup(appName) {
        laptopNotifs = laptopNotifs.filter(n => n && (String(n.appName || "Notification") !== appName));
        const next = Object.assign({}, expandedGroups);
        delete next[appName];
        expandedGroups = next;
        saveHistory();
    }

    // ── Open / Close / Tab control ──────────────────────────────────────────
    function open(tabIdx) {
        if (typeof tabIdx === "number" && (tabIdx === 0 || tabIdx === 1)) {
            activeTab = tabIdx;
        }
        expanded = true;
        writeStatus();
        updateClock();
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
            readonly property int drawerWidth: 316
            width: drawerWidth
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: 0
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
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 2
                anchors.bottomMargin: 12
                spacing: 10

                // ── HEADER ──────────────────────────────────────────────────
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    ColumnLayout {
                        spacing: 2
                        RowLayout {
                            spacing: 8
                            Text {
                                text: root.clockText
                                color: root.cText
                                font.family: root.fontUi
                                font.pixelSize: 25
                                font.weight: Font.Bold
                                font.letterSpacing: -0.5
                            }
                            Rectangle {
                                visible: root.dndEnabled
                                height: 18
                                radius: 9
                                width: dndPillLbl.implicitWidth + 12
                                color: Qt.rgba(249/255, 226/255, 175/255, 0.16)
                                border.width: 1
                                border.color: Qt.rgba(249/255, 226/255, 175/255, 0.4)
                                Text {
                                    id: dndPillLbl
                                    anchors.centerIn: parent
                                    text: "DND"
                                    color: root.cWarn
                                    font.family: root.fontUi
                                    font.pixelSize: 9
                                    font.weight: Font.Bold
                                    font.letterSpacing: 0.6
                                }
                            }
                        }
                        Text {
                            text: root.dateText
                            color: root.cMuted
                            font.family: root.fontUi
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Search toggle
                    Rectangle {
                        width: 30; height: 30; radius: 9
                        color: root.searchVisible ? root.cChipActive : (searchHover.hovered ? root.cChipHover : root.cChip)
                        border.width: 1
                        border.color: root.searchVisible ? root.cCardBorderHover : (searchHover.hovered ? root.cCardBorder : "transparent")
                        Behavior on color { ColorAnimation { duration: 130 } }
                        Behavior on border.color { ColorAnimation { duration: 130 } }
                        Text {
                            anchors.centerIn: parent
                            text: "󰍉"
                            color: root.searchVisible ? root.cText : root.cSubtext
                            font.family: root.fontUi
                            font.pixelSize: 14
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
                        width: 30; height: 30; radius: 9
                        color: root.dndEnabled ? Qt.rgba(249/255, 226/255, 175/255, 0.18) : (dndHover.hovered ? root.cChipHover : root.cChip)
                        border.width: 1
                        border.color: root.dndEnabled ? Qt.rgba(249/255, 226/255, 175/255, 0.45) : (dndHover.hovered ? root.cCardBorder : "transparent")
                        Behavior on color { ColorAnimation { duration: 130 } }
                        Behavior on border.color { ColorAnimation { duration: 130 } }
                        Text {
                            anchors.centerIn: parent
                            text: root.dndEnabled ? "󰂛" : "󰂚"
                            color: root.dndEnabled ? root.cWarn : root.cSubtext
                            font.family: root.fontUi
                            font.pixelSize: 14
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
                        width: 30; height: 30; radius: 9
                        color: closeHover.hovered ? root.cChipHover : root.cChip
                        border.width: 1
                        border.color: closeHover.hovered ? root.cCardBorder : "transparent"
                        Behavior on color { ColorAnimation { duration: 130 } }
                        Text {
                            anchors.centerIn: parent
                            text: "✕"
                            color: closeHover.hovered ? root.cText : root.cSubtext
                            font.pixelSize: 11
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
                    color: root.cWell
                    border.width: 1
                    border.color: searchInput.activeFocus ? root.cCardBorderHover : root.cCardBorder
                    Behavior on border.color { ColorAnimation { duration: 140 } }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 8
                        spacing: 6

                        Text { text: "󰍉"; color: root.cMuted; font.family: root.fontUi; font.pixelSize: 13 }
                        TextInput {
                            id: searchInput
                            Layout.fillWidth: true
                            color: root.cText
                            font.family: root.fontUi
                            font.pixelSize: 12
                            clip: true
                            text: root.searchQuery
                            onTextChanged: root.searchQuery = text
                            Text {
                                anchors.fill: parent
                                text: root.activeTab === 0 ? "Filter laptop notifications..." : "Filter phone notifications..."
                                color: root.cMuted
                                font.family: root.fontUi
                                font.pixelSize: 11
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
                    Layout.preferredHeight: 38
                    radius: 11
                    color: root.cWell
                    border.width: 1
                    border.color: root.cHairline

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 3
                        spacing: 3

                        // Laptop tab
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 8
                            color: root.activeTab === 0 ? root.cChipActive : (lapTabHover.hovered ? root.cChip : "transparent")
                            border.width: root.activeTab === 0 ? 1 : 0
                            border.color: root.cCardBorderHover
                            Behavior on color { ColorAnimation { duration: 140 } }

                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 6
                                Text { text: "󰌢"; color: root.activeTab === 0 ? root.cText : root.cMuted; font.family: root.fontUi; font.pixelSize: 13 }
                                Text {
                                    text: "Laptop"
                                    color: root.activeTab === 0 ? root.cText : root.cSubtext
                                    font.family: root.fontUi
                                    font.pixelSize: 12
                                    font.weight: root.activeTab === 0 ? Font.DemiBold : Font.Normal
                                }
                                Rectangle {
                                    visible: root.laptopNotifs.length > 0
                                    width: Math.max(18, lapBadge.implicitWidth + 8)
                                    height: 16
                                    radius: 8
                                    color: root.laptopUnreadCount > 0 ? root.cAccent : Qt.rgba(1, 1, 1, 0.14)
                                    Text {
                                        id: lapBadge
                                        anchors.centerIn: parent
                                        text: root.laptopUnreadCount > 0 ? String(root.laptopUnreadCount) : String(root.laptopNotifs.length)
                                        color: root.laptopUnreadCount > 0 ? root.cOnAccent : root.cSubtext
                                        font.family: root.fontUi
                                        font.pixelSize: 9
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
                            radius: 8
                            color: root.activeTab === 1 ? root.cChipActive : (phTabHover.hovered ? root.cChip : "transparent")
                            border.width: root.activeTab === 1 ? 1 : 0
                            border.color: root.cCardBorderHover
                            Behavior on color { ColorAnimation { duration: 140 } }

                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 6
                                Text { text: "󰄜"; color: root.activeTab === 1 ? root.cText : root.cMuted; font.family: root.fontUi; font.pixelSize: 13 }
                                Text {
                                    text: "Phone"
                                    color: root.activeTab === 1 ? root.cText : root.cSubtext
                                    font.family: root.fontUi
                                    font.pixelSize: 12
                                    font.weight: root.activeTab === 1 ? Font.DemiBold : Font.Normal
                                }
                                Rectangle {
                                    visible: root.phoneNotifs.length > 0
                                    width: Math.max(18, phBadge.implicitWidth + 8)
                                    height: 16
                                    radius: 8
                                    color: Qt.rgba(1, 1, 1, 0.14)
                                    Text {
                                        id: phBadge
                                        anchors.centerIn: parent
                                        text: String(root.phoneNotifs.length)
                                        color: root.cSubtext
                                        font.family: root.fontUi
                                        font.pixelSize: 9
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
                    Layout.topMargin: 2
                    spacing: 6

                    // Laptop toolbar
                    Text {
                        visible: root.activeTab === 0
                        text: root.laptopNotifs.length === 0
                            ? "No notifications"
                            : (root.laptopNotifs.length + (root.laptopNotifs.length === 1 ? " notification" : " notifications"))
                        color: root.cMuted
                        font.family: root.fontUi
                        font.pixelSize: 10
                        font.weight: Font.Medium
                    }

                    // Phone toolbar
                    RowLayout {
                        visible: root.activeTab === 1
                        spacing: 6
                        Rectangle {
                            width: 6; height: 6; radius: 3
                            color: root.phoneConnected ? root.cSuccess : root.cMuted
                        }
                        Text {
                            text: root.phoneConnected ? (root.phoneDeviceName || "Phone") : "Disconnected"
                            color: root.phoneConnected ? root.cSubtext : root.cMuted
                            font.family: root.fontUi
                            font.pixelSize: 10
                            font.weight: Font.Medium
                        }
                        Text {
                            visible: root.phoneConnected && root.phoneBattery >= 0
                            text: (root.phoneCharging ? " " : "󰁹 ") + root.phoneBattery + "%"
                            color: root.phoneBattery <= 20 && !root.phoneCharging ? root.cDanger : root.cMuted
                            font.family: root.fontUi
                            font.pixelSize: 10
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Group toggle (Laptop)
                    Rectangle {
                        visible: root.activeTab === 0
                        Layout.preferredHeight: 24
                        Layout.preferredWidth: grpRow.implicitWidth + 16
                        radius: 7
                        color: root.groupByApp ? root.cChipHover : (grpHover.hovered ? root.cChip : "transparent")
                        border.width: root.groupByApp ? 1 : 0
                        border.color: root.cCardBorder
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Row {
                            id: grpRow
                            anchors.centerIn: parent
                            spacing: 5
                            Rectangle {
                                width: 5; height: 5; radius: 2.5
                                anchors.verticalCenter: parent.verticalCenter
                                color: root.groupByApp ? root.cAccent : root.cMuted
                                Behavior on color { ColorAnimation { duration: 120 } }
                            }
                            Text {
                                text: root.groupByApp ? "Grouped" : "Group"
                                color: root.groupByApp ? root.cText : root.cSubtext
                                font.family: root.fontUi
                                font.pixelSize: 10
                                font.weight: root.groupByApp ? Font.DemiBold : Font.Medium
                            }
                        }
                        HoverHandler { id: grpHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.groupByApp = !root.groupByApp
                        }
                    }

                    // Ping / Ring / Refresh (Phone)
                    Rectangle {
                        visible: root.activeTab === 1 && root.phoneConnected
                        Layout.preferredHeight: 24
                        Layout.preferredWidth: 24
                        radius: 7
                        color: pingHover.hovered ? root.cChipHover : root.cChip
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Text { anchors.centerIn: parent; text: "󰂞"; color: root.cSubtext; font.family: root.fontUi; font.pixelSize: 11 }
                        HoverHandler { id: pingHover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.pingPhone() }
                    }
                    Rectangle {
                        visible: root.activeTab === 1 && root.phoneConnected
                        Layout.preferredHeight: 24
                        Layout.preferredWidth: 24
                        radius: 7
                        color: ringHover.hovered ? root.cChipHover : root.cChip
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Text { anchors.centerIn: parent; text: "󰕾"; color: root.cSubtext; font.family: root.fontUi; font.pixelSize: 11 }
                        HoverHandler { id: ringHover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.ringPhone() }
                    }
                    Rectangle {
                        visible: root.activeTab === 1
                        Layout.preferredHeight: 24
                        Layout.preferredWidth: 24
                        radius: 7
                        color: refHover.hovered ? root.cChipHover : root.cChip
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Text {
                            anchors.centerIn: parent
                            text: "󰑐"
                            color: root.phoneLoading ? root.cInfo : root.cSubtext
                            font.family: root.fontUi
                            font.pixelSize: 11
                        }
                        HoverHandler { id: refHover }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.refreshPhoneNotifications() }
                    }

                    // Clear All button
                    Rectangle {
                        Layout.preferredHeight: 24
                        Layout.preferredWidth: clrText.implicitWidth + 14
                        radius: 7
                        visible: (root.activeTab === 0 && root.laptopNotifs.length > 0) || (root.activeTab === 1 && root.phoneNotifs.length > 0)
                        color: clrHover.hovered ? Qt.rgba(243/255, 139/255, 168/255, 0.20) : root.cChip
                        border.width: 1
                        border.color: clrHover.hovered ? Qt.rgba(243/255, 139/255, 168/255, 0.45) : "transparent"
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Text {
                            id: clrText
                            anchors.centerIn: parent
                            text: "Clear all"
                            color: clrHover.hovered ? root.cDanger : root.cSubtext
                            font.family: root.fontUi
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

                // Subtle divider between controls and list
                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: root.cHairline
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
                        spacing: 6
                        model: root.filteredLaptopNotifs
                        boundsBehavior: Flickable.StopAtBounds

                        ScrollBar.vertical: ScrollBar {
                            policy: ScrollBar.AsNeeded
                            width: 4
                            contentItem: Rectangle {
                                radius: 2
                                color: Qt.rgba(1, 1, 1, 0.22)
                            }
                            background: Item {}
                        }

                        delegate: Item {
                            id: lapDelegate
                            required property var modelData
                            readonly property bool isGrp: !!modelData.isGroupHeader
                            readonly property bool inGrp: !!modelData.inGroup
                            width: laptopList.width
                            height: isGrp ? grpCard.implicitHeight : lapCard.implicitHeight

                            // Collapsible Group Header Card
                            Rectangle {
                                id: grpCard
                                visible: lapDelegate.isGrp
                                width: parent.width
                                implicitHeight: grpCol.implicitHeight + 18
                                radius: 12
                                color: grpCardHover.hovered ? root.cCardHover : root.cCard
                                border.width: 1
                                border.color: lapDelegate.modelData.expanded ? root.cCardBorderHover : (grpCardHover.hovered ? root.cCardBorderHover : root.cCardBorder)
                                Behavior on color { ColorAnimation { duration: 130 } }
                                Behavior on border.color { ColorAnimation { duration: 130 } }

                                HoverHandler { id: grpCardHover }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.toggleGroup(lapDelegate.modelData.appName)
                                }

                                // Subtle stacked card indicator when collapsed
                                Rectangle {
                                    visible: !lapDelegate.modelData.expanded
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    anchors.bottomMargin: -3
                                    height: 4
                                    radius: 2
                                    color: Qt.rgba(1, 1, 1, 0.04)
                                    border.width: 1
                                    border.color: Qt.rgba(1, 1, 1, 0.06)
                                    z: -1
                                }

                                ColumnLayout {
                                    id: grpCol
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.leftMargin: 11
                                    anchors.rightMargin: 11
                                    anchors.topMargin: 9
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 7

                                        Rectangle {
                                            width: 22; height: 22; radius: 6
                                            color: lapDelegate.modelData.urgency === 2 ? Qt.rgba(243/255, 139/255, 168/255, 0.18) : Qt.rgba(1, 1, 1, 0.09)
                                            Text {
                                                anchors.centerIn: parent
                                                text: root.appGlyph(lapDelegate.modelData.appName)
                                                color: lapDelegate.modelData.urgency === 2 ? root.cDanger : root.cText
                                                font.family: root.fontUi
                                                font.pixelSize: 11
                                            }
                                        }
                                        Text {
                                            text: String(lapDelegate.modelData.appName || "")
                                            color: root.cText
                                            font.family: root.fontUi
                                            font.pixelSize: 11
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                        Rectangle {
                                            height: 16
                                            radius: 8
                                            width: Math.max(18, grpCntLbl.implicitWidth + 8)
                                            color: Qt.rgba(1, 1, 1, 0.14)
                                            Text {
                                                id: grpCntLbl
                                                anchors.centerIn: parent
                                                text: String(lapDelegate.modelData.count || 0)
                                                color: root.cSubtext
                                                font.family: root.fontUi
                                                font.pixelSize: 9
                                                font.weight: Font.Bold
                                            }
                                        }
                                        // Timestamp (hidden on hover) / Dismiss group (shown on hover)
                                        Item {
                                            width: grpCardHover.hovered ? 20 : grpTsLbl.implicitWidth
                                            height: 20
                                            Text {
                                                id: grpTsLbl
                                                anchors.right: parent.right
                                                anchors.verticalCenter: parent.verticalCenter
                                                visible: !grpCardHover.hovered
                                                text: root.formatRelTime(lapDelegate.modelData.timestamp)
                                                color: root.cMuted
                                                font.family: root.fontUi
                                                font.pixelSize: 10
                                            }
                                            Rectangle {
                                                anchors.fill: parent
                                                radius: 6
                                                visible: grpCardHover.hovered
                                                color: grpDisHover.hovered ? Qt.rgba(243/255, 139/255, 168/255, 0.22) : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: grpDisHover.hovered ? root.cDanger : root.cSubtext
                                                    font.pixelSize: 10
                                                }
                                                HoverHandler { id: grpDisHover }
                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: root.dismissLaptopGroup(lapDelegate.modelData.appName)
                                                }
                                            }
                                        }
                                        Text {
                                            text: lapDelegate.modelData.expanded ? "▾" : "▸"
                                            color: root.cMuted
                                            font.family: root.fontUi
                                            font.pixelSize: 12
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        visible: !lapDelegate.modelData.expanded && String(lapDelegate.modelData.preview || "").length > 0
                                        text: String(lapDelegate.modelData.preview || "")
                                        color: root.cSubtext
                                        font.family: root.fontUi
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                        maximumLineCount: 1
                                    }
                                }
                            }

                            // Notification card
                            Rectangle {
                                id: lapCard
                                visible: !lapDelegate.isGrp
                                readonly property bool isExpanded: !!root.expandedIds[lapDelegate.modelData.id]
                                readonly property bool isCritical: lapDelegate.modelData.urgency === 2
                                readonly property string rawSummary: String(lapDelegate.modelData.summary || "")
                                readonly property string rawBody: String(lapDelegate.modelData.body || "")
                                readonly property string rawApp: String(lapDelegate.modelData.appName || "Notification")
                                readonly property bool hideDupSummary: rawSummary.trim().toLowerCase() === rawApp.trim().toLowerCase() && rawBody.length > 0
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.leftMargin: lapDelegate.inGrp ? 12 : 0
                                implicitHeight: lapCol.implicitHeight + 18
                                radius: 12
                                color: lapCardHover.hovered ? root.cCardHover : root.cCard
                                border.width: 1
                                border.color: isCritical ? Qt.rgba(243/255, 139/255, 168/255, 0.5) : (lapCardHover.hovered ? root.cCardBorderHover : root.cCardBorder)
                                Behavior on color { ColorAnimation { duration: 130 } }
                                Behavior on border.color { ColorAnimation { duration: 130 } }

                                HoverHandler { id: lapCardHover }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.toggleExpandedItem(lapDelegate.modelData.id)
                                }

                                // Critical left accent bar
                                Rectangle {
                                    visible: lapCard.isCritical
                                    width: 3
                                    radius: 1.5
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    anchors.leftMargin: 3
                                    anchors.topMargin: 9
                                    anchors.bottomMargin: 9
                                    color: root.cDanger
                                }

                                ColumnLayout {
                                    id: lapCol
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.leftMargin: 11
                                    anchors.rightMargin: 11
                                    anchors.topMargin: 9
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Rectangle {
                                            width: 20; height: 20; radius: 6
                                            visible: !lapDelegate.inGrp
                                            color: lapCard.isCritical ? Qt.rgba(243/255, 139/255, 168/255, 0.18) : Qt.rgba(1, 1, 1, 0.08)
                                            Text {
                                                anchors.centerIn: parent
                                                text: root.appGlyph(lapCard.rawApp)
                                                color: lapCard.isCritical ? root.cDanger : root.cText
                                                font.family: root.fontUi
                                                font.pixelSize: 10
                                            }
                                        }
                                        Text {
                                            text: lapCard.rawApp
                                            color: root.cMuted
                                            font.family: root.fontUi
                                            font.pixelSize: 10
                                            font.weight: Font.Medium
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                        // Right-aligned timestamp at rest; swaps cleanly with Copy/Dismiss on hover
                                        Text {
                                            visible: !lapCardHover.hovered
                                            text: root.formatRelTime(lapDelegate.modelData.timestamp)
                                            color: root.cMuted
                                            font.family: root.fontUi
                                            font.pixelSize: 10
                                        }
                                        Row {
                                            visible: lapCardHover.hovered
                                            spacing: 3
                                            Rectangle {
                                                width: 20; height: 20; radius: 6
                                                color: lapCopyHover.hovered ? Qt.rgba(1, 1, 1, 0.16) : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "󰆏"
                                                    color: lapCopyHover.hovered ? root.cText : root.cSubtext
                                                    font.family: root.fontUi
                                                    font.pixelSize: 11
                                                }
                                                HoverHandler { id: lapCopyHover }
                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: {
                                                        const txt = lapCard.rawSummary + (lapCard.rawBody ? "\n" + lapCard.rawBody : "");
                                                        root.copyText(txt);
                                                    }
                                                }
                                            }
                                            Rectangle {
                                                width: 20; height: 20; radius: 6
                                                color: lapDisHover.hovered ? Qt.rgba(243/255, 139/255, 168/255, 0.22) : "transparent"
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "✕"
                                                    color: lapDisHover.hovered ? root.cDanger : root.cSubtext
                                                    font.pixelSize: 10
                                                }
                                                HoverHandler { id: lapDisHover }
                                                MouseArea {
                                                    anchors.fill: parent
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: root.dismissLaptopNotif(lapDelegate.modelData.id)
                                                }
                                            }
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        visible: !lapCard.hideDupSummary && lapCard.rawSummary.length > 0
                                        text: lapCard.rawSummary
                                        color: root.cText
                                        font.family: root.fontUi
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: lapCard.isExpanded ? 10 : 2
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        visible: lapCard.rawBody.length > 0
                                        text: lapCard.rawBody
                                        color: lapCard.hideDupSummary ? root.cText : root.cSubtext
                                        font.family: root.fontUi
                                        font.pixelSize: lapCard.hideDupSummary ? 12 : 11
                                        font.weight: lapCard.hideDupSummary ? Font.Medium : Font.Normal
                                        lineHeight: 1.2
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
                            spacing: 8
                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                width: 56; height: 56; radius: 28
                                color: root.cChip
                                border.width: 1
                                border.color: root.cHairline
                                Text {
                                    anchors.centerIn: parent
                                    text: root.dndEnabled ? "󰂛" : "󰂚"
                                    color: root.dndEnabled ? root.cWarn : root.cMuted
                                    font.family: root.fontUi
                                    font.pixelSize: 24
                                }
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: root.searchQuery.length > 0 ? "No matching notifications" : "All caught up"
                                color: root.cText
                                font.family: root.fontUi
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: root.searchQuery.length > 0 ? "Try a different search term" : "Laptop notifications will appear here"
                                color: root.cMuted
                                font.family: root.fontUi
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

                        ScrollBar.vertical: ScrollBar {
                            policy: ScrollBar.AsNeeded
                            width: 4
                            contentItem: Rectangle {
                                radius: 2
                                color: Qt.rgba(1, 1, 1, 0.22)
                            }
                            background: Item {}
                        }

                        delegate: Rectangle {
                            id: phCard
                            required property var modelData
                            readonly property bool isExpanded: !!root.expandedIds[modelData.id]
                            readonly property bool isReplying: root.replyingNotifId === modelData.id
                            readonly property var actionList: Array.isArray(modelData.actions) ? modelData.actions : []
                            width: phoneList.width
                            implicitHeight: phCol.implicitHeight + 24
                            radius: 13
                            color: phCardHover.hovered ? root.cCardHover : root.cCard
                            border.width: 1
                            border.color: isReplying ? Qt.rgba(137/255, 220/255, 235/255, 0.55) : (phCardHover.hovered ? root.cCardBorderHover : root.cCardBorder)
                            Behavior on color { ColorAnimation { duration: 130 } }
                            Behavior on border.color { ColorAnimation { duration: 130 } }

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
                                anchors.margins: 12
                                spacing: 5

                                // Top row: app name, silent indicator, copy, dismiss
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 7

                                    Rectangle {
                                        width: 22; height: 22; radius: 7
                                        color: Qt.rgba(137/255, 220/255, 235/255, 0.14)
                                        Text {
                                            anchors.centerIn: parent
                                            text: root.appGlyph(phCard.modelData.appName)
                                            color: root.cInfo
                                            font.family: root.fontUi
                                            font.pixelSize: 11
                                        }
                                    }
                                    Text {
                                        text: String(phCard.modelData.appName || "Phone")
                                        color: root.cSubtext
                                        font.family: root.fontUi
                                        font.pixelSize: 10
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                        Layout.maximumWidth: 160
                                    }
                                    Text {
                                        visible: !!phCard.modelData.silent
                                        text: "silent"
                                        color: root.cMuted
                                        font.family: root.fontUi
                                        font.pixelSize: 9
                                    }
                                    Item { Layout.fillWidth: true }
                                    Row {
                                        visible: phCardHover.hovered
                                        spacing: 3
                                        Rectangle {
                                            width: 20; height: 20; radius: 6
                                            color: phCopyHover.hovered ? Qt.rgba(1, 1, 1, 0.16) : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "󰆏"
                                                color: phCopyHover.hovered ? root.cText : root.cSubtext
                                                font.family: root.fontUi
                                                font.pixelSize: 11
                                            }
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
                                        Rectangle {
                                            visible: phCard.modelData.dismissable !== false
                                            width: 20; height: 20; radius: 6
                                            color: phDisHover.hovered ? Qt.rgba(243/255, 139/255, 168/255, 0.22) : "transparent"
                                            Text {
                                                anchors.centerIn: parent
                                                text: "✕"
                                                color: phDisHover.hovered ? root.cDanger : root.cSubtext
                                                font.pixelSize: 10
                                            }
                                            HoverHandler { id: phDisHover }
                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.dismissPhoneNotif(phCard.modelData.deviceId, phCard.modelData.id)
                                            }
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: String(phCard.modelData.title || phCard.modelData.ticker || "")
                                    color: root.cText
                                    font.family: root.fontUi
                                    font.pixelSize: 12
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
                                    font.family: root.fontUi
                                    font.pixelSize: 11
                                    lineHeight: 1.25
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
                                        color: phCard.isReplying ? Qt.rgba(137/255, 220/255, 235/255, 0.22) : (repHover.hovered ? root.cChipHover : root.cChip)
                                        border.width: 1
                                        border.color: phCard.isReplying ? Qt.rgba(137/255, 220/255, 235/255, 0.55) : root.cCardBorder
                                        Behavior on color { ColorAnimation { duration: 120 } }
                                        Text {
                                            id: repLbl
                                            anchors.centerIn: parent
                                            text: "󰑚 Reply"
                                            color: phCard.isReplying ? root.cInfo : root.cText
                                            font.family: root.fontUi
                                            font.pixelSize: 10
                                        }
                                        HoverHandler { id: repHover }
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
                                            color: actHover.hovered ? root.cChipHover : root.cChip
                                            border.width: 1
                                            border.color: root.cCardBorder
                                            Behavior on color { ColorAnimation { duration: 120 } }
                                            Text {
                                                id: actLbl
                                                anchors.centerIn: parent
                                                text: String(modelData)
                                                color: root.cText
                                                font.family: root.fontUi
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
                                    color: root.cWell
                                    border.width: 1
                                    border.color: Qt.rgba(137/255, 220/255, 235/255, 0.55)

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 9
                                        anchors.rightMargin: 6
                                        spacing: 6

                                        TextInput {
                                            id: replyInput
                                            Layout.fillWidth: true
                                            color: root.cText
                                            font.family: root.fontUi
                                            font.pixelSize: 11
                                            clip: true
                                            text: phCard.isReplying ? root.replyDraft : ""
                                            onTextChanged: { if (phCard.isReplying) root.replyDraft = text; }
                                            onAccepted: root.sendPhoneReply(phCard.modelData.deviceId, phCard.modelData.id, replyInput.text)
                                            Text {
                                                anchors.fill: parent
                                                text: "Type reply and press Enter..."
                                                color: root.cMuted
                                                font.family: root.fontUi
                                                font.pixelSize: 11
                                                visible: replyInput.text.length === 0
                                                verticalAlignment: Text.AlignVCenter
                                            }
                                        }
                                        Rectangle {
                                            width: 24; height: 22; radius: 6
                                            color: root.cInfo
                                            Text { anchors.centerIn: parent; text: "󰒊"; color: root.cOnAccent; font.family: root.fontUi; font.pixelSize: 11 }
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
                            spacing: 8
                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                width: 56; height: 56; radius: 28
                                color: root.cChip
                                border.width: 1
                                border.color: root.cHairline
                                Text {
                                    anchors.centerIn: parent
                                    text: !root.phoneConnected ? "󰄝" : "󰄜"
                                    color: root.cMuted
                                    font.family: root.fontUi
                                    font.pixelSize: 24
                                }
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: !root.phoneAvailable ? "qdbus6 not found"
                                    : (!root.phoneConnected ? "Phone not connected"
                                    : (root.searchQuery.length > 0 ? "No matching notifications" : "No phone notifications"))
                                color: root.cText
                                font.family: root.fontUi
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }
                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: !root.phoneAvailable ? "Install qt6-tools for KDE Connect D-Bus"
                                    : (!root.phoneConnected ? "Open KDE Connect on your phone to sync"
                                    : "Active phone notifications appear here live")
                                color: root.cMuted
                                font.family: root.fontUi
                                font.pixelSize: 11
                                horizontalAlignment: Text.AlignHCenter
                            }
                            Rectangle {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.topMargin: 4
                                visible: !root.phoneConnected && root.phoneAvailable
                                height: 28; radius: 9
                                width: openKdeTxt.implicitWidth + 22
                                color: openKdeHover.hovered ? root.cChipHover : root.cChip
                                border.width: 1; border.color: root.cCardBorderHover
                                Behavior on color { ColorAnimation { duration: 120 } }
                                Text {
                                    id: openKdeTxt
                                    anchors.centerIn: parent
                                    text: "Open KDE Connect"
                                    color: root.cText
                                    font.family: root.fontUi
                                    font.pixelSize: 11
                                }
                                HoverHandler { id: openKdeHover }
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
                        anchors.bottomMargin: 8
                        opacity: root.toastText.length > 0 ? 1.0 : 0.0
                        visible: opacity > 0.01
                        height: 28
                        width: toastLbl.implicitWidth + 24
                        radius: 14
                        color: Qt.rgba(0.05, 0.06, 0.09, 0.88)
                        border.width: 1
                        border.color: root.cCardBorderHover
                        Behavior on opacity { NumberAnimation { duration: 160 } }
                        Text {
                            id: toastLbl
                            anchors.centerIn: parent
                            text: root.toastText
                            color: root.cText
                            font.family: root.fontUi
                            font.pixelSize: 11
                        }
                    }
                }
            }
        }
    }
}
