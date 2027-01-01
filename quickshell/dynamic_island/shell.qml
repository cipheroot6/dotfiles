pragma ComponentBehavior: Bound
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Services.Notifications
import "qml/core"
import "qml/productivity"


Scope {
    id: shellRoot


    function toggleTodo() {
        // Close control center on all windows first
        shellRoot.forEachWindow((w) => { if (w && w.closeControlCenter) w.closeControlCenter(); });
        todoVariants.instances.forEach((w) => { if (w) w.toggle(); });
    }

    function toggleJournal() {
        shellRoot.forEachWindow((w) => { if (w && w.closeControlCenter) w.closeControlCenter(); });
        journalVariants.instances.forEach((w) => { if (w) w.toggle(); });
    }

    function lockJournal() {
        journalVariants.instances.forEach((w) => { if (w) w.lock(); });
    }

    function forEachWindow(callback) {
        const windows = panelVariants.instances ? panelVariants.instances : [];
        for (let index = 0; index < windows.length; index++) {
            const window = windows[index];
            if (window)
                callback(window);
        }
    }

    function anyOverviewOpen() {
        const windows = panelVariants.instances ? panelVariants.instances : [];
        for (let index = 0; index < windows.length; index++) {
            const window = windows[index];
            if (window && window.overviewPhase !== "closed")
                return true;
        }

        return false;
    }

    function prepareOverviewAll() {
        shellRoot.forEachWindow((window) => window.prepareOverview());
    }

    function cancelPreparedOverviewAll() {
        shellRoot.forEachWindow((window) => window.cancelPreparedOverview());
    }

    function openOverviewAll() {
        shellRoot.forEachWindow((window) => window.openOverview());
    }

    function closeOverviewAll() {
        shellRoot.forEachWindow((window) => window.closeOverview());
    }

    function toggleOverviewAll() {
        if (shellRoot.anyOverviewOpen())
            shellRoot.closeOverviewAll();
        else
            shellRoot.openOverviewAll();
    }

    IpcHandler {
        target: "overview"

        function toggle() {
            shellRoot.toggleOverviewAll();
        }

        function open() {
            shellRoot.openOverviewAll();
        }

        function close() {
            shellRoot.closeOverviewAll();
        }

        function refreshWallpaperCache() {
            shellRoot.forEachWindow((window) => {
                if (window && window.prewarmWallpaperCache)
                    window.prewarmWallpaperCache();
            });
        }
    }

    GlobalShortcut {
        appid: UserConfig.overviewGlobalShortcutAppid
        name: UserConfig.overviewGlobalShortcutName

        onPressed: shellRoot.toggleOverviewAll()
    }

    GlobalShortcut {
        appid: UserConfig.overviewGlobalShortcutAppid
        name: "dynamic-island-time-hold"

        onPressed: {
            shellRoot.forEachWindow((w) => {
                if (w && w.tempShowTime)
                    w.tempShowTime();
            });
        }

        onReleased: {
            shellRoot.forEachWindow((w) => {
                if (w && w.restoreFromTempShowTime)
                    w.restoreFromTempShowTime();
            });
        }
    }

    IpcHandler {
        target: "time-hold"

        function press() {
            shellRoot.forEachWindow((w) => {
                if (w && w.tempShowTime)
                    w.tempShowTime();
            });
        }

        function release() {
            shellRoot.forEachWindow((w) => {
                if (w && w.restoreFromTempShowTime)
                    w.restoreFromTempShowTime();
            });
        }
    }




    IpcHandler {
        target: "todo"
        function toggle() {
            todoVariants.instances.forEach((w) => { if (w) w.toggle(); });
        }
    }

    IpcHandler {
        target: "workout"
        function toggle() {
            workoutVariants.instances.forEach((w) => { if (w) w.toggle(); });
        }
    }

    IpcHandler {
        target: "pomodoro"
        function toggle() {
            shellRoot.forEachWindow((w) => { if (w && w.togglePomodoro) w.togglePomodoro(); });
        }
    }

    IpcHandler {
        target: "aiprompt"
        function toggle() {
            shellRoot.forEachWindow((w) => { if (w && w.toggleAiPrompt) w.toggleAiPrompt(); });
        }
    }

    IpcHandler {
        target: "clipboard"
        function toggle() {
            shellRoot.forEachWindow((w) => { if (w && w.toggleClipboard) w.toggleClipboard(); });
        }
    }

    IpcHandler {
        target: "volume-mixer"
        function toggle() {
            shellRoot.forEachWindow((w) => { if (w && w.toggleVolumeMixer) w.toggleVolumeMixer(); });
        }
    }

    function anyLauncherOpen() {
        const windows = panelVariants.instances ? panelVariants.instances : [];
        for (let index = 0; index < windows.length; index++) {
            const window = windows[index];
            if (window && window.appLauncherOpen)
                return true;
        }
        return false;
    }

    function targetWindow() {
        const windows = panelVariants.instances ? panelVariants.instances : [];
        let target = null;
        for (let index = 0; index < windows.length; index++) {
            const window = windows[index];
            if (window && window.monitorFocused)
                return window;
            if (!target && window)
                target = window;
        }
        return target;
    }

    function openLauncherOnFocused() {
        const target = targetWindow();
        if (target && target.setAppLauncherVisible)
            target.setAppLauncherVisible(true);
    }

    function closeLauncherAll() {
        shellRoot.forEachWindow((w) => {
            if (w && w.setAppLauncherVisible)
                w.setAppLauncherVisible(false);
        });
    }

    function toggleLauncher() {
        if (shellRoot.anyLauncherOpen())
            shellRoot.closeLauncherAll();
        else
            shellRoot.openLauncherOnFocused();
    }

    function toggleNotificationCenter() {
        let dismissed = false;
        shellRoot.forEachWindow((w) => {
            if (w && w.isNotificationOpen && w.isNotificationOpen()) {
                w.dismissNotification();
                dismissed = true;
            }
        });
        if (dismissed)
            return;

        const target = targetWindow();
        if (!target || !target.showNotification)
            return;

        if (notificationBridge.hasLastNotification) {
            target.showNotification(
                notificationBridge.lastAppName,
                notificationBridge.lastSummary,
                notificationBridge.lastBody
            );
        } else {
            target.showNotification("Notifications", "No recent notifications", "");
        }
    }

    function launchExternalOrFallback(scriptPath, fallbackFn) {
        if (scriptPath && scriptPath.length > 0) {
            scriptCheckLauncher.exec([
                "sh", "-c",
                "if [ -x \"$1\" ]; then \"$1\" >/dev/null 2>&1 & echo ok; else echo missing; fi",
                "sh", scriptPath
            ]);
            scriptCheckLauncher.pendingFallback = fallbackFn;
            return;
        }
        if (fallbackFn)
            fallbackFn();
    }

    Process {
        id: scriptCheckLauncher
        property var pendingFallback: null
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const fn = scriptCheckLauncher.pendingFallback;
                scriptCheckLauncher.pendingFallback = null;
                if (String(text).trim() !== "ok" && fn)
                    fn();
            }
        }
    }

    QtObject {
        id: notificationBridge

        property bool captureActive: false
        property int captureStage: -1
        property string pendingAppName: ""
        property string pendingSummary: ""
        property string pendingBody: ""
        property string lastAppName: ""
        property string lastSummary: ""
        property string lastBody: ""
        property bool hasLastNotification: false

        function resetCapture() {
            captureActive = false;
            captureStage = -1;
            pendingAppName = "";
            pendingSummary = "";
            pendingBody = "";
        }

        function beginCapture() {
            resetCapture();
            captureActive = true;
            captureStage = 0;
        }

        function decodeMonitorString(line) {
            const match = line.match(/^\s*string "(.*)"\s*$/);
            if (!match)
                return "";

            try {
                return JSON.parse("\"" + match[1] + "\"");
            } catch (error) {
                return match[1].replace(/\\"/g, "\"").replace(/\\\\/g, "\\");
            }
        }

        function commitCapture() {
            lastAppName = pendingAppName;
            lastSummary = pendingSummary;
            lastBody = pendingBody;
            hasLastNotification = true;
            const appName = pendingAppName;
            const summary = pendingSummary;
            const body = pendingBody;
            shellRoot.forEachWindow((w) => {
                if (w && w.showNotification)
                    w.showNotification(appName, summary, body);
            });
            resetCapture();
        }

        function handleLine(rawLine) {
            const line = String(rawLine === undefined || rawLine === null ? "" : rawLine).trim();
            if (line === "")
                return;

            if (line.indexOf("member=Notify") !== -1) {
                beginCapture();
                return;
            }
            if (!captureActive)
                return;

            switch (captureStage) {
            case 0:
                if (!line.startsWith("string "))
                    return;
                pendingAppName = decodeMonitorString(line);
                captureStage = 1;
                return;
            case 1:
                if (!line.startsWith("uint32 "))
                    return;
                captureStage = 2;
                return;
            case 2:
                if (!line.startsWith("string "))
                    return;
                captureStage = 3;
                return;
            case 3:
                if (!line.startsWith("string "))
                    return;
                pendingSummary = decodeMonitorString(line);
                captureStage = 4;
                return;
            case 4:
                if (!line.startsWith("string "))
                    return;
                pendingBody = decodeMonitorString(line);
                commitCapture();
                return;
            default:
                resetCapture();
            }
        }
    }

    Timer {
        id: notificationMonitorRestartTimer
        interval: 1200
        repeat: false
        onTriggered: notificationMonitor.running = true
    }

    Process {
        id: notificationMonitor
        running: true
        command: ["dbus-monitor", "--session", "type='method_call',interface='org.freedesktop.Notifications',member='Notify'"]
        onExited: notificationMonitorRestartTimer.restart()
        stdout: SplitParser {
            splitMarker: "\n"
            onRead: function(data) {
                notificationBridge.handleLine(data);
            }
        }
    }

    Process {
        id: clipboardDaemon
        readonly property string appendClipScript: decodeURIComponent(String(Qt.resolvedUrl("bin/append_clip.py")).replace(/^file:\/\//, ""))
        command: ["sh", "-c", "pkill -f \"wl-paste --watch.*append_clip\\.py\" 2>/dev/null || true; exec wl-paste --watch python3 \"$1\"", "sh", appendClipScript]
        Component.onCompleted: exec(command)
    }

    GlobalShortcut {
        appid: UserConfig.overviewGlobalShortcutAppid
        name: "dynamic-island-launcher"

        onPressed: shellRoot.toggleLauncher()
    }

    IpcHandler {
        target: "launcher"
        function toggle() {
            shellRoot.toggleLauncher();
        }
        function open() {
            shellRoot.closeLauncherAll();
            shellRoot.openLauncherOnFocused();
        }
        function close() {
            shellRoot.closeLauncherAll();
        }
    }

    IpcHandler {
        target: "island"
        function toggle() {
            shellRoot.forEachWindow((w) => {
                if (w && w.toggleIslandVisibility)
                    w.toggleIslandVisibility();
            });
        }
    }

    function dispatchIslandAction(action) {
        switch (action) {
        case "swipeRight": {
            const w = shellRoot.targetWindow();
            if (w && w.swipeRight) w.swipeRight();
            return;
        }
        case "swipeLeft": {
            const w = shellRoot.targetWindow();
            if (w && w.swipeLeft) w.swipeLeft();
            return;
        }
        case "showClock": {
            const w = shellRoot.targetWindow();
            if (w && w.showClock) w.showClock();
            return;
        }
        case "showTimer": {
            const w = shellRoot.targetWindow();
            if (w && w.showTimer) w.showTimer();
            return;
        }
        case "togglePlayer": {
            const w = shellRoot.targetWindow();
            if (w && w.togglePlayer) w.togglePlayer();
            return;
        }
        case "toggleControlCenter": {
            const w = shellRoot.targetWindow();
            if (w && w.toggleControlCenter) w.toggleControlCenter();
            return;
        }
        case "togglePowerMenu":
            shellRoot.launchExternalOrFallback(UserConfig.scriptPaths["button_4"], function() {
                shellRoot.toggleLauncher();
            });
            return;
        case "toggleNotificationCenter":
            shellRoot.toggleNotificationCenter();
            return;
        case "toggleWallpaperPicker": {
            const openSettingsScript = decodeURIComponent(String(Qt.resolvedUrl("open-settings.sh")).replace(/^file:\/\//, ""));
            shellRoot.launchExternalOrFallback(UserConfig.scriptPaths["button_3"], function() {
                Quickshell.execDetached(["sh", openSettingsScript]);
            });
            return;
        }
        case "toggleApplicationLauncher":
            shellRoot.toggleLauncher();
            return;
        case "toggleFileShelf": {
            const w = shellRoot.targetWindow();
            if (w && w.toggleDropzone) w.toggleDropzone();
            return;
        }
        case "toggleCalendar": {
            Quickshell.execDetached(["qs", "-p", Quickshell.env("HOME") + "/.config/quickshell/quickbar/shell.qml", "ipc", "call", "quickbar", "openPanel", "calendar"]);
            return;
        }
        default:
            return;
        }
    }

    IpcHandler {
        target: "input-prompt"
        function set(source: string, kind: string, cmd: string, text: string): void {
            shellRoot.forEachWindow((w) => {
                if (w && w.setInputPrompt)
                    w.setInputPrompt(source, kind, cmd, text);
            });
        }
        function clear(): void {
            shellRoot.forEachWindow((w) => {
                if (w && w.clearInputPrompt)
                    w.clearInputPrompt();
            });
        }
    }

    IpcHandler {
        target: "dynamic_island"
        function swipeRight() { shellRoot.dispatchIslandAction("swipeRight"); }
        function swipeLeft() { shellRoot.dispatchIslandAction("swipeLeft"); }
        function showClock() { shellRoot.dispatchIslandAction("showClock"); }
        function showTimer() { shellRoot.dispatchIslandAction("showTimer"); }
        function togglePlayer() { shellRoot.dispatchIslandAction("togglePlayer"); }
        function toggleControlCenter() { shellRoot.dispatchIslandAction("toggleControlCenter"); }
        function togglePowerMenu() { shellRoot.dispatchIslandAction("togglePowerMenu"); }
        function toggleNotificationCenter() { shellRoot.dispatchIslandAction("toggleNotificationCenter"); }
        function toggleWallpaperPicker() { shellRoot.dispatchIslandAction("toggleWallpaperPicker"); }
        function toggleApplicationLauncher() { shellRoot.dispatchIslandAction("toggleApplicationLauncher"); }
        function toggleFileShelf() { shellRoot.dispatchIslandAction("toggleFileShelf"); }
        function toggleCalendar() { shellRoot.dispatchIslandAction("toggleCalendar"); }
    }

    IpcHandler {
        target: "journal"
        function toggle() { shellRoot.toggleJournal(); }
        function lock() { shellRoot.lockJournal(); }
    }

    // Legacy compatibility alias for existing Hyprland/Niri binds targeting "tide"
    IpcHandler {
        target: "tide"
        function swipeRight() { shellRoot.dispatchIslandAction("swipeRight"); }
        function swipeLeft() { shellRoot.dispatchIslandAction("swipeLeft"); }
        function showClock() { shellRoot.dispatchIslandAction("showClock"); }
        function showTimer() { shellRoot.dispatchIslandAction("showTimer"); }
        function togglePlayer() { shellRoot.dispatchIslandAction("togglePlayer"); }
        function toggleControlCenter() { shellRoot.dispatchIslandAction("toggleControlCenter"); }
        function togglePowerMenu() { shellRoot.dispatchIslandAction("togglePowerMenu"); }
        function toggleNotificationCenter() { shellRoot.dispatchIslandAction("toggleNotificationCenter"); }
        function toggleWallpaperPicker() { shellRoot.dispatchIslandAction("toggleWallpaperPicker"); }
        function toggleApplicationLauncher() { shellRoot.dispatchIslandAction("toggleApplicationLauncher"); }
        function toggleFileShelf() { shellRoot.dispatchIslandAction("toggleFileShelf"); }
        function toggleCalendar() { shellRoot.dispatchIslandAction("toggleCalendar"); }
    }


    NotificationServer {
        bodySupported: true
        actionsSupported: false
        imageSupported: false
        onNotification: (notification) => {
            notification.tracked = false;
            shellRoot.forEachWindow((w) => {
                if (w && w.showNotification)
                    w.showNotification(notification.appName || "Notification", notification.summary || "", notification.body || "");
            });
        }
    }

    Variants {
        id: panelVariants

        model: Quickshell.screens

        DynamicIslandWindow {
            required property var modelData

            screen: modelData
            shellRootController: shellRoot
        }
    }

    Variants {
        id: todoVariants

        model: Quickshell.screens

        TodoPopup {
            required property var modelData
            screen: modelData
        }
    }

    Variants {
        id: journalVariants

        model: Quickshell.screens

        JournalPopup {
            required property var modelData
            screen: modelData
        }
    }

    Variants {
        id: workoutVariants

        model: Quickshell.screens

        WorkoutPopup {
            required property var modelData
            screen: modelData
        }
    }
}
