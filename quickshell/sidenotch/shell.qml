import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Layouts

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cGlass: "#c710121a"
    property color cHandle: "#c710121a"
    property color cSurface: "#1affffff"
    property color cSurfaceHover: "#28ffffff"
    property color cSurfaceActive: "#36ffffff"
    property color cBorder: "#24e6eaf2"
    property color cBorderStrong: "#66ffffff"
    property color cText: "#e6eaf2"
    property color cSubtext: "#9ca3b8"
    property color cAccent: "#ffffff"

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
                if (th.panelBg) { root.cGlass = th.panelBg; root.cHandle = th.panelBg; }
                if (th.surface) root.cSurface = th.surface;
                if (th.surfaceHover) root.cSurfaceHover = th.surfaceHover;
                if (th.surfaceActive) root.cSurfaceActive = th.surfaceActive;
                if (th.border) root.cBorder = th.border;
                if (th.borderStrong) root.cBorderStrong = th.borderStrong;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cSubtext = th.subtext;
                if (th.accent) root.cAccent = th.accent;
            } catch (e) {}
        }
    }
    // 0 = Sketchpad, 1 = Notepad, 2 = Timer / Stopwatch / Pomodoro, 3 = Alarm
    property bool expanded: false
    property int activeTab: 0
    property bool handleVisible: expanded

    // Notepad state
    property var noteTabs: [{ id: 1, title: "Note 1", content: "" }]
    property int noteActiveIdx: 0
    property bool noteDirty: false
    property bool noteLoaded: false
    readonly property string noteStorePath: Quickshell.env("HOME") + "/.local/state/quickshell/sidenotch-notes.json"
    readonly property string legacyNotePath: Quickshell.env("HOME") + "/.local/state/quickshell/sidenotch-notes.txt"

    // Focus tab state: 0 = Timer, 1 = Stopwatch, 2 = Pomodoro
    property int focusMode: 2
    property bool focusSettingsOpen: false

    // Timer state (seconds)
    property int timerDuration: 300
    property int timerRemaining: 300
    property bool timerRunning: false

    // Stopwatch state (deciseconds)
    property int swDecis: 0
    property bool swRunning: false
    property var swLaps: []

    // Pomodoro state (0 = Work, 1 = Short, 2 = Long)
    property int pomoWorkMins: 25
    property int pomoShortMins: 5
    property int pomoLongMins: 15
    property int pomoSessions: 4
    property int pomoPhase: 0
    property int pomoRemaining: 1500
    property bool pomoRunning: false
    property int pomoDoneCount: 0

    // Alarm state
    // Each alarm: { id, hour, minute, label, enabled, days: [0..6] (0=Sun..6=Sat) }
    property var alarms: []
    property bool alarmAdding: false
    property int alarmDraftHour: 7
    property int alarmDraftMinute: 0
    property string alarmDraftLabel: ""
    property var alarmDraftDays: []
    property string alarmClockText: ""
    property string lastAlarmMinuteKey: ""
    property var ringingAlarm: null
    property var snoozeTargetMs: 0
    property string snoozeLabel: ""
    readonly property string alarmStorePath: Quickshell.env("HOME") + "/.local/state/quickshell/sidenotch-alarms.json"
    readonly property string liveStatePath: Quickshell.env("HOME") + "/.local/state/quickshell/sidenotch-live.json"
    readonly property string alarmSoundPath: "/usr/share/sounds/freedesktop/stereo/alarm-clock-elapsed.oga"
    property string lastLiveJson: ""
    property int snoozeDurationMs: 0

    // Sketchpad state
    property var strokes: []       // [{ color, width, eraser, points: [{x, y}] }]
    property var redoStack: []
    property var currentStroke: null
    property bool eraserMode: false
    property color penColor: "#ffffff"
    property int penWidth: 4
    property int eraserWidth: 16
    property int sketchCanvasHeight: 1200
    readonly property string sketchStorePath: Quickshell.env("HOME") + "/.local/state/quickshell/sidenotch-sketch.json"
    property var penPalette: [
        "#ffffff", "#d4d4d8", "#a1a1aa",
        "#f38ba8", "#fab387", "#f9e2af",
        "#a6e3a1", "#89dceb", "#89b4fa", "#cba6f7"
    ]

    function fmtMMSS(secs) {
        const s = Math.max(0, Math.floor(secs));
        const m = Math.floor(s / 60);
        const r = s % 60;
        return (m < 10 ? "0" : "") + m + ":" + (r < 10 ? "0" : "") + r;
    }

    function fmtStopwatch(decis) {
        const total = Math.max(0, Math.floor(decis));
        const d = total % 10;
        const secs = Math.floor(total / 10);
        const m = Math.floor(secs / 60);
        const s = secs % 60;
        return (m < 10 ? "0" : "") + m + ":" + (s < 10 ? "0" : "") + s + "." + d;
    }

    function notifyUser(title, body) {
        notifyProc.command = ["notify-send", "-u", "normal", title, body];
        notifyProc.running = true;
    }

    function pad2(n) {
        const v = Math.max(0, Math.floor(n));
        return (v < 10 ? "0" : "") + v;
    }

    function fmtAlarmTime(h, m) {
        return pad2(h) + ":" + pad2(m);
    }

    function fmtAlarmDays(days) {
        if (!days || days.length === 0) return "Once";
        if (days.length === 7) return "Daily";
        const sorted = days.slice().sort((a, b) => a - b);
        const key = sorted.join(",");
        if (key === "1,2,3,4,5") return "Weekdays";
        if (key === "0,6") return "Weekends";
        const names = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
        return sorted.map(d => names[d]).join(" ");
    }

    function loadAlarms() {
        alarmLoadProc.command = ["sh", "-c", "cat \"$1\" 2>/dev/null || echo '[]'", "sh", alarmStorePath];
        alarmLoadProc.running = true;
    }

    function saveAlarms() {
        const json = JSON.stringify(alarms);
        alarmSaveProc.command = ["sh", "-c", "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1\"", "sh", alarmStorePath, json];
        alarmSaveProc.running = true;
    }

    function openAlarmDraft() {
        const now = new Date();
        now.setMinutes(now.getMinutes() + 5);
        alarmDraftHour = now.getHours();
        alarmDraftMinute = now.getMinutes();
        alarmDraftLabel = "";
        alarmDraftDays = [];
        alarmAdding = true;
        alarmHhInput.text = pad2(alarmDraftHour);
        alarmMmInput.text = pad2(alarmDraftMinute);
        alarmLabelInput.text = "";
        alarmHhInput.forceActiveFocus();
        alarmHhInput.selectAll();
    }

    function toggleDraftDay(dayIdx) {
        const next = alarmDraftDays.slice();
        const pos = next.indexOf(dayIdx);
        if (pos >= 0) next.splice(pos, 1);
        else next.push(dayIdx);
        alarmDraftDays = next;
    }

    function addAlarmFromDraft(hhText, mmText) {
        const h = Math.max(0, Math.min(23, parseInt(hhText, 10)));
        const m = Math.max(0, Math.min(59, parseInt(mmText, 10)));
        const finalH = isNaN(h) ? alarmDraftHour : h;
        const finalM = isNaN(m) ? alarmDraftMinute : m;
        const item = {
            id: Date.now(),
            hour: finalH,
            minute: finalM,
            label: alarmDraftLabel.trim(),
            enabled: true,
            days: alarmDraftDays.slice().sort((a, b) => a - b)
        };
        const next = alarms.concat([item]);
        next.sort((a, b) => (a.hour * 60 + a.minute) - (b.hour * 60 + b.minute));
        alarms = next;
        alarmAdding = false;
        saveAlarms();
    }

    function toggleAlarmEnabled(id) {
        alarms = alarms.map(a => a.id === id ? Object.assign({}, a, { enabled: !a.enabled }) : a);
        saveAlarms();
    }

    function deleteAlarm(id) {
        alarms = alarms.filter(a => a.id !== id);
        if (ringingAlarm && ringingAlarm.id === id) dismissAlarm();
        saveAlarms();
    }

    function playAlarmSound() {
        alarmSoundProc.command = ["sh", "-c", "pw-play \"$1\" || paplay \"$1\"", "sh", alarmSoundPath];
        alarmSoundProc.running = true;
    }

    function fireQuickbarPlasma(tone, where) {
        Quickshell.execDetached([
            "qs", "ipc", "-p",
            Quickshell.env("HOME") + "/.config/quickshell/quickbar/shell.qml",
            "call", "plasma", "fire", tone || "critical", where || "alarm"
        ]);
    }

    function triggerAlarm(alarmObj) {
        ringingAlarm = alarmObj;
        activeTab = 3;
        expanded = true;
        playAlarmSound();
        fireQuickbarPlasma("critical", "alarm");
        notifyUser("Alarm", (alarmObj.label ? alarmObj.label + " — " : "") + fmtAlarmTime(alarmObj.hour, alarmObj.minute));
    }

    function dismissAlarm() {
        ringingAlarm = null;
        snoozeTargetMs = 0;
        snoozeLabel = "";
        if (alarmSoundProc.running) alarmSoundProc.running = false;
    }

    function snoozeAlarm(mins) {
        const lbl = ringingAlarm && ringingAlarm.label ? ringingAlarm.label : "Snoozed Alarm";
        ringingAlarm = null;
        if (alarmSoundProc.running) alarmSoundProc.running = false;
        snoozeDurationMs = mins * 60 * 1000;
        snoozeTargetMs = Date.now() + snoozeDurationMs;
        snoozeLabel = lbl;
        syncLiveState();
    }

    function checkAlarms() {
        const now = new Date();
        if (expanded && activeTab === 3) {
            alarmClockText = pad2(now.getHours()) + ":" + pad2(now.getMinutes()) + ":" + pad2(now.getSeconds());
        }

        // Check snooze target
        if (snoozeTargetMs > 0 && now.getTime() >= snoozeTargetMs) {
            const lbl = snoozeLabel;
            snoozeTargetMs = 0;
            snoozeLabel = "";
            triggerAlarm({
                id: -1,
                hour: now.getHours(),
                minute: now.getMinutes(),
                label: lbl,
                enabled: false,
                days: []
            });
            return;
        }

        const key = now.getFullYear() + "-" + now.getMonth() + "-" + now.getDate() + "-" + now.getHours() + "-" + now.getMinutes();
        if (key === lastAlarmMinuteKey) return;
        lastAlarmMinuteKey = key;

        const h = now.getHours();
        const m = now.getMinutes();
        const d = now.getDay();
        let changed = false;
        let matched = null;
        const nextAlarms = alarms.map(a => {
            if (!a.enabled) return a;
            if (a.hour !== h || a.minute !== m) return a;
            const dayOk = !a.days || a.days.length === 0 || a.days.indexOf(d) >= 0;
            if (!dayOk) return a;
            matched = a;
            if (!a.days || a.days.length === 0) {
                changed = true;
                return Object.assign({}, a, { enabled: false });
            }
            return a;
        });

        if (changed) {
            alarms = nextAlarms;
            saveAlarms();
        }
        if (matched) triggerAlarm(matched);
    }

    function syncLiveState() {
        const items = [];
        // Priority: ringing alarm > timer > pomodoro > stopwatch > snooze
        if (ringingAlarm !== null) {
            items.push({
                type: "alarm",
                state: "ringing",
                label: ringingAlarm.label || "Alarm",
                time: fmtAlarmTime(ringingAlarm.hour, ringingAlarm.minute),
                progress: 1.0,
                color: "#f38ba8",
                urgent: true
            });
        }
        if (timerRunning) {
            const p = timerDuration > 0 ? Math.max(0, Math.min(1, timerRemaining / timerDuration)) : 0;
            items.push({
                type: "timer",
                state: "running",
                label: "Timer",
                time: fmtMMSS(timerRemaining),
                duration: timerDuration,
                remaining: timerRemaining,
                endMs: Date.now() + timerRemaining * 1000,
                progress: p,
                color: "#89dceb",
                urgent: false
            });
        }
        if (pomoRunning) {
            const total = (pomoPhase === 0 ? pomoWorkMins : (pomoPhase === 1 ? pomoShortMins : pomoLongMins)) * 60;
            const p = total > 0 ? Math.max(0, Math.min(1, pomoRemaining / total)) : 0;
            items.push({
                type: "pomodoro",
                state: "running",
                phase: pomoPhase,
                label: pomoPhase === 0 ? "Focus" : (pomoPhase === 1 ? "Short Break" : "Long Break"),
                time: fmtMMSS(pomoRemaining),
                duration: total,
                remaining: pomoRemaining,
                endMs: Date.now() + pomoRemaining * 1000,
                progress: p,
                color: "#ffffff",
                urgent: false
            });
        }
        if (swRunning) {
            const secs = Math.floor(swDecis / 10);
            const p = (secs % 60) / 60;
            items.push({
                type: "stopwatch",
                state: "running",
                label: "Stopwatch",
                time: fmtMMSS(secs),
                decis: swDecis,
                ts: Date.now(),
                progress: p,
                color: "#89dceb",
                urgent: false
            });
        }
        if (ringingAlarm === null && snoozeTargetMs > 0) {
            const remMs = Math.max(0, snoozeTargetMs - Date.now());
            const remSecs = Math.ceil(remMs / 1000);
            const p = snoozeDurationMs > 0 ? Math.max(0, Math.min(1, remMs / snoozeDurationMs)) : 0;
            items.push({
                type: "snooze",
                state: "snoozed",
                label: snoozeLabel || "Snooze",
                time: fmtMMSS(remSecs),
                duration: Math.ceil(snoozeDurationMs / 1000),
                remaining: remSecs,
                endMs: snoozeTargetMs,
                progress: p,
                color: "#f9e2af",
                urgent: false
            });
        }

        const payload = JSON.stringify({ items: items });
        if (payload === lastLiveJson) return;
        lastLiveJson = payload;
        liveStateProc.command = [
            "sh", "-c",
            "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1.tmp\" && mv -f \"$1.tmp\" \"$1\"",
            "sh", liveStatePath, payload
        ];
        liveStateProc.running = true;
    }

    onTimerRunningChanged: syncLiveState()
    onPomoRunningChanged: syncLiveState()
    onSwRunningChanged: syncLiveState()
    onRingingAlarmChanged: syncLiveState()
    onSnoozeTargetMsChanged: syncLiveState()

    function saveSketch() {
        const payload = JSON.stringify({
            height: sketchCanvasHeight,
            strokes: strokes
        });
        sketchSaveProc.command = [
            "sh", "-c",
            "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1.tmp\" && mv -f \"$1.tmp\" \"$1\"",
            "sh", sketchStorePath, payload
        ];
        sketchSaveProc.running = true;
    }

    function loadSketch() {
        sketchLoadProc.command = ["sh", "-c", "cat \"$1\" 2>/dev/null || echo '{}'", "sh", sketchStorePath];
        sketchLoadProc.running = true;
    }

    function ensureSketchHeightForY(y) {
        if (y + 220 > sketchCanvasHeight) {
            sketchCanvasHeight = Math.ceil((y + 520) / 200) * 200;
        }
    }

    function syncCurrentNoteContent() {
        if (!noteTabs || noteTabs.length === 0) return;
        const idx = Math.max(0, Math.min(noteTabs.length - 1, noteActiveIdx));
        const next = noteTabs.slice();
        next[idx] = Object.assign({}, next[idx], { content: noteEdit.text });
        noteTabs = next;
    }

    function applyActiveNoteToEditor() {
        if (!noteTabs || noteTabs.length === 0) return;
        const idx = Math.max(0, Math.min(noteTabs.length - 1, noteActiveIdx));
        noteActiveIdx = idx;
        noteLoaded = false;
        noteEdit.text = String(noteTabs[idx].content || "");
        noteLoaded = true;
    }

    function saveNoteNow() {
        noteSaveTimer.stop();
        syncCurrentNoteContent();
        const payload = JSON.stringify({
            activeIdx: noteActiveIdx,
            tabs: noteTabs
        });
        noteSaveProc.command = [
            "sh", "-c",
            "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1.tmp\" && mv -f \"$1.tmp\" \"$1\"",
            "sh", noteStorePath, payload
        ];
        noteSaveProc.running = true;
        noteDirty = false;
    }

    function loadNote() {
        noteLoadProc.command = [
            "sh", "-c",
            "if [ -f \"$1\" ]; then cat \"$1\"; elif [ -f \"$2\" ]; then printf '__LEGACY__'; cat \"$2\"; fi",
            "sh", noteStorePath, legacyNotePath
        ];
        noteLoadProc.running = true;
    }

    function switchNoteTab(idx) {
        if (idx === noteActiveIdx || idx < 0 || idx >= noteTabs.length) return;
        syncCurrentNoteContent();
        noteActiveIdx = idx;
        applyActiveNoteToEditor();
        saveNoteNow();
        noteEdit.forceActiveFocus();
    }

    function addNoteTab() {
        syncCurrentNoteContent();
        let maxNum = 0;
        for (let i = 0; i < noteTabs.length; i++) {
            const m = String(noteTabs[i].title || "").match(/^Note (\d+)$/);
            if (m) maxNum = Math.max(maxNum, parseInt(m[1], 10));
        }
        const nextTab = { id: Date.now(), title: "Note " + (maxNum + 1), content: "" };
        noteTabs = noteTabs.concat([nextTab]);
        noteActiveIdx = noteTabs.length - 1;
        applyActiveNoteToEditor();
        saveNoteNow();
        noteEdit.forceActiveFocus();
    }

    function closeNoteTab(idx) {
        if (noteTabs.length <= 1) return;
        syncCurrentNoteContent();
        const next = noteTabs.slice();
        next.splice(idx, 1);
        noteTabs = next;
        if (noteActiveIdx >= noteTabs.length) noteActiveIdx = noteTabs.length - 1;
        else if (idx < noteActiveIdx) noteActiveIdx -= 1;
        applyActiveNoteToEditor();
        saveNoteNow();
        noteEdit.forceActiveFocus();
    }

    Component.onCompleted: {
        loadAlarms();
        loadSketch();
        loadNote();
        checkAlarms();
        syncLiveState();
    }

    function setPomoPhase(phase) {
        pomoPhase = phase;
        pomoRunning = false;
        pomoRemaining = (phase === 0 ? pomoWorkMins : (phase === 1 ? pomoShortMins : pomoLongMins)) * 60;
    }

    function applyTimerInputs(mmText, ssText) {
        const m = Math.max(0, Math.min(99, parseInt(mmText, 10) || 0));
        const s = Math.max(0, Math.min(59, parseInt(ssText, 10) || 0));
        const total = m * 60 + s;
        if (total > 0) {
            timerDuration = total;
            timerRemaining = total;
        }
    }

    function openTab(idx) {
        if (expanded && activeTab === idx) {
            expanded = false;
            return;
        }
        activeTab = idx;
        expanded = true;
        if (idx === 1) noteEdit.forceActiveFocus();
        if (idx === 3) checkAlarms();
    }

    function toggleExpand() {
        expanded = !expanded;
        if (expanded && activeTab === 1) noteEdit.forceActiveFocus();
        if (expanded && activeTab === 3) checkAlarms();
    }

    Process { id: notifyProc }
    Process { id: alarmSaveProc }
    Process { id: alarmSoundProc }
    Process { id: liveStateProc }
    Process { id: sketchSaveProc }
    Process { id: noteSaveProc }

    Process {
        id: noteLoadProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                if (text.indexOf("__LEGACY__") === 0) {
                    const legacyText = text.slice(10);
                    root.noteTabs = [{ id: 1, title: "Note 1", content: legacyText }];
                    root.noteActiveIdx = 0;
                    root.applyActiveNoteToEditor();
                    root.saveNoteNow();
                    return;
                }
                try {
                    const parsed = JSON.parse(text);
                    if (parsed && Array.isArray(parsed.tabs) && parsed.tabs.length > 0) {
                        root.noteTabs = parsed.tabs;
                        root.noteActiveIdx = (typeof parsed.activeIdx === "number")
                            ? Math.max(0, Math.min(parsed.tabs.length - 1, parsed.activeIdx))
                            : 0;
                        root.applyActiveNoteToEditor();
                        root.noteDirty = false;
                        return;
                    }
                } catch (e) {}
                root.noteTabs = [{ id: 1, title: "Note 1", content: "" }];
                root.noteActiveIdx = 0;
                root.applyActiveNoteToEditor();
                root.noteDirty = false;
            }
        }
    }

    Timer {
        id: noteSaveTimer
        interval: 400
        repeat: false
        onTriggered: root.saveNoteNow()
    }

    Process {
        id: sketchLoadProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    const parsed = JSON.parse(text);
                    if (parsed && Array.isArray(parsed.strokes)) {
                        root.strokes = parsed.strokes;
                        let maxY = 0;
                        for (let i = 0; i < parsed.strokes.length; i++) {
                            const pts = parsed.strokes[i].points || [];
                            for (let j = 0; j < pts.length; j++) {
                                if (pts[j].y > maxY) maxY = pts[j].y;
                            }
                        }
                        const savedH = (typeof parsed.height === "number" && parsed.height >= 1200) ? parsed.height : 1200;
                        root.sketchCanvasHeight = Math.max(savedH, Math.ceil((maxY + 320) / 200) * 200);
                        drawCanvas.requestPaint();
                    }
                } catch (e) {}
            }
        }
    }

    Process {
        id: alarmLoadProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    const parsed = JSON.parse(text);
                    if (Array.isArray(parsed)) root.alarms = parsed;
                } catch (e) {}
            }
        }
    }

    // Fast 1s tick only when alarm UI is visible or something is actively running
    readonly property bool needsFastTick: (root.expanded && root.activeTab === 3)
        || root.snoozeTargetMs > 0
        || root.ringingAlarm !== null
        || root.timerRunning
        || root.pomoRunning
        || root.swRunning

    Timer {
        interval: 1000
        repeat: true
        running: root.needsFastTick
        onTriggered: {
            root.checkAlarms();
            root.syncLiveState();
        }
    }

    // Low-power 15s background alarm check when completely idle
    Timer {
        interval: 15000
        repeat: true
        running: !root.needsFastTick && root.alarms.length > 0
        onTriggered: root.checkAlarms()
    }

    Timer {
        interval: 4000
        repeat: true
        running: root.ringingAlarm !== null
        onTriggered: {
            if (!alarmSoundProc.running) root.playAlarmSound();
        }
    }

    IpcHandler {
        target: "sidenotch"
        function toggle(): void { root.toggleExpand(); }
        function openTab(tab: int): void {
            const clamped = Math.max(0, Math.min(3, tab));
            root.activeTab = clamped;
            root.expanded = true;
            if (clamped === 1) noteEdit.forceActiveFocus();
            if (clamped === 3) root.checkAlarms();
        }
        function openFocus(mode: int): void {
            root.focusMode = Math.max(0, Math.min(2, mode));
            root.activeTab = 2;
            root.expanded = true;
        }
        function timerStart(): void {
            if (root.timerRemaining <= 0) root.timerRemaining = root.timerDuration;
            root.timerRunning = true;
            root.syncLiveState();
        }
        function timerPause(): void {
            root.timerRunning = false;
            root.syncLiveState();
        }
        function timerToggle(): void {
            if (!root.timerRunning && root.timerRemaining <= 0)
                root.timerRemaining = root.timerDuration;
            root.timerRunning = !root.timerRunning;
            root.syncLiveState();
        }
        function timerReset(): void {
            root.timerRunning = false;
            root.timerRemaining = root.timerDuration;
            root.syncLiveState();
        }
        function timerSet(seconds: int): void {
            const s = Math.max(1, seconds);
            root.timerRunning = false;
            root.timerDuration = s;
            root.timerRemaining = s;
            root.syncLiveState();
        }
        function pomoToggle(): void {
            root.pomoRunning = !root.pomoRunning;
            root.syncLiveState();
        }
        function pomoSkip(): void {
            root.pomoRunning = false;
            if (root.pomoPhase === 0) {
                root.pomoDoneCount += 1;
                root.setPomoPhase((root.pomoDoneCount % root.pomoSessions === 0) ? 2 : 1);
            } else {
                root.setPomoPhase(0);
            }
            root.syncLiveState();
        }
        function pomoReset(): void {
            root.pomoRunning = false;
            root.setPomoPhase(root.pomoPhase);
            root.syncLiveState();
        }
        function swToggle(): void {
            root.swRunning = !root.swRunning;
            root.syncLiveState();
        }
        function swReset(): void {
            root.swRunning = false;
            root.swDecis = 0;
            root.syncLiveState();
        }
        function alarmDismiss(): void {
            root.dismissAlarm();
            root.syncLiveState();
        }
        function alarmSnooze(mins: int): void {
            root.snoozeAlarm(Math.max(1, mins));
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.timerRunning
        onTriggered: {
            if (root.timerRemaining > 1) {
                root.timerRemaining -= 1;
            } else {
                root.timerRemaining = 0;
                root.timerRunning = false;
                root.playAlarmSound();
                root.fireQuickbarPlasma("critical", "alarm");
                root.notifyUser("Timer Done", "Your countdown has finished.");
            }
        }
    }

    Timer {
        interval: 100
        repeat: true
        running: root.swRunning
        onTriggered: root.swDecis += 1
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.pomoRunning
        onTriggered: {
            if (root.pomoRemaining > 1) {
                root.pomoRemaining -= 1;
            } else {
                root.pomoRunning = false;
                if (root.pomoPhase === 0) {
                    root.pomoDoneCount += 1;
                    const nextBreak = (root.pomoDoneCount % root.pomoSessions === 0) ? 2 : 1;
                    root.setPomoPhase(nextBreak);
                    root.fireQuickbarPlasma("info", "pomodoro");
                    root.notifyUser("Pomodoro", "Focus session complete! Time for a break.");
                } else {
                    root.setPomoPhase(0);
                    root.fireQuickbarPlasma("info", "pomodoro");
                    root.notifyUser("Pomodoro", "Break over! Ready to focus?");
                }
            }
        }
    }

    PanelWindow {
        id: win
        anchors {
            right: true
        }
        visible: root.expanded
        implicitWidth: root.expanded ? 426 : 0
        implicitHeight: root.expanded ? 492 : 194
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:sidenotch"
        WlrLayershell.keyboardFocus: root.expanded && (root.activeTab === 1 || (root.activeTab === 2 && root.focusMode === 0) || (root.activeTab === 3 && root.alarmAdding)) ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None
        WlrLayershell.exclusiveZone: 0

        Behavior on implicitWidth {
            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
        }
        Behavior on implicitHeight {
            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
        }

        // Main sliding drawer panel
        Rectangle {
            id: drawer
            anchors.right: notchHandle.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 390
            height: 472
            radius: 22
            color: root.cGlass
            border.width: 1
            border.color: root.cBorder
            visible: root.expanded
            opacity: root.expanded ? 1 : 0
            clip: true

            Behavior on opacity { NumberAnimation { duration: 160 } }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 12

                // ── TAB 0: SKETCHPAD ─────────────────────────────────────────
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: root.activeTab === 0

                    Rectangle {
                        anchors.fill: parent
                        radius: 14
                        color: "#55090b10"
                        border.width: 1
                        border.color: root.cBorder
                        clip: true

                        // Scrollable drawing surface
                        Flickable {
                            id: sketchFlick
                            anchors.fill: parent
                            contentWidth: width
                            contentHeight: root.sketchCanvasHeight
                            interactive: false
                            boundsBehavior: Flickable.StopAtBounds
                            clip: true

                            // Dotted grid background
                            Canvas {
                                id: gridCanvas
                                width: sketchFlick.width
                                height: root.sketchCanvasHeight
                                onPaint: {
                                    const ctx = getContext("2d");
                                    ctx.clearRect(0, 0, width, height);
                                    ctx.fillStyle = "rgba(255,255,255,0.09)";
                                    const step = 18;
                                    for (let x = step; x < width; x += step) {
                                        for (let y = step; y < height; y += step) {
                                            ctx.fillRect(x, y, 1.5, 1.5);
                                        }
                                    }
                                }
                                Component.onCompleted: requestPaint()
                                onWidthChanged: requestPaint()
                                onHeightChanged: requestPaint()
                            }

                            // Drawing canvas
                            Canvas {
                                id: drawCanvas
                                width: sketchFlick.width
                                height: root.sketchCanvasHeight

                                function renderAll() {
                                    const ctx = getContext("2d");
                                    ctx.clearRect(0, 0, width, height);
                                    ctx.lineCap = "round";
                                    ctx.lineJoin = "round";
                                    const all = root.currentStroke ? root.strokes.concat([root.currentStroke]) : root.strokes;
                                    for (let i = 0; i < all.length; i++) {
                                        const s = all[i];
                                        if (!s.points || s.points.length === 0) continue;
                                        ctx.save();
                                        if (s.eraser) {
                                            ctx.globalCompositeOperation = "destination-out";
                                            ctx.strokeStyle = "rgba(0,0,0,1)";
                                        } else {
                                            ctx.globalCompositeOperation = "source-over";
                                            ctx.strokeStyle = s.color;
                                        }
                                        ctx.lineWidth = s.width;
                                        ctx.beginPath();
                                        ctx.moveTo(s.points[0].x, s.points[0].y);
                                        if (s.points.length === 1) {
                                            ctx.lineTo(s.points[0].x + 0.1, s.points[0].y + 0.1);
                                        } else {
                                            for (let j = 1; j < s.points.length; j++) {
                                                ctx.lineTo(s.points[j].x, s.points[j].y);
                                            }
                                        }
                                        ctx.stroke();
                                        ctx.restore();
                                    }
                                }

                                onPaint: renderAll()
                                onWidthChanged: requestPaint()
                                onHeightChanged: requestPaint()
                            }

                            MouseArea {
                                width: sketchFlick.width
                                height: root.sketchCanvasHeight
                                hoverEnabled: true
                                preventStealing: true
                                cursorShape: Qt.CrossCursor
                                onPressed: (mouse) => {
                                    root.redoStack = [];
                                    root.ensureSketchHeightForY(mouse.y);
                                    root.currentStroke = {
                                        color: root.penColor.toString(),
                                        width: root.eraserMode ? root.eraserWidth : root.penWidth,
                                        eraser: root.eraserMode,
                                        points: [{ x: mouse.x, y: mouse.y }]
                                    };
                                    drawCanvas.requestPaint();
                                }
                                onPositionChanged: (mouse) => {
                                    if (!pressed || !root.currentStroke) return;
                                    root.ensureSketchHeightForY(mouse.y);
                                    root.currentStroke.points.push({ x: mouse.x, y: mouse.y });
                                    drawCanvas.requestPaint();
                                }
                                onReleased: {
                                    if (!root.currentStroke) return;
                                    const next = root.strokes.slice();
                                    next.push(root.currentStroke);
                                    root.strokes = next;
                                    root.currentStroke = null;
                                    drawCanvas.requestPaint();
                                    root.saveSketch();
                                }
                                onWheel: (wheel) => {
                                    const maxY = Math.max(0, sketchFlick.contentHeight - sketchFlick.height);
                                    const dy = wheel.pixelDelta.y !== 0 ? wheel.pixelDelta.y : wheel.angleDelta.y * 0.5;
                                    sketchFlick.contentY = Math.max(0, Math.min(maxY, sketchFlick.contentY - dy));
                                    wheel.accepted = true;
                                }
                            }
                        }

                        // Thin vertical scroll indicator
                        Rectangle {
                            anchors.right: parent.right
                            anchors.rightMargin: 4
                            width: 4
                            radius: 2
                            color: "#44ffffff"
                            visible: sketchFlick.contentHeight > sketchFlick.height
                            height: Math.max(24, (sketchFlick.height / sketchFlick.contentHeight) * (sketchFlick.height - 16))
                            y: 8 + (sketchFlick.contentY / Math.max(1, sketchFlick.contentHeight - sketchFlick.height)) * (sketchFlick.height - 16 - height)
                        }

                        // Floating 2-row bottom toolbar (colors + tools/thickness)
                        Rectangle {
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 10
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.min(parent.width - 16, Math.max(colorRow.implicitWidth, toolRow.implicitWidth) + 22)
                            height: toolbarCol.implicitHeight + 14
                            radius: 16
                            color: "#d412151e"
                            border.width: 1
                            border.color: root.cBorder

                            Column {
                                id: toolbarCol
                                anchors.centerIn: parent
                                spacing: 6

                                // Row 1: Color swatches
                                Row {
                                    id: colorRow
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 8

                                    Repeater {
                                        model: root.penPalette
                                        delegate: Rectangle {
                                            required property string modelData
                                            width: 18; height: 18; radius: 9
                                            color: modelData
                                            border.width: (!root.eraserMode && root.penColor.toString() === Qt.color(modelData).toString()) ? 2 : 1
                                            border.color: (!root.eraserMode && root.penColor.toString() === Qt.color(modelData).toString()) ? "#ffffff" : "#44000000"
                                            MouseArea {
                                                anchors.fill: parent
                                                anchors.margins: -3
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    root.eraserMode = false;
                                                    root.penColor = modelData;
                                                }
                                            }
                                        }
                                    }
                                }

                                // Row 2: Undo/Redo | Pen/Eraser | Thickness | Clear
                                Row {
                                    id: toolRow
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 4

                                    // Undo
                                    Rectangle {
                                        width: 26; height: 26; radius: 13
                                        color: undoMa.containsMouse ? root.cSurfaceHover : "transparent"
                                        Text {
                                            anchors.centerIn: parent; text: "󰕌"
                                            color: root.strokes.length > 0 ? root.cText : "#55ffffff"
                                            font.pixelSize: 13; font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: undoMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.strokes.length === 0) return;
                                                const s = root.strokes.slice();
                                                const last = s.pop();
                                                root.strokes = s;
                                                root.redoStack = root.redoStack.concat([last]);
                                                drawCanvas.requestPaint();
                                                root.saveSketch();
                                            }
                                        }
                                    }

                                    // Redo
                                    Rectangle {
                                        width: 26; height: 26; radius: 13
                                        color: redoMa.containsMouse ? root.cSurfaceHover : "transparent"
                                        Text {
                                            anchors.centerIn: parent; text: "󰑎"
                                            color: root.redoStack.length > 0 ? root.cText : "#55ffffff"
                                            font.pixelSize: 13; font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: redoMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.redoStack.length === 0) return;
                                                const r = root.redoStack.slice();
                                                const item = r.pop();
                                                root.redoStack = r;
                                                root.strokes = root.strokes.concat([item]);
                                                drawCanvas.requestPaint();
                                                root.saveSketch();
                                            }
                                        }
                                    }

                                    Rectangle { width: 1; height: 14; color: root.cBorder; anchors.verticalCenter: parent.verticalCenter }

                                    // Pen
                                    Rectangle {
                                        width: 26; height: 26; radius: 13
                                        color: !root.eraserMode ? root.cSurfaceActive : (penMa.containsMouse ? root.cSurfaceHover : "transparent")
                                        border.width: !root.eraserMode ? 1 : 0; border.color: root.cBorderStrong
                                        Text {
                                            anchors.centerIn: parent; text: "󰏫"
                                            color: !root.eraserMode ? root.cAccent : root.cSubtext
                                            font.pixelSize: 13; font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: penMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: root.eraserMode = false
                                        }
                                    }

                                    // Eraser
                                    Rectangle {
                                        width: 26; height: 26; radius: 13
                                        color: root.eraserMode ? root.cSurfaceActive : (eraseMa.containsMouse ? root.cSurfaceHover : "transparent")
                                        border.width: root.eraserMode ? 1 : 0; border.color: root.cBorderStrong
                                        Text {
                                            anchors.centerIn: parent; text: "󰇾"
                                            color: root.eraserMode ? root.cAccent : root.cSubtext
                                            font.pixelSize: 13; font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: eraseMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: root.eraserMode = true
                                        }
                                    }

                                    Rectangle { width: 1; height: 14; color: root.cBorder; anchors.verticalCenter: parent.verticalCenter }

                                    // Thickness decrease
                                    Rectangle {
                                        width: 22; height: 26; radius: 11
                                        color: szDecMa.containsMouse ? root.cSurfaceHover : "transparent"
                                        Text {
                                            anchors.centerIn: parent; text: "−"
                                            color: root.cText; font.pixelSize: 14; font.weight: Font.Bold
                                            font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: szDecMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.eraserMode) root.eraserWidth = Math.max(6, root.eraserWidth - 4);
                                                else root.penWidth = Math.max(1, root.penWidth - 1);
                                            }
                                        }
                                    }

                                    // Live thickness dot + value
                                    Item {
                                        width: 36; height: 26
                                        Row {
                                            anchors.centerIn: parent
                                            spacing: 4
                                            Rectangle {
                                                anchors.verticalCenter: parent.verticalCenter
                                                readonly property int d: root.eraserMode
                                                    ? Math.max(6, Math.min(16, Math.round(root.eraserWidth * 0.36)))
                                                    : Math.max(3, Math.min(16, root.penWidth + 1))
                                                width: d; height: d; radius: d / 2
                                                color: root.eraserMode ? "transparent" : root.penColor
                                                border.width: root.eraserMode ? 1.5 : 0
                                                border.color: root.cText
                                            }
                                            Text {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: String(root.eraserMode ? root.eraserWidth : root.penWidth)
                                                color: root.cSubtext
                                                font.pixelSize: 10
                                                font.family: "JetBrainsMono Nerd Font Propo"
                                            }
                                        }
                                    }

                                    // Thickness increase
                                    Rectangle {
                                        width: 22; height: 26; radius: 11
                                        color: szIncMa.containsMouse ? root.cSurfaceHover : "transparent"
                                        Text {
                                            anchors.centerIn: parent; text: "+"
                                            color: root.cText; font.pixelSize: 14; font.weight: Font.Bold
                                            font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: szIncMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                if (root.eraserMode) root.eraserWidth = Math.min(48, root.eraserWidth + 4);
                                                else root.penWidth = Math.min(24, root.penWidth + 1);
                                            }
                                        }
                                    }

                                    Rectangle { width: 1; height: 14; color: root.cBorder; anchors.verticalCenter: parent.verticalCenter }

                                    // Clear
                                    Rectangle {
                                        width: 26; height: 26; radius: 13
                                        color: clrMa.containsMouse ? root.cSurfaceHover : "transparent"
                                        Text {
                                            anchors.centerIn: parent; text: "󰩺"
                                            color: root.cSubtext
                                            font.pixelSize: 13; font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: clrMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                root.strokes = [];
                                                root.redoStack = [];
                                                root.sketchCanvasHeight = 1200;
                                                sketchFlick.contentY = 0;
                                                drawCanvas.requestPaint();
                                                root.saveSketch();
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── TAB 1: NOTEPAD ───────────────────────────────────────────
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 10
                    visible: root.activeTab === 1

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Column {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                text: "NOTEPAD"
                                color: root.cSubtext
                                font.pixelSize: 10
                                font.weight: Font.Bold
                                font.letterSpacing: 1.2
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            Text {
                                text: noteEdit.length + " chars · " + (root.noteDirty ? "Saving..." : "Saved")
                                color: root.cSubtext
                                font.pixelSize: 10
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }
                        }

                        Rectangle {
                            width: 30
                            height: 30
                            radius: 10
                            color: clrNoteMa.containsMouse ? root.cSurfaceHover : root.cSurface
                            border.width: 1
                            border.color: root.cBorder

                            Text {
                                anchors.centerIn: parent
                                text: "󰩺"
                                color: clrNoteMa.containsMouse ? root.cAccent : root.cSubtext
                                font.pixelSize: 14
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            MouseArea {
                                id: clrNoteMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    noteEdit.text = "";
                                    root.saveNoteNow();
                                    noteEdit.forceActiveFocus();
                                }
                            }
                        }
                    }

                    // Horizontal scrollable note tabs
                    Flickable {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 30
                        contentWidth: noteTabRow.implicitWidth
                        contentHeight: 30
                        boundsBehavior: Flickable.StopAtBounds
                        clip: true

                        Row {
                            id: noteTabRow
                            spacing: 6
                            height: 30

                            Repeater {
                                model: root.noteTabs
                                delegate: Rectangle {
                                    required property var modelData
                                    required property int index
                                    readonly property bool sel: root.noteActiveIdx === index
                                    height: 28
                                    width: noteTabInner.implicitWidth + 16
                                    radius: 9
                                    color: sel ? root.cAccent : (noteTabMa.containsMouse ? root.cSurfaceHover : root.cSurface)
                                    border.width: 1
                                    border.color: sel ? root.cAccent : root.cBorder

                                    Row {
                                        id: noteTabInner
                                        anchors.centerIn: parent
                                        spacing: 6

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: modelData.title || ("Note " + (index + 1))
                                            color: sel ? "#0c0e16" : root.cSubtext
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                            font.family: "JetBrainsMono Nerd Font Propo"
                                        }

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: root.noteTabs.length > 1
                                            text: "×"
                                            color: sel ? "#880c0e16" : (closeTabMa.containsMouse ? root.cAccent : "#669ca3b8")
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                            font.family: "JetBrainsMono Nerd Font Propo"

                                            MouseArea {
                                                id: closeTabMa
                                                anchors.fill: parent
                                                anchors.margins: -4
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: root.closeNoteTab(index)
                                            }
                                        }
                                    }

                                    MouseArea {
                                        id: noteTabMa
                                        anchors.fill: parent
                                        z: -1
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.switchNoteTab(index)
                                    }
                                }
                            }

                            // New tab button
                            Rectangle {
                                width: 28
                                height: 28
                                radius: 9
                                color: newNoteTabMa.containsMouse ? root.cSurfaceHover : root.cSurface
                                border.width: 1
                                border.color: root.cBorder

                                Text {
                                    anchors.centerIn: parent
                                    text: "+"
                                    color: newNoteTabMa.containsMouse ? root.cAccent : root.cText
                                    font.pixelSize: 14
                                    font.weight: Font.Bold
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                }

                                MouseArea {
                                    id: newNoteTabMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.addNoteTab()
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 14
                        color: "#55090b10"
                        border.width: 1
                        border.color: noteEdit.activeFocus ? root.cBorderStrong : root.cBorder
                        clip: true

                        Flickable {
                            id: noteFlick
                            anchors.fill: parent
                            anchors.margins: 12
                            anchors.rightMargin: 16
                            contentWidth: width
                            contentHeight: Math.max(height, noteEdit.paintedHeight + 8)
                            boundsBehavior: Flickable.StopAtBounds
                            clip: true

                            TextEdit {
                                id: noteEdit
                                width: noteFlick.width
                                height: Math.max(noteFlick.height, paintedHeight + 8)
                                color: root.cText
                                selectionColor: "#44ffffff"
                                selectedTextColor: "#ffffff"
                                wrapMode: TextEdit.Wrap
                                selectByMouse: true
                                font.pixelSize: 12
                                font.family: "JetBrainsMono Nerd Font Propo"
                                onTextChanged: {
                                    if (!root.noteLoaded) return;
                                    root.noteDirty = true;
                                    noteSaveTimer.restart();
                                }
                                onCursorRectangleChanged: {
                                    if (cursorRectangle.y < noteFlick.contentY) {
                                        noteFlick.contentY = cursorRectangle.y;
                                    } else if (cursorRectangle.y + cursorRectangle.height > noteFlick.contentY + noteFlick.height) {
                                        noteFlick.contentY = cursorRectangle.y + cursorRectangle.height - noteFlick.height;
                                    }
                                }

                                Text {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    text: "Write your notes here..."
                                    color: "#55e6eaf2"
                                    visible: noteEdit.length === 0
                                    font.pixelSize: 12
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                }
                            }
                        }

                        // Thin vertical scroll indicator
                        Rectangle {
                            anchors.right: parent.right
                            anchors.rightMargin: 5
                            width: 4
                            radius: 2
                            color: "#44ffffff"
                            visible: noteFlick.contentHeight > noteFlick.height
                            height: Math.max(24, (noteFlick.height / noteFlick.contentHeight) * (parent.height - 16))
                            y: 8 + (noteFlick.contentY / Math.max(1, noteFlick.contentHeight - noteFlick.height)) * (parent.height - 16 - height)
                        }
                    }
                }

                // ── TAB 2: TIMER / STOPWATCH / POMODORO (Repo-style minimal) ──
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: root.activeTab === 2

                    // Top segmented pill bar (TIMER | STOPWATCH | POMODORO)
                    Rectangle {
                        id: modePillBar
                        anchors.top: parent.top
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: parent.width - 12
                        height: 36
                        radius: 18
                        color: "#18ffffff"
                        border.width: 1
                        border.color: root.cBorder

                        Row {
                            anchors.fill: parent
                            anchors.margins: 3

                            Repeater {
                                model: [
                                    { idx: 0, label: "TIMER" },
                                    { idx: 1, label: "STOPWATCH" },
                                    { idx: 2, label: "POMODORO" }
                                ]
                                delegate: Rectangle {
                                    required property var modelData
                                    readonly property bool sel: root.focusMode === modelData.idx
                                    width: (modePillBar.width - 6) / 3
                                    height: modePillBar.height - 6
                                    radius: 15
                                    color: sel ? root.cAccent : "transparent"

                                    Behavior on color { ColorAnimation { duration: 150 } }

                                    Text {
                                        anchors.centerIn: parent
                                        text: modelData.label
                                        color: sel ? "#0c0e16" : root.cSubtext
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                        font.letterSpacing: 0.8
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            root.focusMode = modelData.idx;
                                            root.focusSettingsOpen = false;
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Centered Pomodoro settings card (matches repo screenshot)
                    Rectangle {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -6
                        width: parent.width - 16
                        height: pomoSettingsCol.implicitHeight + 28
                        radius: 18
                        color: "#14ffffff"
                        border.width: 1
                        border.color: root.cBorder
                        visible: root.focusMode === 2 && root.focusSettingsOpen

                        Column {
                            id: pomoSettingsCol
                            anchors.centerIn: parent
                            width: parent.width - 36
                            spacing: 14

                            Repeater {
                                model: [
                                    { key: "work", label: "WORK (M)", min: 1, max: 120 },
                                    { key: "short", label: "SHORT BREAK (M)", min: 1, max: 60 },
                                    { key: "long", label: "LONG BREAK (M)", min: 1, max: 60 },
                                    { key: "sessions", label: "SESSIONS", min: 1, max: 12 }
                                ]
                                delegate: RowLayout {
                                    required property var modelData
                                    width: pomoSettingsCol.width
                                    spacing: 10

                                    readonly property int currentVal: {
                                        if (modelData.key === "work") return root.pomoWorkMins;
                                        if (modelData.key === "short") return root.pomoShortMins;
                                        if (modelData.key === "long") return root.pomoLongMins;
                                        return root.pomoSessions;
                                    }

                                    function adjust(delta) {
                                        const next = Math.max(modelData.min, Math.min(modelData.max, currentVal + delta));
                                        if (modelData.key === "work") {
                                            root.pomoWorkMins = next;
                                            if (root.pomoPhase === 0 && !root.pomoRunning) root.pomoRemaining = next * 60;
                                        } else if (modelData.key === "short") {
                                            root.pomoShortMins = next;
                                            if (root.pomoPhase === 1 && !root.pomoRunning) root.pomoRemaining = next * 60;
                                        } else if (modelData.key === "long") {
                                            root.pomoLongMins = next;
                                            if (root.pomoPhase === 2 && !root.pomoRunning) root.pomoRemaining = next * 60;
                                        } else {
                                            root.pomoSessions = next;
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: modelData.label
                                        color: root.cSubtext
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        font.letterSpacing: 0.6
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }

                                    Rectangle {
                                        width: 28; height: 28; radius: 14
                                        color: decMa.containsMouse ? root.cSurfaceHover : "#18ffffff"
                                        border.width: 1; border.color: root.cBorder
                                        Text {
                                            anchors.centerIn: parent; text: "-"
                                            color: root.cText; font.pixelSize: 14; font.weight: Font.Bold
                                            font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: decMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: adjust(-1)
                                        }
                                    }

                                    Text {
                                        Layout.preferredWidth: 36
                                        horizontalAlignment: Text.AlignHCenter
                                        text: String(currentVal)
                                        color: root.cAccent
                                        font.pixelSize: 15
                                        font.weight: Font.Bold
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }

                                    Rectangle {
                                        width: 28; height: 28; radius: 14
                                        color: incMa.containsMouse ? root.cSurfaceHover : "#18ffffff"
                                        border.width: 1; border.color: root.cBorder
                                        Text {
                                            anchors.centerIn: parent; text: "+"
                                            color: root.cText; font.pixelSize: 14; font.weight: Font.Bold
                                            font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            id: incMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                            onClicked: adjust(1)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Centered readout (matches repo's spacious minimal look)
                    Column {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: -12
                        spacing: 8
                        width: parent.width
                        visible: !(root.focusMode === 2 && root.focusSettingsOpen)

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: {
                                if (root.focusMode === 0) return "TIMER";
                                if (root.focusMode === 1) return "STOPWATCH";
                                if (root.pomoPhase === 0) return "FOCUS (" + (root.pomoDoneCount % root.pomoSessions) + "/" + root.pomoSessions + ")";
                                if (root.pomoPhase === 1) return "SHORT BREAK";
                                return "LONG BREAK";
                            }
                            color: root.cAccent
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            font.letterSpacing: 1.4
                            font.family: "JetBrainsMono Nerd Font Propo"
                        }

                        // Editable MM:SS inputs when Timer is stopped
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 2
                            visible: root.focusMode === 0 && !root.timerRunning

                            TextInput {
                                id: timerMmInput
                                width: 92
                                horizontalAlignment: TextInput.AlignRight
                                color: activeFocus ? root.cAccent : "#f2f4f8"
                                selectionColor: "#44ffffff"
                                selectedTextColor: "#ffffff"
                                font.pixelSize: 64
                                font.weight: Font.Bold
                                font.family: "JetBrainsMono Nerd Font Propo"
                                maximumLength: 2
                                validator: IntValidator { bottom: 0; top: 99 }
                                text: {
                                    const m = Math.floor(Math.max(0, root.timerRemaining) / 60);
                                    return (m < 10 ? "0" : "") + m;
                                }
                                onEditingFinished: root.applyTimerInputs(timerMmInput.text, timerSsInput.text)
                            }

                            Text {
                                text: ":"
                                color: "#f2f4f8"
                                font.pixelSize: 64
                                font.weight: Font.Bold
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            TextInput {
                                id: timerSsInput
                                width: 92
                                horizontalAlignment: TextInput.AlignLeft
                                color: activeFocus ? root.cAccent : "#f2f4f8"
                                selectionColor: "#44ffffff"
                                selectedTextColor: "#ffffff"
                                font.pixelSize: 64
                                font.weight: Font.Bold
                                font.family: "JetBrainsMono Nerd Font Propo"
                                maximumLength: 2
                                validator: IntValidator { bottom: 0; top: 59 }
                                text: {
                                    const s = Math.floor(Math.max(0, root.timerRemaining) % 60);
                                    return (s < 10 ? "0" : "") + s;
                                }
                                onEditingFinished: root.applyTimerInputs(timerMmInput.text, timerSsInput.text)
                            }
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: !(root.focusMode === 0 && !root.timerRunning)
                            text: {
                                if (root.focusMode === 0) return root.fmtMMSS(root.timerRemaining);
                                if (root.focusMode === 1) return root.fmtStopwatch(root.swDecis);
                                return root.fmtMMSS(root.pomoRemaining);
                            }
                            color: "#f2f4f8"
                            font.pixelSize: root.focusMode === 1 ? 56 : 68
                            font.weight: Font.Bold
                            font.family: "JetBrainsMono Nerd Font Propo"
                        }

                        // Compact presets popover when gear button is toggled in Timer
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: root.focusSettingsOpen && root.focusMode === 0
                            height: 34
                            width: settingsRow.implicitWidth + 16
                            radius: 12
                            color: "#22ffffff"
                            border.width: 1
                            border.color: root.cBorder

                            Row {
                                id: settingsRow
                                anchors.centerIn: parent
                                spacing: 6

                                Repeater {
                                    model: [
                                        { label: "1m", val: 60 },
                                        { label: "5m", val: 300 },
                                        { label: "10m", val: 600 },
                                        { label: "25m", val: 1500 }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool active: root.timerDuration === modelData.val
                                        width: 48
                                        height: 24
                                        radius: 8
                                        color: active ? root.cAccent : "#1affffff"
                                        Text {
                                            anchors.centerIn: parent
                                            text: modelData.label
                                            color: active ? "#0c0e16" : root.cText
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                            font.family: "JetBrainsMono Nerd Font Propo"
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                root.timerRunning = false;
                                                root.timerDuration = modelData.val;
                                                root.timerRemaining = modelData.val;
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Compact stopwatch laps when recorded
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            visible: root.focusMode === 1 && root.swLaps.length > 0
                            text: root.swLaps.slice(0, 3).map((t, i) => "L" + (root.swLaps.length - i) + " " + t).join("   ")
                            color: root.cSubtext
                            font.pixelSize: 11
                            font.family: "JetBrainsMono Nerd Font Propo"
                        }
                    }

                    // Bottom 3 rounded icon buttons (Gear/Lap | Big Play-Pause | Skip/Reset)
                    Row {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 10
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 16

                        // Left button: Settings gear (or Lap in Stopwatch)
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 46
                            height: 46
                            radius: 15
                            color: root.focusSettingsOpen && root.focusMode !== 1
                                ? root.cSurfaceActive
                                : (leftBtnMa.containsMouse ? root.cSurfaceHover : root.cSurface)
                            border.width: 1
                            border.color: root.focusSettingsOpen && root.focusMode !== 1 ? root.cBorderStrong : root.cBorder

                            Text {
                                anchors.centerIn: parent
                                text: root.focusMode === 1 ? "󰈻" : "󰒓"
                                color: root.cText
                                font.pixelSize: 18
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            MouseArea {
                                id: leftBtnMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (root.focusMode === 1) {
                                        if (root.swDecis > 0)
                                            root.swLaps = [root.fmtStopwatch(root.swDecis)].concat(root.swLaps).slice(0, 20);
                                    } else {
                                        root.focusSettingsOpen = !root.focusSettingsOpen;
                                    }
                                }
                            }
                        }

                        // Center big square Play / Pause button
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 68
                            height: 68
                            radius: 20
                            color: playMa.containsMouse ? "#e8eaf0" : root.cAccent

                            Text {
                                anchors.centerIn: parent
                                text: {
                                    const running = root.focusMode === 0 ? root.timerRunning
                                        : (root.focusMode === 1 ? root.swRunning : root.pomoRunning);
                                    return running ? "󰏤" : "󰐊";
                                }
                                color: "#0c0e16"
                                font.pixelSize: 28
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            MouseArea {
                                id: playMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (root.focusMode === 0) {
                                        if (alarmSoundProc.running) alarmSoundProc.running = false;
                                        if (!root.timerRunning) {
                                            root.applyTimerInputs(timerMmInput.text, timerSsInput.text);
                                            if (root.timerRemaining === 0)
                                                root.timerRemaining = root.timerDuration;
                                        }
                                        root.timerRunning = !root.timerRunning;
                                    } else if (root.focusMode === 1) {
                                        root.swRunning = !root.swRunning;
                                    } else {
                                        root.pomoRunning = !root.pomoRunning;
                                    }
                                }
                            }
                        }

                        // Right button: Skip (Pomodoro) / Reset (Timer & Stopwatch)
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 46
                            height: 46
                            radius: 15
                            color: rightBtnMa.containsMouse ? root.cSurfaceHover : root.cSurface
                            border.width: 1
                            border.color: root.cBorder

                            Text {
                                anchors.centerIn: parent
                                text: root.focusMode === 2 ? "󰒭" : "󰑐"
                                color: root.cText
                                font.pixelSize: 18
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            MouseArea {
                                id: rightBtnMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (root.focusMode === 0) {
                                        if (alarmSoundProc.running) alarmSoundProc.running = false;
                                        root.timerRunning = false;
                                        root.timerRemaining = root.timerDuration;
                                        root.syncLiveState();
                                    } else if (root.focusMode === 1) {
                                        root.swRunning = false;
                                        root.swDecis = 0;
                                        root.swLaps = [];
                                    } else {
                                        if (root.pomoPhase === 0) {
                                            root.pomoDoneCount += 1;
                                            root.setPomoPhase((root.pomoDoneCount % root.pomoSessions === 0) ? 2 : 1);
                                        } else {
                                            root.setPomoPhase(0);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── TAB 3: ALARM ─────────────────────────────────────────────
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 10
                    visible: root.activeTab === 3

                    // Header: live clock + add/cancel button
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Column {
                            Layout.fillWidth: true
                            spacing: 1

                            Text {
                                text: "ALARM"
                                color: root.cSubtext
                                font.pixelSize: 10
                                font.weight: Font.Bold
                                font.letterSpacing: 1.2
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            Text {
                                text: root.alarmClockText
                                color: root.cAccent
                                font.pixelSize: 22
                                font.weight: Font.Bold
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }
                        }

                        Rectangle {
                            height: 32
                            width: addAlarmTxt.implicitWidth + 22
                            radius: 10
                            color: addAlarmMa.containsMouse ? "#e8eaf0" : (root.alarmAdding ? root.cSurfaceHover : root.cAccent)
                            border.width: root.alarmAdding ? 1 : 0
                            border.color: root.cBorder

                            Text {
                                id: addAlarmTxt
                                anchors.centerIn: parent
                                text: root.alarmAdding ? "CANCEL" : "+ NEW"
                                color: root.alarmAdding ? root.cText : "#0c0e16"
                                font.pixelSize: 11
                                font.weight: Font.Bold
                                font.letterSpacing: 0.6
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            MouseArea {
                                id: addAlarmMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (root.alarmAdding) root.alarmAdding = false;
                                    else root.openAlarmDraft();
                                }
                            }
                        }
                    }

                    // Ringing banner
                    Rectangle {
                        Layout.fillWidth: true
                        visible: root.ringingAlarm !== null
                        height: ringingCol.implicitHeight + 20
                        radius: 14
                        color: "#33ffffff"
                        border.width: 1
                        border.color: root.cAccent

                        ColumnLayout {
                            id: ringingCol
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Text {
                                    text: "󰂞"
                                    color: root.cAccent
                                    font.pixelSize: 20
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                }

                                Column {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        text: root.ringingAlarm ? root.fmtAlarmTime(root.ringingAlarm.hour, root.ringingAlarm.minute) : ""
                                        color: root.cAccent
                                        font.pixelSize: 16
                                        font.weight: Font.Bold
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }
                                    Text {
                                        text: (root.ringingAlarm && root.ringingAlarm.label) ? root.ringingAlarm.label : "Alarm ringing"
                                        color: root.cText
                                        font.pixelSize: 11
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 30
                                    radius: 9
                                    color: snoozeMa.containsMouse ? root.cSurfaceActive : root.cSurface
                                    border.width: 1
                                    border.color: root.cBorderStrong
                                    Text {
                                        anchors.centerIn: parent
                                        text: "SNOOZE 5m"
                                        color: root.cText
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                        font.letterSpacing: 0.6
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }
                                    MouseArea {
                                        id: snoozeMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.snoozeAlarm(5)
                                    }
                                }

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 30
                                    radius: 9
                                    color: dismissMa.containsMouse ? "#e8eaf0" : root.cAccent
                                    Text {
                                        anchors.centerIn: parent
                                        text: "DISMISS"
                                        color: "#0c0e16"
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                        font.letterSpacing: 0.6
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }
                                    MouseArea {
                                        id: dismissMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.dismissAlarm()
                                    }
                                }
                            }
                        }
                    }

                    // Snooze indicator pill
                    Rectangle {
                        Layout.fillWidth: true
                        visible: root.ringingAlarm === null && root.snoozeTargetMs > 0
                        height: 32
                        radius: 10
                        color: root.cSurface
                        border.width: 1
                        border.color: root.cBorder

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 8
                            spacing: 6

                            Text {
                                Layout.fillWidth: true
                                text: "Snoozed: " + (root.snoozeLabel || "Alarm")
                                color: root.cSubtext
                                font.pixelSize: 11
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            Text {
                                text: "Cancel"
                                color: cancelSnoozeMa.containsMouse ? root.cAccent : root.cText
                                font.pixelSize: 10
                                font.weight: Font.Bold
                                font.family: "JetBrainsMono Nerd Font Propo"
                                MouseArea {
                                    id: cancelSnoozeMa
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.dismissAlarm()
                                }
                            }
                        }
                    }

                    // Add alarm form
                    Rectangle {
                        Layout.fillWidth: true
                        visible: root.alarmAdding
                        height: draftCol.implicitHeight + 28
                        radius: 16
                        color: "#14ffffff"
                        border.width: 1
                        border.color: root.cBorder

                        ColumnLayout {
                            id: draftCol
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 12

                            // HH : MM editable inputs
                            Row {
                                Layout.alignment: Qt.AlignHCenter
                                spacing: 4

                                TextInput {
                                    id: alarmHhInput
                                    width: 78
                                    horizontalAlignment: TextInput.AlignRight
                                    color: activeFocus ? root.cAccent : "#f2f4f8"
                                    selectionColor: "#44ffffff"
                                    selectedTextColor: "#ffffff"
                                    selectByMouse: true
                                    font.pixelSize: 48
                                    font.weight: Font.Bold
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                    maximumLength: 2
                                    inputMethodHints: Qt.ImhDigitsOnly
                                    validator: RegularExpressionValidator { regularExpression: /^[0-9]{0,2}$/ }
                                    text: "07"
                                    onActiveFocusChanged: {
                                        if (activeFocus) {
                                            selectAll();
                                        } else {
                                            const v = Math.max(0, Math.min(23, parseInt(text, 10) || 0));
                                            root.alarmDraftHour = v;
                                            text = root.pad2(v);
                                        }
                                    }
                                    onTextChanged: {
                                        const v = parseInt(text, 10);
                                        if (!isNaN(v)) root.alarmDraftHour = Math.max(0, Math.min(23, v));
                                    }
                                    Keys.onTabPressed: {
                                        alarmMmInput.forceActiveFocus();
                                        alarmMmInput.selectAll();
                                    }
                                }

                                Text {
                                    text: ":"
                                    color: "#f2f4f8"
                                    font.pixelSize: 48
                                    font.weight: Font.Bold
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                }

                                TextInput {
                                    id: alarmMmInput
                                    width: 78
                                    horizontalAlignment: TextInput.AlignLeft
                                    color: activeFocus ? root.cAccent : "#f2f4f8"
                                    selectionColor: "#44ffffff"
                                    selectedTextColor: "#ffffff"
                                    selectByMouse: true
                                    font.pixelSize: 48
                                    font.weight: Font.Bold
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                    maximumLength: 2
                                    inputMethodHints: Qt.ImhDigitsOnly
                                    validator: RegularExpressionValidator { regularExpression: /^[0-9]{0,2}$/ }
                                    text: "00"
                                    onActiveFocusChanged: {
                                        if (activeFocus) {
                                            selectAll();
                                        } else {
                                            const v = Math.max(0, Math.min(59, parseInt(text, 10) || 0));
                                            root.alarmDraftMinute = v;
                                            text = root.pad2(v);
                                        }
                                    }
                                    onTextChanged: {
                                        const v = parseInt(text, 10);
                                        if (!isNaN(v)) root.alarmDraftMinute = Math.max(0, Math.min(59, v));
                                    }
                                    Keys.onTabPressed: alarmLabelInput.forceActiveFocus()
                                }
                            }

                            // Optional label input
                            Rectangle {
                                Layout.fillWidth: true
                                height: 34
                                radius: 10
                                color: root.cSurface
                                border.width: 1
                                border.color: root.cBorder

                                TextInput {
                                    id: alarmLabelInput
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: root.cText
                                    selectByMouse: true
                                    font.pixelSize: 12
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                    onTextChanged: root.alarmDraftLabel = text

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "Label (optional)"
                                        color: "#66e6eaf2"
                                        visible: parent.text === ""
                                        font.pixelSize: 12
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }
                                }
                            }

                            // Repeat day pills (Mon..Sun)
                            Row {
                                Layout.alignment: Qt.AlignHCenter
                                spacing: 6

                                Repeater {
                                    model: [
                                        { d: 1, l: "M" },
                                        { d: 2, l: "T" },
                                        { d: 3, l: "W" },
                                        { d: 4, l: "T" },
                                        { d: 5, l: "F" },
                                        { d: 6, l: "S" },
                                        { d: 0, l: "S" }
                                    ]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool sel: root.alarmDraftDays.indexOf(modelData.d) >= 0
                                        width: 34
                                        height: 30
                                        radius: 9
                                        color: sel ? root.cAccent : (dayMa.containsMouse ? root.cSurfaceHover : root.cSurface)
                                        border.width: 1
                                        border.color: sel ? root.cAccent : root.cBorder

                                        Text {
                                            anchors.centerIn: parent
                                            text: modelData.l
                                            color: sel ? "#0c0e16" : root.cSubtext
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                            font.family: "JetBrainsMono Nerd Font Propo"
                                        }

                                        MouseArea {
                                            id: dayMa
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.toggleDraftDay(modelData.d)
                                        }
                                    }
                                }
                            }

                            // Save button
                            Rectangle {
                                Layout.fillWidth: true
                                height: 36
                                radius: 11
                                color: saveAlarmMa.containsMouse ? "#e8eaf0" : root.cAccent

                                Text {
                                    anchors.centerIn: parent
                                    text: "SAVE ALARM"
                                    color: "#0c0e16"
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    font.letterSpacing: 0.8
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                }

                                MouseArea {
                                    id: saveAlarmMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.addAlarmFromDraft(alarmHhInput.text, alarmMmInput.text)
                                }
                            }
                        }
                    }

                    // Empty state
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !root.alarmAdding && root.alarms.length === 0

                        Column {
                            anchors.centerIn: parent
                            spacing: 8

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "󰀠"
                                color: "#44e6eaf2"
                                font.pixelSize: 36
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "No alarms set"
                                color: root.cSubtext
                                font.pixelSize: 12
                                font.family: "JetBrainsMono Nerd Font Propo"
                            }
                        }
                    }

                    // Alarm list
                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: !root.alarmAdding && root.alarms.length > 0
                        spacing: 8
                        clip: true
                        model: root.alarms

                        delegate: Rectangle {
                            required property var modelData
                            width: ListView.view.width
                            height: 62
                            radius: 14
                            color: modelData.enabled ? root.cSurface : "#0dffffff"
                            border.width: 1
                            border.color: modelData.enabled ? root.cBorder : "#18e6eaf2"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 12
                                spacing: 10

                                Column {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Text {
                                        text: root.fmtAlarmTime(modelData.hour, modelData.minute)
                                        color: modelData.enabled ? root.cAccent : "#66e6eaf2"
                                        font.pixelSize: 22
                                        font.weight: Font.Bold
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }

                                    Text {
                                        text: (modelData.label ? modelData.label + " · " : "") + root.fmtAlarmDays(modelData.days)
                                        elide: Text.ElideRight
                                        width: parent.width
                                        color: modelData.enabled ? root.cSubtext : "#449ca3b8"
                                        font.pixelSize: 10
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }
                                }

                                // Toggle pill
                                Rectangle {
                                    width: 40
                                    height: 22
                                    radius: 11
                                    color: modelData.enabled ? root.cAccent : "#26ffffff"

                                    Behavior on color { ColorAnimation { duration: 140 } }

                                    Rectangle {
                                        width: 16
                                        height: 16
                                        radius: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        x: modelData.enabled ? parent.width - width - 3 : 3
                                        color: modelData.enabled ? "#0c0e16" : "#a0a8bc"

                                        Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.toggleAlarmEnabled(modelData.id)
                                    }
                                }

                                // Delete button
                                Rectangle {
                                    width: 28
                                    height: 28
                                    radius: 9
                                    color: delAlarmMa.containsMouse ? root.cSurfaceHover : "transparent"

                                    Text {
                                        anchors.centerIn: parent
                                        text: "󰩺"
                                        color: delAlarmMa.containsMouse ? root.cAccent : root.cSubtext
                                        font.pixelSize: 14
                                        font.family: "JetBrainsMono Nerd Font Propo"
                                    }

                                    MouseArea {
                                        id: delAlarmMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.deleteAlarm(modelData.id)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Right-edge vertical notch handle (matches screenshot geometry, autohides)
        Rectangle {
            id: notchHandle
            anchors.right: parent.right
            anchors.rightMargin: root.handleVisible ? 0 : -24
            anchors.verticalCenter: parent.verticalCenter
            width: 24
            height: 194
            radius: 12
            color: root.cHandle
            border.width: 1
            border.color: root.cBorder
            opacity: root.handleVisible ? 1 : 0

            Behavior on anchors.rightMargin {
                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
            }
            Behavior on opacity {
                NumberAnimation { duration: 160 }
            }

            // Flatten right side flush to screen edge
            Rectangle {
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 12
                color: root.cHandle
            }

            Column {
                anchors.centerIn: parent
                spacing: 8

                // Expand / collapse chevron
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.expanded ? "›" : "‹"
                    color: chevMa.containsMouse ? root.cAccent : root.cSubtext
                    font.pixelSize: 16
                    font.weight: Font.Bold
                    font.family: "JetBrainsMono Nerd Font Propo"

                    MouseArea {
                        id: chevMa
                        anchors.fill: parent
                        anchors.margins: -6
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.toggleExpand()
                    }
                }

                // 4 vertical tab pills (active grows taller like the screenshot!)
                Repeater {
                    model: [
                        { idx: 1, tip: "Notepad" },
                        { idx: 2, tip: "Focus" },
                        { idx: 3, tip: "Alarm" },
                        { idx: 0, tip: "Sketchpad" }
                    ]
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool isActive: root.activeTab === modelData.idx
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 10
                        height: isActive ? (root.expanded ? 54 : 42) : 14
                        radius: 5
                        color: isActive ? root.cAccent : (dotMa.containsMouse ? "#77ffffff" : "#30ffffff")

                        Behavior on height { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                        Behavior on color { ColorAnimation { duration: 140 } }

                        MouseArea {
                            id: dotMa
                            anchors.fill: parent
                            anchors.margins: -5
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.openTab(modelData.idx)
                        }
                    }
                }
            }
        }
    }
}
