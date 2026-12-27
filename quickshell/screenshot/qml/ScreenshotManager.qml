pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import "."

Scope {
    id: root

    signal done()

    property bool active: false
    property string captureType: Theme.captureType // "screenshot" | "record"
    property string mode: "region"          // "region" | "window" | "screen" | "color"
    property string initialMode: "region"
    property string defaultAction: Theme.screenshotAction
    property bool ocrAvailable: false
    property string captureTimestamp: ""

    // Recording options (in-overlay live toggles)
    property string recordAudio: Theme.recordAudio          // "none" | "output" | "input" | "both"
    property bool recordCursor: Theme.recordCursor
    property int recordCountdown: Theme.recordCountdown     // 0 | 3 | 5 | 10 (recorder only)
    property string recordContainer: Theme.recordContainer  // "mp4" | "mkv" | "gif"
    property string recordAspectRatio: Theme.recordAspectRatio // "free" | "16:9" | "9:16" | "1:1"
    property bool replayMode: Theme.replayEnabled

    // Countdown & active recording HUD state
    property bool countingDown: false
    property int countdownRemaining: 0
    property bool recordingActive: false
    property bool recordingPollArmed: false
    property bool recordingPaused: false
    property int recordingElapsedSec: 0
    property bool recordingIsRegion: false
    property string recordingMonitorName: ""
    property real recordingX: 0
    property real recordingY: 0
    property real recordingWidth: 0
    property real recordingHeight: 0
    property var recordingScreen: null

    // Selection coordinates
    property real selectionX: 0
    property real selectionY: 0
    property real selectionWidth: 0
    property real selectionHeight: 0

    // Confirmation state
    property bool hasSelection: false

    // Window info
    property string selectedWindowTitle: ""
    property string selectedWindowClass: ""

    // Monitor tracking
    property var hyprlandMonitor: Hyprland.focusedMonitor
    property var activeScreen: null

    // IPC data (fresh on each capture)
    property var windowsFromIpc: []
    property var monitorsFromIpc: []
    property var workspacesFromIpc: []
    property point cursorFromIpc: Qt.point(-1, -1)
    property int selectedWorkspaceIndex: 0
    readonly property var selectedWorkspace: root.workspacesFromIpc.length > 0 ? root.workspacesFromIpc[Math.max(0, Math.min(root.selectedWorkspaceIndex, root.workspacesFromIpc.length - 1))] : null

    // Size in the monitor's own pixels, as it will be saved
    readonly property real monitorScale: root.hyprlandMonitor?.scale || 1
    readonly property int realWidth: Math.round(root.selectionWidth * root.monitorScale)
    readonly property int realHeight: Math.round(root.selectionHeight * root.monitorScale)
    readonly property bool canConfirm: root.hasSelection || (root.mode === "window" && root.selectionWidth > 0) || (root.mode === "color" && root.pickX >= 0)

    // Color mode
    property real pickX: -1
    property real pickY: -1
    property color pickedColor: Theme.scrimColor
    property point sampledAt: Qt.point(-1, -1)
    property bool copyPending: false
    readonly property string pickedText: colorText(root.pickedColor, Theme.screenshotColorFormat)

    // Window rounding and border size from Hyprland
    property int hyprRounding: 0
    property int hyprBorderSize: 2
    readonly property int selectionRadius: root.mode === "window" ? root.hyprRounding : 0

    readonly property string finishScript: Qt.resolvedUrl("../scripts/screenshot.sh").toString().replace("file://", "")
    readonly property string recordScript: Qt.resolvedUrl("../scripts/record.sh").toString().replace("file://", "")

    readonly property bool activeAnimations: Theme.screenshotAnimations && root.active && root.mode !== "region"

    readonly property var modes: root.captureType === "record" ? ["region", "window", "screen", "workspace"] : ["region", "window", "screen", "workspace", "color"]
    readonly property var modeLabels: ({
            region: "Region",
            window: "Window",
            screen: "Screen",
            workspace: "Workspace",
            color: "Color"
        })
    readonly property var modeIcons: ({
            region: "\u{f0a6d}",
            window: "\u{f05af}",
            screen: "\u{f0379}",
            workspace: "\u{f01d9}",
            color: "\u{f020a}"
        })

    Behavior on selectionX {
        enabled: root.activeAnimations
        NumberAnimation {
            duration: Theme.animDurationLong
            easing.type: Easing.OutExpo
        }
    }
    Behavior on selectionY {
        enabled: root.activeAnimations
        NumberAnimation {
            duration: Theme.animDurationLong
            easing.type: Easing.OutExpo
        }
    }
    Behavior on selectionWidth {
        enabled: root.activeAnimations
        NumberAnimation {
            duration: Theme.animDurationLong
            easing.type: Easing.OutExpo
        }
    }
    Behavior on selectionHeight {
        enabled: root.activeAnimations
        NumberAnimation {
            duration: Theme.animDurationLong
            easing.type: Easing.OutExpo
        }
    }

    // One hyprctl call; --batch separates the replies with two blank lines
    Process {
        id: hyprctlInfo
        command: ["hyprctl", "-j", "--batch", "monitors; clients; getoption decoration:rounding; getoption general:border_size; cursorpos; workspaces"]
        stdout: StdioCollector {
            onStreamFinished: {
                const parts = text.split("\n\n\n").map(part => {
                    try {
                        return JSON.parse(part);
                    } catch (e) {
                        return null;
                    }
                });
                root.monitorsFromIpc = parts[0] ?? [];
                root.windowsFromIpc = parts[1] ?? [];
                root.hyprRounding = parts[2]?.int ?? 0;
                root.hyprBorderSize = parts[3]?.int ?? 2;
                root.cursorFromIpc = parts[4] ? Qt.point(parts[4].x, parts[4].y) : Qt.point(-1, -1);
                const rawWs = Array.isArray(parts[5]) ? parts[5] : [];
                root.workspacesFromIpc = rawWs.filter(w => w && w.id > 0).sort((a, b) => a.id - b.id);
                root.applyInitialMode();
                root.startGrimCapture();
            }
        }
    }

    Process {
        id: ocrCheck
        command: ["sh", "-c", "command -v tesseract"]
        onExited: code => root.ocrAvailable = code === 0
    }

    Process {
        id: grimCapture
        onExited: root.active = true
    }

    Process {
        id: recStartProc
        onExited: code => {
            if (code !== 0) {
                root.recordingActive = false;
                root.recordingPollArmed = false;
                root.done();
            } else {
                root.recordingPollArmed = true;
            }
        }
    }

    Process {
        id: recCheckProc
        command: ["pgrep", "-f", "^gpu-screen-recorder "]
        onExited: code => {
            if (root.recordingActive && code !== 0) {
                root.recordingActive = false;
                root.recordingPaused = false;
                recPollTimer.stop();
                recElapsedTimer.stop();
                root.done();
            }
        }
    }

    Timer {
        id: countdownTimer
        interval: 1000
        repeat: true
        onTriggered: {
            if (root.countdownRemaining > 1) {
                root.countdownRemaining -= 1;
            } else {
                countdownTimer.stop();
                root.countingDown = false;
                root.startRecordingNow();
            }
        }
    }

    Timer {
        id: recElapsedTimer
        interval: 1000
        repeat: true
        running: root.recordingActive && !root.recordingPaused
        onTriggered: root.recordingElapsedSec += 1
    }

    Timer {
        id: recPollTimer
        interval: 500
        repeat: true
        running: root.recordingActive && root.recordingPollArmed
        onTriggered: {
            if (!recCheckProc.running)
                recCheckProc.running = true;
        }
    }

    function startCapture(modeOverride: string, actionOverride: string, captureTypeOverride: string) {
        const ctype = (captureTypeOverride === "record" || captureTypeOverride === "screenshot") ? captureTypeOverride : Theme.captureType;
        root.captureType = ctype;
        const allowedModes = ctype === "record" ? ["region", "window", "screen", "workspace"] : ["region", "window", "screen", "workspace", "color"];
        root.initialMode = (modeOverride && allowedModes.includes(modeOverride)) ? modeOverride : (allowedModes.includes(Theme.screenshotMode) ? Theme.screenshotMode : "region");
        root.defaultAction = (actionOverride && ["save", "copy", "edit"].includes(actionOverride)) ? actionOverride : Theme.screenshotAction;
        root.recordAudio = Theme.recordAudio;
        root.recordCursor = Theme.recordCursor;
        root.recordCountdown = Theme.recordCountdown;
        root.recordContainer = Theme.recordContainer;
        root.recordAspectRatio = Theme.recordAspectRatio;
        root.replayMode = Theme.replayEnabled;
        prepareCapture();
        hyprctlInfo.running = true;
        ocrCheck.running = true;
    }

    function tempPathForScreen(screenName: string): string {
        if (root.captureTimestamp === "")
            return "";
        return Quickshell.cachePath(`screenshot-${root.captureTimestamp}-${screenName}.png`);
    }

    function cleanupTempFiles() {
        const paths = root.monitorsFromIpc.map(m => tempPathForScreen(m.name));
        if (paths.length > 0)
            Quickshell.execDetached(["rm", "-f", ...paths]);
        root.captureTimestamp = "";
    }

    function cancelCapture() {
        root.hasSelection = false;
        cleanupTempFiles();
        root.active = false;
        root.done();
    }

    function resetSelection() {
        root.hasSelection = false;
        root.selectionX = 0;
        root.selectionY = 0;
        root.selectionWidth = 0;
        root.selectionHeight = 0;
        root.selectedWindowTitle = "";
        root.selectedWindowClass = "";
    }

    function setMode(newMode: string) {
        resetSelection();
        root.mode = newMode;

        if (newMode === "screen") {
            root.selectionX = 0;
            root.selectionY = 0;
            root.selectionWidth = root.activeScreen?.width || 1920;
            root.selectionHeight = root.activeScreen?.height || 1080;
            root.hasSelection = true;
            root.selectedWindowTitle = root.hyprlandMonitor?.name || "Monitor";
        } else if (newMode === "workspace") {
            const activeWsId = root.monitorsFromIpc.find(m => m.name === root.activeScreen?.name)?.activeWorkspace?.id;
            const idx = root.workspacesFromIpc.findIndex(w => w.id === activeWsId);
            root.selectedWorkspaceIndex = idx >= 0 ? idx : 0;
            applyWorkspaceSelection();
        }
    }

    function applyWorkspaceSelection() {
        const ws = root.selectedWorkspace;
        if (!ws) {
            resetSelection();
            return;
        }
        const targetScreen = Quickshell.screens.find(s => s.name === ws.monitor);
        if (targetScreen) {
            root.activeScreen = targetScreen;
            root.hyprlandMonitor = Hyprland.monitorFor(targetScreen);
        }
        root.selectionX = 0;
        root.selectionY = 0;
        root.selectionWidth = root.activeScreen?.width || 1920;
        root.selectionHeight = root.activeScreen?.height || 1080;
        root.hasSelection = true;
        root.selectedWindowTitle = `WS ${ws.name}`;
        root.selectedWindowClass = ws.lastwindowtitle || ws.monitor || "";
    }

    function cycleWorkspace(delta: int) {
        if (root.workspacesFromIpc.length === 0)
            return;
        const len = root.workspacesFromIpc.length;
        root.selectedWorkspaceIndex = ((root.selectedWorkspaceIndex + delta) % len + len) % len;
        if (root.mode === "workspace")
            applyWorkspaceSelection();
    }

    function setCaptureType(newType: string) {
        if (newType !== "screenshot" && newType !== "record")
            return;
        root.captureType = newType;
        Theme.setSetting("captureType", newType);
        if (newType === "record" && root.mode === "color")
            setMode("region");
    }

    function cycleAudio() {
        const order = ["output", "input", "both", "none"];
        const idx = order.indexOf(root.recordAudio);
        root.recordAudio = order[(idx + 1) % order.length];
        Theme.setSetting("recordAudio", root.recordAudio);
    }

    function toggleCursor() {
        root.recordCursor = !root.recordCursor;
        Theme.setSetting("recordCursor", root.recordCursor);
    }

    function cycleCountdown() {
        if (root.captureType !== "record")
            return;
        const order = [0, 3, 5, 10];
        const idx = order.indexOf(root.recordCountdown);
        root.recordCountdown = order[(idx + 1) % order.length];
        Theme.setSetting("recordCountdown", root.recordCountdown);
    }

    function cycleContainer() {
        const order = ["mp4", "mkv", "gif"];
        const idx = order.indexOf(root.recordContainer);
        root.recordContainer = order[(idx + 1) % order.length];
        Theme.setSetting("recordContainer", root.recordContainer);
    }

    function cycleAspectRatio() {
        const order = ["free", "16:9", "9:16", "1:1"];
        const idx = order.indexOf(root.recordAspectRatio);
        root.recordAspectRatio = order[(idx + 1) % order.length];
        Theme.setSetting("recordAspectRatio", root.recordAspectRatio);
    }

    function toggleReplay() {
        root.replayMode = !root.replayMode;
        Theme.setSetting("replayEnabled", root.replayMode);
    }

    function setRegion(left: real, top: real, right: real, bottom: real) {
        const w = root.activeScreen?.width ?? 0;
        const h = root.activeScreen?.height ?? 0;
        let l = Math.max(0, Math.min(left, right));
        let t = Math.max(0, Math.min(top, bottom));
        let r = Math.min(w, Math.max(left, right));
        let b = Math.min(h, Math.max(top, bottom));

        if (root.captureType === "record" && root.recordAspectRatio !== "free") {
            const parts = root.recordAspectRatio.split(":");
            const ratio = Number(parts[0]) / Number(parts[1]);
            let rw = r - l;
            let rh = b - t;
            if (rw > 0 && rh > 0) {
                if (rw / rh > ratio)
                    rw = rh * ratio;
                else
                    rh = rw / ratio;
                if (right < left)
                    l = Math.max(0, r - rw);
                else
                    r = Math.min(w, l + rw);
                if (bottom < top)
                    t = Math.max(0, b - rh);
                else
                    b = Math.min(h, t + rh);
            }
        }

        root.selectionX = l;
        root.selectionY = t;
        root.selectionWidth = Math.max(0, r - l);
        root.selectionHeight = Math.max(0, b - t);
    }

    function moveRegion(x: real, y: real) {
        const w = root.activeScreen?.width ?? 0;
        const h = root.activeScreen?.height ?? 0;
        root.selectionX = Math.max(0, Math.min(x, w - root.selectionWidth));
        root.selectionY = Math.max(0, Math.min(y, h - root.selectionHeight));
    }

    function nudge(dx: int, dy: int, resize: bool) {
        if (root.mode === "color") {
            setPick(root.pickX + dx, root.pickY + dy);
            return;
        }
        if (root.mode !== "region" || !root.hasSelection)
            return;
        if (resize)
            setRegion(root.selectionX, root.selectionY, root.selectionX + Math.max(1, root.selectionWidth + dx), root.selectionY + Math.max(1, root.selectionHeight + dy));
        else
            moveRegion(root.selectionX + dx, root.selectionY + dy);
    }

    function setPick(x: real, y: real) {
        const w = root.activeScreen?.width ?? 1;
        const h = root.activeScreen?.height ?? 1;
        root.pickX = Math.max(0, Math.min(Math.floor(x), w - 1));
        root.pickY = Math.max(0, Math.min(Math.floor(y), h - 1));
    }

    function colorText(c: color, format: string): string {
        const channel = v => Math.round(v * 255);
        switch (format) {
        case "rgb":
            return `rgb(${channel(c.r)}, ${channel(c.g)}, ${channel(c.b)})`;
        case "hsl":
            return `hsl(${Math.round(Math.max(0, c.hslHue) * 360)}, ${Math.round(c.hslSaturation * 100)}%, ${Math.round(c.hslLightness * 100)}%)`;
        default:
            return "#" + [c.r, c.g, c.b].map(v => channel(v).toString(16).padStart(2, "0")).join("");
        }
    }

    function setSample(x: real, y: real, c: color) {
        root.pickedColor = c;
        root.sampledAt = Qt.point(x, y);
        if (root.copyPending && x === root.pickX && y === root.pickY)
            copyColor();
    }

    function copyColor() {
        if (root.sampledAt.x !== root.pickX || root.sampledAt.y !== root.pickY) {
            root.copyPending = true;
            return;
        }
        root.copyPending = false;
        const text = root.pickedText;
        const hex = colorText(root.pickedColor, "hex");
        Quickshell.execDetached(["sh", "-c", `
            wl-copy -- "$1"
            dir="\${XDG_CACHE_HOME:-$HOME/.cache}/quickshell/screenshots"
            mkdir -p "$dir"
            swatch="$dir/color-\${2#\\#}.png"
            magick -size 64x64 "xc:$2" "$swatch"
            notify-send -a Screenshot -i "$swatch" -h string:desktop-entry:org.xfce.screenshooter "$3" "$1"
        `, "sh", text, hex, "Color copied"]);
        cancelCapture();
    }

    function confirmSelection() {
        if (root.captureType === "screenshot") {
            if (root.mode === "color") {
                if (root.pickX >= 0)
                    copyColor();
                return;
            }
            if (root.mode === "window" && !root.hasSelection && root.selectionWidth <= 0)
                return;
            finish(root.defaultAction);
            return;
        }

        // Record mode
        if (root.mode === "window" && !root.hasSelection && root.selectionWidth <= 0)
            return;
        if (root.selectionWidth < 5 || root.selectionHeight < 5)
            return;
        prepareRecordingStart();
    }

    function editSelection() {
        if (root.captureType === "screenshot" && root.mode !== "color" && root.canConfirm)
            finish("edit");
    }

    function copyText() {
        if (root.captureType === "screenshot" && root.mode !== "color" && root.canConfirm && root.ocrAvailable)
            finish("ocr:" + Theme.screenshotOcrLanguages.join("+"));
    }

    function finish(action: string) {
        if (root.mode === "workspace" && root.selectedWorkspace) {
            const ws = root.selectedWorkspace;
            const mon = root.monitorsFromIpc.find(m => m.name === ws.monitor);
            const prevWsId = mon?.activeWorkspace?.id;
            if (prevWsId && prevWsId !== ws.id) {
                saveWorkspaceScreenshot(ws.id, prevWsId, ws.monitor, action);
                return;
            }
        }
        saveScreenshot(root.selectionX, root.selectionY, root.selectionWidth, root.selectionHeight, action);
    }

    function saveWorkspaceScreenshot(targetWsId: int, prevWsId: int, monitorName: string, action: string) {
        const scale = root.monitorsFromIpc.find(m => m.name === monitorName)?.scale || 1;
        const w = Math.round((root.activeScreen?.width || 1920) * scale);
        const h = Math.round((root.activeScreen?.height || 1080) * scale);
        const geometry = `${w}x${h}+0+0`;
        const freshPath = Quickshell.cachePath(`workspace-${Date.now()}-${monitorName}.png`);
        const tempFiles = root.monitorsFromIpc.map(m => tempPathForScreen(m.name));

        root.active = false;
        root.hasSelection = false;
        root.captureTimestamp = "";

        Quickshell.execDetached([
            "sh", "-c",
            'finish="$1"; target_ws="$2"; prev_ws="$3"; mon="$4"; fresh="$5"; act="$6"; geom="$7"; folder="$8"; fname="$9"; shift 9; rm -f "$@"; hyprctl dispatch workspace "$target_ws" >/dev/null && sleep 0.2 && grim -l 0 -o "$mon" "$fresh" && hyprctl dispatch workspace "$prev_ws" >/dev/null && exec "$finish" "$act" "$fresh" "$geom" "$folder" "$fname" "$fresh"',
            "sh", root.finishScript, String(targetWsId), String(prevWsId), monitorName, freshPath, action, geometry, Theme.screenshotFolder, Theme.screenshotFilename, ...tempFiles
        ]);
        root.done();
    }

    function prepareRecordingStart() {
        const isWs = root.mode === "workspace" && root.selectedWorkspace;
        root.recordingIsRegion = root.mode !== "screen" && !isWs;
        root.recordingMonitorName = isWs ? root.selectedWorkspace.monitor : (root.hyprlandMonitor?.name || "");
        root.recordingX = root.selectionX;
        root.recordingY = root.selectionY;
        root.recordingWidth = root.selectionWidth;
        root.recordingHeight = root.selectionHeight;
        root.recordingScreen = root.activeScreen;

        if (isWs) {
            const mon = root.monitorsFromIpc.find(m => m.name === root.selectedWorkspace.monitor);
            if (!mon || mon.activeWorkspace?.id !== root.selectedWorkspace.id)
                Quickshell.execDetached(["hyprctl", "dispatch", "workspace", String(root.selectedWorkspace.id)]);
        }

        root.active = false;
        root.hasSelection = false;
        cleanupTempFiles();

        if (root.recordCountdown > 0) {
            root.countdownRemaining = root.recordCountdown;
            root.countingDown = true;
            countdownTimer.start();
        } else {
            startRecordingNow();
        }
    }

    function cancelCountdown() {
        countdownTimer.stop();
        root.countingDown = false;
        root.countdownRemaining = 0;
        root.done();
    }

    function startRecordingNow() {
        const monitor = root.monitorsFromIpc.find(m => m.name === root.recordingMonitorName);
        const scale = monitor?.scale || root.hyprlandMonitor?.scale || 1;
        const monX = monitor?.x ?? 0;
        const monY = monitor?.y ?? 0;

        let target = root.recordingMonitorName;
        let regionGeom = "";
        if (root.recordingIsRegion) {
            target = "region";
            const rw = Math.max(2, Math.round(root.recordingWidth) & ~1);
            const rh = Math.max(2, Math.round(root.recordingHeight) & ~1);
            const rx = Math.round(monX + root.recordingX);
            const ry = Math.round(monY + root.recordingY);
            regionGeom = `${rw}x${rh}+${rx}+${ry}`;
        }

        root.recordingElapsedSec = 0;
        root.recordingPaused = false;
        root.recordingPollArmed = false;
        root.recordingActive = true;

        recStartProc.command = [
            root.recordScript,
            "start",
            target,
            regionGeom,
            String(Theme.recordFps),
            Theme.recordQuality,
            Theme.recordCodec,
            root.recordContainer,
            root.recordAudio,
            root.recordCursor ? "yes" : "no",
            Theme.recordFolder,
            Theme.recordFilename,
            Theme.recordCopyClipboard ? "1" : "0",
            root.replayMode ? String(Theme.replaySeconds) : "0"
        ];
        recStartProc.running = true;
    }

    function togglePauseRecording() {
        if (!root.recordingActive)
            return;
        root.recordingPaused = !root.recordingPaused;
        Quickshell.execDetached([root.recordScript, "pause"]);
    }

    function stopRecording() {
        if (!root.recordingActive)
            return;
        Quickshell.execDetached([root.recordScript, "stop"]);
    }

    function saveReplay() {
        if (!root.recordingActive || !root.replayMode)
            return;
        Quickshell.execDetached([root.recordScript, "save-replay"]);
    }

    function windowsOnScreen(screenName: string): var {
        const monitor = root.monitorsFromIpc.find(m => m.name === screenName);
        if (!monitor)
            return [];

        const specialId = monitor.specialWorkspace?.name ? monitor.specialWorkspace.id : null;
        const activeId = monitor.activeWorkspace?.id;
        const rank = win => [win.workspace?.id === specialId ? 0 : 1, win.pinned ? 0 : 1, win.fullscreen ? 0 : 1, win.floating ? 0 : 1, win.focusHistoryID ?? 0];

        return root.windowsFromIpc.filter(win => {
            if (!win?.at || !win?.size || win.hidden || win.mapped === false)
                return false;
            if (win.title === "" && win.class === "")
                return false;
            return win.workspace?.id === activeId || (specialId !== null && win.workspace?.id === specialId);
        }).sort((a, b) => {
            const ra = rank(a);
            const rb = rank(b);
            for (let i = 0; i < ra.length; i++)
                if (ra[i] !== rb[i])
                    return ra[i] - rb[i];
            return 0;
        }).map(win => ({
                    x: win.at[0] - monitor.x,
                    y: win.at[1] - monitor.y,
                    width: win.size[0],
                    height: win.size[1],
                    title: win.title || win.class || "Window",
                    windowClass: win.class || ""
                }));
    }

    function checkWindowAt(mouseX: real, mouseY: real, screenName: string) {
        const win = windowsOnScreen(screenName).find(w => mouseX >= w.x && mouseX <= w.x + w.width && mouseY >= w.y && mouseY <= w.y + w.height);
        if (!win) {
            resetSelection();
            return;
        }
        root.selectionX = win.x;
        root.selectionY = win.y;
        root.selectionWidth = win.width;
        root.selectionHeight = win.height;
        root.selectedWindowTitle = win.title;
        root.selectedWindowClass = win.windowClass;
    }

    function applyInitialMode() {
        const focused = root.monitorsFromIpc.find(m => m.focused);
        const screen = Quickshell.screens.find(s => s.name === focused?.name);
        if (screen) {
            root.activeScreen = screen;
            root.hyprlandMonitor = Hyprland.monitorFor(screen);
        }

        setMode(root.initialMode);
        const monitor = root.monitorsFromIpc.find(m => m.name === root.activeScreen?.name);
        if (root.mode === "window" && monitor)
            checkWindowAt(root.cursorFromIpc.x - monitor.x, root.cursorFromIpc.y - monitor.y, monitor.name);
        else if (root.mode === "color" && monitor)
            setPick(root.cursorFromIpc.x - monitor.x, root.cursorFromIpc.y - monitor.y);
    }

    function prepareCapture() {
        root.mode = root.initialMode;
        root.pickX = -1;
        root.pickY = -1;
        root.sampledAt = Qt.point(-1, -1);
        root.copyPending = false;
        resetSelection();
        root.activeScreen = null;

        const monitor = Hyprland.focusedMonitor;
        if (monitor) {
            for (const screen of Quickshell.screens) {
                if (screen.name === monitor.name) {
                    root.activeScreen = screen;
                    root.hyprlandMonitor = monitor;
                    break;
                }
            }
        }

        root.captureTimestamp = String(Date.now());
    }

    // Uncompressed PNGs (-l 0): ~35ms instead of ~1.5s per monitor
    function startGrimCapture() {
        const args = [];
        for (const monitor of root.monitorsFromIpc)
            args.push(monitor.name, tempPathForScreen(monitor.name));
        grimCapture.command = ["sh", "-c", 'while [ $# -gt 0 ]; do grim -l 0 -o "$1" "$2" & shift 2; done; wait', "sh", ...args];
        grimCapture.running = true;
    }

    function saveScreenshot(x: real, y: real, width: real, height: real, action: string) {
        if (width < 5 || height < 5)
            return;

        const scale = root.hyprlandMonitor?.scale || 1;
        const sourcePath = tempPathForScreen(root.hyprlandMonitor?.name || "");
        const geometry = Math.round(width * scale) + "x" + Math.round(height * scale) + "+" + Math.round(x * scale) + "+" + Math.round(y * scale);
        const tempFiles = root.monitorsFromIpc.map(m => tempPathForScreen(m.name));

        root.active = false;
        root.hasSelection = false;
        root.captureTimestamp = "";
        Quickshell.execDetached([root.finishScript, action, sourcePath, geometry, Theme.screenshotFolder, Theme.screenshotFilename, ...tempFiles]);
        root.done();
    }

    Loader {
        active: root.active
        sourceComponent: Component {
            Variants {
                model: Quickshell.screens

                delegate: ScreenshotOverlay {
                    required property var modelData
                    screen: modelData
                    screenshot: root
                }
            }
        }
    }

    Loader {
        active: root.countingDown || root.recordingActive
        sourceComponent: Component {
            RecordingHud {
                screenshot: root
                screen: root.recordingScreen ?? root.activeScreen ?? Quickshell.screens[0]
            }
        }
    }
}
