import QtQml
import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Services.Mpris
import Quickshell.Wayland
import "../island"
import "../controlcenter"
import "../productivity"
import "../workspace"
import "../extras"


PanelWindow {
    // Timer restart is handled inside calendarShell which lives in
    // islandContainer scope — see onCalendarOpenChanged Connections there.

    id: root

    property var shellRootController: null
    property string overviewPhase: "closed"
    property bool overviewPreloading: false
    readonly property bool overviewPreparing: overviewPhase === "preparing"
    readonly property bool overviewVisible: overviewPhase === "preparing" || overviewPhase === "opening" || overviewPhase === "open"
    readonly property bool overviewLoaderActive: overviewPhase !== "closed" || overviewPreloading
    readonly property bool overviewDataReady: overviewLoader.item ? !!overviewLoader.item.overviewDataReady : false
    readonly property bool overviewWallpaperReady: overviewWallpaperCacheLoader.item ? (overviewWallpaperCacheLoader.item.cacheAvailable || !overviewWallpaperCacheLoader.item.busy) : false
    readonly property bool overviewVisualReady: overviewDataReady && overviewWallpaperReady
    readonly property bool overviewContentVisible: (overviewPhase === "opening" || overviewPhase === "open") && overviewVisualReady
    readonly property var hyprMonitor: screen ? Hyprland.monitorFor(screen) : Hyprland.focusedMonitor
    readonly property string hyprMonitorName: hyprMonitor && hyprMonitor.name ? String(hyprMonitor.name) : ""
    readonly property bool monitorFocused: hyprMonitor ? hyprMonitor.focused : false
    readonly property bool connectivityPromptActive: controlCenterLoader.item ? controlCenterLoader.item.hasConnectivityPrompt : false
    readonly property int currentMonitorWorkspaceId: hyprMonitor && hyprMonitor.activeWorkspace ? hyprMonitor.activeWorkspace.id : 1
    readonly property bool anyPopupOpen: {
        if (!islandContainer)
            return false;

        const s = islandContainer.islandState;
        const islandExpanded = s === "expanded"
            || s === "control_center"
            || s === "stopwatch"
            || s === "timer"
            || s === "pomodoro"
            || s === "clipboard"
            || s === "dropzone"
            || s === "volume_mixer";
        return islandExpanded
            || root.wifiConnectivityDetailOpen
            || root.bluetoothConnectivityDetailOpen
            || root.calendarOpen
            || root.appLauncherOpen;
    }
    readonly property bool anyActiveUiHovered: {
        const capsuleHovered = typeof capsuleHoverHandler !== "undefined" && capsuleHoverHandler && capsuleHoverHandler.hovered;
        const wifiHovered = wifiConnectivityDetailShell.visible && wifiConnectivityDetailShell.hovered;
        const bluetoothHovered = bluetoothConnectivityDetailShell.visible && bluetoothConnectivityDetailShell.hovered;
        const calendarHovered = calendarShell.visible && calendarShell.hovered;
        const launcherHovered = appLauncherShell.visible && appLauncherShell.hovered;
        return capsuleHovered || wifiHovered || bluetoothHovered || calendarHovered || launcherHovered;
    }
    readonly property bool activeWorkspaceHasFullscreen: globalHyprlandData.activeWorkspace ? !!globalHyprlandData.activeWorkspace.hasfullscreen : false
    readonly property var vmWindowClassNeedles: [
        "virtualbox",
        "virtualboxvm",
        "qemu",
        "virt-manager",
        "remote-viewer",
        "virt-viewer",
        "looking-glass-client",
        "vmware",
        "vmplayer",
        "gnome-boxes",
        "org.gnome.boxes",
        "86box",
        "dosbox",
        "pcem"
    ]
    function isVmWindow(win) {
        if (!win)
            return false;

        const cls = String(win.class || "").toLowerCase();
        const initialCls = String(win.initialClass || "").toLowerCase();
        for (let i = 0; i < vmWindowClassNeedles.length; i++) {
            const needle = vmWindowClassNeedles[i];
            if (cls.indexOf(needle) !== -1 || initialCls.indexOf(needle) !== -1)
                return true;
        }
        return false;
    }
    readonly property bool activeWorkspaceFullscreenIsVm: {
        if (!activeWorkspaceHasFullscreen || !globalHyprlandData || !globalHyprlandData.activeWorkspace)
            return false;

        const wsId = globalHyprlandData.activeWorkspace.id;
        const windows = globalHyprlandData.windowList || [];
        let foundFullscreen = false;
        for (let i = 0; i < windows.length; i++) {
            const win = windows[i];
            if (!win || !win.workspace || win.workspace.id !== wsId)
                continue;
            if (Number(win.fullscreen || 0) <= 0)
                continue;

            foundFullscreen = true;
            if (!isVmWindow(win))
                return false;
        }
        return foundFullscreen;
    }
    property bool manuallyHidden: false
    readonly property bool shouldHideClockPill: {
        if (root.overviewVisible)
            return false;

        if (root.manuallyHidden)
            return true;

        if (!islandContainer)
            return false;

        const s = islandContainer.islandState;
        const isResting = s === "normal" || s === "lyrics" || s === "custom" || s === "live_timers";
        return activeWorkspaceHasFullscreen && !activeWorkspaceFullscreenIsVm && isResting;
    }
    // Side notch live state (alarm, timer, pomodoro, stopwatch, snooze)
    property var snItems: []
    FileView {
        id: sidenotchLiveFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/sidenotch-live.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(text());
                root.snItems = (parsed && Array.isArray(parsed.items)) ? parsed.items : [];
            } catch (e) {
                root.snItems = [];
            }
        }
    }

    function snItemAt(idx) {
        if (!snItems || idx < 0 || idx >= snItems.length)
            return null;
        return snItems[idx];
    }

    function ringColorFor(type) {
        if (type.startsWith("sn:")) {
            const it = snItemAt(parseInt(type.slice(3), 10));
            return (it && it.color) ? it.color : "#ffffff";
        }
        if (type === "timer")
            return (timerLoader.item && timerLoader.item.finished) ? "#f38ba8" : "#ffffff";
        if (type === "pomodoro")
            return root.pomodoroIsOnBreak ? "#a6e3a1" : "#ffffff";
        return "#ffffff";
    }

    function ringProgressFor(type) {
        if (type.startsWith("sn:")) {
            const it = snItemAt(parseInt(type.slice(3), 10));
            return (it && typeof it.progress === "number") ? it.progress : 0;
        }
        if (type === "timer")
            return timerLoader.item ? timerLoader.item.ringProgress : 0;
        if (type === "pomodoro")
            return pomodoroLoader.item ? pomodoroLoader.item.ringProgress : 0;
        return stopwatchLoader.item ? stopwatchLoader.item.ringProgress : 0;
    }

    function ringTimeFor(type) {
        if (type.startsWith("sn:")) {
            const it = snItemAt(parseInt(type.slice(3), 10));
            return (it && it.time) ? it.time : "";
        }
        if (type === "timer")
            return timerLoader.item ? timerLoader.item.timeString : "";
        if (type === "pomodoro")
            return pomodoroLoader.item ? pomodoroLoader.item.timeString : "";
        return stopwatchLoader.item ? stopwatchLoader.item.timeString : "";
    }

    readonly property bool swActive: root.stopwatchMounted && stopwatchLoader.item && stopwatchLoader.item.isRunning
    readonly property bool tmActive: root.timerMounted && timerLoader.item && (timerLoader.item.running || timerLoader.item.finished)
    readonly property bool pmActive: pomodoroLoader.item && pomodoroLoader.item.active
    // Permanent left-to-right slot order (never reordered by urgent/dynamic filters)
    readonly property var fixedLiveTypeOrder: ["timer", "pomodoro", "stopwatch", "snooze", "alarm"]
    // When the lyrics layer runs out of ring slots (max 2), prefer timer & stopwatch over pomodoro
    readonly property var lyricRingPriorityOrder: ["timer", "stopwatch", "snooze", "alarm", "pomodoro"]

    function liveOrderRank(type, orderList) {
        const idx = orderList.indexOf(type);
        return idx >= 0 ? idx : orderList.length;
    }

    function ringItemType(key) {
        if (key && key.startsWith("sn:")) {
            const it = snItemAt(parseInt(key.slice(3), 10));
            return (it && it.type) ? String(it.type) : "";
        }
        return String(key || "");
    }

    readonly property var activeRingList: {
        const list = [];
        if (tmActive)
            list.push("timer");
        if (swActive)
            list.push("stopwatch");
        if (pmActive)
            list.push("pomodoro");
        for (let i = 0; i < snItems.length; i++) {
            if (snItems[i])
                list.push("sn:" + i);
        }
        // Pick top 2 by preference: timer & stopwatch over pomodoro
        list.sort((a, b) => liveOrderRank(ringItemType(a), lyricRingPriorityOrder) - liveOrderRank(ringItemType(b), lyricRingPriorityOrder));
        const selected = list.slice(0, 2);
        // Keep permanent left-to-right positioning on the lyrics layer
        selected.sort((a, b) => liveOrderRank(ringItemType(a), fixedLiveTypeOrder) - liveOrderRank(ringItemType(b), fixedLiveTypeOrder));
        return selected;
    }
    readonly property var orderedLiveItems: {
        const list = [];
        for (let i = 0; i < snItems.length; i++) {
            if (snItems[i])
                list.push(snItems[i]);
        }
        list.sort((a, b) => liveOrderRank(String(a.type || ""), fixedLiveTypeOrder) - liveOrderRank(String(b.type || ""), fixedLiveTypeOrder));
        return list;
    }
    readonly property int activeRingCount: activeRingList.length
    readonly property bool bothRunning: activeRingCount >= 2
    readonly property bool persistentRingActive: activeRingCount >= 1
    readonly property string rightRingType: activeRingList.length >= 2 ? activeRingList[1] : (activeRingList.length === 1 ? activeRingList[0] : "")
    readonly property string leftRingType: activeRingList.length >= 2 ? activeRingList[0] : ""
    readonly property real normalPillWidth: {
        const showRings = islandContainer ? islandContainer.hasAvailableLyrics : false;
        let baseW = audioLayoutPill ? audioLayoutPill.preferredWidth : Math.max(UserConfig.islandWidth, 180);
        if (showRings && root.bothRunning) return Math.max(baseW, 56 + 120 + 56);
        if (showRings && root.persistentRingActive) return Math.max(baseW, (UserConfig.petEnabled ? 58 : 16) + 120 + 56);
        return Math.max(UserConfig.islandWidth, baseW);
    }
    readonly property string iconFontFamily: UserConfig.iconFontFamily
    readonly property string textFontFamily: UserConfig.textFontFamily
    readonly property string heroFontFamily: UserConfig.heroFontFamily
    readonly property string timeFontFamily: UserConfig.timeFontFamily
    readonly property int dynamicIslandAcceptedButtons: UserConfig.mouseButtonsMask([UserConfig.dynamicIslandSwipeButton, UserConfig.dynamicIslandPrimaryButton, UserConfig.dynamicIslandSecondaryButton, UserConfig.dynamicIslandMiddleButton])
    readonly property real overviewWallpaperScale: 0.18
    readonly property real overviewWallpaperCacheScaleMultiplier: 1.75
    readonly property int overviewWallpaperTargetWidth: {
        const screenWidth = hyprMonitor ? hyprMonitor.width : (screen ? screen.width : 1920);
        const monitorScale = hyprMonitor && hyprMonitor.scale ? hyprMonitor.scale : 1;
        const workspaceWidth = Math.max(180, screenWidth * overviewWallpaperScale / monitorScale);
        return Math.max(1, Math.round(workspaceWidth * overviewWallpaperCacheScaleMultiplier));
    }
    readonly property int overviewWallpaperTargetHeight: {
        const screenHeight = hyprMonitor ? hyprMonitor.height : (screen ? screen.height : 1080);
        const monitorScale = hyprMonitor && hyprMonitor.scale ? hyprMonitor.scale : 1;
        const workspaceHeight = Math.max(120, screenHeight * overviewWallpaperScale / monitorScale);
        return Math.max(1, Math.round(workspaceHeight * overviewWallpaperCacheScaleMultiplier));
    }
    readonly property real overviewCapsuleWidth: islandContainer.overviewView ? islandContainer.overviewView.width : 760
    readonly property real overviewCapsuleHeight: islandContainer.overviewView ? islandContainer.overviewView.height : 308
    readonly property real overviewCapsuleRadius: islandContainer.overviewView ? islandContainer.overviewView.largeWorkspaceRadius + islandContainer.overviewView.outerPadding : 44
    readonly property color overviewCapsuleColor: islandContainer.overviewView ? islandContainer.overviewView.cardColor : "#ee17181b"
    readonly property color overviewCapsuleBorderColor: islandContainer.overviewView ? islandContainer.overviewView.cardBorderColor : "#33ffffff"
    property bool wifiConnectivityDetailOpen: false
    property bool wifiConnectivityDetailMounted: false
    property bool bluetoothConnectivityDetailOpen: false
    property bool bluetoothConnectivityDetailMounted: false
    property bool calendarOpen: false
    property bool calendarMounted: false
    property bool aiPromptOpen: false
    property bool aiPromptMounted: false
    property string pendingAiPromptText: ""
    property bool appLauncherOpen: false
    property bool appLauncherMounted: false
    property bool stopwatchMounted: false
    property bool timerMounted: false
    property bool pomodoroIsOnBreak: false
    property bool overviewWallpaperRefreshPending: false
    readonly property bool anyConnectivityDetailMounted: wifiConnectivityDetailMounted || bluetoothConnectivityDetailMounted
    readonly property real connectivityDetailWidth: 318
    readonly property real connectivityDetailHeight: 336
    readonly property real connectivityDetailGap: 16
    readonly property int connectivityDetailAnimationDuration: 360
    readonly property real calendarPanelWidth: 320
    readonly property real calendarPanelHeight: 348
    readonly property int calendarAnimationDuration: 360
    readonly property string overviewWallpaperSource: overviewWallpaperCacheLoader.item ? overviewWallpaperCacheLoader.item.effectiveSource : UserConfig.wallpaperPath

    function togglePomodoro() {
        if (pomodoroLoader.item)
            pomodoroLoader.item.toggle();

    }



    function toggleClipboard() {
        islandContainer.handleConfiguredClickAction("toggleClipboard");
    }

    function toggleVolumeMixer() {
        islandContainer.handleConfiguredClickAction("toggleVolumeMixer");
    }

    function togglePlayer() {
        islandContainer.handleConfiguredClickAction("toggleExpandedPlayer");
    }

    function toggleControlCenter() {
        islandContainer.handleConfiguredClickAction("toggleControlCenter");
    }

    function toggleDropzone() {
        islandContainer.handleConfiguredClickAction("toggleDropzone");
    }

    function showClock() {
        islandContainer.userSwipedAwayFromLyrics = true;
        islandContainer.showTimeCapsule();
    }

    function showTimer() {
        if (islandContainer.islandState === "timer")
            islandContainer.smartRestoreState();
        else
            islandContainer.showTimer();
    }

    function swipeRight() {
        if (islandContainer.islandState === "custom") {
            islandContainer.userSwipedAwayFromLyrics = true;
            if (islandContainer.shouldShowLiveTimers)
                islandContainer.showLiveTimersCapsule();
            else
                islandContainer.showTimeCapsule();
        } else {
            islandContainer.userSwipedAwayFromLyrics = false;
            islandContainer.showLyricsCapsule();
        }
    }

    function swipeLeft() {
        if (islandContainer.islandState === "lyrics") {
            islandContainer.userSwipedAwayFromLyrics = true;
            if (islandContainer.shouldShowLiveTimers)
                islandContainer.showLiveTimersCapsule();
            else
                islandContainer.showTimeCapsule();
        } else if (islandContainer.hasCustomLeftItems) {
            islandContainer.userSwipedAwayFromLyrics = true;
            islandContainer.showCustomCapsule();
        } else if (islandContainer.shouldShowLiveTimers) {
            islandContainer.showLiveTimersCapsule();
        } else {
            islandContainer.showTimeCapsule();
        }
    }

    function showNotification(appName, summary, body) {
        if (islandContainer)
            islandContainer.showNotificationCapsule(appName, summary, body);
    }

    function isNotificationOpen() {
        return islandContainer && islandContainer.islandState === "notification";
    }

    function dismissNotification() {
        if (isNotificationOpen())
            islandContainer.smartRestoreState();
    }

    function setInputPrompt(source, kind, cmd, text) {
        if (inputPromptPill)
            inputPromptPill.setManualPrompt(source, kind, cmd, text);
    }

    function clearInputPrompt() {
        if (inputPromptPill)
            inputPromptPill.clear();
    }

    function toggleIslandVisibility() {
        manuallyHidden = !manuallyHidden;
    }


    function closeControlCenter() {
        if (islandContainer.islandState === "control_center")
            islandContainer.restoreRestingCapsule(false);

    }

    function beginOverviewOpening() {
        if (!overviewPreparing)
            return ;

        if (overviewLoader.status !== Loader.Ready || !overviewVisualReady)
            return ;

        overviewPreloading = false;
        overviewPhase = "opening";
        overviewRevealTimer.restart();
    }

    function prepareOverview() {
        if (overviewPhase !== "closed")
            return ;

        overviewPreloading = true;
        overviewPreloadExpireTimer.restart();
    }

    function cancelPreparedOverview() {
        if (overviewPhase !== "closed")
            return ;

        overviewPreloadExpireTimer.stop();
        overviewPreloading = false;
    }

    function tempShowTime() {
        if (islandContainer)
            islandContainer.tempShowTime();
    }

    function restoreFromTempShowTime() {
        if (islandContainer)
            islandContainer.restoreFromTempShowTime();
    }


    function openOverview() {
        if (overviewPhase !== "closed")
            return ;

        overviewPreloadExpireTimer.stop();
        overviewPreloading = true;
        overviewPhase = "preparing";
        if (overviewLoader.status === Loader.Ready)
            beginOverviewOpening();

    }

    function closeOverview() {
        if (!overviewLoaderActive)
            return ;

        overviewRevealTimer.stop();
        overviewPreloadExpireTimer.stop();
        islandContainer.restoreRestingCapsule(true);
        overviewPreloading = false;
        overviewPhase = "closed";
    }

    function closeOverviewEverywhere() {
        if (shellRootController && shellRootController.closeOverviewAll) {
            shellRootController.closeOverviewAll();
            return ;
        }
        closeOverview();
    }

    function setConnectivityDetailVisible(kind, open) {
        const nextOpen = !!open;
        if (kind === "wifi") {
            if (nextOpen) {
                wifiConnectivityDetailCleanupTimer.stop();
                wifiConnectivityDetailMounted = true;
                wifiConnectivityDetailOpen = true;
            } else {
                if (!wifiConnectivityDetailMounted && !wifiConnectivityDetailOpen)
                    return ;

                wifiConnectivityDetailOpen = false;
                wifiConnectivityDetailCleanupTimer.restart();
            }
            return ;
        }
        if (kind === "bluetooth") {
            if (nextOpen) {
                bluetoothConnectivityDetailCleanupTimer.stop();
                bluetoothConnectivityDetailMounted = true;
                bluetoothConnectivityDetailOpen = true;
            } else {
                if (!bluetoothConnectivityDetailMounted && !bluetoothConnectivityDetailOpen)
                    return ;

                bluetoothConnectivityDetailOpen = false;
                bluetoothConnectivityDetailCleanupTimer.restart();
            }
        }
    }

    function closeAllConnectivityDetails() {
        setConnectivityDetailVisible("wifi", false);
        setConnectivityDetailVisible("bluetooth", false);
    }

    function setCalendarVisible(open) {
        const nextOpen = !!open;
        if (nextOpen) {
            calendarCleanupTimer.stop();
            calendarMounted = true;
            calendarOpen = true;
        } else {
            if (!calendarMounted && !calendarOpen)
                return ;

            calendarOpen = false;
            calendarCleanupTimer.restart();
        }
    }

    function toggleCalendar() {
        if (calendarOpen)
            setCalendarVisible(false);
        else
            setCalendarVisible(true);
    }

    function setAiPromptVisible(open, initialPrompt) {
        const nextOpen = !!open;
        if (nextOpen) {
            if (typeof initialPrompt === "string" && initialPrompt.trim().length > 0)
                pendingAiPromptText = initialPrompt.trim();
            setAppLauncherVisible(false);
            aiPromptCleanupTimer.stop();
            aiPromptMounted = true;
            aiPromptOpen = true;
            if (aiPromptShell.item && pendingAiPromptText.length > 0) {
                const prompt = pendingAiPromptText;
                pendingAiPromptText = "";
                aiPromptShell.item.initialPrompt = prompt;
                aiPromptShell.item.consumeInitialPrompt();
            }
        } else {
            if (!aiPromptMounted && !aiPromptOpen)
                return ;

            aiPromptOpen = false;
            aiPromptCleanupTimer.restart();
        }
    }

    function toggleAiPrompt() {
        if (aiPromptOpen)
            setAiPromptVisible(false);
        else
            setAiPromptVisible(true);
    }

    function setAppLauncherVisible(open) {
        const nextOpen = !!open;
        if (nextOpen) {
            setAiPromptVisible(false);
            setCalendarVisible(false);
            if (islandContainer && (islandContainer.islandState === "control_center" || islandContainer.islandState === "expanded"))
                islandContainer.smartRestoreState();
            appLauncherCleanupTimer.stop();
            appLauncherMounted = true;
            appLauncherOpen = true;
        } else {
            if (!appLauncherMounted && !appLauncherOpen)
                return ;

            appLauncherOpen = false;
            appLauncherCleanupTimer.restart();
        }
    }

    function toggleAppLauncher() {
        if (appLauncherOpen)
            setAppLauncherVisible(false);
        else
            setAppLauncherVisible(true);
    }

    function collapseAll() {
        if (islandContainer)
            islandContainer.restoreRestingCapsule(false);

        root.wifiConnectivityDetailOpen = false;
        root.bluetoothConnectivityDetailOpen = false;
        root.setCalendarVisible(false);
        root.setAiPromptVisible(false);
        root.setAppLauncherVisible(false);
    }

    function openOverviewEverywhere() {
        if (shellRootController && shellRootController.openOverviewAll) {
            shellRootController.openOverviewAll();
            return ;
        }
        openOverview();
    }

    function prepareOverviewEverywhere() {
        if (shellRootController && shellRootController.prepareOverviewAll) {
            shellRootController.prepareOverviewAll();
            return ;
        }
        prepareOverview();
    }

    function cancelPreparedOverviewEverywhere() {
        if (shellRootController && shellRootController.cancelPreparedOverviewAll) {
            shellRootController.cancelPreparedOverviewAll();
            return ;
        }
        cancelPreparedOverview();
    }

    function toggleOverviewEverywhere() {
        if (shellRootController && shellRootController.toggleOverviewAll) {
            shellRootController.toggleOverviewAll();
            return ;
        }
        if (overviewLoaderActive)
            closeOverviewEverywhere();
        else
            openOverviewEverywhere();
    }

    function normalizeWorkspaceId(rawValue) {
        const parsed = parseInt(String(rawValue === undefined || rawValue === null ? "" : rawValue), 10);
        return isNaN(parsed) ? -1 : parsed;
    }

    function syncWorkspaceState() {
        if (currentMonitorWorkspaceId >= 1)
            islandContainer.currentWs = currentMonitorWorkspaceId;

    }

    function showWorkspaceForThisMonitor(workspaceId) {
        const targetWorkspaceId = normalizeWorkspaceId(workspaceId);
        if (targetWorkspaceId >= 1)
            islandContainer.showWorkspaceCapsule(targetWorkspaceId);

    }

    function prewarmWallpaperCache() {
        overviewWallpaperRefreshPending = true;
        overviewWallpaperCacheKeepAliveTimer.restart();
        if (overviewWallpaperCacheLoader.item) {
            overviewWallpaperCacheLoader.item.refreshNow();
            overviewWallpaperRefreshPending = false;
        }
    }

    function handleWorkspaceEvent(event) {
        if (!event)
            return ;

        if (hyprMonitorName === "")
            return ;

        if (event.name === "workspacev2" || event.name === "workspace") {
            const args = event.parse(event.name === "workspacev2" ? 2 : 1);
            const targetWorkspaceId = normalizeWorkspaceId(args.length > 0 ? args[0] : "");
            if (targetWorkspaceId < 1)
                return ;

            Qt.callLater(() => {
                const focusedWorkspace = Hyprland.focusedWorkspace;
                if (!root.monitorFocused || !focusedWorkspace)
                    return ;

                if (focusedWorkspace.id !== targetWorkspaceId)
                    return ;

                root.showWorkspaceForThisMonitor(targetWorkspaceId);
            });
            return ;
        }
        if (event.name === "focusedmonv2" || event.name === "focusedmon") {
            const args = event.parse(2);
            const targetMonitorName = args.length > 0 ? String(args[0]) : "";
            const targetWorkspaceId = normalizeWorkspaceId(args.length > 1 ? args[1] : "");
            if (targetWorkspaceId < 1)
                return ;

            if (hyprMonitorName !== "" && targetMonitorName !== hyprMonitorName)
                return ;

            // `focusedmonv2` covers jumping to a workspace that already lives on another monitor.
            showWorkspaceForThisMonitor(targetWorkspaceId);
        }
    }

    color: "transparent"
    anchors.top: true
    anchors.left: true
    anchors.right: true
    anchors.bottom: root.anyPopupOpen
    implicitHeight: {
        const topMargin = Math.max(0, UserConfig.islandTopMargin);
        const pillHeight = Math.max(24, UserConfig.islandHeight);
        if (root.overviewVisible) {
            return Math.max(Math.ceil(topMargin + root.connectivityDetailHeight + 12), Math.ceil(topMargin + root.overviewCapsuleHeight + 8));
        }

        let height = Math.max(Math.ceil(topMargin + root.connectivityDetailHeight + 24), 0);

        if (root.calendarMounted) {
            height = Math.max(height, Math.ceil(topMargin + pillHeight + 8 + root.calendarPanelHeight + 8));
        }
        if (root.aiPromptMounted) {
            height = Math.max(height, Math.ceil(topMargin + pillHeight + 8 + 340 + 8));
        }
        if (root.appLauncherMounted) {
            height = Math.max(height, Math.ceil(topMargin + pillHeight + 8 + 430 + 8));
        }

        return height;
    }
    exclusiveZone: -1
    aboveWindows: true
    focusable: root.monitorFocused && (root.overviewVisible || root.connectivityPromptActive || root.aiPromptOpen || root.appLauncherOpen)
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: {
        const needsKeys = root.monitorFocused && (root.overviewVisible || root.connectivityPromptActive || root.aiPromptOpen || root.appLauncherOpen || (islandContainer && islandContainer.islandState === "timer" && timerLoader.item && timerLoader.item.inputMode));
        return needsKeys ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None;
    }
    WlrLayershell.onKeyboardFocusChanged: {
        console.log("DynamicIslandWindow: keyboardFocus changed to", WlrLayershell.keyboardFocus, "on monitor", screen.name, "monitorFocused=", root.monitorFocused, "aiPromptOpen=", root.aiPromptOpen);
    }

    HyprlandFocusGrab {
        id: aiPromptFocusGrab
        windows: [ root ]
        active: root.aiPromptOpen && root.monitorFocused
    }

    HyprlandFocusGrab {
        id: appLauncherFocusGrab
        windows: [ root ]
        active: root.appLauncherOpen && root.monitorFocused
        onCleared: root.setAppLauncherVisible(false)
    }
    onOverviewVisibleChanged: {
        if (overviewVisible && monitorFocused)
            overviewFocusTimer.restart();

    }
    onConnectivityPromptActiveChanged: {
        if (connectivityPromptActive && monitorFocused)
            connectivityPromptFocusTimer.restart();

    }
    onOverviewVisualReadyChanged: {
        if (overviewVisualReady)
            beginOverviewOpening();

    }
    onMonitorFocusedChanged: {
        if (overviewVisible && monitorFocused)
            overviewFocusTimer.restart();

        if (connectivityPromptActive && monitorFocused)
            connectivityPromptFocusTimer.restart();

    }
    onHyprMonitorChanged: syncWorkspaceState()


    HyprlandData {
        id: globalHyprlandData
    }

    // (Resting clock pill & dummyTimeMeasureText removed — clock only runs on-demand when ControlCenter is open)

    Timer {
        id: overviewFocusTimer

        interval: 0
        repeat: false
        onTriggered: islandContainer.forceActiveFocus()
    }

    Timer {
        id: connectivityPromptFocusTimer

        interval: 0
        repeat: false
        onTriggered: islandContainer.forceActiveFocus()
    }

    Timer {
        id: overviewRevealTimer

        interval: 0
        repeat: false
        onTriggered: {
            if (root.overviewPhase === "opening")
                root.overviewPhase = "open";

        }
    }

    Timer {
        id: overviewPreloadExpireTimer

        interval: 1200
        repeat: false
        onTriggered: {
            if (root.overviewPhase === "closed")
                root.overviewPreloading = false;

        }
    }

    Timer {
        id: wifiConnectivityDetailCleanupTimer

        interval: root.connectivityDetailAnimationDuration
        repeat: false
        onTriggered: root.wifiConnectivityDetailMounted = false
    }

    Timer {
        id: bluetoothConnectivityDetailCleanupTimer

        interval: root.connectivityDetailAnimationDuration
        repeat: false
        onTriggered: root.bluetoothConnectivityDetailMounted = false
    }

    Timer {
        id: calendarCleanupTimer

        interval: root.calendarAnimationDuration
        repeat: false
        onTriggered: root.calendarMounted = false
    }

    Timer {
        id: aiPromptCleanupTimer

        interval: 180
        repeat: false
        onTriggered: root.aiPromptMounted = false
    }

    Timer {
        id: appLauncherCleanupTimer

        interval: 180
        repeat: false
        onTriggered: root.appLauncherMounted = false
    }

    Timer {
        id: overviewWallpaperCacheKeepAliveTimer

        interval: 3000
        repeat: false
    }

    Loader {
        id: overviewWallpaperCacheLoader

        active: root.overviewLoaderActive || overviewWallpaperCacheKeepAliveTimer.running || (item && item.busy)
        asynchronous: false
        visible: false
        onLoaded: {
            if (root.overviewWallpaperRefreshPending && item) {
                item.refreshNow();
                root.overviewWallpaperRefreshPending = false;
            }
        }

        sourceComponent: Component {
            WallpaperThumbnailCache {
                sourcePath: UserConfig.wallpaperPath
                targetWidth: root.overviewWallpaperTargetWidth
                targetHeight: root.overviewWallpaperTargetHeight
            }

        }

    }

    // --- 基础时钟引擎 ---
    QtObject {
        id: timeObj

        property string currentTime: "00:00"
        property string currentDateLabel: "Mon, Jan 01"
        readonly property var monthNames: ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
        readonly property var dayNames: ["Sun", "Mon", "Tues", "Wed", "Thu", "Fri", "Sat"]

        function padTwoDigits(value) {
            return value < 10 ? "0" + value : String(value);
        }

        function formatDateLabel(now) {
            return dayNames[now.getDay()] + ", " + monthNames[now.getMonth()] + " " + padTwoDigits(now.getDate());
        }

        function updateNow() {
            const now = new Date();
            const use24 = UserConfig.clockFormat === "24";
            const hours = use24 ? padTwoDigits(now.getHours()) : String(now.getHours() % 12 || 12);
            const mins = padTwoDigits(now.getMinutes());
            currentTime = now.getDate() + "  " + dayNames[now.getDay()] + "  " + hours + ":" + mins;
            currentDateLabel = formatDateLabel(now);
            return now;
        }
    }

    Connections {
        target: UserConfig
        function onClockFormatChanged() {
            timeObj.updateNow();
        }
    }

    Timer {
        id: clockTimer

        running: controlCenterLoader.active
        repeat: true
        triggeredOnStart: true
        interval: 1000
        onTriggered: {
            const now = timeObj.updateNow();
            interval = (60 - now.getSeconds()) * 1000 - now.getMilliseconds();
        }
    }

    // --- 灵动岛主容器与全局状态 ---
    FocusScope {
        id: islandContainer

        property string islandState: "normal"
        property string splitIcon: UserConfig.statusIcons["default"]
        property real osdProgress: -1
        property bool osdProgressAnimationEnabled: true
        property string osdCustomText: ""
        property int currentWs: root.currentMonitorWorkspaceId > 0 ? root.currentMonitorWorkspaceId : 1
        readonly property alias batteryCapacity: telemetry.batteryCapacity
        readonly property alias isCharging: telemetry.isCharging
        readonly property alias currentVolume: telemetry.currentVolume
        readonly property alias isMuted: telemetry.isMuted
        readonly property alias currentBrightness: telemetry.currentBrightness
        readonly property alias currentCpuUsage: telemetry.currentCpuUsage
        readonly property bool customStatsHovered: islandState === "custom" && capsuleHoverHandler.hovered
        onCustomStatsHoveredChanged: {
            if (customStatsHovered) {
                autoHideTimer.stop();
            } else {
                if (islandState === "custom") {
                    restartAutoHideTimer(10000);
                }
            }
        }
        property string notificationAppName: ""
        property string notificationSummary: ""
        property string notificationBody: ""
        readonly property alias cavaLevels: telemetry.cavaLevels
        property real swipeTransitionProgress: 0
        property string workspaceOriginSide: "none"
        property string splitOriginSide: "none"
        property string restingState: "normal"
        property bool expandedByPlayerAutoOpen: false
        property real customCapsuleWidth: 220
        property real lyricsCapsuleWidth: 220
        property real liveTimersCapsuleWidth: Math.max(UserConfig.islandWidth, 160)
        property bool sideSwipeSettling: false
        readonly property int defaultAutoHideInterval: 1250
        readonly property int notificationAutoHideInterval: 4200
        readonly property int swipeAnimationDuration: 220
        readonly property bool blocksTransientSplit: islandState === "expanded" || islandState === "control_center" || islandState === "notification"
        readonly property bool splitShowsProgress: islandState === "split" && osdProgress >= 0
        readonly property bool splitShowsText: islandState === "split" && osdProgress < 0 && osdCustomText !== ""
        readonly property bool splitShowsIconOnly: islandState === "split" && osdProgress < 0 && osdCustomText === ""
        readonly property bool splitUsesExtendedLayout: splitShowsProgress || splitShowsText
        readonly property real splitCapsuleWidth: splitShowsProgress ? 248 : (splitShowsText ? 220 : 140)
        readonly property bool canShowSideSwipe: islandState === "normal" || islandState === "custom" || islandState === "lyrics" || islandState === "live_timers" || (islandState === "long_capsule" && workspaceOriginSide === "none")
        readonly property real rightSwipeProgress: Math.max(0, swipeTransitionProgress)
        readonly property alias customLeftItems: telemetry.customLeftItems
        readonly property alias hasCustomLeftItems: telemetry.hasCustomLeftItems
        readonly property bool isMediaPlaying: islandContainer.activePlayer !== null && islandContainer.activePlayer.playbackState === MprisPlaybackState.Playing
        readonly property bool hasAvailableLyrics: isMediaPlaying && (mediaBridge.hasPrimaryLyrics || mediaBridge.ytCaption !== "" || mediaBridge.displayText !== "")
        onHasAvailableLyricsChanged: syncRestingLiveState()
        readonly property bool shouldShowLiveTimers: root.orderedLiveItems.length > 0 && !hasAvailableLyrics
        readonly property real centerPillWidth: (islandState === "live_timers" || (restingState === "live_timers" && shouldShowLiveTimers)) ? liveTimersCapsuleWidth : root.normalPillWidth
        readonly property bool customSwipeVisible: !root.overviewVisible && hasCustomLeftItems && (capsuleMouseArea.sideSwipeInteractive ? swipeTransitionProgress < 0 : (islandState === "custom" || (islandState === "normal" && swipeTransitionProgress < 0) || (islandState === "live_timers" && swipeTransitionProgress < 0) || (islandState === "split" && splitOriginSide === "left") || (islandState === "long_capsule" && (workspaceOriginSide === "left" || swipeTransitionProgress < 0))))
        readonly property bool lyricsSwipeVisible: !root.overviewVisible && (capsuleMouseArea.sideSwipeInteractive ? swipeTransitionProgress > 0 || (swipeTransitionProgress >= 0 && restingState !== "live_timers") : (islandState === "lyrics" || (islandState === "normal" && swipeTransitionProgress >= 0) || (islandState === "live_timers" && swipeTransitionProgress > 0) || (islandState === "split" && splitOriginSide === "right") || (islandState === "long_capsule" && (workspaceOriginSide === "right" || swipeTransitionProgress > 0))))
        readonly property bool liveTimersSwipeVisible: !root.overviewVisible && root.orderedLiveItems.length > 0 && (capsuleMouseArea.sideSwipeInteractive ? (restingState === "live_timers" && Math.abs(swipeTransitionProgress) < 1) : (islandState === "live_timers" && Math.abs(swipeTransitionProgress) < 0.001))
        readonly property bool expandedLayerVisible: !root.overviewVisible && islandState === "expanded"
        readonly property bool notificationLayerVisible: !root.overviewVisible && islandState === "notification"
        readonly property bool controlCenterLayerVisible: !root.overviewVisible && islandState === "control_center"
        readonly property bool clipboardLayerVisible: !root.overviewVisible && islandState === "clipboard"
        readonly property bool volumeMixerLayerVisible: !root.overviewVisible && islandState === "volume_mixer"
        readonly property alias lyricsDisplayText: mediaBridge.displayText
        readonly property var overviewView: overviewLoader.item && overviewLoader.item.overviewView ? overviewLoader.item.overviewView : null
        readonly property alias activePlayer: mediaBridge.activePlayer
        readonly property alias activePlayerName: mediaBridge.activePlayerName
        readonly property alias currentTrack: mediaBridge.currentTrack
        readonly property alias currentArtist: mediaBridge.currentArtist
        readonly property alias currentArtUrl: mediaBridge.currentArtUrl
        readonly property alias trackProgress: mediaBridge.trackProgress
        readonly property alias timePlayed: mediaBridge.timePlayed
        readonly property alias timeTotal: mediaBridge.timeTotal

        IslandTelemetryBridge {
            id: telemetry

            statsActive: customSwipeLoader.active
            statsHovered: islandContainer.customStatsHovered
            currentWs: islandContainer.currentWs
            timeText: timeObj.currentTime
            dateText: timeObj.currentDateLabel
            leftSwipeConfigItems: UserConfig.dynamicIslandLeftSwipeItems
            onTransientOsdRequested: function(icon, progress, customText) {
                islandContainer.showTransientCapsule(icon, progress, customText);
            }
        }

        MediaLyricsBridge {
            id: mediaBridge

            expandedProgressActive: islandContainer.islandState === "expanded"
            onTrackChanged: {
                islandContainer.userSwipedAwayFromLyrics = false;
                const isPlayingNow = islandContainer.activePlayer && islandContainer.activePlayer.playbackState === MprisPlaybackState.Playing;
                if (currentTrack !== "" && isPlayingNow && islandContainer.islandState !== "control_center" && islandContainer.islandState !== "notification") {
                    if (islandContainer.islandState === "expanded" && !islandContainer.expandedByPlayerAutoOpen) {
                        islandContainer.updateRestingStateForLyrics();
                        return;
                    }
                    if (!UserConfig.disableAutoExpandOnTrackChange)
                        islandContainer.showExpandedPlayer(true);
                }
                islandContainer.updateRestingStateForLyrics();
            }
            onLyricsStateChanged: islandContainer.updateRestingStateForLyrics()
            onActivePlaybackStateChanged: function(playing) {
                if (playing) {
                    islandContainer.handlePlayStateTriggered();
                } else if (islandContainer.isTempShowingTime) {
                    islandContainer.preTempRestingState = root.orderedLiveItems.length > 0 ? "live_timers" : "normal";
                } else if (islandContainer.restingState === "lyrics" || islandContainer.restingState === "normal") {
                    islandContainer.syncRestingLiveState();
                }
            }
        }

        function handleConfiguredClickAction(actionName) {
            switch (actionName) {
            case "":
            case "none":
                return ;
            case "toggleExpandedPlayer":
                if (islandState === "expanded") {
                    autoHideTimer.stop();
                    smartRestoreState();
                } else {
                    showExpandedPlayer(false);
                }
                return ;
            case "openExpandedPlayer":
                showExpandedPlayer(false);
                return ;
            case "closeExpandedPlayer":
                if (islandState === "expanded")
                    smartRestoreState();

                return ;
            case "toggleControlCenter":
                if (islandState === "control_center")
                    smartRestoreState();
                else
                    showControlCenter();
                return ;
            case "openControlCenter":
                showControlCenter();
                return ;
            case "closeControlCenter":
                if (islandState === "control_center")
                    smartRestoreState();

                return ;
            case "toggleAiPrompt":
                if (islandState === "aiprompt")
                    smartRestoreState();
                else
                    showAiPrompt();
                return ;
            case "openAiPrompt":
                showAiPrompt();
                return ;
            case "closeAiPrompt":
                if (islandState === "aiprompt")
                    smartRestoreState();
                return ;
            case "toggleAppLauncher":
                root.toggleAppLauncher();
                return ;
            case "openAppLauncher":
                root.setAppLauncherVisible(true);
                return ;
            case "closeAppLauncher":
                root.setAppLauncherVisible(false);
                return ;
            case "toggleClipboard":
                if (islandState === "clipboard")
                    smartRestoreState();
                else
                    showClipboard();
                return ;
            case "toggleDropzone":
                if (islandState === "dropzone")
                    smartRestoreState();
                else
                    showDropzone();
                return ;
            case "openDropzone":
                showDropzone();
                return ;
            case "closeDropzone":
                if (islandState === "dropzone")
                    smartRestoreState();
                return ;
            case "openClipboard":
                showClipboard();
                return ;
            case "closeClipboard":
                if (islandState === "clipboard")
                    smartRestoreState();
                return ;
            case "toggleVolumeMixer":
                if (islandState === "volume_mixer")
                    smartRestoreState();
                else
                    showVolumeMixer();
                return ;
            case "openVolumeMixer":
                showVolumeMixer();
                return ;
            case "closeVolumeMixer":
                if (islandState === "volume_mixer")
                    smartRestoreState();
                return ;
            case "toggleOverview":
                root.toggleOverviewEverywhere();
                return ;
            case "openOverview":
                root.openOverviewEverywhere();
                return ;
            case "closeOverview":
                root.closeOverviewEverywhere();
                return ;
            case "toggleLyrics":
                if (restingState === "lyrics") {
                    islandContainer.userSwipedAwayFromLyrics = true;
                    showTimeCapsule();
                } else {
                    islandContainer.userSwipedAwayFromLyrics = false;
                    showLyricsCapsule();
                }
                return ;
            case "showLyrics":
                islandContainer.userSwipedAwayFromLyrics = false;
                showLyricsCapsule();
                return ;
            case "showTime":
                islandContainer.userSwipedAwayFromLyrics = true;
                showTimeCapsule();
                return ;
            case "restoreRestingCapsule":
                smartRestoreState();
                return ;
            default:
                console.warn("Unknown Dynamic Island click action:", actionName);
            }
        }

        function clamp01(value) {
            return telemetry.clamp01(value);
        }

        function refreshMissingLeftSwipeValues() {
            telemetry.refreshMissingLeftSwipeValues();
        }

        function brightnessStatusIcon(value) {
            return telemetry.brightnessStatusIcon(value);
        }

        function normalizeRestingState(nextState) {
            if (nextState === "lyrics")
                return "lyrics";

            if (nextState === "custom" && hasCustomLeftItems)
                return "custom";

            if (nextState === "live_timers" && root.orderedLiveItems.length > 0)
                return "live_timers";

            return "normal";
        }

        function restingStateProgress(nextState) {
            switch (normalizeRestingState(nextState)) {
            case "custom":
                return -1;
            case "lyrics":
                return 2;
            default:
                return 0;
            }
        }

        function restingStateSide(nextState) {
            switch (normalizeRestingState(nextState)) {
            case "custom":
                return "left";
            case "lyrics":
                return "right";
            default:
                return "none";
            }
        }

        function swipeRestProgressForState() {
            switch (islandState) {
            case "custom":
                return -1;
            case "lyrics":
                return 2;
            default:
                return 0;
            }
        }

        function currentTransientOriginSide() {
            switch (islandState) {
            case "custom":
                return "left";
            case "lyrics":
                return "right";
            case "long_capsule":
                return workspaceOriginSide;
            case "split":
                return splitOriginSide;
            default:
                return "none";
            }
        }

        function setOsdProgress(nextProgress, animate) {
            osdProgressAnimationReset.stop();
            osdProgressAnimationEnabled = animate;
            osdProgress = nextProgress;
            if (!animate)
                osdProgressAnimationReset.restart();

        }

        function abortSideTransientMode() {
            sideTransientRestoreTimer.stop();
            workspaceOriginSide = "none";
            splitOriginSide = "none";
        }

        function clearTransientCapsule() {
            setOsdProgress(-1, false);
            osdCustomText = "";
            notificationAppName = "";
            notificationSummary = "";
            notificationBody = "";
        }

        function syncCustomCapsuleWidth() {
            const view = customSwipeLoader.item;
            if (view && view.preferredWidth > 0)
                customCapsuleWidth = view.preferredWidth;
            else
                customCapsuleWidth = 220;
        }

        function syncLyricsCapsuleWidth() {
            const view = lyricsSwipeLoader.item;
            if (view && view.preferredWidth > 0)
                lyricsCapsuleWidth = view.preferredWidth;
            else
                lyricsCapsuleWidth = Math.max(root.normalPillWidth, lyricsCapsuleWidth);
        }

        function syncLiveTimersCapsuleWidth() {
            const view = liveTimersLoader.item;
            if (view && view.preferredWidth > 0)
                liveTimersCapsuleWidth = view.preferredWidth;
            else
                liveTimersCapsuleWidth = Math.max(UserConfig.islandWidth, 160);
        }

        function prepareRestingCapsuleGeometry() {
            if (restingState === "custom")
                syncCustomCapsuleWidth();

            if (restingState === "lyrics")
                syncLyricsCapsuleWidth();

            if (restingState === "live_timers")
                syncLiveTimersCapsuleWidth();

        }

        function applyRestingVisuals() {
            prepareRestingCapsuleGeometry();
            swipeTransitionProgress = restingStateProgress(restingState);
        }

        function sideSwipeRestProgressForProgress(progressValue) {
            if (progressValue <= -0.5)
                return -1;

            if (progressValue >= 0.5)
                return 2;

            return 0;
        }

        function sideSwipeRestWidthForProgress(progressValue) {
            if (progressValue <= -0.5)
                return customCapsuleWidth;

            if (progressValue >= 0.5)
                return lyricsCapsuleWidth;

            return centerPillWidth;
        }

        function customSideSwipeDragDistance() {
            const view = customSwipeLoader.item;
            if (view && view.dragDistance > 0)
                return view.dragDistance;

            return Math.max(root.normalPillWidth, customCapsuleWidth + 4);
        }

        function lyricsSideSwipeDragDistance() {
            const view = lyricsSwipeLoader.item;
            if (view && view.dragDistance > 0)
                return view.dragDistance;

            return Math.max(root.normalPillWidth, lyricsCapsuleWidth + 2);
        }

        function sideSwipeDragDistanceForDirection(direction) {
            if (direction === "left")
                return customSideSwipeDragDistance();

            if (direction === "right")
                return lyricsSideSwipeDragDistance();

            return root.normalPillWidth;
        }

        function advanceSideSwipeProgress(currentProgress, deltaX) {
            const minProgress = hasCustomLeftItems ? -1 : 0;
            const maxProgress = 2;
            let nextProgress = Math.max(minProgress, Math.min(maxProgress, currentProgress));
            let remainingDelta = deltaX;
            if (remainingDelta > 0) {
                if (nextProgress < 0) {
                    const leftDistance = Math.max(1, sideSwipeDragDistanceForDirection("left"));
                    const progressToCenter = Math.min(-nextProgress, remainingDelta / leftDistance);
                    nextProgress += progressToCenter;
                    remainingDelta -= progressToCenter * leftDistance;
                }
                if (remainingDelta > 0 && nextProgress < maxProgress) {
                    const rightDistance = Math.max(1, sideSwipeDragDistanceForDirection("right"));
                    nextProgress = Math.min(maxProgress, nextProgress + remainingDelta / rightDistance);
                }
            } else if (remainingDelta < 0) {
                if (nextProgress > 0) {
                    const rightDistance = Math.max(1, sideSwipeDragDistanceForDirection("right"));
                    const progressToCenter = Math.min(nextProgress, -remainingDelta / rightDistance);
                    nextProgress -= progressToCenter;
                    remainingDelta += progressToCenter * rightDistance;
                }
                if (remainingDelta < 0 && nextProgress > minProgress) {
                    const leftDistance = Math.max(1, sideSwipeDragDistanceForDirection("left"));
                    nextProgress = Math.max(minProgress, nextProgress + remainingDelta / leftDistance);
                }
            }
            return Math.max(minProgress, Math.min(maxProgress, nextProgress));
        }

        function resolveSideSwipeSettle(startProgress, finalProgress) {
            let settleAction = "time";
            let settleProgress = 0;
            let settleWidth = centerPillWidth;

            if (hasCustomLeftItems && finalProgress <= -0.44) {
                settleAction = "custom";
                settleProgress = -1;
                settleWidth = customCapsuleWidth;
            } else if (finalProgress > -0.44 && finalProgress < 0.44) {
                settleAction = "time";
                settleProgress = 0;
                settleWidth = centerPillWidth;
            } else if (finalProgress >= 0.44) {
                settleAction = "lyrics";
                settleProgress = 2;
                settleWidth = lyricsCapsuleWidth;
            } else {
                settleProgress = sideSwipeRestProgressForProgress(startProgress);
                settleWidth = sideSwipeRestWidthForProgress(startProgress);
                if (settleProgress === -1) settleAction = "custom";
                else if (settleProgress === 2) settleAction = "lyrics";
                else settleAction = "time";
            }

            return {
                "action": settleAction,
                "progress": settleProgress,
                "width": settleWidth
            };
        }

        function beginSideSwipeSettle(targetWidth) {
            sideSwipeSettling = true;
            mainCapsule.displayedWidth = targetWidth;
            sideSwipeSettleReset.restart();
        }

        function cancelSideSwipeSettle() {
            sideSwipeSettleReset.stop();
            sideSwipeSettling = false;
        }

        function finishSideSwipeSettle() {
            sideSwipeSettling = false;
            mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
        }

        function restartAutoHideTimer(duration) {
            autoHideTimer.interval = duration === undefined ? defaultAutoHideInterval : duration;
            autoHideTimer.restart();
        }

        function stopAutoHideTimer() {
            autoHideTimer.stop();
            autoHideTimer.interval = defaultAutoHideInterval;
        }

        function showTransientCapsule(icon, progress, customText) {
            if (progress === undefined)
                progress = -1;

            if (customText === undefined)
                customText = "";

            if (blocksTransientSplit)
                return ;

            const nextProgress = progress >= 0 ? progress : -1;
            const animateProgress = islandState === "split" && osdProgress >= 0 && nextProgress >= 0;
            const animateFromSide = currentTransientOriginSide();
            abortSideTransientMode();
            splitIcon = icon;
            osdCustomText = customText;
            setOsdProgress(nextProgress, animateProgress);
            splitOriginSide = animateFromSide;
            islandState = "split";
            swipeTransitionProgress = 0;
            restartAutoHideTimer();
        }

        function showNotificationCapsule(appName, summary, body) {
            if (root.overviewVisible || islandState === "control_center" || islandState === "expanded")
                return ;

            const cleanedAppName = cleanNotificationText(appName);
            const cleanedSummary = cleanNotificationText(summary);
            const cleanedBody = cleanNotificationText(body);
            const resolvedSummary = cleanedSummary !== "" ? cleanedSummary : (cleanedBody !== "" ? cleanedBody : "New notification");
            abortSideTransientMode();
            clearTransientCapsule();
            notificationAppName = cleanedAppName !== "" ? cleanedAppName : "Notification";
            notificationSummary = resolvedSummary;
            notificationBody = cleanedSummary !== "" ? cleanedBody : "";
            islandState = "notification";
            restartAutoHideTimer(notificationAutoHideInterval);
        }

        function suppressCapsuleClick() {
            capsuleMouseArea.suppressNextClick = true;
            swipeSuppressReset.restart();
        }

        function restoreRestingCapsule(forceImmediate) {
            if (forceImmediate === undefined)
                forceImmediate = false;

            const normalizedRestingState = normalizeRestingState(restingState);
            const targetSide = restingStateSide(normalizedRestingState);
            const shouldAnimateToSide = targetSide !== "none" && ((islandState === "long_capsule" && workspaceOriginSide === targetSide) || (islandState === "split" && splitOriginSide === targetSide));
            if (!forceImmediate && shouldAnimateToSide) {
                expandedByPlayerAutoOpen = false;
                prepareRestingCapsuleGeometry();
                swipeTransitionProgress = restingStateProgress(normalizedRestingState);
                stopAutoHideTimer();
                sideTransientRestoreTimer.restart();
                return ;
            }
            abortSideTransientMode();
            prepareRestingCapsuleGeometry();
            islandState = normalizedRestingState;
            clearTransientCapsule();
            applyRestingVisuals();
            expandedByPlayerAutoOpen = false;
            stopAutoHideTimer();
        }

        function setRestingState(nextState) {
            restingState = normalizeRestingState(nextState);
        }

        function smartRestoreState() {
            restoreRestingCapsule();
        }

        function showRestingCapsule(nextState) {
            setRestingState(nextState);
            restoreRestingCapsule();
            stopAutoHideTimer();
        }

        function showExpandedPlayer(autoOpened) {
            cancelSideSwipeSettle();
            abortSideTransientMode();
            clearTransientCapsule();
            islandState = "expanded";
            mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
            expandedByPlayerAutoOpen = autoOpened;
            root.setCalendarVisible(false);
            if (autoOpened)
                restartAutoHideTimer();
            else
                restartAutoHideTimer(10000);
        }

        function showControlCenter() {
            cancelSideSwipeSettle();
            abortSideTransientMode();
            clearTransientCapsule();
            islandState = "control_center";
            mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
            root.setCalendarVisible(false);
            restartAutoHideTimer(10000);
        }

        function showDropzone() {
            if (islandState === "dropzone")
                return ;

            restingState = "normal";
            islandState = "dropzone";
        }

        function showAiPrompt() {
            cancelSideSwipeSettle();
            abortSideTransientMode();
            clearTransientCapsule();
            islandState = "aiprompt";
            mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
            root.setCalendarVisible(false);
            stopAutoHideTimer();
        }

        function showClipboard() {
            cancelSideSwipeSettle();
            abortSideTransientMode();
            clearTransientCapsule();
            islandState = "clipboard";
            mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
            root.setCalendarVisible(false);
            stopAutoHideTimer();
        }

        function showVolumeMixer() {
            cancelSideSwipeSettle();
            abortSideTransientMode();
            clearTransientCapsule();
            islandState = "volume_mixer";
            mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
            root.setCalendarVisible(false);
            stopAutoHideTimer();
        }

        function showCustomCapsule() {
            if (!hasCustomLeftItems) {
                showTimeCapsule();
                return ;
            }
            refreshMissingLeftSwipeValues();
            showRestingCapsule("custom");
        }

        function showLyricsCapsule() {
            showRestingCapsule("lyrics");
        }

        function showLiveTimersCapsule() {
            showRestingCapsule("live_timers");
        }

        function showTimeCapsule() {
            showRestingCapsule("normal");
        }

        function showStopwatch() {
            root.stopwatchMounted = true;
            clearTransientCapsule();
            islandState = "stopwatch";
            swipeTransitionProgress = 0;
            autoHideTimer.interval = 10000;
            autoHideTimer.restart();
        }

        function showTimer() {
            root.timerMounted = true;
            clearTransientCapsule();
            islandState = "timer";
            swipeTransitionProgress = 0;
            autoHideTimer.interval = 10000;
            autoHideTimer.restart();
        }

        function showPomodoro() {
            clearTransientCapsule();
            islandState = "pomodoro";
            swipeTransitionProgress = 0;
            autoHideTimer.interval = 10000;
            autoHideTimer.restart();
        }

        function showWorkspaceCapsule(wsId) {
            currentWs = wsId;
            if (islandState === "control_center" || islandState === "notification")
                return ;

            const animateFromSide = currentTransientOriginSide();
            clearTransientCapsule();
            sideTransientRestoreTimer.stop();
            workspaceOriginSide = animateFromSide;
            splitOriginSide = "none";
            islandState = "long_capsule";
            swipeTransitionProgress = 0;
            restartAutoHideTimer();
        }

        function cleanNotificationText(text) {
            return String(text === undefined || text === null ? "" : text).replace(/<[^>]*>/g, " ").replace(/&nbsp;/g, " ").replace(/&amp;/g, "&").replace(/&quot;/g, "\"").replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/\s+/g, " ").trim();
        }

        function cycleActivePlayer() {
            mediaBridge.cycleActivePlayer();
        }

        anchors.fill: parent
        focus: root.monitorFocused && (root.overviewVisible || root.connectivityPromptActive)
        onControlCenterLayerVisibleChanged: {
            if (!controlCenterLayerVisible) {
                if (controlCenterLoader.item)
                    controlCenterLoader.item.closeConnectivityPanels();
                else
                    root.closeAllConnectivityDetails();
            }
        }
        onCustomLeftItemsChanged: {
            if (restingState === "custom" && !hasCustomLeftItems) {
                restingState = "normal";
                if (islandState === "custom" || (islandState === "split" && splitOriginSide === "left") || (islandState === "long_capsule" && workspaceOriginSide === "left"))
                    restoreRestingCapsule(true);
                else
                    applyRestingVisuals();
            } else if (restingState === "custom") {
                syncCustomCapsuleWidth();
            }
        }
        Keys.onPressed: (event) => {
            if (!root.overviewVisible)
                return ;

            if (UserConfig.overviewCloseKey && event.key === UserConfig.overviewCloseKey) {
                root.closeOverviewEverywhere();
                event.accepted = true;
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                root.closeOverviewEverywhere();
                event.accepted = true;
            } else if (UserConfig.overviewPreviousWorkspaceKey && event.key === UserConfig.overviewPreviousWorkspaceKey) {
                Hyprland.dispatch('hl.dsp.focus({ workspace = "r-1" })');
                event.accepted = true;
            } else if (UserConfig.overviewNextWorkspaceKey && event.key === UserConfig.overviewNextWorkspaceKey) {
                Hyprland.dispatch('hl.dsp.focus({ workspace = "r+1" })');
                event.accepted = true;
            } else if (event.key === Qt.Key_Up) {
                Hyprland.dispatch('hl.dsp.focus({ workspace = "r-5" })');
                event.accepted = true;
            } else if (event.key === Qt.Key_Down) {
                Hyprland.dispatch('hl.dsp.focus({ workspace = "r+5" })');
                event.accepted = true;
            }
        }

        property string lastCheckedTrack: ""
        property string preTempRestingState: ""
        property bool isTempShowingTime: false
        property bool userSwipedAwayFromLyrics: false

        Timer {
            id: tempShowTimeSafetyTimer
            interval: 1000
            onTriggered: {
                console.log("[DynamicIsland] tempShowTimeSafetyTimer triggered - auto-restoring");
                islandContainer.restoreFromTempShowTime();
            }
        }

        function tempShowTime() {
            console.log("[DynamicIsland] tempShowTime() called - currently showing time:", isTempShowingTime, "preTempRestingState:", preTempRestingState);
            if (isTempShowingTime) {
                tempShowTimeSafetyTimer.restart();
                return;
            }
            isTempShowingTime = true;
            preTempRestingState = restingState;

            setRestingState("normal");
            showTimeCapsule();
            tempShowTimeSafetyTimer.start();
        }

        function restoreFromTempShowTime() {
            console.log("[DynamicIsland] restoreFromTempShowTime() called - currently showing time:", isTempShowingTime, "preTempRestingState:", preTempRestingState);
            tempShowTimeSafetyTimer.stop();
            if (!isTempShowingTime) return;
            isTempShowingTime = false;

            setRestingState(preTempRestingState);
            if (preTempRestingState === "lyrics") {
                showLyricsCapsule();
            } else if (preTempRestingState === "custom") {
                showCustomCapsule();
            } else if (preTempRestingState === "live_timers" && root.orderedLiveItems.length > 0) {
                showLiveTimersCapsule();
            } else {
                showTimeCapsule();
            }
        }

        function syncRestingLiveState() {
            const targetState = (hasAvailableLyrics && !userSwipedAwayFromLyrics)
                ? "lyrics"
                : (root.orderedLiveItems.length > 0 ? "live_timers" : "normal");

            if (isTempShowingTime) {
                preTempRestingState = targetState;
                return;
            }

            if (restingState === "custom" && islandState === "custom")
                return;

            if (hasAvailableLyrics && userSwipedAwayFromLyrics && islandState === "normal")
                return;

            setRestingState(targetState);
            if (capsuleMouseArea.sideSwipeInteractive)
                return;

            if (islandState === "normal" || islandState === "lyrics" || islandState === "live_timers") {
                if (islandState !== targetState) {
                    if (targetState === "lyrics")
                        showLyricsCapsule();
                    else if (targetState === "live_timers")
                        showLiveTimersCapsule();
                    else
                        showTimeCapsule();
                }
            }
        }

        function updateRestingStateForLyrics() {
            if (currentTrack === "" || currentTrack === "Unknown") {
                lastCheckedTrack = "";
                syncRestingLiveState();
                return;
            }

            if (!mediaBridge.hasPrimaryLyrics && mediaBridge.backendStatus !== "starting" && mediaBridge.backendStatus !== "idle") {
                mediaBridge.ensureYtCaptionLookup();
            } else if (!mediaBridge.hasPrimaryLyrics && (mediaBridge.backendStatus === "starting" || mediaBridge.backendStatus === "idle")) {
                syncRestingLiveState();
                return;
            }

            lastCheckedTrack = currentTrack;
            syncRestingLiveState();
        }

        function handlePlayStateTriggered() {
            if (currentTrack === "" || currentTrack === "Unknown") {
                return;
            }
            updateRestingStateForLyrics();
        }

        Timer {
            id: autoHideTimer

            interval: islandContainer.defaultAutoHideInterval
            onTriggered: {
                const s = islandContainer.islandState;
                if (s === "notification" || s === "split" || s === "long_capsule") {
                    islandContainer.smartRestoreState();
                    root.setCalendarVisible(false);
                }
            }
        }

        Timer {
            id: lyricsPauseTimer

            interval: 0
            running: islandContainer.restingState === "lyrics" && islandContainer.activePlayer !== null && islandContainer.activePlayer.playbackState === MprisPlaybackState.Paused
            repeat: false
            onTriggered: {
                islandContainer.syncRestingLiveState();
            }
        }

        Timer {
            id: osdProgressAnimationReset

            interval: 0
            onTriggered: islandContainer.osdProgressAnimationEnabled = true
        }

        Timer {
            id: sideTransientRestoreTimer

            interval: islandContainer.swipeAnimationDuration
            onTriggered: {
                islandContainer.workspaceOriginSide = "none";
                islandContainer.splitOriginSide = "none";
                islandContainer.prepareRestingCapsuleGeometry();
                islandContainer.islandState = islandContainer.normalizeRestingState(islandContainer.restingState);
                islandContainer.clearTransientCapsule();
                islandContainer.applyRestingVisuals();
                islandContainer.expandedByPlayerAutoOpen = false;
            }
        }

        Timer {
            id: sideSwipeSettleReset

            interval: mainCapsule.morphDuration
            onTriggered: islandContainer.finishSideSwipeSettle()
        }

        Connections {
            function onRawEvent(event) {
                root.handleWorkspaceEvent(event);
            }

            target: Hyprland
        }

        Connections {
            function onOrderedLiveItemsChanged() {
                islandContainer.syncRestingLiveState();
            }

            target: root
        }

        Connections {
            function onActiveWorkspaceChanged() {
                root.syncWorkspaceState();
            }

            target: root.hyprMonitor
        }

        // Background dismiss area to collapse dynamic island on click outside
        MouseArea {
            id: dismissArea

            anchors.fill: parent
            z: -10
            enabled: root.anyPopupOpen
            onPressed: {
                root.collapseAll();
            }
        }

        // Liquid Mercury / Metaball SDF surface oozing straight down from the top edge
        // Settled position matches the exact original UserConfig.islandTopMargin (no shift).
        MetaballBridge {
            id: islandMetaball
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: 0
            anchors.bottom: parent.bottom
            z: 4
            edge: 0
            gap: Math.max(0, UserConfig.islandTopMargin)
            open: !mainCapsule.isBarIdle && !root.overviewVisible && !root.overviewContentVisible && !root.shouldHideClockPill
            targetWidth: mainCapsule.baseTargetWidth
            targetHeight: mainCapsule.targetHeight
            cardRadius: mainCapsule.targetRadius
            targetCenter: {
                const posRatio = Math.max(0, Math.min(100, UserConfig.islandPositionX)) / 100.0;
                const w = parent.width > 100 ? parent.width : root.width;
                return Math.round((w - mainCapsule.baseTargetWidth) * posRatio) + mainCapsule.baseTargetWidth * 0.5;
            }
            anchorPos: targetCenter
            anchorHalfWidth: Math.min(60, Math.max(34, root.normalPillWidth * 0.42))
            fillColor: Qt.rgba(
                mainCapsule.themePanelBg.r,
                mainCapsule.themePanelBg.g,
                mainCapsule.themePanelBg.b,
                Math.max(mainCapsule.themePanelBg.a, 0.72)
            )
            borderColor: mainCapsule.themeBorder
            accentColor: mainCapsule.themeAccent
        }

        // --- UI 渲染：灵动岛主干 ---
        Rectangle {
            id: mainCapsule

            property int morphDuration: 400
            property real outlineWidth: 0
            property color outlineColor: "transparent"
            property real displayedWidth: baseTargetWidth
            readonly property real baseTargetWidth: {
                if (root.overviewVisible)
                    return root.overviewCapsuleWidth;

                if (sideTransientRestoreTimer.running) {
                    if (islandContainer.restingState === "lyrics" && ((islandContainer.islandState === "split" && islandContainer.splitOriginSide === "right") || (islandContainer.islandState === "long_capsule" && islandContainer.workspaceOriginSide === "right")))
                        return islandContainer.lyricsCapsuleWidth;

                    if (islandContainer.restingState === "aiprompt" && ((islandContainer.islandState === "split" && islandContainer.splitOriginSide === "right") || (islandContainer.islandState === "long_capsule" && islandContainer.workspaceOriginSide === "right")))
                        return 420;

                    if (islandContainer.restingState === "custom" && ((islandContainer.islandState === "split" && islandContainer.splitOriginSide === "left") || (islandContainer.islandState === "long_capsule" && islandContainer.workspaceOriginSide === "left")))
                        return islandContainer.customCapsuleWidth;

                }
                switch (islandContainer.islandState) {
                case "split":
                    return islandContainer.splitCapsuleWidth;
                case "long_capsule":
                    return 220;
                case "custom":
                    return islandContainer.customStatsHovered ? 360 : islandContainer.customCapsuleWidth;
                case "aiprompt":
                    return 420;
                case "clipboard":
                    return 360;
                case "dropzone":
                    return 380;
                case "volume_mixer":
                    return 380;
                case "lyrics":
                    return islandContainer.lyricsCapsuleWidth;
                case "live_timers":
                    return islandContainer.liveTimersCapsuleWidth;
                case "stopwatch":
                    return 368;
                case "timer":
                    return 368;
                case "pomodoro":
                    return 340;
                case "control_center":
                    return 420;
                case "expanded":
                    return 400;
                case "notification":
                    if (!notificationLoader.item)
                        return 272;

                    return Math.max(notificationLoader.item.minimumWidth, Math.min(notificationLoader.item.maximumWidth, notificationLoader.item.preferredWidth));
                default:
                    return root.normalPillWidth;
                }
            }
            readonly property bool isBarIdle: !root.overviewVisible && !root.overviewContentVisible
                && (islandContainer.islandState === "normal" || islandContainer.islandState === "lyrics" || islandContainer.islandState === "live_timers" || (islandContainer.islandState === "custom" && !islandContainer.customStatsHovered))

            readonly property real targetHeight: {
                if (root.overviewVisible)
                    return root.overviewCapsuleHeight;



                switch (islandContainer.islandState) {
                case "control_center":
                    return 336;
                case "stopwatch":
                    return 126;
                case "timer":
                    return 142;
                case "pomodoro":
                    return 114;
                case "expanded":
                    return 165;
                case "aiprompt":
                    return 340;
                case "clipboard":
                    return 300;
                case "dropzone":
                    return 340;
                case "volume_mixer":
                    return 360;
                case "custom":
                    return islandContainer.customStatsHovered ? 256 : 30;
                case "notification":
                    return notificationLoader.item ? Math.max(56, Math.min(68, notificationLoader.item.preferredHeight)) : 56;
                default:
                    return isBarIdle ? 32 : Math.max(24, UserConfig.islandHeight);
                }
            }
            readonly property real targetRadius: {
                if (root.overviewVisible)
                    return root.overviewCapsuleRadius;

                if (isBarIdle)
                    return 0;

                switch (islandContainer.islandState) {
                case "control_center":
                    return 34;
                case "expanded":
                    return 40;
                case "aiprompt":
                    return 24;
                case "clipboard":
                    return 24;
                case "dropzone":
                    return 24;
                case "volume_mixer":
                    return 24;
                case "custom":
                    return islandContainer.customStatsHovered ? 24 : Math.max(12, UserConfig.islandHeight / 2);
                case "notification":
                    return mainCapsule.targetHeight / 2;
                default:
                    return Math.max(12, mainCapsule.targetHeight / 2);
                }
            }
            readonly property real sideSwipePreviewWidth: mainCapsule.sideSwipeWidthForProgress(islandContainer.swipeTransitionProgress)

            function sideSwipeWidthForProgress(progressValue) {
                const centerW = islandContainer.centerPillWidth;
                if (progressValue < 0)
                    return centerW + (islandContainer.customCapsuleWidth - centerW) * islandContainer.clamp01(-progressValue);

                if (progressValue > 0) {
                    return centerW + (islandContainer.lyricsCapsuleWidth - centerW) * (progressValue / 2.0);
                }

                return centerW;
            }

            z: 5
            visible: !root.shouldHideClockPill
            property color themeBaseColor: "#10121a"
            property color themePanelBg: "#8c10121a"
            property color themeBorder: "#33e6eaf2"
            property color themeAccent: "#ffffff"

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
                        if (th.base) mainCapsule.themeBaseColor = th.base;
                        if (th.panelBg) mainCapsule.themePanelBg = th.panelBg;
                        if (th.border) mainCapsule.themeBorder = th.border;
                        if (th.accent) mainCapsule.themeAccent = th.accent;
                    } catch (e) {}
                }
            }

            color: root.overviewContentVisible ? root.overviewCapsuleColor : "transparent"
            y: isBarIdle ? 0 : (Math.max(0, UserConfig.islandTopMargin) + (root.overviewVisible ? 0 : islandMetaball.contentOffsetY))
            x: Math.round((parent.width - width) * (Math.max(0, Math.min(100, UserConfig.islandPositionX)) / 100.0))
            clip: true
            width: displayedWidth
            height: targetHeight
            radius: targetRadius
            transformOrigin: Item.Top
            scale: (isBarIdle || root.overviewVisible || root.overviewContentVisible) ? 1.0 : islandMetaball.contentScale
            opacity: (isBarIdle || root.overviewVisible || root.overviewContentVisible) ? 1.0 : islandMetaball.contentOpacity
            onBaseTargetWidthChanged: {
                if (!capsuleMouseArea.sideSwipeInteractive && !islandContainer.sideSwipeSettling)
                    displayedWidth = baseTargetWidth;

            }
            border.width: root.overviewContentVisible ? outlineWidth : 0
            border.color: outlineColor

            HoverHandler {
                id: capsuleHoverHandler
            }

            // No border so the capsule blends seamlessly into quickbar

            MouseArea {
                id: capsuleMouseArea

                property real swipeStartX: 0
                property real swipeStartY: 0
                property real swipeStartProgress: 0
                property real swipeLastX: 0
                readonly property real sideSwipeVerticalTolerance: 24
                property bool swipeArmed: false
                property bool swipeMoved: false
                property bool sideSwipeInteractive: false
                property bool suppressNextClick: false
                property bool preparedOverviewOnPress: false
                // Delays primary-button single-click action by a short window so
                // a double-click can intercept it and open the calendar instead.
                property string _pendingClickKind: ""
                // "primary" | "secondary" | ""
                property var lastClickTime: 0
                property int customClickCount: 0
                property real hoverStartX: 0
                property bool hoverSwipeTracking: false
                hoverEnabled: true

                anchors.fill: parent
                z: -1
                enabled: !root.overviewVisible
                acceptedButtons: root.dynamicIslandAcceptedButtons
                preventStealing: true

                onEntered: {
                    hoverStartX = mouseX;
                    hoverSwipeTracking = true;
                }

                onExited: {
                    hoverSwipeTracking = false;
                }

                onWheel: (wheel) => {
                    // Vertical swipe: up=stopwatch, down=timer (always available)
                    let deltaY = 0;
                    if (Math.abs(wheel.pixelDelta.y) > 0)
                        deltaY = wheel.pixelDelta.y;
                    else if (Math.abs(wheel.angleDelta.y) > 0)
                        deltaY = wheel.angleDelta.y / 3;
                    let deltaX = 0;
                    if (Math.abs(wheel.pixelDelta.x) > 0)
                        deltaX = wheel.pixelDelta.x;
                    else if (Math.abs(wheel.angleDelta.x) > 0)
                        deltaX = wheel.angleDelta.x / 3;
                    if (Math.abs(deltaY) > 2 && Math.abs(deltaY) >= Math.abs(deltaX)) {
                        wheel.accepted = false;
                        return ;
                    }
                    if (!islandContainer.canShowSideSwipe) {
                        wheel.accepted = false;
                        return ;
                    }
                    if (Math.abs(deltaX) > 0) {
                        if (!wheelReleaseTimer.running) {
                            swipeStartProgress = islandContainer.swipeTransitionProgress;
                            sideSwipeInteractive = true;
                            islandContainer.cancelSideSwipeSettle();
                        }
                        wheelReleaseTimer.restart();
                        const nextProgress = islandContainer.advanceSideSwipeProgress(islandContainer.swipeTransitionProgress, deltaX * 2);
                        islandContainer.swipeTransitionProgress = nextProgress;
                        mainCapsule.displayedWidth = mainCapsule.sideSwipePreviewWidth;
                        wheel.accepted = true;
                    } else {
                        wheel.accepted = false;
                    }
                }
                onPressed: (mouse) => {
                    const mappedPoint = capsuleMouseArea.mapToItem(islandContainer, mouse.x, mouse.y);
                    swipeStartX = mappedPoint.x;
                    swipeStartY = mappedPoint.y;
                    islandContainer.cancelSideSwipeSettle();
                    swipeArmed = mouse.button === UserConfig.mouseButton(UserConfig.dynamicIslandSwipeButton) && islandContainer.canShowSideSwipe;
                    swipeStartProgress = islandContainer.swipeTransitionProgress;
                    swipeLastX = mappedPoint.x;
                    swipeMoved = false;
                    sideSwipeInteractive = swipeArmed;
                    islandContainer.swipeTransitionProgress = swipeStartProgress;
                    let pressedAction = "";
                    if (mouse.button === UserConfig.mouseButton(UserConfig.dynamicIslandPrimaryButton))
                        pressedAction = UserConfig.dynamicIslandPrimaryAction;
                    else if (mouse.button === UserConfig.mouseButton(UserConfig.dynamicIslandSecondaryButton))
                        pressedAction = UserConfig.dynamicIslandSecondaryAction;
                    preparedOverviewOnPress = pressedAction === "openOverview" || (pressedAction === "toggleOverview" && root.overviewPhase === "closed");
                    if (preparedOverviewOnPress)
                        root.prepareOverviewEverywhere();

                }
                onPositionChanged: (mouse) => {
                    if (!pressed) {
                        if (hoverSwipeTracking && islandContainer.canShowSideSwipe) {
                            const totalDelta = mouse.x - hoverStartX;
                            const threshold = width * 0.45;
                            
                            if (totalDelta > threshold) {
                                if (islandContainer.islandState === "custom") {
                                    if (islandContainer.shouldShowLiveTimers)
                                        islandContainer.showLiveTimersCapsule();
                                    else
                                        islandContainer.showTimeCapsule();
                                } else if (islandContainer.islandState !== "lyrics") {
                                    islandContainer.showLyricsCapsule();
                                }
                                hoverSwipeTracking = false; 
                            } else if (totalDelta < -threshold) {
                                if (islandContainer.islandState === "lyrics") {
                                    if (islandContainer.shouldShowLiveTimers)
                                        islandContainer.showLiveTimersCapsule();
                                    else
                                        islandContainer.showTimeCapsule();
                                } else if (islandContainer.islandState !== "custom" && islandContainer.hasCustomLeftItems) {
                                    islandContainer.showCustomCapsule();
                                }
                                hoverSwipeTracking = false;
                            }
                        }
                        return;
                    }

                    if (!swipeArmed || suppressNextClick)
                        return ;

                    const mappedPoint = capsuleMouseArea.mapToItem(islandContainer, mouse.x, mouse.y);
                    const deltaX = mappedPoint.x - swipeLastX;
                    const deltaY = Math.abs(mappedPoint.y - swipeStartY);
                    const adjustedDeltaX = deltaY < sideSwipeVerticalTolerance ? deltaX : 0;
                    const nextProgress = islandContainer.advanceSideSwipeProgress(islandContainer.swipeTransitionProgress, adjustedDeltaX);
                    swipeMoved = swipeMoved || Math.abs(nextProgress - swipeStartProgress) > 0.03 || deltaY > 6;
                    swipeLastX = mappedPoint.x;
                    islandContainer.swipeTransitionProgress = nextProgress;
                    mainCapsule.displayedWidth = mainCapsule.sideSwipePreviewWidth;
                }
                onReleased: {
                    if (swipeMoved) {
                        if (preparedOverviewOnPress)
                            root.cancelPreparedOverviewEverywhere();

                        preparedOverviewOnPress = false;
                        suppressNextClick = true;
                        swipeSuppressReset.restart();
                    }
                    let settleResult = {
                        "action": "",
                        "progress": islandContainer.sideSwipeRestProgressForProgress(swipeStartProgress),
                        "width": islandContainer.sideSwipeRestWidthForProgress(swipeStartProgress)
                    };
                    if (swipeArmed)
                        settleResult = islandContainer.resolveSideSwipeSettle(swipeStartProgress, islandContainer.swipeTransitionProgress);

                    sideSwipeInteractive = false;
                    if (swipeArmed)
                        islandContainer.beginSideSwipeSettle(settleResult.width);
                    else
                        mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
                    if (swipeArmed) {
                        switch (settleResult.action) {
                        case "time":
                            islandContainer.userSwipedAwayFromLyrics = true;
                            if (islandContainer.shouldShowLiveTimers)
                                islandContainer.showLiveTimersCapsule();
                            else
                                islandContainer.showTimeCapsule();
                            break;
                        case "custom":
                            islandContainer.userSwipedAwayFromLyrics = true;
                            islandContainer.showCustomCapsule();
                            break;
                        case "aiprompt":
                            islandContainer.userSwipedAwayFromLyrics = true;
                            islandContainer.showAiPrompt();
                            break;
                        case "lyrics":
                            islandContainer.userSwipedAwayFromLyrics = false;
                            islandContainer.showLyricsCapsule();
                            break;
                        default:
                            islandContainer.swipeTransitionProgress = settleResult.progress;
                        }
                    } else {
                        islandContainer.swipeTransitionProgress = settleResult.progress;
                    }
                    swipeArmed = false;
                    swipeMoved = false;
                }
                onCanceled: {
                    if (preparedOverviewOnPress)
                        root.cancelPreparedOverviewEverywhere();

                    swipeArmed = false;
                    swipeMoved = false;
                    sideSwipeInteractive = false;
                    suppressNextClick = false;
                    preparedOverviewOnPress = false;
                    swipeSuppressReset.stop();
                    mainCapsule.displayedWidth = mainCapsule.baseTargetWidth;
                    islandContainer.swipeTransitionProgress = islandContainer.swipeRestProgressForState();
                }
                onClicked: (mouse) => {
                    if (suppressNextClick) {
                        swipeSuppressReset.stop();
                        suppressNextClick = false;
                        preparedOverviewOnPress = false;
                        return ;
                    }
                    if (mouse.button === UserConfig.mouseButton(UserConfig.dynamicIslandPrimaryButton)) {
                        preparedOverviewOnPress = false;
                        let currentTime = Date.now();
                        
                        if (currentTime - lastClickTime < 300) {
                            customClickCount++;
                        } else {
                            customClickCount = 1;
                        }
                        
                        lastClickTime = currentTime;
                        
                        if (customClickCount === 2) {
                            // Defer double-click action to allow time for a potential 3rd click
                            _pendingClickKind = "primary";
                            singleClickDelayTimer.restart();
                        } else if (customClickCount === 3) {
                            // Triple click detected! Execute instantly.
                            singleClickDelayTimer.stop();
                            _pendingClickKind = "";
                            customClickCount = 0;
                            lastClickTime = 0;
                            if (preparedOverviewOnPress) {
                                root.cancelPreparedOverviewEverywhere();
                                preparedOverviewOnPress = false;
                            }
                            const blockingStates = ["stopwatch", "timer", "pomodoro", "aiprompt", "clipboard", "volume_mixer"];
                            if (blockingStates.indexOf(islandContainer.islandState) === -1) {
                                islandContainer.handleConfiguredClickAction("toggleDropzone");
                            }
                        } else {
                            // First click of potential double/triple click
                            _pendingClickKind = "calendar";
                            singleClickDelayTimer.restart();
                        }
                        return ;
                    }
                    if (mouse.button === UserConfig.mouseButton(UserConfig.dynamicIslandSecondaryButton)) {
                        preparedOverviewOnPress = false;
                        islandContainer.handleConfiguredClickAction(UserConfig.dynamicIslandSecondaryAction);
                    }
                    if (mouse.button === UserConfig.mouseButton(UserConfig.dynamicIslandMiddleButton)) {
                        preparedOverviewOnPress = false;
                        islandContainer.handleConfiguredClickAction(UserConfig.dynamicIslandMiddleAction);
                    }
                }

                Timer {
                    id: swipeSuppressReset

                    interval: 180
                    repeat: false
                    onTriggered: capsuleMouseArea.suppressNextClick = false
                }

                Timer {
                    id: wheelReleaseTimer

                    interval: 200
                    onTriggered: {
                        if (!capsuleMouseArea.sideSwipeInteractive)
                            return ;

                        let settleResult = islandContainer.resolveSideSwipeSettle(capsuleMouseArea.swipeStartProgress, islandContainer.swipeTransitionProgress);
                        capsuleMouseArea.sideSwipeInteractive = false;
                        islandContainer.beginSideSwipeSettle(settleResult.width);
                        switch (settleResult.action) {
                        case "time":
                            islandContainer.userSwipedAwayFromLyrics = true;
                            if (islandContainer.shouldShowLiveTimers)
                                islandContainer.showLiveTimersCapsule();
                            else
                                islandContainer.showTimeCapsule();
                            break;
                        case "custom":
                            islandContainer.userSwipedAwayFromLyrics = true;
                            islandContainer.showCustomCapsule();
                            break;
                        case "aiprompt":
                            islandContainer.userSwipedAwayFromLyrics = true;
                            islandContainer.showAiPrompt();
                            break;
                        case "lyrics":
                            islandContainer.userSwipedAwayFromLyrics = false;
                            islandContainer.showLyricsCapsule();
                            break;
                        default:
                            islandContainer.swipeTransitionProgress = settleResult.progress;
                        }
                    }
                }

                Timer {
                    id: singleClickDelayTimer

                    interval: 300 // comfortable double-click window
                    repeat: false
                    onTriggered: {
                        const kind = capsuleMouseArea._pendingClickKind;
                        capsuleMouseArea._pendingClickKind = "";
                        if (kind === "calendar") {
                            root.toggleCalendar();
                        } else if (kind === "primary") {
                            const blockingStates = ["stopwatch", "timer", "pomodoro", "aiprompt", "clipboard", "volume_mixer"];
                            if (blockingStates.indexOf(islandContainer.islandState) === -1)
                                islandContainer.handleConfiguredClickAction(UserConfig.dynamicIslandPrimaryAction);
                        } else if (kind === "secondary") {
                            islandContainer.handleConfiguredClickAction(UserConfig.dynamicIslandSecondaryAction);
                        }
                    }
                }

            }

            Loader {
                id: customSwipeLoader

                anchors.fill: parent
                active: islandContainer.customSwipeVisible
                asynchronous: false
                visible: active
                onLoaded: islandContainer.syncCustomCapsuleWidth()

                sourceComponent: Component {
                    SwipeCustomInfoLayer {
                        items: islandContainer.customLeftItems
                        cavaLevels: islandContainer.cavaLevels
                        timeText: ""
                        iconFontFamily: root.iconFontFamily
                        textFontFamily: root.heroFontFamily
                        timeFontFamily: root.heroFontFamily
                        textPixelSize: UserConfig.bodyFontSize
                        iconPixelSize: UserConfig.bodyFontSize
                        persistentRingActive: root.persistentRingActive && islandContainer.hasAvailableLyrics
                        bothRunning: root.bothRunning && islandContainer.hasAvailableLyrics
                        minimumWidth: 220
                        maximumWidth: Math.max(220, root.width - 48)
                        transitionProgress: islandContainer.swipeTransitionProgress
                        showSecondaryText: islandContainer.workspaceOriginSide !== "left" && islandContainer.splitOriginSide !== "left" && islandContainer.restingState !== "live_timers" && islandContainer.islandState !== "live_timers"
                        showCondition: true
                        onPreferredWidthChanged: islandContainer.syncCustomCapsuleWidth()

                        hovered: islandContainer.customStatsHovered
                        cpuUsage: telemetry.currentCpuUsage
                        cpuTemp: telemetry.currentCpuTemp
                        fanRpm: telemetry.currentFanRpm
                        fanMaxRpm: telemetry.currentFanMaxRpm
                        gpuUsage: telemetry.currentGpuUsage
                        gpuTemp: telemetry.currentGpuTemp >= 0 ? telemetry.currentGpuTemp : telemetry.currentCpuTemp
                        gpuFreqMHz: telemetry.currentGpuFreqMHz
                        systemWatts: telemetry.currentSystemWatts
                        systemWattsSource: telemetry.currentSystemWattsSource
                        batteryWatts: telemetry.currentBatteryWatts
                        batteryPowerStatus: telemetry.currentBatteryPowerStatus
                        acPlugged: telemetry.currentAcPlugged
                        chargerWatts: telemetry.currentChargerWatts
                        cpuFreq: telemetry.currentCpuFreq
                        cpuProcesses: telemetry.currentCpuProcesses
                        ramUsage: telemetry.currentRamUsage
                        ramTotalGB: telemetry.currentRamTotalGB
                        ramUsedGB: telemetry.currentRamUsedGB
                        diskUsage: telemetry.currentDiskUsage
                        diskTotalGB: telemetry.currentDiskTotalGB
                        diskUsedGB: telemetry.currentDiskUsedGB
                    }

                }

            }

            Loader {
                id: lyricsSwipeLoader

                anchors.fill: parent
                active: islandContainer.lyricsSwipeVisible
                asynchronous: false
                visible: active
                onLoaded: islandContainer.syncLyricsCapsuleWidth()

                sourceComponent: Component {
                    SwipeLyricsLayer {
                        lyricText: islandContainer.lyricsDisplayText
                        timeText: ""
                        textFontFamily: root.textFontFamily
                        timeFontFamily: root.timeFontFamily
                        persistentRingActive: root.persistentRingActive && islandContainer.hasAvailableLyrics
                        bothRunning: root.bothRunning && islandContainer.hasAvailableLyrics
                        textPixelSize: UserConfig.bodyFontSize
                        minimumWidth: root.normalPillWidth
                        maximumWidth: Math.max(root.normalPillWidth, root.width - 48)
                        transitionProgress: islandContainer.swipeTransitionProgress
                        showSecondaryText: islandContainer.workspaceOriginSide !== "right" && islandContainer.splitOriginSide !== "right" && islandContainer.restingState !== "live_timers" && islandContainer.islandState !== "live_timers"
                        showCondition: true
                        onPreferredWidthChanged: islandContainer.syncLyricsCapsuleWidth()
                    }

                }

            }

            // Event-driven 0 FPS idle replacement for the removed resting clock pill
            AudioLayoutPill {
                id: audioLayoutPill
                anchors.fill: parent
                z: 10
                showCondition: !root.overviewVisible
                    && islandContainer.islandState === "normal"
                    && islandContainer.restingState === "normal"
                    && !islandContainer.hasAvailableLyrics
                    && Math.abs(islandContainer.swipeTransitionProgress) < 0.01
                transitionProgress: islandContainer.swipeTransitionProgress
                iconFontFamily: root.iconFontFamily
                textFontFamily: root.textFontFamily
                textPixelSize: UserConfig.bodyFontSize
                iconPixelSize: UserConfig.bodyFontSize + 1
                petEnabled: UserConfig.petEnabled
                minimumWidth: UserConfig.islandWidth
            }

            Loader {
                id: liveTimersLoader

                anchors.fill: parent
                active: islandContainer.liveTimersSwipeVisible
                asynchronous: false
                visible: active
                onLoaded: islandContainer.syncLiveTimersCapsuleWidth()

                sourceComponent: Component {
                    SwipeLiveTimersLayer {
                        items: root.orderedLiveItems
                        iconFontFamily: root.iconFontFamily
                        timeFontFamily: root.timeFontFamily
                        textPixelSize: UserConfig.bodyFontSize
                        minimumWidth: Math.max(UserConfig.islandWidth, 156)
                        maximumWidth: Math.max(UserConfig.islandWidth, root.width - 48)
                        transitionProgress: islandContainer.swipeTransitionProgress
                        showCondition: true
                        onPreferredWidthChanged: islandContainer.syncLiveTimersCapsuleWidth()
                    }

                }

            }

            Loader {
                id: splitIconLoader

                anchors.fill: parent
                active: !root.overviewVisible && islandContainer.splitShowsIconOnly
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    SplitIconLayer {
                        iconText: islandContainer.splitIcon
                        iconFontFamily: root.iconFontFamily
                        transitionProgress: islandContainer.swipeTransitionProgress
                        slideDirection: islandContainer.splitOriginSide
                        showCondition: true
                    }

                }

            }

            Loader {
                id: osdLayerLoader

                anchors.fill: parent
                active: !root.overviewVisible && islandContainer.splitUsesExtendedLayout
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    OsdLayer {
                        iconText: islandContainer.splitIcon
                        progress: islandContainer.osdProgress
                        customText: islandContainer.osdCustomText
                        iconFontFamily: root.iconFontFamily
                        textFontFamily: root.textFontFamily
                        heroFontFamily: root.heroFontFamily
                        transitionProgress: islandContainer.swipeTransitionProgress
                        slideDirection: islandContainer.splitOriginSide
                        showCondition: true
                    }

                }

            }

            Loader {
                id: workspaceLayerLoader

                anchors.fill: parent
                active: !root.overviewVisible && islandContainer.islandState === "long_capsule" && (islandContainer.workspaceOriginSide !== "none" || Math.abs(islandContainer.swipeTransitionProgress) < 0.001)
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    WorkspaceLayer {
                        workspaceId: islandContainer.currentWs
                        displayText: "Workspace " + islandContainer.currentWs
                        textFontFamily: root.textFontFamily
                        textPixelSize: UserConfig.bodyFontSize
                        animateVisibility: islandContainer.restingState === "normal"
                        transitionProgress: islandContainer.swipeTransitionProgress
                        showCondition: true
                        slideDirection: islandContainer.workspaceOriginSide
                    }

                }

            }

            Loader {
                id: expandedPlayerLoader

                anchors.fill: parent
                active: islandContainer.expandedLayerVisible
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    ExpandedPlayerLayer {
                        currentArtUrl: islandContainer.currentArtUrl
                        currentTrack: islandContainer.currentTrack
                        currentArtist: islandContainer.currentArtist
                        timePlayed: islandContainer.timePlayed
                        timeTotal: islandContainer.timeTotal
                        trackProgress: islandContainer.trackProgress
                        activePlayer: islandContainer.activePlayer
                        activePlayerName: islandContainer.activePlayerName
                        iconFontFamily: root.iconFontFamily
                        textFontFamily: root.textFontFamily
                        showCondition: islandContainer.expandedLayerVisible
                        onControlPressed: {
                            islandContainer.suppressCapsuleClick();
                            if (!islandContainer.expandedByPlayerAutoOpen)
                                islandContainer.restartAutoHideTimer(10000);

                        }
                        onCyclePlayerRequested: {
                            islandContainer.cycleActivePlayer();
                        }
                    }

                }

            }

            Loader {
                id: notificationLoader

                anchors.fill: parent
                active: islandContainer.notificationLayerVisible
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    NotificationLayer {
                        appName: islandContainer.notificationAppName
                        summary: islandContainer.notificationSummary
                        body: islandContainer.notificationBody
                        iconText: UserConfig.statusIcons["notification"]
                        iconFontFamily: root.iconFontFamily
                        textFontFamily: root.textFontFamily
                        heroFontFamily: root.heroFontFamily
                        showCondition: true
                    }

                }

            }

            Loader {
                id: controlCenterLoader

                anchors.fill: parent
                active: islandContainer.controlCenterLayerVisible || root.anyConnectivityDetailMounted
                onActiveChanged: { if (active) timeObj.updateNow(); }
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    ControlCenterLayer {
                        iconFontFamily: root.iconFontFamily
                        textFontFamily: root.textFontFamily
                        heroFontFamily: root.heroFontFamily
                        currentTime: timeObj.currentTime
                        currentDateLabel: timeObj.currentDateLabel
                        batteryCapacity: islandContainer.batteryCapacity
                        isCharging: islandContainer.isCharging
                        volumeLevel: islandContainer.currentVolume
                        brightnessLevel: islandContainer.currentBrightness
                        currentWorkspace: islandContainer.currentWs
                        currentTrack: islandContainer.currentTrack
                        currentArtist: islandContainer.currentArtist
                        showCondition: islandContainer.controlCenterLayerVisible
                        onTodoToggle: function() {
                            if (root.shellRootController && root.shellRootController.toggleTodo)
                                root.shellRootController.toggleTodo();

                        }
                        onPomodoroToggle: function() {
                            if (pomodoroLoader.item)
                                pomodoroLoader.item.toggle();

                        }
                        onClipboardToggle: function() {
                            root.toggleClipboard();
                        }
                        onVolumeMixerToggle: function() {
                            root.toggleVolumeMixer();
                        }
                        onAppLauncherToggle: function() {
                            root.toggleAppLauncher();
                        }
                        onConnectivityPanelRequested: function(kind, open) {
                            root.setConnectivityDetailVisible(kind, open);
                        }
                    }

                }

            }



            Loader {
                id: clipboardLoader

                anchors.fill: parent
                active: islandContainer.clipboardLayerVisible
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    ClipboardLayer {
                        showCondition: islandContainer.clipboardLayerVisible
                        textFontFamily: root.textFontFamily
                    }
                }
            }

            Loader {
                id: volumeMixerLoader

                anchors.fill: parent
                active: islandContainer.volumeMixerLayerVisible
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    VolumeMixerLayer {
                        showCondition: islandContainer.volumeMixerLayerVisible
                        textFontFamily: root.textFontFamily
                    }
                }
            }

            Loader {
                id: overviewLoader

                anchors.fill: parent
                active: root.overviewLoaderActive
                asynchronous: false
                visible: root.overviewContentVisible
                onStatusChanged: {
                    if (status === Loader.Ready && root.overviewPreparing)
                        root.beginOverviewOpening();

                }

                sourceComponent: Component {
                    Item {
                        id: overviewScene

                        property alias overviewView: overviewView
                        property alias overviewDataReady: hyprlandData.ready

                        anchors.fill: parent

                        HyprlandData {
                            id: hyprlandData
                        }

                        WorkspaceOverviewLayer {
                            id: overviewView

                            anchors.centerIn: parent
                            screen: root.screen
                            hyprlandData: hyprlandData
                            showCondition: root.overviewVisible
                            textFontFamily: root.textFontFamily
                            heroFontFamily: root.heroFontFamily
                            wallpaperPath: root.overviewWallpaperSource
                            windowCornerRadius: UserConfig.workspaceOverviewWindowRadius
                            onCloseRequested: root.closeOverviewEverywhere()
                        }

                    }

                }

            }

            // ── Stopwatch layer (disabled; moved to sidenotch) ───────────────
            Loader {
                id: stopwatchLoader

                anchors.fill: parent
                active: false
                asynchronous: false
                visible: active && islandContainer.islandState === "stopwatch"

                sourceComponent: Component {
                    StopwatchLayer {
                        textFontFamily: root.textFontFamily
                        heroFontFamily: root.heroFontFamily
                        showCondition: islandContainer.islandState === "stopwatch"
                    }

                }

            }

            Loader {
                id: dropzoneLayerLoader

                anchors.fill: parent
                active: islandContainer.islandState === "dropzone"
                asynchronous: false
                visible: active

                sourceComponent: Component {
                    DropzoneLayer {
                        showCondition: islandContainer.islandState === "dropzone"
                        textFontFamily: root.textFontFamily
                        iconFontFamily: root.iconFontFamily
                    }
                }
            }

            // ── Timer layer (disabled; moved to sidenotch) ───────────────────
            Loader {
                id: timerLoader

                anchors.fill: parent
                active: false
                asynchronous: false
                visible: active && islandContainer.islandState === "timer"

                sourceComponent: Component {
                    TimerLayer {
                        textFontFamily: root.textFontFamily
                        heroFontFamily: root.heroFontFamily
                        showCondition: islandContainer.islandState === "timer"
                    }

                }

            }

            // ── Pomodoro layer (disabled; moved to sidenotch) ────────────────
            Loader {
                id: pomodoroLoader

                anchors.fill: parent
                active: false
                asynchronous: false
                visible: active && islandContainer.islandState === "pomodoro"

                sourceComponent: Component {
                    PomodoroLayer {
                        textFontFamily: root.textFontFamily
                        heroFontFamily: root.heroFontFamily
                        iconFontFamily: root.iconFontFamily
                        showCondition: islandContainer.islandState === "pomodoro"
                        onOnBreakChanged: root.pomodoroIsOnBreak = onBreak
                        onActiveChanged: {
                            if (active && islandContainer.islandState !== "pomodoro")
                                islandContainer.showPomodoro();

                        }
                    }

                }

            }

            PersistentTimerRing {
                id: persistentRing

                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                active: root.rightRingType !== ""
                stateVisible: islandContainer.islandState === "lyrics" || (islandContainer.hasAvailableLyrics && (islandContainer.islandState === "normal" || islandContainer.islandState === "custom"))
                heroFontFamily: root.heroFontFamily
                ringColor: root.ringColorFor(root.rightRingType)
                ringProgress: root.ringProgressFor(root.rightRingType)
                ringTime: root.ringTimeFor(root.rightRingType)
            }

            PersistentTimerRing {
                id: persistentLeftRing

                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                active: root.leftRingType !== ""
                stateVisible: islandContainer.islandState === "lyrics" || (islandContainer.hasAvailableLyrics && (islandContainer.islandState === "normal" || islandContainer.islandState === "custom"))
                heroFontFamily: root.heroFontFamily
                ringColor: root.ringColorFor(root.leftRingType)
                ringProgress: root.ringProgressFor(root.leftRingType)
                ringTime: root.ringTimeFor(root.leftRingType)
            }

            // ── PetCat ────────────────────────────────────────────────────────
            Loader {
                id: petCatLoader

                active: UserConfig.petEnabled
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: 42
                height: 58
                opacity: !root.overviewVisible && (islandContainer.islandState === "normal" || islandContainer.islandState === "custom" || islandContainer.islandState === "lyrics" || islandContainer.islandState === "live_timers") ? 1 : 0

                Behavior on opacity {
                    NumberAnimation {
                        duration: 200
                    }

                }

                sourceComponent: Component {
                    PetCat {
                        musicPlaying: islandContainer.activePlayer !== null && islandContainer.activePlayer.playbackState === MprisPlaybackState.Playing
                        cpuUsage: islandContainer.currentCpuUsage * 100
                        notificationIn: islandContainer.islandState === "notification"
                        pomodoroBreak: root.pomodoroIsOnBreak
                        timerFinished: timerLoader.item ? timerLoader.item.timerFinished : false
                    }

                }

            }

            Behavior on displayedWidth {
                enabled: mainCapsule.isBarIdle || root.overviewVisible
                NumberAnimation {
                    duration: capsuleMouseArea.sideSwipeInteractive ? 0 : mainCapsule.morphDuration
                    easing.type: Easing.OutQuint
                }

            }

            Behavior on height {
                enabled: mainCapsule.isBarIdle || root.overviewVisible
                NumberAnimation {
                    duration: mainCapsule.morphDuration
                    easing.type: Easing.OutQuint
                }

            }

            Behavior on radius {
                enabled: mainCapsule.isBarIdle || root.overviewVisible
                NumberAnimation {
                    duration: mainCapsule.morphDuration
                    easing.type: Easing.OutQuint
                }

            }

            Behavior on color {
                ColorAnimation {
                    duration: 280
                    easing.type: Easing.InOutQuad
                }

            }

            Behavior on outlineWidth {
                NumberAnimation {
                    duration: 260
                    easing.type: Easing.InOutQuad
                }

            }

            Behavior on outlineColor {
                ColorAnimation {
                    duration: 260
                    easing.type: Easing.InOutQuad
                }

            }

        }

        InputPromptPill {
            id: inputPromptPill

            anchors.top: mainCapsule.bottom
            anchors.topMargin: 8
            anchors.horizontalCenter: mainCapsule.horizontalCenter
            z: 99
            suppressed: root.overviewVisible
        }

        // Liquid Mercury bridge for Wi-Fi detail panel oozing leftward out of control_center
        MetaballBridge {
            id: wifiMetaball
            x: Math.max(0, mainCapsule.x - root.connectivityDetailWidth - root.connectivityDetailGap - 36)
            y: mainCapsule.y - 16
            width: Math.max(1, mainCapsule.x - x)
            height: root.connectivityDetailHeight + 32
            z: 2
            edge: 2
            gap: root.connectivityDetailGap
            open: root.wifiConnectivityDetailOpen
            targetWidth: root.connectivityDetailWidth
            targetHeight: root.connectivityDetailHeight
            targetCenter: height * 0.5
            anchorPos: height * 0.5
            anchorHalfWidth: 42
            cardRadius: 28
            fillColor: Qt.rgba(
                mainCapsule.themePanelBg.r,
                mainCapsule.themePanelBg.g,
                mainCapsule.themePanelBg.b,
                Math.max(mainCapsule.themePanelBg.a, 0.72)
            )
            borderColor: mainCapsule.themeBorder
            accentColor: mainCapsule.themeAccent
            visible: root.wifiConnectivityDetailMounted || isVisible
        }

        FloatingPopupShell {
            id: wifiConnectivityDetailShell

            open: root.wifiConnectivityDetailOpen
            mounted: root.wifiConnectivityDetailMounted
            width: root.connectivityDetailWidth
            height: root.connectivityDetailHeight
            shownX: Math.max(16, mainCapsule.x - width - root.connectivityDetailGap)
            hiddenX: shownX
            shownY: mainCapsule.y
            hiddenY: mainCapsule.y
            scaleOriginX: width
            scaleOriginY: height * 0.5
            openOvershoot: 0.25
            z: 3

            sourceComponent: Component {
                ConnectivityDetailPanel {
                    provider: controlCenterLoader.item
                    panelKind: "wifi"
                    externalSurface: true
                    iconFontFamily: root.iconFontFamily
                    textFontFamily: root.textFontFamily
                    heroFontFamily: root.heroFontFamily
                    presentationProgress: wifiMetaball.contentOpacity
                }
            }
        }

        // Liquid Mercury bridge for Bluetooth detail panel oozing rightward out of control_center
        MetaballBridge {
            id: bluetoothMetaball
            x: mainCapsule.x + mainCapsule.width
            y: mainCapsule.y - 16
            width: Math.max(1, Math.min(root.width - x, root.connectivityDetailWidth + root.connectivityDetailGap + 36))
            height: root.connectivityDetailHeight + 32
            z: 2
            edge: 1
            gap: root.connectivityDetailGap
            open: root.bluetoothConnectivityDetailOpen
            targetWidth: root.connectivityDetailWidth
            targetHeight: root.connectivityDetailHeight
            targetCenter: height * 0.5
            anchorPos: height * 0.5
            anchorHalfWidth: 42
            cardRadius: 28
            fillColor: Qt.rgba(
                mainCapsule.themePanelBg.r,
                mainCapsule.themePanelBg.g,
                mainCapsule.themePanelBg.b,
                Math.max(mainCapsule.themePanelBg.a, 0.72)
            )
            borderColor: mainCapsule.themeBorder
            accentColor: mainCapsule.themeAccent
            visible: root.bluetoothConnectivityDetailMounted || isVisible
        }

        FloatingPopupShell {
            id: bluetoothConnectivityDetailShell

            open: root.bluetoothConnectivityDetailOpen
            mounted: root.bluetoothConnectivityDetailMounted
            width: root.connectivityDetailWidth
            height: root.connectivityDetailHeight
            shownX: Math.min(root.width - width - 16, mainCapsule.x + mainCapsule.width + root.connectivityDetailGap)
            hiddenX: shownX
            shownY: mainCapsule.y
            hiddenY: mainCapsule.y
            scaleOriginX: 0
            scaleOriginY: height * 0.5
            openOvershoot: 0.25
            z: 3

            sourceComponent: Component {
                ConnectivityDetailPanel {
                    provider: controlCenterLoader.item
                    panelKind: "bluetooth"
                    externalSurface: true
                    iconFontFamily: root.iconFontFamily
                    textFontFamily: root.textFontFamily
                    heroFontFamily: root.heroFontFamily
                    presentationProgress: bluetoothMetaball.contentOpacity
                }
            }
        }

        Connections {
            target: root

            function onCalendarOpenChanged() {
                if (root.calendarOpen) {
                    autoHideTimer.interval = 10000;
                    autoHideTimer.restart();
                }
            }
        }

        // Liquid Mercury bridge for Calendar panel oozing straight down out of mainCapsule
        MetaballBridge {
            id: calendarMetaball
            x: Math.round((root.width - root.calendarPanelWidth) / 2) - 36
            y: mainCapsule.y + mainCapsule.height
            width: root.calendarPanelWidth + 72
            height: Math.max(1, root.height - y)
            z: 2
            edge: 0
            gap: 10
            open: root.calendarOpen
            targetWidth: root.calendarPanelWidth
            targetHeight: root.calendarPanelHeight
            targetCenter: width * 0.5
            anchorPos: width * 0.5
            anchorHalfWidth: 46
            cardRadius: 28
            fillColor: Qt.rgba(
                mainCapsule.themePanelBg.r,
                mainCapsule.themePanelBg.g,
                mainCapsule.themePanelBg.b,
                Math.max(mainCapsule.themePanelBg.a, 0.72)
            )
            borderColor: mainCapsule.themeBorder
            accentColor: mainCapsule.themeAccent
            visible: root.calendarMounted || isVisible
        }

        FloatingPopupShell {
            id: calendarShell

            open: root.calendarOpen
            mounted: root.calendarMounted
            width: root.calendarPanelWidth
            height: root.calendarPanelHeight
            shownX: Math.round((root.width - width) / 2)
            hiddenX: shownX
            shownY: mainCapsule.y + mainCapsule.height + 10
            hiddenY: shownY
            scaleOriginX: width / 2
            scaleOriginY: 0
            openOvershoot: 0.25
            z: 3

            onContentLoaded: {
                if (item) {
                    item.userInteracted.connect(function() {
                        autoHideTimer.interval = 10000;
                        autoHideTimer.restart();
                    });
                }
            }

            sourceComponent: Component {
                CalendarLayer {
                    externalSurface: true
                    textFontFamily: root.textFontFamily
                    heroFontFamily: root.heroFontFamily
                    iconFontFamily: root.iconFontFamily
                    presentationProgress: calendarMetaball.contentOpacity
                }
            }
        }

        FloatingPopupShell {
            id: aiPromptShell

            open: root.aiPromptOpen
            mounted: root.aiPromptMounted
            width: 420
            height: 340
            shownX: Math.round((root.width - width) / 2)
            hiddenX: shownX
            shownY: mainCapsule.y + mainCapsule.height + 10
            hiddenY: mainCapsule.y + mainCapsule.height - 12
            scaleOriginX: width / 2
            scaleOriginY: 0
            openOvershoot: 0.45
            z: 3

            onContentLoaded: {
                if (item && root.pendingAiPromptText.length > 0) {
                    const prompt = root.pendingAiPromptText;
                    root.pendingAiPromptText = "";
                    item.initialPrompt = prompt;
                    item.consumeInitialPrompt();
                }
            }

            sourceComponent: Component {
                AiPromptLayer {
                    textFontFamily: root.textFontFamily
                    ollamaEndpoint: UserConfig.ollamaEndpoint
                    ollamaModel: UserConfig.ollamaModel
                    ollamaApiKey: UserConfig.ollamaApiKey
                    onCloseRequested: root.setAiPromptVisible(false)
                }
            }
        }

        // Liquid Mercury bridge for App Launcher oozing straight down out of mainCapsule
        MetaballBridge {
            id: appLauncherMetaball
            x: Math.round((root.width - 540) / 2) - 36
            y: mainCapsule.y + mainCapsule.height
            width: 540 + 72
            height: Math.max(1, root.height - y)
            z: 3
            edge: 0
            gap: 10
            open: root.appLauncherOpen
            targetWidth: 540
            targetHeight: 430
            targetCenter: width * 0.5
            anchorPos: width * 0.5
            anchorHalfWidth: 58
            cardRadius: 28
            openStiffness: 220
            openDamping: 18
            closeStiffness: 340
            closeDamping: 27
            fillColor: Qt.rgba(
                mainCapsule.themePanelBg.r,
                mainCapsule.themePanelBg.g,
                mainCapsule.themePanelBg.b,
                Math.max(mainCapsule.themePanelBg.a, 0.72)
            )
            borderColor: mainCapsule.themeBorder
            accentColor: mainCapsule.themeAccent
            visible: root.appLauncherMounted || isVisible
        }

        FloatingPopupShell {
            id: appLauncherShell

            open: root.appLauncherOpen
            mounted: root.appLauncherMounted
            width: 540
            height: 430
            shownX: Math.round((root.width - width) / 2)
            hiddenX: shownX
            shownY: mainCapsule.y + mainCapsule.height + 10
            hiddenY: shownY
            scaleOriginX: width / 2
            scaleOriginY: 0
            minScaleX: 0.96
            openOvershoot: 0.16
            z: 4

            sourceComponent: Component {
                AppLauncherLayer {
                    externalSurface: true
                    presentationProgress: appLauncherMetaball.contentOpacity
                    textFontFamily: root.textFontFamily
                    iconFontFamily: root.iconFontFamily
                    heroFontFamily: root.heroFontFamily
                    wallpaperPath: UserConfig.wallpaperPath
                    runningWindows: globalHyprlandData ? globalHyprlandData.windowList : []
                    onCloseRequested: root.setAppLauncherVisible(false)
                    onAiHandoffRequested: function(promptText) {
                        root.setAiPromptVisible(true, promptText);
                    }
                    onIslandActionRequested: function(actionId) {
                        root.setAppLauncherVisible(false);
                        switch (actionId) {
                        case "__control_center__":
                            if (islandContainer) islandContainer.showControlCenter();
                            break;
                        case "__clipboard__":
                            root.toggleClipboard();
                            break;
                        case "__volume_mixer__":
                            root.toggleVolumeMixer();
                            break;
                        case "__todo__":
                            if (root.shellRootController && root.shellRootController.toggleTodo)
                                root.shellRootController.toggleTodo();
                            break;
                        case "__pomodoro__":
                            if (pomodoroLoader.item) pomodoroLoader.item.toggle();
                            break;
                        case "__overview__":
                            root.openOverviewEverywhere();
                            break;
                        case "__ai_prompt__":
                            root.setAiPromptVisible(true);
                            break;
                        default:
                            break;
                        }
                    }
                }
            }
        }

        Connections {
            function onAnyActiveUiHoveredChanged() {
                if (root.anyActiveUiHovered) {
                    autoHideTimer.stop();
                } else {
                    const state = islandContainer.islandState;
                    if (root.anyPopupOpen || state === "expanded" || state === "long_capsule" || state === "notification" || state === "split") {
                        autoHideTimer.interval = state === "notification" ? islandContainer.notificationAutoHideInterval : 10000;
                        autoHideTimer.restart();
                    }
                }
            }

            target: root
        }

        Behavior on osdProgress {
            enabled: islandContainer.osdProgressAnimationEnabled

            SmoothedAnimation {
                velocity: 1.2
                duration: 180
                easing.type: Easing.InOutQuad
            }

        }

        Behavior on swipeTransitionProgress {
            NumberAnimation {
                duration: capsuleMouseArea.sideSwipeInteractive ? 0 : islandContainer.swipeAnimationDuration
                easing.type: Easing.OutCubic
            }

        }

    }

    mask: Region {
        Region {
            item: mainCapsule.visible ? mainCapsule : null
        }

        Region {
            intersection: Intersection.Combine
            x: Math.floor(inputPromptPill.x)
            y: Math.floor(inputPromptPill.y)
            width: inputPromptPill.shown ? Math.ceil(inputPromptPill.implicitWidth) : 0
            height: inputPromptPill.shown ? Math.ceil(inputPromptPill.implicitHeight) : 0
        }

        // Fullscreen input mask when a popup is open to capture clicks outside
        Region {
            intersection: Intersection.Combine
            x: 0
            y: 0
            width: root.anyPopupOpen ? root.width : 0
            height: root.anyPopupOpen ? root.height : 0
        }

        // Keep pointer delivery stable while a side swipe is active, even over empty workspace space.
        Region {
            intersection: Intersection.Combine
            x: 0
            y: capsuleMouseArea.sideSwipeInteractive ? Math.max(0, Math.floor(mainCapsule.y - capsuleMouseArea.sideSwipeVerticalTolerance)) : 0
            width: capsuleMouseArea.sideSwipeInteractive ? root.width : 0
            height: capsuleMouseArea.sideSwipeInteractive ? Math.ceil(mainCapsule.height + capsuleMouseArea.sideSwipeVerticalTolerance * 2) : 0
        }

        Region {
            intersection: Intersection.Combine
            x: Math.floor(wifiConnectivityDetailShell.x)
            y: Math.floor(wifiConnectivityDetailShell.y)
            width: wifiConnectivityDetailShell.visible ? Math.ceil(wifiConnectivityDetailShell.width) : 0
            height: wifiConnectivityDetailShell.visible ? Math.ceil(wifiConnectivityDetailShell.height) : 0
        }

        Region {
            intersection: Intersection.Combine
            x: Math.floor(bluetoothConnectivityDetailShell.x)
            y: Math.floor(bluetoothConnectivityDetailShell.y)
            width: bluetoothConnectivityDetailShell.visible ? Math.ceil(bluetoothConnectivityDetailShell.width) : 0
            height: bluetoothConnectivityDetailShell.visible ? Math.ceil(bluetoothConnectivityDetailShell.height) : 0
        }

        Region {
            intersection: Intersection.Combine
            x: Math.floor(calendarShell.x)
            y: Math.floor(calendarShell.y)
            width: calendarShell.visible ? Math.ceil(calendarShell.width) : 0
            height: calendarShell.visible ? Math.ceil(calendarShell.height) : 0
        }

        Region {
            intersection: Intersection.Combine
            x: Math.floor(aiPromptShell.x)
            y: Math.floor(aiPromptShell.y)
            width: aiPromptShell.visible ? Math.ceil(aiPromptShell.width) : 0
            height: aiPromptShell.visible ? Math.ceil(aiPromptShell.height) : 0
        }

        Region {
            intersection: Intersection.Combine
            x: Math.floor(appLauncherShell.x)
            y: Math.floor(appLauncherShell.y)
            width: appLauncherShell.visible ? Math.ceil(appLauncherShell.width) : 0
            height: appLauncherShell.visible ? Math.ceil(appLauncherShell.height) : 0
        }

    }

    DropArea {
        id: islandDropArea
        anchors.fill: parent
        
        onEntered: (drag) => {
            if (drag.hasUrls || drag.hasText) {
                islandContainer.showDropzone();
                drag.accept();
            }
        }
        
        onDropped: (drag) => {
            if (drag.hasUrls) {
                let urls = drag.urls;
                let arr = UserConfig.dropzoneItems.slice();
                for (let i = 0; i < urls.length; i++) {
                    arr.push(String(urls[i]));
                }
                UserConfig.dropzoneItems = arr;
                drag.accept();
            } else if (drag.hasText) {
                let arr = UserConfig.dropzoneItems.slice();
                arr.push(String(drag.text));
                UserConfig.dropzoneItems = arr;
                drag.accept();
            }
            
            // Auto close after 5 seconds
            dropzoneAutoCloseTimer.restart();
        }
    }

    Timer {
        id: dropzoneAutoCloseTimer
        interval: 5000
        repeat: false
        onTriggered: {
            if (islandContainer.islandState === "dropzone") {
                islandContainer.smartRestoreState();
            }
        }
    }
}
