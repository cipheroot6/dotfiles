import QtQuick
import QtQuick.Controls
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Widgets
import IslandBackend
import "../core"

Item {
    id: launcherLayer

    signal closeRequested()
    signal aiHandoffRequested(string promptText)
    signal islandActionRequested(string actionId)

    property string textFontFamily: UserConfig.textFontFamily
    property string iconFontFamily: UserConfig.iconFontFamily
    property string heroFontFamily: UserConfig.heroFontFamily
    property string wallpaperPath: UserConfig.wallpaperPath
    property var runningWindows: []

    property color accentColor: "#ffffff"
    Behavior on accentColor {
        ColorAnimation { duration: 450; easing.type: Easing.OutCubic }
    }

    property string searchQuery: ""
    property bool gridMode: false
    property var recentIds: []
    property var frecencyCounts: ({})
    property int currentIndex: 0
    property string launchingId: ""
    property var pendingLaunchAction: null
    property string toastText: ""

    // Plain JS lookup array so ListModel only ever stores primitive types
    property var entryLookup: []
    // Sub-actions drill-down state
    property var activeSubActionEntry: null
    property string activeSubActionAppName: ""
    property var activeSubActionList: []

    readonly property string stateDirPath: {
        const xdg = Quickshell.env("XDG_STATE_HOME");
        if (xdg && xdg.length > 0)
            return xdg + "/dynamic_island";
        const home = Quickshell.env("HOME");
        return (home ? home : "") + "/.local/state/dynamic_island";
    }
    readonly property string frecencyFilePath: stateDirPath + "/launcher_frecency.json"

    readonly property var builtInCommands: [
        { id: "cmd:control_center", name: "Control Center", subtitle: "Open Dynamic Island Control Center", icon: "preferences-system", action: "__control_center__", kind: "Island", keywords: "settings wifi bluetooth volume brightness" },
        { id: "cmd:clipboard", name: "Clipboard History", subtitle: "View recent copied items", icon: "edit-paste", action: "__clipboard__", kind: "Island", keywords: "copy paste history" },
        { id: "cmd:volume_mixer", name: "Volume Mixer", subtitle: "Per-application audio levels", icon: "audio-volume-high", action: "__volume_mixer__", kind: "Island", keywords: "audio sound pulseaudio pipewire" },
        { id: "cmd:todo", name: "Todo List", subtitle: "Toggle markdown todo popup", icon: "view-list-symbolic", action: "__todo__", kind: "Island", keywords: "tasks checklist notes" },
        { id: "cmd:pomodoro", name: "Pomodoro Timer", subtitle: "Focus & break timer", icon: "alarm-symbolic", action: "__pomodoro__", kind: "Island", keywords: "focus timer break" },
        { id: "cmd:overview", name: "Workspace Overview", subtitle: "Show all Hyprland workspaces & windows", icon: "preferences-desktop-workspaces", action: "__overview__", kind: "Island", keywords: "workspaces windows expose" },
        { id: "cmd:ai", name: "AI Assistant", subtitle: "Open Dynamic Island AI chat", icon: "system-search", action: "__ai_prompt__", kind: "Island", keywords: "ollama llm chat ai" },
        { id: "cmd:settings", name: "Dynamic Island Settings", subtitle: "Open configuration app", icon: "preferences-desktop", exec: "/home/cipheroot/.config/quickshell/dynamic_island/open-settings.sh", kind: "System", keywords: "config preferences theme" },
        { id: "cmd:lock", name: "Lock Screen", subtitle: "Lock session with hyprlock", icon: "system-lock-screen", exec: "hyprlock", kind: "Power", keywords: "lock screen security" },
        { id: "cmd:suspend", name: "Suspend", subtitle: "Put system to sleep", icon: "system-suspend", exec: "systemctl suspend", kind: "Power", keywords: "sleep suspend power" },
        { id: "cmd:reboot", name: "Reboot", subtitle: "Restart the computer", icon: "system-reboot", exec: "systemctl reboot", kind: "Power", keywords: "restart reboot power" },
        { id: "cmd:shutdown", name: "Shut Down", subtitle: "Power off the computer", icon: "system-shutdown", exec: "systemctl poweroff", kind: "Power", keywords: "shutdown poweroff halt" }
    ]

    anchors.fill: parent
    anchors.margins: 12

    onWallpaperPathChanged: extractWallpaperAccent()
    onRunningWindowsChanged: {
        if (visible)
            rebuildModel();
    }

    onVisibleChanged: {
        if (visible) {
            searchQuery = "";
            searchInput.text = "";
            activeSubActionEntry = null;
            activeSubActionList = [];
            currentIndex = 0;
            launchingId = "";
            pendingLaunchAction = null;
            toastText = "";
            loadFrecency();
            extractWallpaperAccent();
            rebuildModel();
            focusTimer.restart();
        }
    }

    function forceInputFocus() {
        focusTimer.restart();
    }

    Timer {
        id: focusTimer
        interval: 60
        repeat: false
        onTriggered: searchInput.forceActiveFocus()
    }

    Timer {
        id: launchExecuteTimer
        interval: 95
        repeat: false
        onTriggered: {
            const fn = launcherLayer.pendingLaunchAction;
            launcherLayer.pendingLaunchAction = null;
            launcherLayer.launchingId = "";
            launcherLayer.closeRequested();
            if (fn)
                fn();
        }
    }

    Timer {
        id: toastTimer
        interval: 900
        repeat: false
        onTriggered: launcherLayer.toastText = ""
    }

    TextEdit {
        id: clipboardHelper
        visible: false
    }

    function copyToClipboard(textValue) {
        clipboardHelper.text = String(textValue);
        clipboardHelper.selectAll();
        clipboardHelper.copy();
    }

    Canvas {
        id: accentCanvas
        width: 16
        height: 16
        visible: false
        property string loadedUrl: ""

        onImageLoaded: {
            const ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.drawImage(loadedUrl, 0, 0, width, height);
            const data = ctx.getImageData(0, 0, width, height).data;
            let bestR = 137, bestG = 180, bestB = 250;
            let bestScore = -1;

            for (let i = 0; i < data.length; i += 4) {
                const r = data[i] / 255;
                const g = data[i + 1] / 255;
                const b = data[i + 2] / 255;
                const max = Math.max(r, g, b);
                const min = Math.min(r, g, b);
                const d = max - min;
                const l = (max + min) / 2;
                const s = d === 0 ? 0 : d / (1 - Math.abs(2 * l - 1));
                if (l < 0.12 || l > 0.88)
                    continue;
                const score = s * (1 - Math.abs(l - 0.55));
                if (score > bestScore) {
                    bestScore = score;
                    bestR = data[i];
                    bestG = data[i + 1];
                    bestB = data[i + 2];
                }
            }

            if (bestScore > 0.15) {
                const c = Qt.rgba(bestR / 255, bestG / 255, bestB / 255, 1.0);
                if (c.hslLightness < 0.62)
                    launcherLayer.accentColor = Qt.hsla(c.hslHue, Math.min(0.85, Math.max(0.5, c.hslSaturation)), 0.68, 1.0);
                else
                    launcherLayer.accentColor = c;
            } else {
                launcherLayer.accentColor = "#ffffff";
            }
        }
    }

    function extractWallpaperAccent() {
        const p = String(wallpaperPath || "").trim();
        if (!p) {
            accentColor = "#ffffff";
            return;
        }
        const url = p.indexOf("file://") === 0 ? p : ("file://" + p);
        if (accentCanvas.loadedUrl !== url) {
            accentCanvas.loadedUrl = url;
            accentCanvas.loadImage(url);
        }
    }

    function loadFrecency() {
        if (frecencyReader.running)
            frecencyReader.running = false;
        frecencyReader.exec(["cat", frecencyFilePath]);
    }

    function saveFrecency() {
        const payload = JSON.stringify({
            recent: recentIds,
            counts: frecencyCounts
        }, null, 2);
        frecencyWriter.exec([
            "python3", "-c",
            "import os, sys; p = sys.argv[1]; os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'w').write(sys.argv[2])",
            frecencyFilePath,
            payload
        ]);
    }

    function recordLaunch(appId) {
        if (!appId)
            return;
        const nextRecent = recentIds.filter((id) => id !== appId);
        nextRecent.unshift(appId);
        if (nextRecent.length > 24)
            nextRecent.length = 24;
        recentIds = nextRecent;

        const nextCounts = Object.assign({}, frecencyCounts);
        nextCounts[appId] = (nextCounts[appId] || 0) + 1;
        frecencyCounts = nextCounts;
        saveFrecency();
    }

    function resolveIconSource(iconName) {
        if (!iconName)
            return "";
        return Quickshell.iconPath(iconName, true) || "";
    }

    function fallbackGlyphFor(kind, appId, appName) {
        switch (kind) {
        case "calc": return "";
        case "shell":
        case "shell_term": return "";
        case "ai": return "󰚩";
        case "web": return "󰖟";
        case "island_action":
            if (appId === "cmd:control_center") return "";
            if (appId === "cmd:clipboard") return "󰅍";
            if (appId === "cmd:volume_mixer") return "󰕾";
            if (appId === "cmd:todo") return "󰄬";
            if (appId === "cmd:pomodoro") return "󰔛";
            if (appId === "cmd:overview") return "󰖲";
            if (appId === "cmd:ai") return "󰚩";
            return "󰀻";
        case "exec_cmd":
            if (appId === "cmd:lock") return "";
            if (appId === "cmd:suspend") return "󰤄";
            if (appId === "cmd:reboot") return "󰜉";
            if (appId === "cmd:shutdown") return "⏻";
            if (appId === "cmd:settings") return "";
            return "";
        default:
            return appName && appName.length > 0 ? appName.charAt(0).toUpperCase() : "󰀻";
        }
    }

    function findRunningWindowForEntry(entry) {
        if (!entry || !runningWindows || runningWindows.length === 0)
            return null;
        const startup = String(entry.startupClass || "").toLowerCase();
        const entryId = String(entry.id || "").toLowerCase().replace(/\.desktop$/, "");
        const entryName = String(entry.name || "").toLowerCase();

        for (let i = 0; i < runningWindows.length; ++i) {
            const win = runningWindows[i];
            if (!win)
                continue;
            const cls = String(win.class || "").toLowerCase();
            const initCls = String(win.initialClass || "").toLowerCase();
            if ((startup && (cls === startup || initCls === startup)) ||
                (entryId && (cls === entryId || initCls === entryId)) ||
                (entryName && (cls === entryName || initCls === entryName))) {
                return win;
            }
        }
        return null;
    }

    function evaluateMath(expr) {
        const src = expr.trim();
        if (!src)
            return null;

        let pos = 0;
        function skipWs() {
            while (pos < src.length && /\s/.test(src[pos]))
                pos++;
        }
        function parseExpr() {
            let val = parseTerm();
            while (true) {
                skipWs();
                if (pos < src.length && src[pos] === "+") {
                    pos++;
                    val += parseTerm();
                } else if (pos < src.length && src[pos] === "-") {
                    pos++;
                    val -= parseTerm();
                } else {
                    break;
                }
            }
            return val;
        }
        function parseTerm() {
            let val = parsePower();
            while (true) {
                skipWs();
                if (pos < src.length && src[pos] === "*") {
                    if (pos + 1 < src.length && src[pos + 1] === "*")
                        break;
                    pos++;
                    val *= parsePower();
                } else if (pos < src.length && src[pos] === "/") {
                    pos++;
                    const d = parsePower();
                    val = d === 0 ? NaN : (val / d);
                } else if (pos < src.length && src[pos] === "%") {
                    pos++;
                    val %= parsePower();
                } else {
                    break;
                }
            }
            return val;
        }
        function parsePower() {
            let base = parseUnary();
            skipWs();
            if (pos < src.length && src[pos] === "^") {
                pos++;
                return Math.pow(base, parsePower());
            }
            if (pos + 1 < src.length && src[pos] === "*" && src[pos + 1] === "*") {
                pos += 2;
                return Math.pow(base, parsePower());
            }
            return base;
        }
        function parseUnary() {
            skipWs();
            if (pos < src.length && src[pos] === "+") {
                pos++;
                return parseUnary();
            }
            if (pos < src.length && src[pos] === "-") {
                pos++;
                return -parseUnary();
            }
            return parsePrimary();
        }
        function parsePrimary() {
            skipWs();
            if (pos >= src.length)
                return NaN;
            if (src[pos] === "(") {
                pos++;
                const v = parseExpr();
                skipWs();
                if (pos < src.length && src[pos] === ")")
                    pos++;
                else
                    return NaN;
                return v;
            }
            const numMatch = src.slice(pos).match(/^(\d+(\.\d*)?|\.\d+)/);
            if (numMatch) {
                pos += numMatch[0].length;
                return parseFloat(numMatch[0]);
            }
            const idMatch = src.slice(pos).match(/^[a-zA-Z_][a-zA-Z0-9_]*/);
            if (idMatch) {
                const name = idMatch[0].toLowerCase();
                pos += idMatch[0].length;
                if (name === "pi") return Math.PI;
                if (name === "e") return Math.E;
                skipWs();
                if (pos < src.length && src[pos] === "(") {
                    pos++;
                    const arg1 = parseExpr();
                    let arg2 = NaN;
                    skipWs();
                    if (pos < src.length && src[pos] === ",") {
                        pos++;
                        arg2 = parseExpr();
                    }
                    skipWs();
                    if (pos < src.length && src[pos] === ")")
                        pos++;
                    else
                        return NaN;
                    switch (name) {
                    case "sqrt": return Math.sqrt(arg1);
                    case "sin": return Math.sin(arg1);
                    case "cos": return Math.cos(arg1);
                    case "tan": return Math.tan(arg1);
                    case "abs": return Math.abs(arg1);
                    case "round": return Math.round(arg1);
                    case "floor": return Math.floor(arg1);
                    case "ceil": return Math.ceil(arg1);
                    case "log": return Math.log(arg1);
                    case "pow": return Math.pow(arg1, arg2);
                    case "min": return Math.min(arg1, arg2);
                    case "max": return Math.max(arg1, arg2);
                    default: return NaN;
                    }
                }
                return NaN;
            }
            return NaN;
        }

        const val = parseExpr();
        skipWs();
        if (pos !== src.length || typeof val !== "number" || !isFinite(val))
            return null;
        return Number.isInteger(val) ? String(val) : String(Math.round(val * 1000000) / 1000000);
    }

    function scoreText(name, subtitle, keywords, categories, id, queryLower) {
        if (queryLower.length === 0)
            return 1;
        if (name === queryLower)
            return 1000;
        if (name.indexOf(queryLower) === 0)
            return 800 - name.length;

        const words = name.split(/[\s\-_]+/);
        for (let i = 0; i < words.length; ++i) {
            if (words[i].indexOf(queryLower) === 0)
                return 650 - name.length;
        }

        if (name.indexOf(queryLower) !== -1)
            return 500 - name.indexOf(queryLower);
        if (subtitle.indexOf(queryLower) !== -1)
            return 350;
        if (keywords.indexOf(queryLower) !== -1)
            return 280;
        if (categories.indexOf(queryLower) !== -1)
            return 220;
        if (id.indexOf(queryLower) !== -1)
            return 140;

        let qi = 0;
        for (let ni = 0; ni < name.length && qi < queryLower.length; ++ni) {
            if (name[ni] === queryLower[qi])
                qi++;
        }
        if (qi === queryLower.length)
            return 100;
        return 0;
    }

    function rebuildModel() {
        filteredModel.clear();
        const nextEntries = [];

        if (activeSubActionEntry) {
            for (let i = 0; i < activeSubActionList.length; ++i) {
                const act = activeSubActionList[i];
                const idx = nextEntries.length;
                nextEntries.push(act);
                filteredModel.append({
                    kind: "subaction",
                    entryIdx: idx,
                    appId: "sub:" + i,
                    appName: String(act.name || "Action"),
                    subtitle: activeSubActionAppName + " action",
                    iconSource: resolveIconSource(activeSubActionEntry.icon),
                    runningAddr: "",
                    runningWs: "",
                    hasActions: false,
                    badgeText: "Action",
                    payload: ""
                });
            }
            entryLookup = nextEntries;
            currentIndex = filteredModel.count > 0 ? 0 : -1;
            appList.currentIndex = currentIndex;
            return;
        }

        const rawQuery = searchQuery.trim();

        if (rawQuery.indexOf("=") === 0) {
            const expr = rawQuery.slice(1).trim();
            const res = evaluateMath(expr);
            entryLookup = [];
            filteredModel.append({
                kind: "calc",
                entryIdx: -1,
                appId: "calc:result",
                appName: res !== null ? ("= " + res) : (expr.length === 0 ? "Type a math expression..." : "Invalid expression"),
                subtitle: res !== null ? ("Copy " + res + " to clipboard") : "Supports + - * / ^ sqrt() sin() cos() pi",
                iconSource: resolveIconSource("accessories-calculator"),
                runningAddr: "",
                runningWs: "",
                hasActions: false,
                badgeText: res !== null ? "Copy ↵" : "Calc",
                payload: res !== null ? res : ""
            });
            currentIndex = 0;
            appList.currentIndex = 0;
            return;
        }

        if (rawQuery.indexOf(">") === 0) {
            const cmd = rawQuery.slice(1).trim();
            const displayCmd = cmd.length > 0 ? cmd : "Enter shell command...";
            entryLookup = [];
            filteredModel.append({
                kind: "shell_term",
                entryIdx: -1,
                appId: "shell:term",
                appName: "Run in Ghostty: " + displayCmd,
                subtitle: "Open interactive terminal",
                iconSource: resolveIconSource("com.mitchellh.ghostty"),
                runningAddr: "",
                runningWs: "",
                hasActions: false,
                badgeText: "Ghostty ↵",
                payload: cmd
            });
            filteredModel.append({
                kind: "shell",
                entryIdx: -1,
                appId: "shell:bg",
                appName: "Run in Background: " + displayCmd,
                subtitle: "Execute silently without terminal",
                iconSource: resolveIconSource("utilities-terminal"),
                runningAddr: "",
                runningWs: "",
                hasActions: false,
                badgeText: "BG",
                payload: cmd
            });
            currentIndex = 0;
            appList.currentIndex = 0;
            return;
        }

        if (rawQuery.indexOf("?") === 0) {
            const q = rawQuery.slice(1).trim();
            entryLookup = [];
            filteredModel.append({
                kind: "ai",
                entryIdx: -1,
                appId: "ai:handoff",
                appName: q.length > 0 ? ("Ask AI: \"" + q + "\"") : "Open Dynamic Island AI Chat",
                subtitle: "Hand off prompt to AI Assistant",
                iconSource: resolveIconSource("system-search"),
                runningAddr: "",
                runningWs: "",
                hasActions: false,
                badgeText: "AI ↵",
                payload: q
            });
            if (q.length > 0) {
                filteredModel.append({
                    kind: "web",
                    entryIdx: -1,
                    appId: "web:search",
                    appName: "Search Web: \"" + q + "\"",
                    subtitle: "Open DuckDuckGo search in browser",
                    iconSource: resolveIconSource("firefox"),
                    runningAddr: "",
                    runningWs: "",
                    hasActions: false,
                    badgeText: "Web",
                    payload: q
                });
            }
            currentIndex = 0;
            appList.currentIndex = 0;
            return;
        }

        const queryLower = rawQuery.toLowerCase();
        const recentSet = {};
        for (let i = 0; i < recentIds.length; ++i)
            recentSet[recentIds[i]] = i;

        const results = [];

        const rawEntries = DesktopEntries.applications && DesktopEntries.applications.values
            ? DesktopEntries.applications.values
            : [];
        for (let i = 0; i < rawEntries.length; ++i) {
            const entry = rawEntries[i];
            if (!entry || entry.noDisplay)
                continue;
            const appId = String(entry.id || "");
            const name = String(entry.name || "");
            if (!name)
                continue;
            if (appId.toLowerCase().indexOf("brave") !== -1 || name.toLowerCase().indexOf("brave") !== -1)
                continue;

            const isRecent = recentSet[appId] !== undefined;
            const generic = String(entry.genericName || "");
            const comment = String(entry.comment || "");
            const subtitle = generic || comment;
            const keywords = entry.keywords ? Array.from(entry.keywords).join(" ").toLowerCase() : "";
            const categories = entry.categories ? Array.from(entry.categories).join(" ").toLowerCase() : "";

            const baseScore = scoreText(
                name.toLowerCase(),
                (generic + " " + comment).toLowerCase(),
                keywords,
                categories,
                appId.toLowerCase(),
                queryLower
            );
            if (baseScore <= 0)
                continue;

            const count = frecencyCounts[appId] || 0;
            const frecencyBoost = Math.min(180, count * 18) + (isRecent ? Math.max(0, 40 - recentSet[appId] * 3) : 0);
            const runWin = findRunningWindowForEntry(entry);
            const wsId = runWin && runWin.workspace ? String(runWin.workspace.id || "") : "";

            const idx = nextEntries.length;
            nextEntries.push(entry);

            results.push({
                kind: "app",
                entryIdx: idx,
                appId: appId,
                appName: name,
                subtitle: subtitle,
                iconSource: resolveIconSource(entry.icon),
                runningAddr: runWin ? String(runWin.address || "") : "",
                runningWs: wsId,
                hasActions: !!(entry.actions && entry.actions.length > 0),
                badgeText: runWin ? ("● WS " + wsId) : "",
                payload: "",
                recentOrder: isRecent ? recentSet[appId] : 9999,
                score: baseScore + (queryLower.length > 0 ? frecencyBoost : 0)
            });
        }

        if (queryLower.length > 0) {
            for (let i = 0; i < builtInCommands.length; ++i) {
                const cmd = builtInCommands[i];
                const baseScore = scoreText(
                    cmd.name.toLowerCase(),
                    cmd.subtitle.toLowerCase(),
                    cmd.keywords.toLowerCase(),
                    cmd.kind.toLowerCase(),
                    cmd.id.toLowerCase(),
                    queryLower
                );
                if (baseScore <= 0)
                    continue;

                results.push({
                    kind: cmd.action ? "island_action" : "exec_cmd",
                    entryIdx: -1,
                    appId: cmd.id,
                    appName: cmd.name,
                    subtitle: cmd.subtitle,
                    iconSource: resolveIconSource(cmd.icon),
                    runningAddr: "",
                    runningWs: "",
                    hasActions: false,
                    badgeText: cmd.kind,
                    payload: cmd.action ? cmd.action : cmd.exec,
                    recentOrder: 9999,
                    score: baseScore - 20
                });
            }
        }

        results.sort((a, b) => {
            if (queryLower.length > 0) {
                if (b.score !== a.score)
                    return b.score - a.score;
            } else {
                const aRunning = a.runningAddr.length > 0;
                const bRunning = b.runningAddr.length > 0;
                if (aRunning !== bRunning)
                    return aRunning ? -1 : 1;
                if (a.recentOrder !== b.recentOrder)
                    return a.recentOrder - b.recentOrder;
            }
            return a.appName.localeCompare(b.appName);
        });

        entryLookup = nextEntries;
        for (let i = 0; i < results.length; ++i)
            filteredModel.append(results[i]);

        if (filteredModel.count > 0) {
            currentIndex = 0;
            appList.currentIndex = 0;
            appGrid.currentIndex = 0;
            appList.positionViewAtBeginning();
            appGrid.positionViewAtBeginning();
        } else {
            currentIndex = -1;
        }
    }

    function executeItem(item, forceNewInstance) {
        if (!item || launchingId.length > 0)
            return;

        if (item.kind === "calc") {
            if (item.payload) {
                copyToClipboard(item.payload);
                toastText = "Copied " + item.payload;
                toastTimer.restart();
                launchingId = item.appId;
                pendingLaunchAction = null;
                launchExecuteTimer.restart();
            }
            return;
        }

        if (item.kind === "ai") {
            const prompt = item.payload;
            closeRequested();
            aiHandoffRequested(prompt);
            return;
        }

        if (item.kind === "web") {
            const q = encodeURIComponent(item.payload);
            launchingId = item.appId;
            pendingLaunchAction = () => {
                Quickshell.execDetached(["xdg-open", "https://duckduckgo.com/?q=" + q]);
            };
            launchExecuteTimer.restart();
            return;
        }

        if (item.kind === "shell") {
            if (!item.payload)
                return;
            launchingId = item.appId;
            const cmd = item.payload;
            pendingLaunchAction = () => {
                Quickshell.execDetached(["sh", "-c", cmd]);
            };
            launchExecuteTimer.restart();
            return;
        }

        if (item.kind === "shell_term") {
            if (!item.payload)
                return;
            launchingId = item.appId;
            const cmd = item.payload;
            pendingLaunchAction = () => {
                Quickshell.execDetached(["ghostty", "-e", "sh", "-c", cmd + "; echo ''; read -p 'Press Enter to close...' _"]);
            };
            launchExecuteTimer.restart();
            return;
        }

        if (item.kind === "island_action") {
            islandActionRequested(item.payload);
            return;
        }

        if (item.kind === "exec_cmd") {
            launchingId = item.appId;
            const cmd = item.payload;
            pendingLaunchAction = () => {
                Quickshell.execDetached(["sh", "-c", cmd]);
            };
            launchExecuteTimer.restart();
            return;
        }

        if (item.kind === "subaction") {
            const act = (item.entryIdx >= 0 && item.entryIdx < entryLookup.length) ? entryLookup[item.entryIdx] : null;
            if (!act)
                return;
            launchingId = item.appId;
            pendingLaunchAction = () => act.execute();
            launchExecuteTimer.restart();
            return;
        }

        if (item.kind === "app") {
            const entry = (item.entryIdx >= 0 && item.entryIdx < entryLookup.length) ? entryLookup[item.entryIdx] : null;
            if (!entry)
                return;
            launchingId = item.appId;
            const addr = item.runningAddr;
            const appId = item.appId;

            if (addr && !forceNewInstance) {
                const safeAddr = String(addr).replace(/[^0-9a-fA-FxX]/g, "");
                pendingLaunchAction = () => {
                    recordLaunch(appId);
                    Quickshell.execDetached([
                        "sh", "-c",
                        "sleep 0.06 && hyprctl dispatch 'hl.dsp.focus({ window = \"address:" + safeAddr + "\" })'"
                    ]);
                };
            } else {
                pendingLaunchAction = () => {
                    recordLaunch(appId);
                    entry.execute();
                };
            }
            launchExecuteTimer.restart();
        }
    }

    function openSubActionsForCurrent() {
        if (currentIndex < 0 || currentIndex >= filteredModel.count)
            return false;
        const item = filteredModel.get(currentIndex);
        if (!item || item.kind !== "app" || !item.hasActions)
            return false;
        const entry = (item.entryIdx >= 0 && item.entryIdx < entryLookup.length) ? entryLookup[item.entryIdx] : null;
        if (!entry)
            return false;
        activeSubActionEntry = entry;
        activeSubActionAppName = item.appName;
        activeSubActionList = Array.from(entry.actions || []);
        rebuildModel();
        return true;
    }

    function exitSubActions() {
        if (!activeSubActionEntry)
            return false;
        activeSubActionEntry = null;
        activeSubActionAppName = "";
        activeSubActionList = [];
        rebuildModel();
        return true;
    }

    function moveSelection(delta) {
        if (filteredModel.count <= 0)
            return;
        let next = currentIndex + delta;
        if (next < 0)
            next = filteredModel.count - 1;
        else if (next >= filteredModel.count)
            next = 0;
        currentIndex = next;
        appList.currentIndex = next;
        appGrid.currentIndex = next;
        if (isGridViewActive)
            appGrid.positionViewAtIndex(next, GridView.Contain);
        else
            appList.positionViewAtIndex(next, ListView.Contain);
    }

    function launchSelected(forceNew) {
        if (currentIndex < 0 || currentIndex >= filteredModel.count)
            return;
        const item = filteredModel.get(currentIndex);
        if (item)
            executeItem(item, !!forceNew);
    }

    readonly property bool isGridViewActive: gridMode && !activeSubActionEntry && searchQuery.trim().length === 0

    Connections {
        target: DesktopEntries
        function onApplicationsChanged() {
            launcherLayer.rebuildModel();
        }
    }

    Process {
        id: frecencyReader
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    const trimmed = text.trim();
                    if (trimmed) {
                        const parsed = JSON.parse(trimmed);
                        launcherLayer.recentIds = Array.isArray(parsed.recent) ? parsed.recent : [];
                        launcherLayer.frecencyCounts = (parsed.counts && typeof parsed.counts === "object") ? parsed.counts : {};
                    }
                } catch (e) {}
                launcherLayer.rebuildModel();
            }
        }
    }

    Process {
        id: frecencyWriter
    }

    ListModel {
        id: filteredModel
    }

    Rectangle {
        id: cardRoot
        anchors.fill: parent
        radius: 28
        color: "#c40d111a"
        border.width: 1.2
        border.color: "#3affffff"
        clip: true

        // Liquid glass vertical refraction sheen
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#24ffffff" }
                GradientStop { position: 0.38; color: "#08ffffff" }
                GradientStop { position: 1.0; color: "#10ffffff" }
            }
        }

        // Inner specular bezel ring
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: Math.max(parent.radius - 1, 0)
            color: "transparent"
            border.width: 1
            border.color: "#1effffff"
        }

        Rectangle {
            anchors.top: parent.top
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width * 0.88
            height: 118
            radius: 59
            opacity: searchInput.activeFocus ? 0.24 : 0.10
            gradient: Gradient {
                GradientStop { position: 0.0; color: launcherLayer.accentColor }
                GradientStop { position: 1.0; color: "transparent" }
            }

            Behavior on opacity {
                NumberAnimation { duration: 280; easing.type: Easing.OutCubic }
            }
        }

        Rectangle {
            anchors.top: parent.top
            anchors.topMargin: 1
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 28
            anchors.rightMargin: 28
            height: 1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "transparent" }
                GradientStop { position: 0.5; color: "#5cffffff" }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        Rectangle {
            id: searchBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 16
            height: 46
            radius: 16
            color: searchInput.activeFocus ? "#22ffffff" : "#16ffffff"
            border.width: 1.5
            border.color: searchInput.activeFocus ? Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.72) : "#1effffff"
            scale: searchInput.activeFocus ? 1.0 : 0.995

            Behavior on color { ColorAnimation { duration: 180; easing.type: Easing.OutCubic } }
            Behavior on border.color { ColorAnimation { duration: 200; easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

            Text {
                id: searchIcon
                anchors.left: parent.left
                anchors.leftMargin: 15
                anchors.verticalCenter: parent.verticalCenter
                text: launcherLayer.activeSubActionEntry ? "←" : ""
                font.family: launcherLayer.activeSubActionEntry ? launcherLayer.textFontFamily : launcherLayer.iconFontFamily
                font.pixelSize: 15
                color: searchInput.activeFocus ? launcherLayer.accentColor : "#a8acb5"
                scale: 1.0

                Behavior on color { ColorAnimation { duration: 180 } }

                SequentialAnimation {
                    id: iconPulseAnim
                    NumberAnimation { target: searchIcon; property: "scale"; to: 1.18; duration: 75; easing.type: Easing.OutCubic }
                    NumberAnimation { target: searchIcon; property: "scale"; to: 1.0; duration: 150; easing.type: Easing.OutBack }
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -6
                    enabled: !!launcherLayer.activeSubActionEntry
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: launcherLayer.exitSubActions()
                }
            }

            TextInput {
                id: searchInput
                anchors.left: searchIcon.right
                anchors.leftMargin: 11
                anchors.right: countBadge.left
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                color: "#f5f7ff"
                selectionColor: Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.35)
                selectedTextColor: "#ffffff"
                font.family: launcherLayer.textFontFamily
                font.pixelSize: 15
                font.weight: Font.Medium
                clip: true

                onTextChanged: {
                    if (launcherLayer.activeSubActionEntry)
                        launcherLayer.exitSubActions();
                    launcherLayer.searchQuery = text;
                    iconPulseAnim.restart();
                    launcherLayer.rebuildModel();
                }

                Keys.onPressed: (event) => {
                    const step = launcherLayer.isGridViewActive ? 4 : 1;
                    if (event.key === Qt.Key_Down || (event.key === Qt.Key_N && (event.modifiers & Qt.ControlModifier))) {
                        launcherLayer.moveSelection(step);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Up || (event.key === Qt.Key_P && (event.modifiers & Qt.ControlModifier))) {
                        launcherLayer.moveSelection(-step);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Right && launcherLayer.isGridViewActive) {
                        launcherLayer.moveSelection(1);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Left && launcherLayer.isGridViewActive) {
                        launcherLayer.moveSelection(-1);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Right && ((event.modifiers & Qt.ControlModifier) || searchInput.cursorPosition === searchInput.text.length)) {
                        if (launcherLayer.openSubActionsForCurrent())
                            event.accepted = true;
                    } else if (event.key === Qt.Key_Left && launcherLayer.activeSubActionEntry) {
                        launcherLayer.exitSubActions();
                        event.accepted = true;
                    } else if (event.key === Qt.Key_G && (event.modifiers & Qt.ControlModifier)) {
                        launcherLayer.gridMode = !launcherLayer.gridMode;
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        launcherLayer.launchSelected(!!(event.modifiers & Qt.ShiftModifier));
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Escape) {
                        if (launcherLayer.activeSubActionEntry) {
                            launcherLayer.exitSubActions();
                        } else if (searchInput.text.length > 0) {
                            searchInput.text = "";
                        } else {
                            launcherLayer.closeRequested();
                        }
                        event.accepted = true;
                    } else if ((event.modifiers & Qt.AltModifier) && event.key >= Qt.Key_1 && event.key <= Qt.Key_9) {
                        const targetIdx = event.key - Qt.Key_1;
                        if (targetIdx < filteredModel.count) {
                            const item = filteredModel.get(targetIdx);
                            if (item)
                                launcherLayer.executeItem(item, !!(event.modifiers & Qt.ShiftModifier));
                        }
                        event.accepted = true;
                    }
                }

                Text {
                    anchors.fill: parent
                    verticalAlignment: Text.AlignVCenter
                    text: launcherLayer.activeSubActionEntry
                        ? (launcherLayer.activeSubActionAppName + " · Actions")
                        : "Search apps, =calc, >cmd, ?ai..."
                    color: "#8e8e93"
                    font.family: launcherLayer.textFontFamily
                    font.pixelSize: 15
                    opacity: searchInput.text.length === 0 ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: 140 } }
                }
            }

            Rectangle {
                id: countBadge
                anchors.right: clearBtn.visible ? clearBtn.left : viewToggleBtn.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                height: 22
                width: countText.implicitWidth + 14
                radius: 11
                color: launcherLayer.toastText.length > 0
                    ? Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.28)
                    : "#16ffffff"

                Behavior on anchors.rightMargin { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

                Text {
                    id: countText
                    anchors.centerIn: parent
                    text: launcherLayer.toastText.length > 0
                        ? launcherLayer.toastText
                        : (filteredModel.count + (filteredModel.count === 1 ? " item" : " items"))
                    color: launcherLayer.toastText.length > 0 ? "#ffffff" : "#a8acb5"
                    font.family: launcherLayer.textFontFamily
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
            }

            Rectangle {
                id: clearBtn
                anchors.right: viewToggleBtn.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 24
                height: 24
                radius: 12
                visible: scale > 0.05
                scale: searchInput.text.length > 0 ? 1.0 : 0.0
                color: clearMouse.containsMouse ? "#33ffffff" : "#1cffffff"

                Behavior on scale { NumberAnimation { duration: 200; easing.type: Easing.OutBack } }
                Behavior on color { ColorAnimation { duration: 140 } }

                Text {
                    anchors.centerIn: parent
                    text: "✕"
                    color: "#f5f5f7"
                    font.pixelSize: 11
                    font.bold: true
                }

                MouseArea {
                    id: clearMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        searchInput.text = "";
                        searchInput.forceActiveFocus();
                    }
                }
            }

            Rectangle {
                id: viewToggleBtn
                anchors.right: parent.right
                anchors.rightMargin: 9
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                radius: 9
                color: launcherLayer.gridMode
                    ? Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.22)
                    : (viewToggleMouse.containsMouse ? "#1effffff" : "#12ffffff")
                border.width: 1
                border.color: launcherLayer.gridMode
                    ? Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.45)
                    : "#16ffffff"

                Behavior on color { ColorAnimation { duration: 150 } }

                Text {
                    anchors.centerIn: parent
                    text: launcherLayer.gridMode ? "☰" : "⊞"
                    color: launcherLayer.gridMode ? "#ffffff" : "#a8acb5"
                    font.pixelSize: 13
                }

                MouseArea {
                    id: viewToggleMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        launcherLayer.gridMode = !launcherLayer.gridMode;
                        searchInput.forceActiveFocus();
                    }
                }
            }
        }

        MouseArea {
            id: listScrollArea
            anchors.top: searchBar.bottom
            anchors.topMargin: 12
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: footerBar.top
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            anchors.bottomMargin: 6
            onWheel: (wheel) => {
                wheel.accepted = true;
                const step = wheel.angleDelta.y > 0 ? -48 : 48;
                const view = launcherLayer.isGridViewActive ? appGrid : appList;
                const maxY = Math.max(0, view.contentHeight - view.height);
                view.contentY = Math.max(0, Math.min(maxY, view.contentY + step));
            }

            ListView {
                id: appList
                anchors.fill: parent
                visible: !launcherLayer.isGridViewActive
                clip: true
                spacing: 4
                model: filteredModel
                boundsBehavior: Flickable.StopAtBounds
                highlightFollowsCurrentItem: true
                highlightMoveDuration: 200
                highlightMoveVelocity: -1

                highlight: Item {
                    width: appList.width
                    height: 54

                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 4
                        radius: 14
                        color: Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.16)
                        border.width: 1
                        border.color: Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.42)

                        Rectangle {
                            anchors.left: parent.left
                            anchors.leftMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            width: 3
                            height: 22
                            radius: 2
                            color: launcherLayer.accentColor
                        }
                    }
                }

                add: Transition {
                    NumberAnimation { properties: "opacity"; from: 0; to: 1; duration: 160; easing.type: Easing.OutCubic }
                    NumberAnimation { properties: "scale"; from: 0.96; to: 1; duration: 200; easing.type: Easing.OutCubic }
                }

                displaced: Transition {
                    NumberAnimation { properties: "y"; duration: 190; easing.type: Easing.OutCubic }
                }

                delegate: Item {
                    id: appRow

                    required property string kind
                    required property int entryIdx
                    required property string appId
                    required property string appName
                    required property string subtitle
                    required property string iconSource
                    required property string runningAddr
                    required property string runningWs
                    required property bool hasActions
                    required property string badgeText
                    required property string payload
                    required property int index

                    readonly property bool isCurrent: launcherLayer.currentIndex === index
                    readonly property bool isLaunching: launcherLayer.launchingId === appId

                    width: appList.width
                    height: 54
                    scale: isLaunching ? 0.96 : 1.0

                    Behavior on scale {
                        NumberAnimation { duration: 110; easing.type: Easing.OutCubic }
                    }

                    Rectangle {
                        id: iconWell
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 40
                        height: 40
                        radius: 11
                        color: appRow.isCurrent ? "#26ffffff" : "#14ffffff"
                        scale: appRow.isLaunching ? 1.12 : (appRow.isCurrent ? 1.06 : 1.0)

                        Behavior on color { ColorAnimation { duration: 150 } }
                        Behavior on scale { NumberAnimation { duration: 240; easing.type: Easing.OutBack } }

                        IconImage {
                            id: rowIconImg
                            anchors.centerIn: parent
                            width: 28
                            height: 28
                            source: appRow.iconSource
                            visible: appRow.iconSource.length > 0 && status === Image.Ready
                            asynchronous: true
                            mipmap: true
                        }

                        Text {
                            anchors.centerIn: parent
                            visible: !rowIconImg.visible
                            text: launcherLayer.fallbackGlyphFor(appRow.kind, appRow.appId, appRow.appName)
                            font.family: appRow.kind === "app" ? launcherLayer.textFontFamily : launcherLayer.iconFontFamily
                            font.pixelSize: appRow.kind === "app" ? 17 : 18
                            font.weight: Font.DemiBold
                            color: appRow.isCurrent ? "#ffffff" : launcherLayer.accentColor
                        }
                    }

                    Column {
                        anchors.left: iconWell.right
                        anchors.leftMargin: 12
                        anchors.right: rightBadges.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        Text {
                            width: parent.width
                            text: appRow.appName
                            color: appRow.isCurrent ? "#ffffff" : "#f5f5f7"
                            font.family: launcherLayer.textFontFamily
                            font.pixelSize: 14
                            font.weight: appRow.isCurrent ? Font.DemiBold : Font.Medium
                            elide: Text.ElideRight

                            Behavior on color { ColorAnimation { duration: 140 } }
                        }

                        Text {
                            width: parent.width
                            visible: appRow.subtitle.length > 0
                            text: appRow.subtitle
                            color: appRow.isCurrent ? "#c7c9cf" : "#9b9da4"
                            font.family: launcherLayer.textFontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight

                            Behavior on color { ColorAnimation { duration: 140 } }
                        }
                    }

                    Row {
                        id: rightBadges
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6

                        Rectangle {
                            visible: appRow.badgeText.length > 0
                            anchors.verticalCenter: parent.verticalCenter
                            height: 22
                            width: badgeLabel.implicitWidth + 14
                            radius: 11
                            color: appRow.runningAddr.length > 0 ? "#2cffffff" : "#1cffffff"
                            border.width: 1
                            border.color: appRow.runningAddr.length > 0 ? "#55ffffff" : "#22ffffff"

                            Text {
                                id: badgeLabel
                                anchors.centerIn: parent
                                text: appRow.badgeText
                                color: appRow.runningAddr.length > 0 ? "#f5f5f7" : "#f5f5f7"
                                font.family: launcherLayer.textFontFamily
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }
                        }

                        Rectangle {
                            visible: appRow.hasActions && appRow.isCurrent
                            anchors.verticalCenter: parent.verticalCenter
                            width: 24
                            height: 24
                            radius: 8
                            color: actionBtnMouse.containsMouse ? "#2effffff" : "#18ffffff"

                            Text {
                                anchors.centerIn: parent
                                text: "›"
                                color: "#f5f5f7"
                                font.pixelSize: 15
                                font.bold: true
                            }

                            MouseArea {
                                id: actionBtnMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: (mouse) => {
                                    mouse.accepted = true;
                                    launcherLayer.currentIndex = appRow.index;
                                    launcherLayer.openSubActionsForCurrent();
                                }
                            }
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            visible: appRow.isCurrent || appRow.index < 9
                            text: appRow.isCurrent ? "↵" : ("Alt+" + (appRow.index + 1))
                            color: appRow.isCurrent ? launcherLayer.accentColor : "#8e8e93"
                            font.family: launcherLayer.textFontFamily
                            font.pixelSize: 11
                            font.weight: Font.Medium
                        }
                    }

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        hoverEnabled: false

                        onClicked: (mouse) => {
                            launcherLayer.executeItem(appRow, !!(mouse.modifiers & Qt.ShiftModifier));
                        }
                    }
                }
            }

            GridView {
                id: appGrid
                anchors.fill: parent
                visible: launcherLayer.isGridViewActive
                clip: true
                cellWidth: Math.floor(width / 4)
                cellHeight: 96
                model: filteredModel
                boundsBehavior: Flickable.StopAtBounds
                highlightFollowsCurrentItem: true
                highlightMoveDuration: 200

                highlight: Item {
                    width: appGrid.cellWidth
                    height: appGrid.cellHeight

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: 16
                        color: Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.16)
                        border.width: 1
                        border.color: Qt.rgba(launcherLayer.accentColor.r, launcherLayer.accentColor.g, launcherLayer.accentColor.b, 0.45)
                    }
                }

                delegate: Item {
                    id: gridCell

                    required property string kind
                    required property int entryIdx
                    required property string appId
                    required property string appName
                    required property string iconSource
                    required property string runningAddr
                    required property string badgeText
                    required property string payload
                    required property int index

                    readonly property bool isCurrent: launcherLayer.currentIndex === index
                    readonly property bool isLaunching: launcherLayer.launchingId === appId

                    width: appGrid.cellWidth
                    height: appGrid.cellHeight
                    scale: isLaunching ? 0.93 : 1.0

                    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                    Column {
                        anchors.centerIn: parent
                        width: parent.width - 14
                        spacing: 6

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 48
                            height: 48
                            radius: 14
                            color: gridCell.isCurrent ? "#26ffffff" : "#14ffffff"
                            scale: gridCell.isCurrent ? 1.08 : 1.0

                            Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutBack } }

                            IconImage {
                                id: gridIconImg
                                anchors.centerIn: parent
                                width: 34
                                height: 34
                                source: gridCell.iconSource
                                visible: gridCell.iconSource.length > 0 && status === Image.Ready
                                asynchronous: true
                                mipmap: true
                            }

                            Text {
                                anchors.centerIn: parent
                                visible: !gridIconImg.visible
                                text: launcherLayer.fallbackGlyphFor(gridCell.kind, gridCell.appId, gridCell.appName)
                                font.family: gridCell.kind === "app" ? launcherLayer.textFontFamily : launcherLayer.iconFontFamily
                                font.pixelSize: gridCell.kind === "app" ? 20 : 22
                                font.weight: Font.DemiBold
                                color: gridCell.isCurrent ? "#ffffff" : launcherLayer.accentColor
                            }

                            Rectangle {
                                visible: gridCell.runningAddr.length > 0
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.margins: -2
                                width: 9
                                height: 9
                                radius: 5
                                color: "#f5f5f7"
                                border.width: 1.5
                                border.color: "#13141b"
                            }
                        }

                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: gridCell.appName
                            color: gridCell.isCurrent ? "#ffffff" : "#f5f5f7"
                            font.family: launcherLayer.textFontFamily
                            font.pixelSize: 11
                            font.weight: gridCell.isCurrent ? Font.DemiBold : Font.Normal
                            elide: Text.ElideRight
                        }
                    }

                    MouseArea {
                        id: gridMouse
                        anchors.fill: parent
                        acceptedButtons: Qt.LeftButton
                        hoverEnabled: false

                        onClicked: (mouse) => {
                            launcherLayer.executeItem(gridCell, !!(mouse.modifiers & Qt.ShiftModifier));
                        }
                    }
                }
            }

            Column {
                anchors.centerIn: parent
                spacing: 8
                visible: filteredModel.count === 0
                opacity: visible ? 1 : 0

                Behavior on opacity { NumberAnimation { duration: 200 } }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: ""
                    font.family: launcherLayer.iconFontFamily
                    font.pixelSize: 28
                    color: "#8e8e93"
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: launcherLayer.searchQuery.trim().length > 0
                        ? "No matching applications"
                        : "No applications found"
                    color: "#a8acb5"
                    font.family: launcherLayer.textFontFamily
                    font.pixelSize: 13
                }
            }
        }

        Item {
            id: footerBar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 18
            anchors.rightMargin: 18
            anchors.bottomMargin: 10
            height: 20

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: launcherLayer.activeSubActionEntry
                    ? "← Back   •   ↵ Run Action   •   Esc Close"
                    : "↵ Launch/Focus   •   Shift+↵ New   •   → Actions   •   Ctrl+G Grid"
                color: "#8e8e93"
                font.family: launcherLayer.textFontFamily
                font.pixelSize: 11
            }

            Text {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: "Esc"
                color: "#8e8e93"
                font.family: launcherLayer.textFontFamily
                font.pixelSize: 11
            }
        }
    }
}
