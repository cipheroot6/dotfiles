pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import "../core"

PanelWindow {
    id: root

    property bool popupVisible: false

    function toggle() {
        popupVisible = !popupVisible;
    }

    onPopupVisibleChanged: {
        if (popupVisible) {
            errorMessage = "";
            statusMessage = "";
            refreshClock();
            clockTimer.start();
            callVault({ cmd: "status" }, "status");
            focusTimer.restart();
        } else {
            clockTimer.stop();
            // Immediately wipe decrypted data & passphrase whenever popup closes
            lock();
        }
    }

    function lock() {
        unlocked = false;
        passphrase = "";
        entries = [];
        dayGroups = [];
        filteredDays = [];
        selectedDayKey = "";
        searchQuery = "";
        errorMessage = "";
        statusMessage = "";
        editingEntryId = "";
        editingText = "";
        undoStack = [];
        redoStack = [];
        pendingUndoEntry = null;
        pendingRedoEntry = null;
        scrollToBottomPending = false;
        passInput.text = "";
        confirmPassInput.text = "";
        pointInput.text = "";
        searchInput.text = "";
    }

    visible: root.popupVisible || journalMetaball.isVisible
    anchors { top: true; left: true; right: true; bottom: true }
    exclusiveZone: -1
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: popupVisible
        ? WlrKeyboardFocus.OnDemand
        : WlrKeyboardFocus.None
    color: "transparent"

    // ── Clear Frosted Glass palette (matches theme.json / Quickbar) ───────────
    readonly property color clrBg:       "#d810121a"
    readonly property color clrSidebar:  "#0cffffff"
    readonly property color clrRowBg:    "#10ffffff"
    readonly property color clrRowHover: "#1affffff"
    readonly property color clrRowSel:   "#24ffffff"
    readonly property color clrBorder:   "#20e6eaf2"
    readonly property color clrBorderHi: "#44ffffff"
    readonly property color clrText:     "#e6eaf2"
    readonly property color clrMuted:    "#9ca3b8"
    readonly property color clrDim:      "#6b7285"
    readonly property color clrAccent:   "#ffffff"
    readonly property color clrOnAccent: "#10121a"
    readonly property color clrDanger:   "#f38ba8"
    readonly property string fontFamily: "JetBrainsMono Nerd Font Propo"

    readonly property string helperPath: Quickshell.env("HOME") + "/.config/quickshell/dynamic_island/bin/journal_vault.py"

    // ── Vault & Date/Hour State (strictly RAM-only) ───────────────────────────
    property bool vaultInitialized: true
    property string vaultDir: Quickshell.env("HOME") + "/.vault"
    property bool unlocked: false
    property bool busy: false
    property string passphrase: ""
    property var entries: []
    property var dayGroups: []
    property var filteredDays: []
    property string selectedDayKey: ""
    property string todayKey: ""
    property int currentHour24: 0
    property string currentClockText: ""
    property int entryFileCount: 0
    property string searchQuery: ""
    property string errorMessage: ""
    property string statusMessage: ""
    property string pendingOp: ""
    property string editingEntryId: ""
    property string editingText: ""
    property var undoStack: []
    property var redoStack: []
    property var pendingUndoEntry: null
    property var pendingRedoEntry: null
    property bool scrollToBottomPending: false

    function findEntryById(entryId) {
        if (!entryId) return null;
        for (let i = 0; i < entries.length; i++) {
            if (entries[i].entryId === entryId) return entries[i];
        }
        return null;
    }

    function pushUndo(action, clearRedo) {
        if (!action) return;
        const next = undoStack.slice();
        next.push(action);
        if (next.length > 50) next.shift();
        undoStack = next;
        if (clearRedo) redoStack = [];
    }

    function pushRedo(action) {
        if (!action) return;
        const next = redoStack.slice();
        next.push(action);
        if (next.length > 50) next.shift();
        redoStack = next;
    }

    function buildInverseAction(action) {
        if (!action || !action.entryId) return null;
        const cur = findEntryById(action.entryId);
        if (action.type === "add") {
            // Undo will delete this entry; redo restores it from current state
            return cur ? {
                type: "delete",
                entryId: action.entryId,
                title: cur.title || "",
                body: cur.body || "",
                tags: Array.isArray(cur.tags) ? cur.tags.slice() : []
            } : null;
        }
        if (action.type === "edit") {
            // Undo restores old text; redo re-applies current text
            return cur ? {
                type: "edit",
                entryId: action.entryId,
                title: cur.title || "",
                body: cur.body || "",
                tags: Array.isArray(cur.tags) ? cur.tags.slice() : []
            } : null;
        }
        if (action.type === "delete") {
            // Undo restores deleted entry; redo deletes it again
            return { type: "add", entryId: action.entryId };
        }
        return null;
    }

    function performUndo() {
        if (!unlocked || busy || undoStack.length === 0) return;
        const next = undoStack.slice();
        const action = next.pop();
        undoStack = next;
        if (!action || !action.entryId) return;
        pendingRedoEntry = buildInverseAction(action);
        if (action.type === "add") {
            callVault({
                cmd: "delete",
                passphrase: passphrase,
                entryId: action.entryId
            }, "undo");
        } else if (action.type === "edit" || action.type === "delete") {
            callVault({
                cmd: "save",
                passphrase: passphrase,
                op: "update",
                entryId: action.entryId,
                title: action.title || "",
                body: action.body || "",
                tags: action.tags || []
            }, "undo");
        }
    }

    function performRedo() {
        if (!unlocked || busy || redoStack.length === 0) return;
        const next = redoStack.slice();
        const action = next.pop();
        redoStack = next;
        if (!action || !action.entryId) return;
        pendingUndoEntry = buildInverseAction(action);
        if (action.type === "add") {
            callVault({
                cmd: "delete",
                passphrase: passphrase,
                entryId: action.entryId
            }, "redo");
        } else if (action.type === "edit" || action.type === "delete") {
            callVault({
                cmd: "save",
                passphrase: passphrase,
                op: "update",
                entryId: action.entryId,
                title: action.title || "",
                body: action.body || "",
                tags: action.tags || []
            }, "redo");
        }
    }

    function pad2(n) {
        return String(n).padStart(2, "0");
    }

    function h12(h) {
        const mod = h % 12;
        return String(mod === 0 ? 12 : mod);
    }

    function ampm(h) {
        return h >= 12 ? "PM" : "AM";
    }

    function dayKeyFromDate(d) {
        return d.getFullYear() + "-" + pad2(d.getMonth() + 1) + "-" + pad2(d.getDate());
    }

    function parseDayKey(key) {
        const p = String(key || "").split("-");
        if (p.length !== 3) return new Date();
        return new Date(parseInt(p[0], 10), parseInt(p[1], 10) - 1, parseInt(p[2], 10));
    }

    function dayLabel(key) {
        const now = new Date();
        const todayStart = new Date(now.getFullYear(), now.getMonth(), now.getDate()).getTime();
        const d = parseDayKey(key);
        const dStart = new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime();
        const diffDays = Math.round((todayStart - dStart) / 86400000);
        if (diffDays === 0) return "Today";
        if (diffDays === 1) return "Yesterday";
        const mon = ["Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"][d.getMonth()];
        return mon + " " + d.getDate();
    }

    function daySubLabel(key) {
        const d = parseDayKey(key);
        const days = ["Sun","Mon","Tue","Wed","Thu","Fri","Sat"];
        const mon = ["Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"][d.getMonth()];
        return days[d.getDay()] + ", " + mon + " " + d.getDate();
    }

    function hourRangeLabel(h24) {
        const nextH = (h24 + 1) % 24;
        const ap1 = ampm(h24);
        const ap2 = ampm(nextH);
        if (ap1 === ap2) {
            return h12(h24) + ":00 – " + h12(nextH) + ":00 " + ap2;
        }
        return h12(h24) + ":00 " + ap1 + " – " + h12(nextH) + ":00 " + ap2;
    }

    function formatTime12(iso) {
        const d = new Date(iso);
        if (isNaN(d.getTime())) return "--:--";
        return h12(d.getHours()) + ":" + pad2(d.getMinutes()) + " " + ampm(d.getHours());
    }

    function refreshClock() {
        const now = new Date();
        const days = ["Sun","Mon","Tue","Wed","Thu","Fri","Sat"];
        const mon = ["Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"];
        currentClockText = days[now.getDay()] + ", " + mon[now.getMonth()] + " " + now.getDate()
            + "  ·  " + h12(now.getHours()) + ":" + pad2(now.getMinutes()) + " " + ampm(now.getHours());
        todayKey = dayKeyFromDate(now);
        currentHour24 = now.getHours();
    }

    function rebuildDayGroups() {
        refreshClock();
        const dayMap = {};

        // Always keep Today available in sidebar for instant capture
        dayMap[todayKey] = { key: todayKey, count: 0, points: [] };

        for (let i = 0; i < entries.length; i++) {
            const e = entries[i];
            // Anchor entry to its original creation time so edits stay in the same hour slot
            const anchorIso = e.createdAt || e.updatedAt;
            const d = new Date(anchorIso);
            const safeD = isNaN(d.getTime()) ? new Date() : d;
            const dk = dayKeyFromDate(safeD);
            if (!dayMap[dk]) {
                dayMap[dk] = { key: dk, count: 0, points: [] };
            }
            const text = (e.body && String(e.body).trim())
                ? String(e.body).trim()
                : String(e.title || "").trim();
            if (!text) continue;
            dayMap[dk].points.push({
                entryId: e.entryId,
                updatedAt: anchorIso,
                hour24: safeD.getHours(),
                time: formatTime12(anchorIso),
                text: text
            });
            dayMap[dk].count += 1;
        }

        const list = Object.keys(dayMap).map(k => dayMap[k]);
        list.sort((a, b) => String(b.key).localeCompare(String(a.key)));

        dayGroups = list;
        if (!selectedDayKey || !dayMap[selectedDayKey]) {
            selectedDayKey = todayKey;
        }
        applyFilter();
    }

    function buildHourSections(points, dayKey) {
        const hourMap = {};
        for (let i = 0; i < points.length; i++) {
            const p = points[i];
            const h = p.hour24;
            if (!hourMap[h]) hourMap[h] = [];
            hourMap[h].push(p);
        }
        const hours = Object.keys(hourMap).map(k => parseInt(k, 10));
        // Chronological order (earliest hour at top)
        hours.sort((a, b) => a - b);
        const sections = [];
        for (let i = 0; i < hours.length; i++) {
            const h = hours[i];
            const pts = hourMap[h].slice();
            // Points within each hour: oldest -> newest so it reads like a natural log
            pts.sort((a, b) => String(a.updatedAt).localeCompare(String(b.updatedAt)));
            sections.push({
                hour24: h,
                label: hourRangeLabel(h),
                isCurrent: dayKey === todayKey && h === currentHour24,
                points: pts
            });
        }
        return sections;
    }

    function applyFilter() {
        const q = String(searchQuery || "").trim().toLowerCase();
        if (!q) {
            filteredDays = dayGroups.slice();
            return;
        }
        const out = [];
        for (let i = 0; i < dayGroups.length; i++) {
            const dg = dayGroups[i];
            const matched = dg.points.filter(p => p.text.toLowerCase().indexOf(q) !== -1);
            if (matched.length > 0) {
                out.push({ key: dg.key, count: matched.length, points: matched });
            }
        }
        filteredDays = out;
        if (out.length > 0 && !out.some(d => d.key === selectedDayKey)) {
            selectedDayKey = out[0].key;
        }
    }

    function selectedDay() {
        for (let i = 0; i < filteredDays.length; i++) {
            if (filteredDays[i].key === selectedDayKey) return filteredDays[i];
        }
        for (let i = 0; i < dayGroups.length; i++) {
            if (dayGroups[i].key === selectedDayKey) return dayGroups[i];
        }
        return { key: todayKey, count: 0, points: [] };
    }

    function callVault(payload, opName) {
        if (busy) return;
        busy = true;
        pendingOp = opName;
        errorMessage = "";
        vaultProc.requestJson = JSON.stringify(payload) + "\n";
        vaultProc.running = false;
        vaultProc.running = true;
    }

    function submitUnlockOrInit() {
        const pw = passInput.text || "";
        if (!pw) {
            errorMessage = "Enter password";
            return;
        }
        if (!vaultInitialized) {
            if (pw.length < 4) {
                errorMessage = "Minimum 4 characters";
                return;
            }
            if (pw !== (confirmPassInput.text || "")) {
                errorMessage = "Passwords do not match";
                return;
            }
            passphrase = pw;
            callVault({ cmd: "init", passphrase: pw }, "init");
            return;
        }
        passphrase = pw;
        callVault({ cmd: "unlock", passphrase: pw }, "unlock");
    }

    function addPoint() {
        if (!unlocked || busy) return;
        const text = String(pointInput.text || "").trim();
        if (!text) return;

        refreshClock();
        const now = new Date();
        let stamp = now;
        // If user is viewing a past date, attach point to that date with current clock time
        if (selectedDayKey && selectedDayKey !== todayKey) {
            const d = parseDayKey(selectedDayKey);
            stamp = new Date(d.getFullYear(), d.getMonth(), d.getDate(), now.getHours(), now.getMinutes(), now.getSeconds());
        }

        pointInput.text = "";
        callVault({
            cmd: "save",
            passphrase: passphrase,
            op: "create",
            title: dayLabel(dayKeyFromDate(stamp)),
            body: text,
            tags: [],
            updatedAt: stamp.toISOString()
        }, "add");
    }

    function deletePoint(entryId) {
        if (!unlocked || busy || !entryId) return;
        const prev = findEntryById(entryId);
        pendingUndoEntry = prev ? {
            type: "delete",
            entryId: entryId,
            title: prev.title || "",
            body: prev.body || "",
            tags: Array.isArray(prev.tags) ? prev.tags.slice() : []
        } : null;
        callVault({
            cmd: "delete",
            passphrase: passphrase,
            entryId: entryId
        }, "delete");
    }

    function startEdit(entryId, currentText) {
        editingEntryId = entryId || "";
        editingText = currentText || "";
    }

    function cancelEdit() {
        editingEntryId = "";
        editingText = "";
    }

    function saveEdit(entryId, newText) {
        if (!unlocked || busy || !entryId) return;
        const clean = String(newText || "").trim();
        if (!clean) {
            cancelEdit();
            return;
        }
        const prev = findEntryById(entryId);
        pendingUndoEntry = (prev && String(prev.body || "") !== clean) ? {
            type: "edit",
            entryId: entryId,
            title: prev.title || "",
            body: prev.body || "",
            tags: Array.isArray(prev.tags) ? prev.tags.slice() : []
        } : null;
        editingEntryId = "";
        editingText = "";
        callVault({
            cmd: "save",
            passphrase: passphrase,
            op: "update",
            entryId: entryId,
            title: "",
            body: clean,
            tags: []
        }, "edit");
    }

    // ── Subprocess bridge (stdin JSON — passphrase never in argv/env) ─────────
    Process {
        id: vaultProc
        property string requestJson: ""
        command: ["python3", root.helperPath]
        stdinEnabled: true

        onStarted: {
            write(requestJson);
            requestJson = "";
            stdinEnabled = false;
        }

        stdout: StdioCollector {
            onStreamFinished: {
                root.busy = false;
                vaultProc.stdinEnabled = true;
                let resp = null;
                try {
                    resp = JSON.parse(String(text || "").trim());
                } catch (e) {
                    root.errorMessage = "Invalid helper response";
                    if (root.pendingOp === "unlock" || root.pendingOp === "init") {
                        root.passphrase = "";
                    }
                    return;
                }
                if (!resp || !resp.ok) {
                    root.errorMessage = (resp && resp.error) ? resp.error : "Operation failed";
                    root.pendingUndoEntry = null;
                    root.pendingRedoEntry = null;
                    if (root.pendingOp === "unlock" || root.pendingOp === "init") {
                        root.passphrase = "";
                    }
                    return;
                }

                if (root.pendingOp === "status") {
                    root.vaultInitialized = !!resp.initialized;
                    root.vaultDir = resp.vaultDir || root.vaultDir;
                    root.entryFileCount = resp.entryFileCount || 0;
                } else if (root.pendingOp === "init") {
                    root.vaultInitialized = true;
                    root.unlocked = true;
                    root.entries = [];
                    root.entryFileCount = 0;
                    passInput.text = "";
                    confirmPassInput.text = "";
                    root.rebuildDayGroups();
                    root.statusMessage = "Ready";
                    focusTimer.restart();
                } else if (root.pendingOp === "unlock" || root.pendingOp === "refresh" || root.pendingOp === "sync") {
                    root.unlocked = true;
                    root.entries = resp.entries || [];
                    root.entryFileCount = resp.entryFileCount || 0;
                    passInput.text = "";
                    root.rebuildDayGroups();
                    if (root.pendingOp === "unlock") {
                        root.selectedDayKey = root.todayKey;
                        root.statusMessage = "";
                        focusTimer.restart();
                        root.scrollToBottomPending = true;
                    } else if (root.pendingOp === "sync") {
                        root.statusMessage = "Synced";
                    }
                    if (root.scrollToBottomPending) {
                        scrollBottomTimer.restart();
                    }
                } else if (root.pendingOp === "add") {
                    if (resp.record && resp.record.entryId) {
                        root.pushUndo({ type: "add", entryId: resp.record.entryId }, true);
                    }
                    root.scrollToBottomPending = true;
                    root.statusMessage = "Saved · " + root.formatTime12(resp.record.updatedAt);
                    root.callVault({ cmd: "unlock", passphrase: root.passphrase }, "refresh");
                    focusTimer.restart();
                } else if (root.pendingOp === "edit") {
                    if (root.pendingUndoEntry) {
                        root.pushUndo(root.pendingUndoEntry, true);
                        root.pendingUndoEntry = null;
                    }
                    root.statusMessage = "Updated · " + root.formatTime12(resp.record.updatedAt);
                    root.callVault({ cmd: "unlock", passphrase: root.passphrase }, "refresh");
                } else if (root.pendingOp === "delete") {
                    if (root.pendingUndoEntry) {
                        root.pushUndo(root.pendingUndoEntry, true);
                        root.pendingUndoEntry = null;
                    }
                    root.statusMessage = "Removed";
                    root.callVault({ cmd: "unlock", passphrase: root.passphrase }, "refresh");
                } else if (root.pendingOp === "undo") {
                    if (root.pendingRedoEntry) {
                        root.pushRedo(root.pendingRedoEntry);
                        root.pendingRedoEntry = null;
                    }
                    root.statusMessage = "Undone";
                    root.callVault({ cmd: "unlock", passphrase: root.passphrase }, "refresh");
                    focusTimer.restart();
                } else if (root.pendingOp === "redo") {
                    if (root.pendingUndoEntry) {
                        root.pushUndo(root.pendingUndoEntry, false);
                        root.pendingUndoEntry = null;
                    }
                    root.statusMessage = "Redone";
                    root.callVault({ cmd: "unlock", passphrase: root.passphrase }, "refresh");
                    focusTimer.restart();
                }
            }
        }
    }

    Timer {
        id: clockTimer
        interval: 30000
        repeat: true
        onTriggered: root.refreshClock()
    }

    Timer {
        id: focusTimer
        interval: 60
        repeat: false
        onTriggered: {
            if (!root.popupVisible) return;
            if (!root.unlocked) passInput.forceActiveFocus();
            else pointInput.forceActiveFocus();
        }
    }

    Timer {
        id: scrollBottomTimer
        interval: 80
        repeat: false
        onTriggered: {
            root.scrollToBottomPending = false;
            timelineFlick.contentY = Math.max(0, timelineFlick.contentHeight - timelineFlick.height);
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.popupVisible
        onActivated: {
            if (root.editingEntryId) {
                root.cancelEdit();
            } else {
                root.popupVisible = false;
            }
        }
    }

    Shortcut {
        sequence: "Ctrl+Z"
        enabled: root.popupVisible && root.unlocked && !root.editingEntryId
            && (!pointInput.activeFocus || pointInput.text.length === 0)
            && (!searchInput.activeFocus || searchInput.text.length === 0)
        onActivated: root.performUndo()
    }

    Shortcut {
        sequence: "Ctrl+Shift+Z"
        enabled: root.popupVisible && root.unlocked && !root.editingEntryId
            && (!pointInput.activeFocus || pointInput.text.length === 0)
            && (!searchInput.activeFocus || searchInput.text.length === 0)
        onActivated: root.performRedo()
    }

    Shortcut {
        sequence: "Ctrl+Y"
        enabled: root.popupVisible && root.unlocked && !root.editingEntryId
            && (!pointInput.activeFocus || pointInput.text.length === 0)
            && (!searchInput.activeFocus || searchInput.text.length === 0)
        onActivated: root.performRedo()
    }

    // Click outside to close & auto-lock immediately
    MouseArea {
        anchors.fill: parent
        enabled: root.popupVisible
        onPressed: root.popupVisible = false
        z: -1
    }

    // Unified frame sync — quickbar's frameBgWin renders the melted glass surface
    readonly property real screenCenterX: {
        const sw = (root.screen && root.screen.width > 0) ? root.screen.width : 0;
        const w = sw > 0 ? sw : (root.width > 200 ? root.width : 1280);
        return Math.round(w * 0.5);
    }

    MetaballBridge {
        id: journalMetaball
        anchors.fill: parent
        edge: 0
        renderShader: false
        gap: 40
        open: root.popupVisible
        targetWidth: cardAnim.width
        targetHeight: cardAnim.height
        targetCenter: root.screenCenterX
        anchorPos: root.screenCenterX
        anchorHalfWidth: 52
        cardRadius: 20
        fillColor: root.clrBg
        borderColor: root.clrBorder
        accentColor: root.clrAccent
        z: 0
        onOpenChanged: journalFrameSyncTimer.restart()
        onTargetWidthChanged: if (open) journalFrameSyncTimer.restart()
        onTargetHeightChanged: if (open) journalFrameSyncTimer.restart()
        onTargetCenterChanged: if (open) journalFrameSyncTimer.restart()
        Component.onCompleted: journalFrameSyncTimer.restart()
    }

    Timer {
        id: journalFrameSyncTimer
        interval: 16
        repeat: false
        onTriggered: {
            const payload = JSON.stringify({
                open: journalMetaball.open,
                w: Math.round(journalMetaball.targetWidth),
                h: Math.round(journalMetaball.targetHeight),
                cx: Math.round(journalMetaball.targetCenter),
                topOffset: 40
            });
            journalFrameSaveProc.command = [
                "sh", "-c",
                "mkdir -p \"$HOME/.local/state/quickshell\" && printf '%s' \"$1\" > \"$HOME/.local/state/quickshell/journal-frame.json.tmp\" && mv -f \"$HOME/.local/state/quickshell/journal-frame.json.tmp\" \"$HOME/.local/state/quickshell/journal-frame.json\"",
                "sh", payload
            ];
            journalFrameSaveProc.running = false;
            journalFrameSaveProc.running = true;
        }
    }

    Process {
        id: journalFrameSaveProc
    }

    // ── Content Card (melts out of Quickbar center) ───────────────────────────
    Item {
        id: cardAnim
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 40 + journalMetaball.contentOffsetY
        width: root.unlocked ? 760 : 320
        height: root.unlocked ? 480 : (root.vaultInitialized ? (root.errorMessage ? 76 : 56) : (root.errorMessage ? 124 : 104))

        opacity: journalMetaball.contentOpacity
        scale: journalMetaball.contentScale
        visible: journalMetaball.isVisible || root.popupVisible

        Behavior on width { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
        Behavior on height { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        Rectangle {
            anchors.fill: parent
            radius: 20
            color: "transparent"
            border.width: 0
            clip: true

            MouseArea { anchors.fill: parent; z: -1 }

            // ── LOCKED VIEW (minimal: password box + Enter only) ──────────────
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8
                visible: !root.unlocked

                Rectangle {
                    Layout.fillWidth: true
                    height: 36
                    radius: 12
                    color: root.clrRowBg
                    border.width: 1
                    border.color: root.errorMessage ? root.clrDanger : (passInput.activeFocus ? root.clrBorderHi : root.clrBorder)

                    TextInput {
                        id: passInput
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        verticalAlignment: TextInput.AlignVCenter
                        echoMode: TextInput.Password
                        color: root.clrText
                        selectionColor: "#40ffffff"
                        selectedTextColor: root.clrText
                        font.family: root.fontFamily
                        font.pixelSize: 12
                        enabled: !root.busy
                        onAccepted: root.submitUnlockOrInit()

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: root.busy ? "..." : (root.vaultInitialized ? "Password" : "New password")
                            color: root.clrMuted
                            font.family: root.fontFamily
                            font.pixelSize: 11
                            visible: !passInput.text && !passInput.activeFocus
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 36
                    radius: 12
                    color: root.clrRowBg
                    border.width: 1
                    border.color: confirmPassInput.activeFocus ? root.clrBorderHi : root.clrBorder
                    visible: !root.vaultInitialized

                    TextInput {
                        id: confirmPassInput
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        verticalAlignment: TextInput.AlignVCenter
                        echoMode: TextInput.Password
                        color: root.clrText
                        selectionColor: "#40ffffff"
                        selectedTextColor: root.clrText
                        font.family: root.fontFamily
                        font.pixelSize: 12
                        enabled: !root.busy
                        onAccepted: root.submitUnlockOrInit()

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "Confirm password"
                            color: root.clrMuted
                            font.family: root.fontFamily
                            font.pixelSize: 11
                            visible: !confirmPassInput.text && !confirmPassInput.activeFocus
                        }
                    }
                }

                Text {
                    text: root.errorMessage
                    color: root.clrDanger
                    font.family: root.fontFamily
                    font.pixelSize: 10
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    visible: !!root.errorMessage
                }
            }

            // ── UNLOCKED VIEW: DATES SIDEBAR + HOUR-WISE TIMELINE ─────────────
            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                visible: root.unlocked

                // Polished Header
                Item {
                    Layout.fillWidth: true
                    height: 46

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        anchors.rightMargin: 14
                        spacing: 10

                        Text {
                            text: "󰂺"
                            color: root.clrAccent
                            font.family: root.fontFamily
                            font.pixelSize: 14
                        }
                        Text {
                            text: "Journal"
                            color: root.clrText
                            font.family: root.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            width: 3
                            height: 3
                            radius: 1.5
                            color: root.clrDim
                        }
                        Text {
                            text: root.currentClockText
                            color: root.clrMuted
                            font.family: root.fontFamily
                            font.pixelSize: 11
                            Layout.fillWidth: true
                        }
                        Text {
                            text: root.errorMessage ? root.errorMessage : root.statusMessage
                            color: root.errorMessage ? root.clrDanger : root.clrText
                            font.family: root.fontFamily
                            font.pixelSize: 10
                        }
                        Rectangle {
                            visible: root.undoStack.length > 0
                            width: 60
                            height: 26
                            radius: 8
                            color: undoBtn.containsMouse ? root.clrRowHover : root.clrRowBg
                            border.width: 1
                            border.color: undoBtn.containsMouse ? root.clrBorderHi : root.clrBorder
                            opacity: root.busy ? 0.5 : 1.0

                            Text {
                                anchors.centerIn: parent
                                text: "↶ Undo"
                                color: root.clrText
                                font.family: root.fontFamily
                                font.pixelSize: 10
                            }
                            MouseArea {
                                id: undoBtn
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                enabled: !root.busy
                                onClicked: root.performUndo()
                            }
                        }
                        Rectangle {
                            visible: root.redoStack.length > 0
                            width: 60
                            height: 26
                            radius: 8
                            color: redoBtn.containsMouse ? root.clrRowHover : root.clrRowBg
                            border.width: 1
                            border.color: redoBtn.containsMouse ? root.clrBorderHi : root.clrBorder
                            opacity: root.busy ? 0.5 : 1.0

                            Text {
                                anchors.centerIn: parent
                                text: "↷ Redo"
                                color: root.clrText
                                font.family: root.fontFamily
                                font.pixelSize: 10
                            }
                            MouseArea {
                                id: redoBtn
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                enabled: !root.busy
                                onClicked: root.performRedo()
                            }
                        }
                        Rectangle {
                            width: 62
                            height: 26
                            radius: 8
                            color: syncBtn.containsMouse ? root.clrRowHover : root.clrRowBg
                            border.width: 1
                            border.color: syncBtn.containsMouse ? root.clrBorderHi : root.clrBorder
                            opacity: root.busy ? 0.5 : 1.0

                            Text {
                                anchors.centerIn: parent
                                text: root.busy ? "..." : "↻ Sync"
                                color: root.clrText
                                font.family: root.fontFamily
                                font.pixelSize: 10
                            }
                            MouseArea {
                                id: syncBtn
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                enabled: !root.busy
                                onClicked: root.callVault({ cmd: "unlock", passphrase: root.passphrase }, "sync")
                            }
                        }
                        Rectangle {
                            width: 68
                            height: 26
                            radius: 8
                            color: closeBtn.containsMouse ? root.clrRowHover : root.clrRowBg
                            border.width: 1
                            border.color: closeBtn.containsMouse ? root.clrBorderHi : root.clrBorder

                            Text {
                                anchors.centerIn: parent
                                text: "󰌾 Lock"
                                color: root.clrText
                                font.family: root.fontFamily
                                font.pixelSize: 10
                            }
                            MouseArea {
                                id: closeBtn
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.popupVisible = false
                            }
                        }
                    }

                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        height: 1
                        color: root.clrBorder
                    }
                }

                // Body Split
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    // ── LEFT SIDEBAR: DATES ONLY ──────────────────────────────
                    Rectangle {
                        Layout.preferredWidth: 186
                        Layout.fillHeight: true
                        color: root.clrSidebar

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            Rectangle {
                                Layout.fillWidth: true
                                height: 32
                                radius: 9
                                color: root.clrRowBg
                                border.width: 1
                                border.color: searchInput.activeFocus ? root.clrBorderHi : root.clrBorder

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 6

                                    Text {
                                        text: "󰍉"
                                        color: root.clrDim
                                        font.family: root.fontFamily
                                        font.pixelSize: 11
                                    }

                                    TextInput {
                                        id: searchInput
                                        Layout.fillWidth: true
                                        color: root.clrText
                                        selectionColor: "#40ffffff"
                                        selectedTextColor: root.clrText
                                        selectByMouse: true
                                        font.family: root.fontFamily
                                        font.pixelSize: 10
                                        verticalAlignment: TextInput.AlignVCenter
                                        onTextChanged: {
                                            root.searchQuery = text;
                                            root.applyFilter();
                                        }
                                        Text {
                                            anchors.fill: parent
                                            verticalAlignment: Text.AlignVCenter
                                            text: "Search..."
                                            color: root.clrDim
                                            font.family: root.fontFamily
                                            font.pixelSize: 10
                                            visible: !searchInput.text && !searchInput.activeFocus
                                        }
                                    }
                                }
                            }

                            ListView {
                                id: dayList
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 4
                                model: root.filteredDays

                                delegate: Rectangle {
                                    id: dayRow
                                    required property var modelData
                                    width: dayList.width
                                    height: 36
                                    radius: 9
                                    readonly property bool selected: modelData.key === root.selectedDayKey
                                    readonly property bool isToday: modelData.key === root.todayKey
                                    color: selected ? root.clrRowSel : (dayMouse.containsMouse ? root.clrRowHover : "transparent")
                                    border.width: selected ? 1 : 0
                                    border.color: root.clrBorderHi

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 11
                                        anchors.rightMargin: 9
                                        spacing: 6

                                        Text {
                                            text: root.dayLabel(dayRow.modelData.key)
                                            color: dayRow.selected ? root.clrAccent : root.clrText
                                            font.family: root.fontFamily
                                            font.pixelSize: 11
                                            font.weight: (dayRow.selected || dayRow.isToday) ? Font.DemiBold : Font.Normal
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }

                                        Rectangle {
                                            visible: dayRow.modelData.count > 0
                                            width: Math.max(20, cntLbl.implicitWidth + 10)
                                            height: 18
                                            radius: 6
                                            color: dayRow.selected ? "#28ffffff" : "#16ffffff"

                                            Text {
                                                id: cntLbl
                                                anchors.centerIn: parent
                                                text: String(dayRow.modelData.count)
                                                color: dayRow.selected ? root.clrText : root.clrMuted
                                                font.family: root.fontFamily
                                                font.pixelSize: 9
                                            }
                                        }
                                    }

                                    MouseArea {
                                        id: dayMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.selectedDayKey = dayRow.modelData.key;
                                            pointInput.forceActiveFocus();
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.right: parent.right
                            width: 1
                            color: root.clrBorder
                        }
                    }

                    // ── RIGHT PANE: ALL ENTRIES FOR SELECTED DATE, HOUR-WISE ──
                    ColumnLayout {
                        id: rightPane
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.leftMargin: 16
                        Layout.rightMargin: 16
                        Layout.topMargin: 14
                        Layout.bottomMargin: 12
                        spacing: 12

                        readonly property var activeDay: root.selectedDay()
                        readonly property var hourSections: root.buildHourSections(activeDay.points || [], activeDay.key || "")

                        // Selected Date Header
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: root.dayLabel(rightPane.activeDay.key)
                                color: root.clrText
                                font.family: root.fontFamily
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                            }
                            Text {
                                text: root.daySubLabel(rightPane.activeDay.key)
                                color: root.clrDim
                                font.family: root.fontFamily
                                font.pixelSize: 11
                                Layout.fillWidth: true
                                visible: root.dayLabel(rightPane.activeDay.key) === "Today" || root.dayLabel(rightPane.activeDay.key) === "Yesterday"
                            }
                            Item {
                                Layout.fillWidth: true
                                visible: root.dayLabel(rightPane.activeDay.key) !== "Today" && root.dayLabel(rightPane.activeDay.key) !== "Yesterday"
                            }
                            Text {
                                text: (rightPane.activeDay.count || 0) + (rightPane.activeDay.count === 1 ? " entry" : " entries")
                                color: root.clrMuted
                                font.family: root.fontFamily
                                font.pixelSize: 10
                            }
                        }

                        // Quick-add point bar
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Rectangle {
                                Layout.fillWidth: true
                                height: 38
                                radius: 11
                                color: root.clrRowBg
                                border.width: 1
                                border.color: pointInput.activeFocus ? root.clrBorderHi : root.clrBorder

                                TextInput {
                                    id: pointInput
                                    anchors.fill: parent
                                    anchors.leftMargin: 13
                                    anchors.rightMargin: 13
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: root.clrText
                                    selectionColor: "#40ffffff"
                                    selectedTextColor: root.clrText
                                    selectByMouse: true
                                    font.family: root.fontFamily
                                    font.pixelSize: 12
                                    onAccepted: root.addPoint()

                                    Text {
                                        anchors.fill: parent
                                        verticalAlignment: Text.AlignVCenter
                                        text: "•  Write a point and press Enter..."
                                        color: root.clrDim
                                        font.family: root.fontFamily
                                        font.pixelSize: 11
                                        visible: !pointInput.text && !pointInput.activeFocus
                                    }
                                }
                            }

                            Rectangle {
                                width: 64
                                height: 38
                                radius: 11
                                color: addBtn.containsMouse ? "#ebffffff" : root.clrAccent
                                opacity: root.busy ? 0.6 : 1.0

                                Text {
                                    anchors.centerIn: parent
                                    text: root.busy ? "..." : "Add"
                                    color: root.clrOnAccent
                                    font.family: root.fontFamily
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                }
                                MouseArea {
                                    id: addBtn
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    enabled: !root.busy
                                    onClicked: root.addPoint()
                                }
                            }
                        }

                        // Hour-grouped scrollable timeline
                        Flickable {
                            id: timelineFlick
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: width
                            contentHeight: timelineCol.implicitHeight
                            clip: true

                            ColumnLayout {
                                id: timelineCol
                                width: timelineFlick.width
                                spacing: 14

                                Repeater {
                                    model: rightPane.hourSections

                                    delegate: ColumnLayout {
                                        id: hourBlock
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 6

                                        // Hour divider header
                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8

                                            Text {
                                                text: hourBlock.modelData.label
                                                color: hourBlock.modelData.isCurrent ? root.clrText : root.clrMuted
                                                font.family: root.fontFamily
                                                font.pixelSize: 10
                                                font.weight: Font.DemiBold
                                            }
                                            Rectangle {
                                                Layout.fillWidth: true
                                                height: 1
                                                color: root.clrBorder
                                            }
                                            Text {
                                                text: String(hourBlock.modelData.points.length)
                                                color: root.clrDim
                                                font.family: root.fontFamily
                                                font.pixelSize: 9
                                            }
                                        }

                                        // Points in this hour
                                        Repeater {
                                            model: hourBlock.modelData.points

                                            delegate: Rectangle {
                                                id: ptRow
                                                required property var modelData
                                                readonly property bool isEditing: root.editingEntryId === modelData.entryId
                                                Layout.fillWidth: true
                                                implicitHeight: Math.max(36, (isEditing ? editInput.implicitHeight : ptText.implicitHeight) + 14)
                                                radius: 10
                                                color: isEditing ? root.clrRowSel : (ptHover.containsMouse ? root.clrRowHover : root.clrRowBg)
                                                border.width: 1
                                                border.color: (isEditing || ptHover.containsMouse) ? root.clrBorderHi : root.clrBorder

                                                MouseArea {
                                                    id: ptHover
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: ptRow.isEditing ? Qt.IBeamCursor : Qt.PointingHandCursor
                                                    onClicked: {
                                                        if (!ptRow.isEditing) {
                                                            root.startEdit(ptRow.modelData.entryId, ptRow.modelData.text);
                                                        }
                                                    }
                                                }

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 12
                                                    anchors.rightMargin: 8
                                                    spacing: 10

                                                    Text {
                                                        text: ptRow.modelData.time
                                                        color: root.clrMuted
                                                        font.family: root.fontFamily
                                                        font.pixelSize: 10
                                                        Layout.preferredWidth: 56
                                                        Layout.alignment: Qt.AlignVCenter
                                                    }

                                                    Rectangle {
                                                        width: 1
                                                        Layout.fillHeight: true
                                                        Layout.topMargin: 3
                                                        Layout.bottomMargin: 3
                                                        color: root.clrBorder
                                                    }

                                                    Text {
                                                        id: ptText
                                                        visible: !ptRow.isEditing
                                                        text: ptRow.modelData.text
                                                        color: root.clrText
                                                        font.family: root.fontFamily
                                                        font.pixelSize: 12
                                                        wrapMode: Text.Wrap
                                                        Layout.fillWidth: true
                                                        Layout.alignment: Qt.AlignVCenter
                                                    }

                                                    TextInput {
                                                        id: editInput
                                                        visible: ptRow.isEditing
                                                        text: ptRow.isEditing ? root.editingText : ""
                                                        color: root.clrText
                                                        selectionColor: "#40ffffff"
                                                        selectedTextColor: root.clrText
                                                        selectByMouse: true
                                                        font.family: root.fontFamily
                                                        font.pixelSize: 12
                                                        wrapMode: Text.Wrap
                                                        Layout.fillWidth: true
                                                        Layout.alignment: Qt.AlignVCenter
                                                        onVisibleChanged: {
                                                            if (visible) {
                                                                forceActiveFocus();
                                                                cursorPosition = text.length;
                                                            }
                                                        }
                                                        onTextEdited: root.editingText = text
                                                        onAccepted: root.saveEdit(ptRow.modelData.entryId, text)
                                                    }

                                                    Rectangle {
                                                        width: 22
                                                        height: 22
                                                        radius: 6
                                                        color: delPtMouse.containsMouse ? "#33f38ba8" : "transparent"
                                                        opacity: (ptRow.isEditing || ptHover.containsMouse || delPtMouse.containsMouse) ? 1.0 : 0.0

                                                        Behavior on opacity { NumberAnimation { duration: 120 } }

                                                        Text {
                                                            anchors.centerIn: parent
                                                            text: "×"
                                                            color: ptRow.isEditing ? root.clrMuted : root.clrDanger
                                                            font.family: root.fontFamily
                                                            font.pixelSize: 13
                                                        }
                                                        MouseArea {
                                                            id: delPtMouse
                                                            anchors.fill: parent
                                                            hoverEnabled: true
                                                            cursorShape: Qt.PointingHandCursor
                                                            onClicked: {
                                                                if (ptRow.isEditing) {
                                                                    root.cancelEdit();
                                                                } else {
                                                                    root.deletePoint(ptRow.modelData.entryId);
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Empty state for selected date
                            ColumnLayout {
                                anchors.centerIn: parent
                                spacing: 6
                                visible: rightPane.hourSections.length === 0

                                Text {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: "No entries for " + root.dayLabel(rightPane.activeDay.key)
                                    color: root.clrMuted
                                    font.family: root.fontFamily
                                    font.pixelSize: 12
                                }
                                Text {
                                    Layout.alignment: Qt.AlignHCenter
                                    text: "Type a point above and press Enter"
                                    color: root.clrDim
                                    font.family: root.fontFamily
                                    font.pixelSize: 10
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
