import QtQuick
import IslandBackend
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import "qml/core"
import "qml/island"
import "qml/controlcenter"
import "qml/productivity"
import "qml/workspace"
import "qml/extras"


Scope {
    id: shellRoot


    function toggleTodo() {
        // Close control center on all windows first
        shellRoot.forEachWindow((w) => { if (w && w.closeControlCenter) w.closeControlCenter(); });
        todoVariants.instances.forEach((w) => { if (w) w.toggle(); });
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

    function openLauncherOnFocused() {
        const windows = panelVariants.instances ? panelVariants.instances : [];
        let target = null;
        for (let index = 0; index < windows.length; index++) {
            const window = windows[index];
            if (window && window.monitorFocused) {
                target = window;
                break;
            }
            if (!target && window)
                target = window;
        }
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
        target: "tide"
        function toggleApplicationLauncher() {
            shellRoot.toggleLauncher();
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
}
