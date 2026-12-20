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
    property string mode: "region"          // "region" | "window" | "screen" | "color"
    property string initialMode: "region"
    property string defaultAction: Theme.screenshotAction
    property bool ocrAvailable: false
    property string captureTimestamp: ""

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
    property point cursorFromIpc: Qt.point(-1, -1)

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

    readonly property string finishScript: Qt.resolvedUrl("screenshot.sh").toString().replace("file://", "")

    readonly property bool activeAnimations: Theme.screenshotAnimations && root.active && root.mode !== "region"

    readonly property var modes: ["region", "window", "screen", "color"]
    readonly property var modeLabels: ({
            region: "Region",
            window: "Window",
            screen: "Screen",
            color: "Color"
        })
    readonly property var modeIcons: ({
            region: "\u{f0a6d}",
            window: "\u{f05af}",
            screen: "\u{f0379}",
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
        command: ["hyprctl", "-j", "--batch", "monitors; clients; getoption decoration:rounding; getoption general:border_size; cursorpos"]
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

    function startCapture(modeOverride: string, actionOverride: string) {
        root.initialMode = (modeOverride && root.modes.includes(modeOverride)) ? modeOverride : Theme.screenshotMode;
        root.defaultAction = (actionOverride && ["save", "copy", "edit"].includes(actionOverride)) ? actionOverride : Theme.screenshotAction;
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
        }
    }

    function setRegion(left: real, top: real, right: real, bottom: real) {
        const w = root.activeScreen?.width ?? 0;
        const h = root.activeScreen?.height ?? 0;
        const l = Math.max(0, Math.min(left, right));
        const t = Math.max(0, Math.min(top, bottom));
        root.selectionX = l;
        root.selectionY = t;
        root.selectionWidth = Math.min(w, Math.max(left, right)) - l;
        root.selectionHeight = Math.min(h, Math.max(top, bottom)) - t;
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
        if (root.mode === "color") {
            if (root.pickX >= 0)
                copyColor();
            return;
        }
        if (root.mode === "window" && !root.hasSelection && root.selectionWidth <= 0)
            return;
        finish(root.defaultAction);
    }

    function editSelection() {
        if (root.mode !== "color" && root.canConfirm)
            finish("edit");
    }

    function copyText() {
        if (root.mode !== "color" && root.canConfirm && root.ocrAvailable)
            finish("ocr:" + Theme.screenshotOcrLanguages.join("+"));
    }

    function finish(action: string) {
        saveScreenshot(root.selectionX, root.selectionY, root.selectionWidth, root.selectionHeight, action);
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
}
