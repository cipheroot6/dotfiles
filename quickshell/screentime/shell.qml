import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cBase: "#8010121a"
    property color cMantle: "#40161924"
    property color cCrust: "#0d0f17"
    property color cSurface0: "#1affffff"
    property color cSurface1: "#28ffffff"
    property color cSurface2: "#3cffffff"
    property color cText: "#e6eaf2"
    property color cSubtext: "#9ca3b8"
    property color cAccent: "#ffffff"
    property color cBlue: "#89dceb"
    property color cGreen: "#a6e3a1"
    property color cPeach: "#fab387"
    property color cRed: "#f38ba8"
    readonly property string fontMain: "JetBrainsMono Nerd Font Propo"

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
                if (th.overlayBg) root.cBase = th.overlayBg;
                if (th.mantleBg) root.cMantle = th.mantleBg;
                if (th.crust) root.cCrust = th.crust;
                if (th.surface) root.cSurface0 = th.surface;
                if (th.surfaceHover) root.cSurface1 = th.surfaceHover;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cSubtext = th.subtext;
                if (th.accent) root.cAccent = th.accent;
                if (th.info) root.cBlue = th.info;
            } catch (e) {}
        }
    }

    // Navigation & UI state
    property date activeDate: new Date()
    property string activeTab: "day" // "day" | "week" | "month"
    property string viewMode: "focus" // "focus" | "battery" | "network" | "disk"
    readonly property bool isBatteryMode: viewMode === "battery"
    property bool isSettingsView: false
    property string appPickerMode: "" // "" | "limit" | "exclude"
    property string pickerQuery: ""
    property string selectedAppClass: ""
    property string selectedAppName: ""
    property string toolStatusMsg: ""

    // Core stats from serpantinum-core
    property int totalSeconds: 0
    property int averageSeconds: 0
    property int yesterdaySeconds: 0
    property string currentApp: ""
    property string peakUsageStr: "N/A"
    property string peakHourToday: "N/A"
    property string weekRange: ""
    property var apps: []
    property var weekApps: []
    property var allKnownApps: []
    property var weekData: []
    property var monthData: []
    property var weekHeatmap: []

    // High-contrast 6-level (empty + 5 active shades) Clear Frosted Glass heatmap ramp
    function heatmapLevel(val, maxVal) {
        if (!val || val <= 0) return 0;
        const r = Math.min(1.0, val / Math.max(maxVal || 1, 1));
        if (r <= 0.20) return 1;
        if (r <= 0.40) return 2;
        if (r <= 0.60) return 3;
        if (r <= 0.80) return 4;
        return 5;
    }
    function heatmapColorForLevel(level) {
        if (level <= 0) return Qt.rgba(0.06, 0.07, 0.11, 0.55);
        if (level === 1) return Qt.rgba(0.32, 0.34, 0.40, 0.48);
        if (level === 2) return Qt.rgba(0.49, 0.51, 0.57, 0.62);
        if (level === 3) return Qt.rgba(0.67, 0.69, 0.75, 0.76);
        if (level === 4) return Qt.rgba(0.84, 0.86, 0.90, 0.89);
        return Qt.rgba(1.0, 1.0, 1.0, 0.98);
    }
    function heatmapColor(val, maxVal) {
        return heatmapColorForLevel(heatmapLevel(val, maxVal));
    }
    function heatmapTextColor(val, maxVal) {
        return heatmapLevel(val, maxVal) >= 3 ? root.cCrust : root.cText;
    }
    property var hourly24: []
    property real maxHourly: 1
    property real maxWeek: 1
    property real maxMonth: 1
    property real maxWeekHour: 1
    property int weekTotalSeconds: 0

    // Extended analytics from analytics.py
    property int streakCurrent: 0
    property real dbSizeKb: 0
    property int allTimeTotal: 0
    property int allTimeDays: 0
    property int allTimeRows: 0
    property var allTimeTopApp: null

    property var dayTod: ({ night: 0, morning: 0, afternoon: 0, evening: 0 })
    property int dayAppsCount: 0
    property real dayTopShare: 0

    property int weekPrevTotal: 0
    property int weekWeekdayAvg: 0
    property int weekWeekendAvg: 0
    property var weekBestDay: ({ date: "", seconds: 0 })
    property int weekAppsCount: 0
    property var weekTod: ({ night: 0, morning: 0, afternoon: 0, evening: 0 })

    property int monthTotal: 0
    property int monthPrevTotal: 0
    property int monthActiveDays: 0
    property int monthDaysInMonth: 30
    property int monthAvgActive: 0
    property int monthWeekdayAvg: 0
    property int monthWeekendAvg: 0
    property var monthBestDay: ({ date: "", seconds: 0 })
    property int monthLongestStreak: 0
    property string monthPeakHour: "N/A"
    property var monthTod: ({ night: 0, morning: 0, afternoon: 0, evening: 0 })
    property var monthSeries: []
    property var monthApps: []
    property real maxMonthSeries: 1

    property int yearNum: (new Date()).getFullYear()
    property int yearTotal: 0
    property int yearPrevTotal: 0
    property int yearActiveDays: 0
    property int yearDaysInYear: 365
    property int yearAvgActive: 0
    property int yearWeekdayAvg: 0
    property int yearWeekendAvg: 0
    property var yearBestDay: ({ date: "", seconds: 0 })
    property var yearBestMonth: ({ month: 0, label: "—", seconds: 0 })
    property int yearLongestStreak: 0
    property var yearDowAvg: []
    property var yearMonths: []
    property var yearHeatmap: []
    property var yearTod: ({ night: 0, morning: 0, afternoon: 0, evening: 0 })
    property var yearApps: []
    property real maxYearMonth: 1
    property real maxYearDay: 1
    property real maxYearDow: 1

    // Wellbeing + display settings (~/.config/serpantinum/settings.json)
    property var rawSettings: ({})
    property int overallLimitSeconds: 0
    property var appLimits: ({})
    property var excludedApps: []
    property string prefDefaultTab: "day"
    property bool pref24Hour: true
    property bool prefShowIcons: true
    property int prefRefreshSec: 5
    property bool appliedInitialTab: false
    property var appCategories: ({}) // { appClassLower: "Work"|"Browser"|"Chat"|"Media"|"Other" }
    property string appSearchQuery: ""
    property string appSortMode: "time" // "time" | "days" | "name"
    property string renameClass: ""
    property string renameText: ""
    property string mergeSrcClass: ""
    property string mergeDstClass: ""
    readonly property var categoryOrder: ["Work", "Browser", "Chat", "Media", "Other"]

    readonly property string settingsPath: Quickshell.env("HOME") + "/.config/serpantinum/settings.json"
    readonly property string dbDirPath: Quickshell.env("HOME") + "/.local/state/quickshell/focustime"
    readonly property string analyticsScript: Quickshell.env("HOME") + "/.config/quickshell/screentime/analytics.py"
    readonly property string dbToolsScript: Quickshell.env("HOME") + "/.config/quickshell/screentime/db_tools.py"

    readonly property int activeLimitSeconds: {
        if (selectedAppClass !== "")
            return Number(appLimits[selectedAppClass.toLowerCase()]) || 0;
        return overallLimitSeconds;
    }

    readonly property var monthNames: [
        "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"
    ]
    readonly property var dayNamesFull: ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]

    // Helpers
    function resolveIcon(appClass, appName) {
        if (!prefShowIcons) return "";
        if (typeof DesktopEntries === "undefined" || !DesktopEntries.applications || !DesktopEntries.applications.values)
            return "";
        let cls = String(appClass || "").toLowerCase();
        let nm = String(appName || "").toLowerCase();
        let entries = DesktopEntries.applications.values;
        for (let i = 0; i < entries.length; i++) {
            let e = entries[i];
            let id = String(e.id || "").toLowerCase().replace(/\.desktop$/, "");
            let wm = String(e.startupClass || "").toLowerCase();
            let en = String(e.name || "").toLowerCase();
            if (cls !== "" && (id === cls || wm === cls || id.endsWith("." + cls) || cls.endsWith("." + id)))
                return e.icon || "";
            if (nm !== "" && en === nm)
                return e.icon || "";
        }
        return "";
    }

    function iconUrl(iconName) {
        if (!iconName) return "";
        let s = String(iconName);
        if (s.startsWith("file://") || s.startsWith("image://")) return s;
        if (s.startsWith("/")) return "file://" + s;
        return Quickshell.iconPath(s, true);
    }

    function desktopNameFor(appClass) {
        if (typeof DesktopEntries === "undefined" || !DesktopEntries.applications || !DesktopEntries.applications.values)
            return "";
        let cls = String(appClass || "").toLowerCase();
        if (!cls) return "";
        let entries = DesktopEntries.applications.values;
        for (let i = 0; i < entries.length; i++) {
            let e = entries[i];
            let id = String(e.id || "").toLowerCase().replace(/\.desktop$/, "");
            let wm = String(e.startupClass || "").toLowerCase();
            if (id === cls || wm === cls || id.endsWith("." + cls) || cls.endsWith("." + id))
                return String(e.name || "");
        }
        return "";
    }

    function smartAppName(appClass, rawName) {
        let nm = String(rawName || "").trim();
        let bad = (nm === "" || nm === "Loading…" || nm === "Loading..." || nm === "Open File" || nm === "Save File");
        if (bad) {
            let dn = desktopNameFor(appClass);
            if (dn !== "") return dn;
        }
        return nm !== "" ? nm : (desktopNameFor(appClass) || String(appClass || "Unknown"));
    }

    function categoryForApp(appClass, appName) {
        let low = String(appClass || "").toLowerCase();
        if (appCategories && appCategories[low]) return appCategories[low];
        let hay = low + " " + String(appName || "").toLowerCase();
        if (/antigrav|code|ghostty|kitty|foot|alacritty|wezterm|nvim|vim|zed|obsidian|nautilus|files|terminal|blender|figma/.test(hay))
            return "Work";
        if (/zen|firefox|brave|chrom|vivaldi|epiphany|librewolf/.test(hay))
            return "Browser";
        if (/telegram|whatsapp|discord|signal|slack|element|kdeconnect\.sms|teams/.test(hay))
            return "Chat";
        if (/spotify|vlc|mpv|youtube|netflix|steam|obs|music/.test(hay))
            return "Media";
        return "Other";
    }

    function categoryColor(cat) {
        if (cat === "Work") return root.cGreen;
        if (cat === "Browser") return root.cBlue;
        if (cat === "Chat") return root.cPeach;
        if (cat === "Media") return root.cAccent;
        return root.cSubtext;
    }

    function cycleCategory(appClass, appName) {
        let low = String(appClass || "").toLowerCase();
        if (!low) return;
        let cur = categoryForApp(appClass, appName);
        let idx = categoryOrder.indexOf(cur);
        let next = categoryOrder[(idx + 1) % categoryOrder.length];
        let copy = Object.assign({}, appCategories);
        copy[low] = next;
        appCategories = copy;
        saveSettings();
    }

    function focusScoreForList(list) {
        if (!Array.isArray(list) || list.length === 0) return 0;
        let work = 0, tot = 0;
        for (let i = 0; i < list.length; i++) {
            let s = Number(list[i].seconds) || 0;
            tot += s;
            if (categoryForApp(list[i].class, list[i].name) === "Work") work += s;
        }
        return tot > 0 ? Math.round(work / tot * 100) : 0;
    }

    function filteredSortedApps(list) {
        if (!Array.isArray(list)) return [];
        let q = appSearchQuery.trim().toLowerCase();
        let out = [];
        for (let i = 0; i < list.length; i++) {
            let a = list[i];
            let nm = smartAppName(a.class, a.name);
            let cls = String(a.class || "");
            let cat = categoryForApp(cls, nm);
            if (q !== "" && nm.toLowerCase().indexOf(q) === -1 && cls.toLowerCase().indexOf(q) === -1 && cat.toLowerCase().indexOf(q) === -1)
                continue;
            out.push(a);
        }
        if (appSortMode === "days") {
            out.sort((a, b) => (Number(b.active_days) || 0) - (Number(a.active_days) || 0) || (Number(b.seconds) || 0) - (Number(a.seconds) || 0));
        } else if (appSortMode === "name") {
            out.sort((a, b) => smartAppName(a.class, a.name).localeCompare(smartAppName(b.class, b.name)));
        } else {
            out.sort((a, b) => (Number(b.seconds) || 0) - (Number(a.seconds) || 0));
        }
        return out;
    }

    function isoDate(d) {
        let local = new Date(d.getTime() - d.getTimezoneOffset() * 60000);
        return local.toISOString().slice(0, 10);
    }

    function parseIsoDate(str) {
        let parts = String(str || "").split("-");
        if (parts.length !== 3) return null;
        let d = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]));
        return isNaN(d.getTime()) ? null : d;
    }

    function isTodaySelected() {
        return isoDate(activeDate) === isoDate(new Date());
    }

    function isCurrentMonth() {
        let now = new Date();
        return activeDate.getFullYear() === now.getFullYear() && activeDate.getMonth() === now.getMonth();
    }

    function isCurrentYear() {
        return activeDate.getFullYear() === (new Date()).getFullYear();
    }

    function formatDbSize(kb) {
        if (kb >= 1024) return (kb / 1024).toFixed(1) + " MB";
        return Math.round(kb) + " KB";
    }

    function fancyDate(d) {
        let today = new Date();
        let yest = new Date(today.getFullYear(), today.getMonth(), today.getDate() - 1);
        let iso = isoDate(d);
        if (iso === isoDate(today)) return "Today";
        if (iso === isoDate(yest)) return "Yesterday";
        return String(d.getDate()).padStart(2, "0") + " " + monthNames[d.getMonth()].slice(0, 3) + " " + d.getFullYear();
    }

    function shortDate(iso) {
        let d = parseIsoDate(iso);
        if (!d) return "—";
        return String(d.getDate()).padStart(2, "0") + " " + monthNames[d.getMonth()].slice(0, 3) + " " + d.getFullYear();
    }

    function formatWeekRangeDmy(d) {
        let wd = (d.getDay() + 6) % 7; // Mon=0..Sun=6
        let mon = new Date(d.getFullYear(), d.getMonth(), d.getDate() - wd);
        let sun = new Date(mon.getFullYear(), mon.getMonth(), mon.getDate() + 6);
        let fmt = dt => String(dt.getDate()).padStart(2, "0") + " " + monthNames[dt.getMonth()].slice(0, 3) + " " + dt.getFullYear();
        if (mon.getFullYear() === sun.getFullYear())
            return String(mon.getDate()).padStart(2, "0") + " " + monthNames[mon.getMonth()].slice(0, 3) + " - " + fmt(sun);
        return fmt(mon) + " - " + fmt(sun);
    }

    function formatTime(secs) {
        let s = Math.max(0, Math.floor(Number(secs) || 0));
        let h = Math.floor(s / 3600);
        let m = Math.floor((s % 3600) / 60);
        if (h > 0) return h + "h " + m + "m";
        if (m > 0) return m + "m";
        return s + "s";
    }

    function formatHour(h) {
        let hr = ((h % 24) + 24) % 24;
        if (pref24Hour) return String(hr).padStart(2, "0") + ":00";
        let ampm = hr >= 12 ? "PM" : "AM";
        let h12 = hr % 12 === 0 ? 12 : hr % 12;
        return h12 + " " + ampm;
    }

    function deltaText(cur, prev, unit) {
        if (cur === 0 && prev === 0) return "No comparison data";
        let diff = cur - prev;
        if (diff === 0) return "Same as prev " + unit;
        let pct = prev > 0 ? (" (" + (diff > 0 ? "+" : "") + Math.round(diff / prev * 100) + "%)") : "";
        return formatTime(Math.abs(diff)) + (diff > 0 ? " more" : " less") + pct;
    }

    function todTotal(t) {
        return (Number(t.night) || 0) + (Number(t.morning) || 0) + (Number(t.afternoon) || 0) + (Number(t.evening) || 0);
    }

    function shiftNav(dir) {
        let today = new Date();
        let todayStart = new Date(today.getFullYear(), today.getMonth(), today.getDate());
        let d;
        if (activeTab === "year") {
            let ty = activeDate.getFullYear() + dir;
            let tm = activeDate.getMonth();
            let lastDay = new Date(ty, tm + 1, 0).getDate();
            d = new Date(ty, tm, Math.min(activeDate.getDate(), lastDay));
            if (dir > 0 && ty === todayStart.getFullYear() && tm === todayStart.getMonth()) d = todayStart;
            if (d.getTime() > todayStart.getTime() && dir > 0) d = todayStart;
        } else if (activeTab === "month") {
            let base = new Date(activeDate.getFullYear(), activeDate.getMonth() + dir, 1);
            let ty = base.getFullYear();
            let tm = base.getMonth();
            let lastDay = new Date(ty, tm + 1, 0).getDate();
            d = new Date(ty, tm, Math.min(activeDate.getDate(), lastDay));
            if (dir > 0 && ty === todayStart.getFullYear() && tm === todayStart.getMonth()) d = todayStart;
            if (d.getTime() > todayStart.getTime() && dir > 0) d = todayStart;
        } else {
            let delta = activeTab === "week" ? dir * 7 : dir;
            d = new Date(activeDate.getFullYear(), activeDate.getMonth(), activeDate.getDate() + delta);
            if (d.getTime() > todayStart.getTime() && dir > 0) d = todayStart;
        }
        activeDate = d;
        refreshStats();
    }

    function changeToDate(isoStr) {
        let d = parseIsoDate(isoStr);
        if (!d) return;
        let today = new Date();
        let todayStart = new Date(today.getFullYear(), today.getMonth(), today.getDate());
        if (d.getTime() > todayStart.getTime()) return;
        activeDate = d;
        activeTab = "day";
        refreshStats();
    }

    function goToToday() {
        activeDate = new Date();
        refreshStats();
    }

    function clearSelectedApp() {
        selectedAppClass = "";
        selectedAppName = "";
        refreshStats();
    }

    // Settings persistence
    function loadSettingsFromText(txt) {
        try {
            let obj = txt && txt.trim() !== "" ? JSON.parse(txt) : {};
            if (!obj || typeof obj !== "object") obj = {};
            rawSettings = obj;
            let wb = obj.wellbeing && typeof obj.wellbeing === "object" ? obj.wellbeing : {};
            overallLimitSeconds = Math.max(0, Math.round(Number(wb.overallDailyLimit) || 0));
            let lims = {};
            if (wb.appLimits && typeof wb.appLimits === "object") {
                let keys = Object.keys(wb.appLimits);
                for (let i = 0; i < keys.length; i++) {
                    let v = Math.max(0, Math.round(Number(wb.appLimits[keys[i]]) || 0));
                    if (v > 0) lims[keys[i].toLowerCase()] = v;
                }
            }
            appLimits = lims;
            excludedApps = Array.isArray(wb.excludedApps)
                ? wb.excludedApps.map(x => String(x).toLowerCase())
                : [];
            let ui = obj.screentimeUi && typeof obj.screentimeUi === "object" ? obj.screentimeUi : {};
            if (["day", "week", "month", "year"].indexOf(ui.defaultTab) !== -1)
                prefDefaultTab = ui.defaultTab;
            if (typeof ui.use24Hour === "boolean") pref24Hour = ui.use24Hour;
            if (typeof ui.showIcons === "boolean") prefShowIcons = ui.showIcons;
            let rs = Number(ui.refreshSeconds);
            if ([5, 15, 30, 60].indexOf(rs) !== -1) prefRefreshSec = rs;
            if (ui.appCategories && typeof ui.appCategories === "object")
                appCategories = ui.appCategories;
            if (!appliedInitialTab) {
                appliedInitialTab = true;
                activeTab = prefDefaultTab;
            }
        } catch (e) {
            console.log("screentime settings parse error:", e);
        }
    }

    function saveSettings() {
        let obj = JSON.parse(JSON.stringify(rawSettings || {}));
        if (!obj.wellbeing || typeof obj.wellbeing !== "object") obj.wellbeing = {};
        obj.wellbeing.overallDailyLimit = overallLimitSeconds;
        obj.wellbeing.appLimits = appLimits;
        obj.wellbeing.excludedApps = excludedApps;
        obj.screentimeUi = {
            defaultTab: prefDefaultTab,
            use24Hour: pref24Hour,
            showIcons: prefShowIcons,
            refreshSeconds: prefRefreshSec,
            appCategories: appCategories
        };
        rawSettings = obj;
        let payload = JSON.stringify(obj, null, 2);
        saveSettingsProc.command = [
            "python3", "-c",
            "import os, sys; p=sys.argv[1]; d=os.path.dirname(p); os.makedirs(d, exist_ok=True); t=p+'.tmp'; f=open(t,'w'); f.write(sys.argv[2]); f.close(); os.replace(t,p)",
            settingsPath, payload
        ];
        saveSettingsProc.running = true;
    }

    function setOverallLimit(secs) {
        overallLimitSeconds = Math.max(0, Math.min(86400, Math.round(secs)));
        saveSettings();
    }

    function setAppLimit(cls, secs) {
        let key = String(cls || "").toLowerCase();
        if (!key) return;
        let copy = Object.assign({}, appLimits);
        if (secs <= 0) delete copy[key];
        else copy[key] = Math.min(86400, Math.round(secs));
        appLimits = copy;
        saveSettings();
    }

    function addExcludedApp(cls) {
        let key = String(cls || "").toLowerCase();
        if (!key || excludedApps.indexOf(key) !== -1) return;
        let copy = excludedApps.slice();
        copy.push(key);
        excludedApps = copy;
        saveSettings();
    }

    function removeExcludedApp(cls) {
        let key = String(cls || "").toLowerCase();
        excludedApps = excludedApps.filter(x => x !== key);
        saveSettings();
    }

    function appDisplayName(cls) {
        let low = String(cls || "").toLowerCase();
        for (let i = 0; i < allKnownApps.length; i++) {
            if (String(allKnownApps[i].class || "").toLowerCase() === low)
                return allKnownApps[i].name || allKnownApps[i].class;
        }
        return cls;
    }

    function filteredPickerApps() {
        let q = pickerQuery.trim().toLowerCase();
        let seen = {};
        let out = [];
        for (let i = 0; i < allKnownApps.length; i++) {
            let a = allKnownApps[i];
            let cls = String(a.class || "");
            let low = cls.toLowerCase();
            if (!low || seen[low]) continue;
            seen[low] = true;
            let nm = String(a.name || cls);
            if (q !== "" && low.indexOf(q) === -1 && nm.toLowerCase().indexOf(q) === -1) continue;
            if (appPickerMode === "limit" && appLimits[low] !== undefined) continue;
            if (appPickerMode === "exclude" && excludedApps.indexOf(low) !== -1) continue;
            out.push({ "class": cls, "name": nm });
        }
        out.sort((a, b) => a.name.localeCompare(b.name));
        return out;
    }

    FileView {
        id: settingsFile
        path: root.settingsPath
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: root.loadSettingsFromText(text())
    }

    Process { id: saveSettingsProc }

    Process {
        id: toolProc
        stdout: StdioCollector {
            onStreamFinished: {
                let s = text.trim();
                if (s !== "") root.toolStatusMsg = s;
            }
        }
    }

    function refreshStats() {
        let iso = isoDate(activeDate);
        let bin = Quickshell.env("HOME") + "/.local/bin/serpantinum-core";
        let cmd = [bin, "screentime", "stats", iso];
        if (selectedAppClass !== "") {
            cmd.push("--app");
            cmd.push(selectedAppClass);
        }
        statsProc.command = cmd;
        statsProc.running = true;

        analyticsProc.command = ["python3", analyticsScript, iso, selectedAppClass];
        analyticsProc.running = true;
    }

    function parseStats(raw) {
        try {
            let data = JSON.parse(raw);
            totalSeconds = Number(data.total) || 0;
            averageSeconds = Number(data.average) || 0;
            yesterdaySeconds = Number(data.yesterday) || 0;
            currentApp = String(data.current || "");
            peakUsageStr = String(data.peak_usage_str || "N/A");
            weekRange = formatWeekRangeDmy(activeDate);
            apps = Array.isArray(data.apps) ? data.apps : [];
            weekApps = Array.isArray(data.week_apps) ? data.week_apps : [];
            allKnownApps = Array.isArray(data.all_known_apps) ? data.all_known_apps : [];
            weekData = Array.isArray(data.week) ? data.week : [];
            monthData = Array.isArray(data.month) ? data.month : [];
            weekHeatmap = Array.isArray(data.week_heatmap) ? data.week_heatmap : [];

            let rawH = Array.isArray(data.hourly) ? data.hourly : [];
            let h24 = [];
            let maxH = 1;
            let bestH = -1;
            let bestV = 0;
            for (let h = 0; h < 24; h++) {
                let v = (Number(rawH[h * 2]) || 0) + (Number(rawH[h * 2 + 1]) || 0);
                h24.push(v);
                if (v > maxH) maxH = v;
                if (v > bestV) { bestV = v; bestH = h; }
            }
            hourly24 = h24;
            maxHourly = maxH;
            peakHourToday = bestH >= 0 ? (formatHour(bestH) + " - " + formatHour(bestH + 1)) : "N/A";

            let maxW = 1;
            let wkSum = 0;
            for (let i = 0; i < weekData.length; i++) {
                let t = Number(weekData[i].total) || 0;
                wkSum += t;
                if (t > maxW) maxW = t;
            }
            maxWeek = maxW;
            weekTotalSeconds = wkSum;

            let maxM = 1;
            for (let i = 0; i < monthData.length; i++) {
                let t = Number(monthData[i].total) || 0;
                if (t > maxM) maxM = t;
            }
            maxMonth = maxM;

            let maxWH = 1;
            for (let d = 0; d < weekHeatmap.length; d++) {
                let row = weekHeatmap[d];
                if (!Array.isArray(row)) continue;
                for (let h = 0; h < row.length; h++) {
                    let v = Number(row[h]) || 0;
                    if (v > maxWH) maxWH = v;
                }
            }
            maxWeekHour = maxWH;
        } catch (e) {
            console.log("screentime parse error:", e);
        }
    }

    function parseAnalytics(raw) {
        try {
            let a = JSON.parse(raw);
            if (!a || typeof a !== "object") return;
            streakCurrent = Number(a.streak_current) || 0;
            dbSizeKb = Number(a.db_size_kb) || 0;
            allTimeTotal = Number(a.all_time_total) || 0;
            allTimeDays = Number(a.all_time_days) || 0;
            allTimeRows = Number(a.all_time_rows) || 0;
            allTimeTopApp = a.all_time_top_app || null;

            if (a.day) {
                dayTod = a.day.tod || dayTod;
                dayAppsCount = Number(a.day.apps_count) || 0;
                dayTopShare = Number(a.day.top_share) || 0;
            }
            if (a.week) {
                weekPrevTotal = Number(a.week.prev_total) || 0;
                weekWeekdayAvg = Number(a.week.weekday_avg) || 0;
                weekWeekendAvg = Number(a.week.weekend_avg) || 0;
                weekBestDay = a.week.best_day || { date: "", seconds: 0 };
                weekAppsCount = Number(a.week.apps_count) || 0;
                weekTod = a.week.tod || weekTod;
            }
            if (a.month) {
                monthTotal = Number(a.month.total) || 0;
                monthPrevTotal = Number(a.month.prev_total) || 0;
                monthActiveDays = Number(a.month.active_days) || 0;
                monthDaysInMonth = Number(a.month.days_in_month) || 30;
                monthAvgActive = Number(a.month.avg_active) || 0;
                monthWeekdayAvg = Number(a.month.weekday_avg) || 0;
                monthWeekendAvg = Number(a.month.weekend_avg) || 0;
                monthBestDay = a.month.best_day || { date: "", seconds: 0 };
                monthLongestStreak = Number(a.month.longest_streak) || 0;
                monthPeakHour = String(a.month.peak_hour || "N/A");
                monthTod = a.month.tod || monthTod;
                monthSeries = Array.isArray(a.month.series) ? a.month.series : [];
                monthApps = Array.isArray(a.month.apps) ? a.month.apps : [];
                let mx = 1;
                for (let i = 0; i < monthSeries.length; i++) {
                    let s = Number(monthSeries[i].seconds) || 0;
                    if (s > mx) mx = s;
                }
                maxMonthSeries = mx;
            }
            if (a.year) {
                yearNum = Number(a.year.year) || activeDate.getFullYear();
                yearTotal = Number(a.year.total) || 0;
                yearPrevTotal = Number(a.year.prev_total) || 0;
                yearActiveDays = Number(a.year.active_days) || 0;
                yearDaysInYear = Number(a.year.days_in_year) || 365;
                yearAvgActive = Number(a.year.avg_active) || 0;
                yearWeekdayAvg = Number(a.year.weekday_avg) || 0;
                yearWeekendAvg = Number(a.year.weekend_avg) || 0;
                yearBestDay = a.year.best_day || { date: "", seconds: 0 };
                yearBestMonth = a.year.best_month || { month: 0, label: "—", seconds: 0 };
                yearLongestStreak = Number(a.year.longest_streak) || 0;
                yearDowAvg = Array.isArray(a.year.dow_avg) ? a.year.dow_avg : [];
                yearMonths = Array.isArray(a.year.months) ? a.year.months : [];
                yearHeatmap = Array.isArray(a.year.heatmap) ? a.year.heatmap : [];
                yearTod = a.year.tod || yearTod;
                yearApps = Array.isArray(a.year.apps) ? a.year.apps : [];
                let mm = 1;
                for (let i = 0; i < yearMonths.length; i++) {
                    let s = Number(yearMonths[i].seconds) || 0;
                    if (s > mm) mm = s;
                }
                maxYearMonth = mm;
                let md = 1;
                for (let c = 0; c < yearHeatmap.length; c++) {
                    let col = yearHeatmap[c];
                    if (!Array.isArray(col)) continue;
                    for (let r = 0; r < col.length; r++) {
                        let s = Number(col[r].seconds) || 0;
                        if (s > md) md = s;
                    }
                }
                maxYearDay = md;
                let mdw = 1;
                for (let i = 0; i < yearDowAvg.length; i++) {
                    let s = Number(yearDowAvg[i].avg) || 0;
                    if (s > mdw) mdw = s;
                }
                maxYearDow = mdw;
            }
        } catch (e) {
            console.log("analytics parse error:", e);
        }
    }

    Process {
        id: statsProc
        stdout: StdioCollector { onStreamFinished: root.parseStats(text.trim()) }
    }

    Process {
        id: analyticsProc
        stdout: StdioCollector { onStreamFinished: root.parseAnalytics(text.trim()) }
    }

    Timer {
        interval: root.prefRefreshSec * 1000
        running: true
        repeat: true
        onTriggered: root.refreshStats()
    }

    Component.onCompleted: {
        settingsFile.reload();
        refreshStats();
    }

    // Reusable Time-of-Day breakdown bar
    component TodStrip: Rectangle {
        id: todRoot
        property var tod: ({ night: 0, morning: 0, afternoon: 0, evening: 0 })
        property string heading: "TIME OF DAY"
        readonly property int sum: Math.max(1, root.todTotal(tod))
        readonly property var segs: [
            { label: "Night", range: "00–06", val: Number(tod.night) || 0, col: root.cBlue },
            { label: "Morning", range: "06–12", val: Number(tod.morning) || 0, col: root.cGreen },
            { label: "Afternoon", range: "12–18", val: Number(tod.afternoon) || 0, col: root.cPeach },
            { label: "Evening", range: "18–24", val: Number(tod.evening) || 0, col: root.cAccent }
        ]
        Layout.fillWidth: true
        Layout.fillHeight: false
        Layout.preferredHeight: 54
        implicitHeight: 54
        radius: 14
        color: root.cMantle

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 12; anchors.rightMargin: 12; anchors.topMargin: 8; anchors.bottomMargin: 8
            spacing: 6

            RowLayout {
                Layout.fillWidth: true; spacing: 12
                Text {
                    text: todRoot.heading
                    color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9; font.letterSpacing: 1.3; font.weight: Font.Bold
                }
                Item { Layout.fillWidth: true }
                Repeater {
                    model: todRoot.segs
                    Row {
                        required property var modelData
                        spacing: 4
                        Rectangle { width: 7; height: 7; radius: 2; color: modelData.col; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            text: modelData.label + " " + Math.round(modelData.val / todRoot.sum * 100) + "%"
                            color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true; height: 8; radius: 4; color: root.cSurface0; clip: true
                Row {
                    anchors.fill: parent
                    Repeater {
                        model: todRoot.segs
                        Rectangle {
                            required property var modelData
                            height: parent.height
                            width: parent.width * (modelData.val / todRoot.sum)
                            color: modelData.col
                        }
                    }
                }
            }
        }
    }

    // Reusable search + sort + focus score bar
    component AppListControls: RowLayout {
        property var sourceList: []
        Layout.fillWidth: true
        Layout.fillHeight: false
        Layout.preferredHeight: 28
        spacing: 6

        Rectangle {
            height: 24; radius: 6; color: root.cSurface0
            implicitWidth: fsTxt.implicitWidth + 14
            Text {
                id: fsTxt; anchors.centerIn: parent
                text: "Focus " + root.focusScoreForList(sourceList) + "%"
                color: root.cGreen; font.family: root.fontMain; font.pixelSize: 9; font.weight: Font.Bold
            }
        }

        Rectangle {
            Layout.fillWidth: true; height: 26; radius: 7; color: root.cSurface0
            TextInput {
                anchors.fill: parent; anchors.leftMargin: 8; anchors.rightMargin: 8; verticalAlignment: Text.AlignVCenter
                color: root.cText; font.family: root.fontMain; font.pixelSize: 10; clip: true
                text: root.appSearchQuery
                onTextChanged: root.appSearchQuery = text
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: parent.text === ""
                    text: "Filter apps or category..."
                    color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10
                }
            }
        }

        Repeater {
            model: [
                { id: "time", label: "Time" },
                { id: "days", label: "Days" },
                { id: "name", label: "A–Z" }
            ]
            Rectangle {
                required property var modelData
                width: 40; height: 24; radius: 6
                color: root.appSortMode === modelData.id ? root.cAccent : root.cSurface0
                Text {
                    anchors.centerIn: parent; text: modelData.label
                    color: root.appSortMode === modelData.id ? root.cCrust : root.cSubtext
                    font.family: root.fontMain; font.pixelSize: 9; font.weight: Font.Bold
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.appSortMode = modelData.id }
            }
        }
    }

    // Reusable app list row
    component AppRow: Rectangle {
        id: rowItem
        required property var modelData
        property bool showDays: false
        readonly property string dispName: root.smartAppName(rowItem.modelData.class, rowItem.modelData.name)
        readonly property string cat: root.categoryForApp(rowItem.modelData.class, dispName)
        width: ListView.view ? ListView.view.width : 300
        height: 46
        radius: 11
        color: arMa.containsMouse ? root.cSurface0 : "transparent"

        MouseArea {
            id: arMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
            onClicked: {
                root.selectedAppClass = String(rowItem.modelData.class || "");
                root.selectedAppName = rowItem.dispName;
                if (root.activeTab === "week") root.activeTab = "day";
                root.refreshStats();
            }
        }

        RowLayout {
            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 10

            Rectangle {
                width: 30; height: 30; radius: 8; color: root.cSurface0
                readonly property string ico: root.resolveIcon(rowItem.modelData.class, rowItem.dispName)
                Image {
                    anchors.fill: parent; anchors.margins: 4
                    fillMode: Image.PreserveAspectFit; smooth: true; mipmap: true
                    visible: parent.ico !== "" && status === Image.Ready
                    source: root.iconUrl(parent.ico)
                }
                Text {
                    anchors.centerIn: parent; visible: parent.ico === ""
                    text: rowItem.dispName.charAt(0).toUpperCase()
                    color: root.cText; font.family: root.fontMain; font.pixelSize: 12; font.weight: Font.Bold
                }
            }

            ColumnLayout {
                Layout.fillWidth: true; spacing: 4
                RowLayout {
                    Layout.fillWidth: true; spacing: 6
                    Text {
                        Layout.fillWidth: true; elide: Text.ElideRight
                        text: rowItem.dispName
                        color: root.cText; font.family: root.fontMain; font.pixelSize: 12; font.weight: Font.DemiBold
                    }
                    // Clickable category badge (cycles Work/Browser/Chat/Media/Other)
                    Rectangle {
                        height: 17; radius: 5
                        implicitWidth: catTxt.implicitWidth + 10
                        color: Qt.alpha(root.categoryColor(rowItem.cat), 0.18)
                        Text {
                            id: catTxt; anchors.centerIn: parent
                            text: rowItem.cat
                            color: root.categoryColor(rowItem.cat)
                            font.family: root.fontMain; font.pixelSize: 8; font.weight: Font.Bold
                        }
                        MouseArea {
                            anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                            onClicked: root.cycleCategory(rowItem.modelData.class, rowItem.dispName)
                        }
                    }
                    Text {
                        visible: rowItem.showDays && (Number(rowItem.modelData.active_days) || 0) > 0
                        text: rowItem.modelData.active_days + "d  ·"
                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10
                    }
                    Text {
                        text: root.formatTime(rowItem.modelData.seconds || 0) + "  (" + (rowItem.modelData.percent || 0) + "%)"
                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11
                    }
                }
                Rectangle {
                    Layout.fillWidth: true; height: 5; radius: 3; color: root.cSurface0
                    Rectangle {
                        height: parent.height; radius: 3
                        width: parent.width * Math.max(0.015, Math.min(1, (Number(rowItem.modelData.percent) || 0) / 100))
                        color: root.categoryColor(rowItem.cat)
                    }
                }
            }
        }
    }

    PanelWindow {
        id: win
        anchors { top: true; bottom: true; left: true; right: true }
        color: "transparent"
        WlrLayershell.namespace: "qs-overlay"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive

        Rectangle {
            anchors.fill: parent
            color: "#33000000"
            MouseArea { anchors.fill: parent; onClicked: Qt.quit() }
        }

        Rectangle {
            id: card
            anchors.centerIn: parent
            width: Math.min(980, parent.width - 40)
            height: Math.min(760, parent.height - 40)
            radius: 26
            color: root.cBase
            border.width: 1
            border.color: "#24e6eaf2"
            focus: true

            Keys.onTabPressed: event => {
                root.isSettingsView = false;
                const modes = ["focus", "battery", "network", "disk"];
                const idx = modes.indexOf(root.viewMode);
                root.viewMode = modes[(idx + 1) % modes.length];
                event.accepted = true;
            }
            Keys.onBacktabPressed: event => {
                root.isSettingsView = false;
                const modes = ["focus", "battery", "network", "disk"];
                const idx = modes.indexOf(root.viewMode);
                root.viewMode = modes[(idx + modes.length - 1) % modes.length];
                event.accepted = true;
            }
            Keys.onPressed: event => {
                if (root.appPickerMode !== "" || (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) return;
                if (event.key === Qt.Key_S) {
                    root.isSettingsView = false; root.viewMode = "focus"; event.accepted = true;
                } else if (event.key === Qt.Key_B) {
                    root.isSettingsView = false; root.viewMode = "battery"; event.accepted = true;
                } else if (event.key === Qt.Key_N) {
                    root.isSettingsView = false; root.viewMode = "network"; event.accepted = true;
                } else if (event.key === Qt.Key_D) {
                    root.isSettingsView = false; root.viewMode = "disk"; event.accepted = true;
                }
            }
            Keys.onEscapePressed: {
                if (root.appPickerMode !== "") {
                    root.appPickerMode = "";
                    root.pickerQuery = "";
                } else if (root.isSettingsView) {
                    root.isSettingsView = false;
                } else if (root.selectedAppClass !== "") {
                    root.clearSelectedApp();
                } else {
                    Qt.quit();
                }
            }

            MouseArea { anchors.fill: parent; onClicked: {} }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 22
                spacing: 12

                // ── HEADER ──
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    spacing: 8

                    // Back button
                    Rectangle {
                        visible: root.isSettingsView || root.selectedAppClass !== ""
                        width: 34; height: 34; radius: 10
                        color: backMa.containsMouse ? root.cSurface1 : root.cSurface0
                        Text { anchors.centerIn: parent; text: "󰁍"; color: root.cText; font.family: root.fontMain; font.pixelSize: 16 }
                        MouseArea {
                            id: backMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.isSettingsView) root.isSettingsView = false;
                                else root.clearSelectedApp();
                            }
                        }
                    }

                    // Focus / Battery / Network / Disk mode switch
                    Rectangle {
                        visible: !root.isSettingsView
                        height: 34; width: 151; radius: 10
                        color: root.cMantle
                        Row {
                            anchors.fill: parent; anchors.margins: 3; spacing: 3
                            Repeater {
                                model: [
                                    { id: "focus", icon: "󰔛" },
                                    { id: "battery", icon: "󱐋" },
                                    { id: "network", icon: "󰤨" },
                                    { id: "disk", icon: "󰋊" }
                                ]
                                Rectangle {
                                    required property var modelData
                                    width: 34; height: 28; radius: 8
                                    color: root.viewMode === modelData.id ? root.cAccent : "transparent"
                                    Text {
                                        anchors.centerIn: parent; text: modelData.icon
                                        color: root.viewMode === modelData.id ? root.cCrust : root.cSubtext
                                        font.family: root.fontMain; font.pixelSize: 14
                                    }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: root.viewMode = modelData.id
                                    }
                                }
                            }
                        }
                    }

                    // Day / Week / Month / Year switch
                    Rectangle {
                        visible: !root.isSettingsView
                        height: 34; width: 256; radius: 10
                        color: root.cMantle
                        Row {
                            anchors.fill: parent; anchors.margins: 3; spacing: 3
                            Repeater {
                                model: [
                                    { id: "day", label: "Day" },
                                    { id: "week", label: "Week" },
                                    { id: "month", label: "Month" },
                                    { id: "year", label: "Year" }
                                ]
                                Rectangle {
                                    required property var modelData
                                    width: 60; height: 28; radius: 8
                                    color: root.activeTab === modelData.id ? root.cAccent : "transparent"
                                    Text {
                                        anchors.centerIn: parent; text: modelData.label
                                        color: root.activeTab === modelData.id ? root.cCrust : root.cSubtext
                                        font.family: root.fontMain; font.pixelSize: 12; font.weight: Font.Bold
                                    }
                                    MouseArea {
                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                        onClicked: root.activeTab = modelData.id
                                    }
                                }
                            }
                        }
                    }

                    // Filtered app / Settings title
                    Text {
                        visible: root.isSettingsView || root.selectedAppClass !== ""
                        Layout.maximumWidth: 200
                        elide: Text.ElideRight
                        text: root.isSettingsView ? (root.isBatteryMode ? "Battery Settings" : "Screen Time Settings") : root.selectedAppName
                        color: root.cText
                        font.family: root.fontMain; font.pixelSize: 14; font.weight: Font.Bold
                    }

                    Item { Layout.fillWidth: true; visible: root.isSettingsView }

                    // Nav ‹ date ›
                    Rectangle {
                        visible: !root.isSettingsView
                        width: 32; height: 32; radius: 10
                        color: prevMa.containsMouse ? root.cSurface1 : root.cSurface0
                        Text { anchors.centerIn: parent; text: "󰅁"; color: root.cText; font.family: root.fontMain; font.pixelSize: 16 }
                        MouseArea {
                            id: prevMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: root.shiftNav(-1)
                        }
                    }

                    Item {
                        visible: !root.isSettingsView
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32

                        Text {
                            anchors.centerIn: parent
                            elide: Text.ElideRight
                            text: root.activeTab === "year"
                                ? String(root.activeDate.getFullYear())
                                : (root.activeTab === "month"
                                    ? (root.monthNames[root.activeDate.getMonth()] + " " + root.activeDate.getFullYear())
                                    : (root.activeTab === "week"
                                        ? (root.weekRange !== "" ? root.weekRange : "Week Overview")
                                        : root.fancyDate(root.activeDate)))
                            color: root.cText
                            font.family: root.fontMain; font.pixelSize: 15; font.weight: Font.DemiBold
                        }

                        Rectangle {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            visible: root.activeTab === "year" ? !root.isCurrentYear() : (root.activeTab === "month" ? !root.isCurrentMonth() : !root.isTodaySelected())
                            height: 28; width: 58; radius: 8
                            color: todayMa.containsMouse ? root.cSurface1 : root.cSurface0
                            Text {
                                anchors.centerIn: parent; text: "Today"
                                color: root.cText; font.family: root.fontMain; font.pixelSize: 11; font.weight: Font.DemiBold
                            }
                            MouseArea {
                                id: todayMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: root.goToToday()
                            }
                        }
                    }

                    Rectangle {
                        visible: !root.isSettingsView
                        readonly property bool atEnd: root.activeTab === "year" ? root.isCurrentYear() : (root.activeTab === "month" ? root.isCurrentMonth() : root.isTodaySelected())
                        width: 32; height: 32; radius: 10
                        opacity: atEnd ? 0.35 : 1.0
                        color: nextMa.containsMouse && !atEnd ? root.cSurface1 : root.cSurface0
                        Text { anchors.centerIn: parent; text: "󰅂"; color: root.cText; font.family: root.fontMain; font.pixelSize: 16 }
                        MouseArea {
                            id: nextMa; anchors.fill: parent; hoverEnabled: true; enabled: !parent.atEnd
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.shiftNav(1)
                        }
                    }

                    // Settings gear
                    Rectangle {
                        visible: root.viewMode === "focus" || root.viewMode === "battery"
                        width: 34; height: 34; radius: 10
                        color: root.isSettingsView ? root.cAccent : (gearMa.containsMouse ? root.cSurface1 : root.cSurface0)
                        Text {
                            anchors.centerIn: parent; text: "󰒓"
                            color: root.isSettingsView ? root.cCrust : root.cText
                            font.family: root.fontMain; font.pixelSize: 16
                        }
                        MouseArea {
                            id: gearMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: { root.toolStatusMsg = ""; root.isSettingsView = !root.isSettingsView; }
                        }
                    }

                    // Close button
                    Rectangle {
                        width: 34; height: 34; radius: 10
                        color: closeMa.containsMouse ? root.cRed : root.cSurface0
                        Text {
                            anchors.centerIn: parent; text: "✕"
                            color: closeMa.containsMouse ? root.cCrust : root.cText
                            font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.Bold
                        }
                        MouseArea {
                            id: closeMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: Qt.quit()
                        }
                    }
                }

                // ── CONTENT STACK ──
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // ═══════════════ BATTERY WELLBEING VIEW ═══════════════
                    BatteryView {
                        anchors.fill: parent
                        visible: !root.isSettingsView && root.viewMode === "battery"
                        active: visible
                        activeTab: root.activeTab
                        activeDate: root.activeDate
                        cSurface0: root.cSurface0
                        cSurface1: root.cSurface1
                        cMantle: root.cMantle
                        cCrust: root.cCrust
                        cText: root.cText
                        cSubtext: root.cSubtext
                        cAccent: root.cAccent
                        cDanger: root.cRed
                        cSuccess: root.cGreen
                        cInfo: root.cBlue
                        cWarn: root.cPeach
                        fontMain: root.fontMain
                    }

                    // ═══════════════ NETWORK VIEW ═══════════════
                    MetricView {
                        anchors.fill: parent
                        mode: "network"
                        visible: !root.isSettingsView && root.viewMode === "network"
                        active: visible
                        activeTab: root.activeTab
                        activeDate: root.activeDate
                        cSurface0: root.cSurface0
                        cSurface1: root.cSurface1
                        cMantle: root.cMantle
                        cCrust: root.cCrust
                        cText: root.cText
                        cSubtext: root.cSubtext
                        cAccent: root.cAccent
                        cDanger: root.cRed
                        cSuccess: root.cGreen
                        cInfo: root.cBlue
                        cWarn: root.cPeach
                        fontMain: root.fontMain
                    }

                    // ═══════════════ DISK VIEW ═══════════════
                    MetricView {
                        anchors.fill: parent
                        mode: "disk"
                        visible: !root.isSettingsView && root.viewMode === "disk"
                        active: visible
                        activeTab: root.activeTab
                        activeDate: root.activeDate
                        cSurface0: root.cSurface0
                        cSurface1: root.cSurface1
                        cMantle: root.cMantle
                        cCrust: root.cCrust
                        cText: root.cText
                        cSubtext: root.cSubtext
                        cAccent: root.cAccent
                        cDanger: root.cRed
                        cSuccess: root.cGreen
                        cInfo: root.cBlue
                        cWarn: root.cPeach
                        fontMain: root.fontMain
                    }

                    // ═══════════════ DAY VIEW ═══════════════
                    ColumnLayout {
                        anchors.fill: parent
                        visible: !root.isSettingsView && root.viewMode === "focus" && root.activeTab === "day"
                        spacing: 10

                        // Stats row
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: false
                            Layout.preferredHeight: 88
                            spacing: 10

                            Rectangle {
                                Layout.fillWidth: false; Layout.preferredWidth: 168; Layout.fillHeight: true
                                radius: 16; color: root.cMantle
                                Column {
                                    anchors.centerIn: parent; spacing: 3
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Daily average"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11 }
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: root.formatTime(root.averageSeconds); color: root.cText; font.family: root.fontMain; font.pixelSize: 20; font.weight: Font.Bold }
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: root.weekRange; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                }
                            }

                            Rectangle {
                                id: heroCard
                                Layout.fillWidth: true; Layout.fillHeight: true
                                radius: 16; color: root.cMantle
                                readonly property int diff: root.totalSeconds - root.yesterdaySeconds
                                readonly property bool overLimit: root.activeLimitSeconds > 0 && root.totalSeconds >= root.activeLimitSeconds

                                ColumnLayout {
                                    anchors.centerIn: parent
                                    width: parent.width - 32
                                    spacing: 2
                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: root.formatTime(root.totalSeconds)
                                        color: root.cText; font.family: root.fontMain; font.pixelSize: 32; font.weight: Font.Black
                                    }
                                    RowLayout {
                                        Layout.alignment: Qt.AlignHCenter; spacing: 4
                                        Text {
                                            visible: heroCard.diff !== 0 && (root.totalSeconds > 0 || root.yesterdaySeconds > 0)
                                            text: heroCard.diff > 0 ? "󰁝" : "󰁅"
                                            color: heroCard.diff > 0 ? root.cPeach : root.cGreen
                                            font.family: root.fontMain; font.pixelSize: 13
                                        }
                                        Text {
                                            text: root.deltaText(root.totalSeconds, root.yesterdaySeconds, "day")
                                            color: heroCard.diff === 0 ? root.cSubtext : (heroCard.diff > 0 ? root.cPeach : root.cGreen)
                                            font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Medium
                                        }
                                    }
                                    ColumnLayout {
                                        visible: root.activeLimitSeconds > 0
                                        Layout.fillWidth: true; Layout.topMargin: 4; spacing: 2
                                        Rectangle {
                                            Layout.fillWidth: true; height: 5; radius: 3; color: root.cSurface0
                                            Rectangle {
                                                height: parent.height; radius: 3
                                                width: parent.width * Math.min(1, root.totalSeconds / Math.max(1, root.activeLimitSeconds))
                                                color: heroCard.overLimit ? root.cRed : root.cAccent
                                            }
                                        }
                                        Text {
                                            Layout.alignment: Qt.AlignHCenter
                                            text: heroCard.overLimit
                                                ? ("Limit reached (" + root.formatTime(root.activeLimitSeconds) + ")")
                                                : (root.formatTime(root.totalSeconds) + " / " + root.formatTime(root.activeLimitSeconds) + " daily limit")
                                            color: heroCard.overLimit ? root.cRed : root.cSubtext
                                            font.family: root.fontMain; font.pixelSize: 9
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: false; Layout.preferredWidth: 168; Layout.fillHeight: true
                                radius: 16; color: root.cMantle
                                Column {
                                    anchors.centerIn: parent; spacing: 3
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Peak hour"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11 }
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: root.peakHourToday; color: root.cText; font.family: root.fontMain; font.pixelSize: 14; font.weight: Font.Bold }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: "Streak: " + root.streakCurrent + "d  ·  Top " + root.dayTopShare + "%"
                                        color: root.cAccent; font.family: root.fontMain; font.pixelSize: 9
                                    }
                                }
                            }
                        }

                        // Today's 24-Hour Activity Bar Chart (purely daily!)
                        Rectangle {
                            id: dayHourlyCard
                            Layout.fillWidth: true
                            Layout.fillHeight: false
                            Layout.preferredHeight: 170
                            radius: 16; color: root.cMantle
                            property int hoverHour: -1

                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 14; spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: root.selectedAppClass !== ""
                                            ? ("HOURLY ACTIVITY · " + root.selectedAppName.toUpperCase())
                                            : "HOURLY ACTIVITY"
                                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.3; font.weight: Font.Bold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: dayHourlyCard.hoverHour >= 0
                                            ? (root.formatHour(dayHourlyCard.hoverHour) + " - " + root.formatHour(dayHourlyCard.hoverHour + 1) + " · " + root.formatTime(root.hourly24[dayHourlyCard.hoverHour] || 0))
                                            : (root.dayAppsCount + " apps active today")
                                        color: root.cAccent; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true; Layout.fillHeight: true; spacing: 5
                                    Repeater {
                                        model: 24
                                        Item {
                                            required property int index
                                            Layout.fillWidth: true; Layout.fillHeight: true
                                            ColumnLayout {
                                                anchors.fill: parent; spacing: 4
                                                Item {
                                                    Layout.fillWidth: true; Layout.fillHeight: true
                                                    Rectangle {
                                                        anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                                                        width: Math.max(8, parent.width * 0.72)
                                                        readonly property real val: root.hourly24[index] || 0
                                                        height: val > 0 ? Math.max(4, (val / root.maxHourly) * parent.height) : 3
                                                        radius: 4
                                                        color: dayHourlyCard.hoverHour === index ? root.cText : (val > 0 ? root.cAccent : root.cSurface0)
                                                        Behavior on height { NumberAnimation { duration: 250; easing.type: Easing.OutQuint } }
                                                    }
                                                }
                                                Text {
                                                    Layout.alignment: Qt.AlignHCenter
                                                    text: index % 3 === 0 ? root.formatHour(index).replace(":00", "") : ""
                                                    color: dayHourlyCard.hoverHour === index ? root.cText : root.cSubtext
                                                    font.family: root.fontMain; font.pixelSize: 9
                                                }
                                            }
                                            MouseArea {
                                                anchors.fill: parent; hoverEnabled: true
                                                onEntered: dayHourlyCard.hoverHour = index
                                                onExited: if (dayHourlyCard.hoverHour === index) dayHourlyCard.hoverHour = -1
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Time of day strip
                        TodStrip { tod: root.dayTod; heading: "TODAY TIME OF DAY" }

                        // App list / filtered 24h chart
                        Rectangle {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            radius: 16; color: root.cMantle; clip: true
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 12; spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text {
                                        text: root.selectedAppClass !== "" ? ("HOURLY ACTIVITY · " + root.selectedAppName.toUpperCase()) : "APPS TODAY"
                                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.4; font.weight: Font.Bold
                                    }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        visible: root.selectedAppClass !== ""
                                        text: "Clear filter (Esc)"
                                        color: root.cAccent; font.family: root.fontMain; font.pixelSize: 11
                                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.clearSelectedApp() }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true; Layout.fillHeight: true; spacing: 4
                                    visible: root.selectedAppClass !== ""
                                    Repeater {
                                        model: 24
                                        ColumnLayout {
                                            required property int index
                                            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 4
                                            Item {
                                                Layout.fillWidth: true; Layout.fillHeight: true
                                                Rectangle {
                                                    anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                                                    width: Math.max(6, parent.width * 0.7)
                                                    readonly property real val: root.hourly24[index] || 0
                                                    height: val > 0 ? Math.max(4, (val / root.maxHourly) * parent.height) : 2
                                                    radius: 4
                                                    color: val > 0 ? root.cAccent : root.cSurface0
                                                }
                                            }
                                            Text {
                                                Layout.alignment: Qt.AlignHCenter
                                                text: index % 3 === 0 ? String(index).padStart(2, "0") : ""
                                                color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9
                                            }
                                        }
                                    }
                                }
                                AppListControls { visible: root.selectedAppClass === ""; sourceList: root.apps }
                                ListView {
                                    id: dailyAppList
                                    visible: root.selectedAppClass === ""
                                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 120
                                    clip: true; spacing: 5; interactive: true; boundsBehavior: Flickable.StopAtBounds
                                    model: root.filteredSortedApps(root.apps)
                                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 4 }
                                    Text {
                                        anchors.centerIn: parent; visible: dailyAppList.count === 0
                                        text: "No tracked app activity on this day."
                                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 12
                                    }
                                    delegate: AppRow {}
                                }
                            }
                        }
                    }

                    // ═══════════════ WEEK VIEW (FIXED HEATMAP) ═══════════════
                    ColumnLayout {
                        anchors.fill: parent
                        visible: !root.isSettingsView && root.viewMode === "focus" && root.activeTab === "week"
                        spacing: 10

                        Rectangle {
                            id: weekHeatCard
                            Layout.fillWidth: true
                            Layout.fillHeight: false
                            Layout.preferredHeight: 264
                            radius: 16; color: root.cMantle
                            readonly property real gap: 4
                            property int hoverDay: -1
                            property int hoverHour: -1

                            function dayLabelFor(idx) {
                                const map = { Mon: "Monday", Tue: "Tuesday", Wed: "Wednesday", Thu: "Thursday", Fri: "Friday", Sat: "Saturday", Sun: "Sunday" };
                                const item = root.weekData[idx];
                                return (item && item.day && map[item.day]) ? map[item.day] : (root.dayNamesFull[idx] || "");
                            }
                            function cellVal(d, h) {
                                let row = root.weekHeatmap[d];
                                return (Array.isArray(row) && row[h]) ? Number(row[h]) : 0;
                            }
                            function cellCol(val) {
                                return root.heatmapColor(val, root.maxWeekHour);
                            }

                            RowLayout {
                                anchors.fill: parent; anchors.margins: 14; spacing: 14

                                // Heatmap takes ALL remaining width
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true; Layout.fillHeight: true; spacing: 8

                                        Column {
                                            id: wkDayLabels
                                            Layout.fillWidth: false; Layout.preferredWidth: 62; Layout.fillHeight: true
                                            spacing: weekHeatCard.gap
                                            Repeater {
                                                model: 7
                                                Text {
                                                    required property int index
                                                    readonly property bool isTarget: root.weekData[index] ? !!root.weekData[index].is_target : false
                                                    width: wkDayLabels.width
                                                    height: (wkDayLabels.height - weekHeatCard.gap * 6) / 7
                                                    verticalAlignment: Text.AlignVCenter
                                                    text: weekHeatCard.dayLabelFor(index)
                                                    color: (isTarget || weekHeatCard.hoverDay === index) ? root.cText : root.cSubtext
                                                    font.family: root.fontMain; font.pixelSize: 10
                                                    font.weight: (isTarget || weekHeatCard.hoverDay === index) ? Font.Bold : Font.Normal
                                                    MouseArea {
                                                        anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                                        onClicked: if (root.weekData[index]) root.changeToDate(root.weekData[index].date)
                                                    }
                                                }
                                            }
                                        }

                                        Item {
                                            id: heatGrid
                                            Layout.fillWidth: true; Layout.fillHeight: true
                                            readonly property real cellW: (width - weekHeatCard.gap * 23) / 24
                                            readonly property real cellH: (height - weekHeatCard.gap * 6) / 7

                                            Repeater {
                                                model: 168
                                                Rectangle {
                                                    required property int index
                                                    readonly property int dayIdx: Math.floor(index / 24)
                                                    readonly property int hourIdx: index % 24
                                                    readonly property real val: weekHeatCard.cellVal(dayIdx, hourIdx)
                                                    x: hourIdx * (heatGrid.cellW + weekHeatCard.gap)
                                                    y: dayIdx * (heatGrid.cellH + weekHeatCard.gap)
                                                    width: heatGrid.cellW
                                                    height: heatGrid.cellH
                                                    radius: Math.min(width, height) * 0.25
                                                    color: weekHeatCard.cellCol(val)
                                                    border.width: (weekHeatCard.hoverDay === dayIdx && weekHeatCard.hoverHour === hourIdx) ? 1.5 : 1
                                                    border.color: (weekHeatCard.hoverDay === dayIdx && weekHeatCard.hoverHour === hourIdx) ? root.cText : (val > 0 ? "transparent" : Qt.rgba(1, 1, 1, 0.08))
                                                    Behavior on color { ColorAnimation { duration: 250 } }
                                                }
                                            }

                                            MouseArea {
                                                anchors.fill: parent; hoverEnabled: true
                                                function upd(mx, my) {
                                                    let h = Math.floor(mx / (heatGrid.cellW + weekHeatCard.gap));
                                                    let d = Math.floor(my / (heatGrid.cellH + weekHeatCard.gap));
                                                    weekHeatCard.hoverHour = (h >= 0 && h < 24) ? h : -1;
                                                    weekHeatCard.hoverDay = (d >= 0 && d < 7) ? d : -1;
                                                }
                                                onPositionChanged: m => upd(m.x, m.y)
                                                onEntered: upd(mouseX, mouseY)
                                                onExited: { weekHeatCard.hoverHour = -1; weekHeatCard.hoverDay = -1; }
                                            }

                                            Rectangle {
                                                readonly property bool active: weekHeatCard.hoverDay >= 0 && weekHeatCard.hoverHour >= 0
                                                readonly property real val: active ? weekHeatCard.cellVal(weekHeatCard.hoverDay, weekHeatCard.hoverHour) : 0
                                                visible: active; z: 10
                                                width: tipTxt.implicitWidth + 16; height: tipTxt.implicitHeight + 10; radius: 8
                                                color: root.cCrust; border.width: 1; border.color: "#33e6eaf2"
                                                x: Math.max(0, Math.min(heatGrid.width - width, (weekHeatCard.hoverHour + 0.5) * (heatGrid.cellW + weekHeatCard.gap) - width / 2))
                                                y: Math.max(0, weekHeatCard.hoverDay * (heatGrid.cellH + weekHeatCard.gap) - height - 4)
                                                Text {
                                                    id: tipTxt; anchors.centerIn: parent
                                                    color: root.cText; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                                                    text: parent.active
                                                        ? (weekHeatCard.dayLabelFor(weekHeatCard.hoverDay) + "  " + root.formatHour(weekHeatCard.hoverHour) + " - " + root.formatHour(weekHeatCard.hoverHour + 1) + "  " + root.formatTime(parent.val)
                                                            + (root.weekData[weekHeatCard.hoverDay] ? ("  ·  Day: " + root.formatTime(Number(root.weekData[weekHeatCard.hoverDay].total) || 0)) : ""))
                                                        : ""
                                                }
                                            }
                                        }

                                        Column {
                                            id: wkDayTotals
                                            Layout.fillWidth: false; Layout.preferredWidth: 48; Layout.fillHeight: true
                                            spacing: weekHeatCard.gap
                                            Repeater {
                                                model: 7
                                                Text {
                                                    required property int index
                                                    readonly property bool isTarget: root.weekData[index] ? !!root.weekData[index].is_target : false
                                                    readonly property real dayTotal: root.weekData[index] ? (Number(root.weekData[index].total) || 0) : 0
                                                    width: wkDayTotals.width
                                                    height: (wkDayTotals.height - weekHeatCard.gap * 6) / 7
                                                    verticalAlignment: Text.AlignVCenter
                                                    horizontalAlignment: Text.AlignRight
                                                    text: dayTotal > 0 ? root.formatTime(dayTotal) : "—"
                                                    color: (isTarget || weekHeatCard.hoverDay === index) ? root.cText : (dayTotal > 0 ? root.cSubtext : Qt.alpha(root.cSubtext, 0.45))
                                                    font.family: root.fontMain; font.pixelSize: 10
                                                    font.weight: (isTarget || weekHeatCard.hoverDay === index) ? Font.Bold : Font.DemiBold
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 8
                                        Item { Layout.fillWidth: false; Layout.preferredWidth: wkDayLabels.width; Layout.preferredHeight: 14 }
                                        Item {
                                            Layout.fillWidth: true; Layout.preferredHeight: 14
                                            Repeater {
                                                model: [0, 6, 12, 18, 23]
                                                Text {
                                                    required property int modelData
                                                    x: Math.min(parent.width - implicitWidth, modelData * (heatGrid.cellW + weekHeatCard.gap))
                                                    text: root.formatHour(modelData)
                                                    color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9
                                                }
                                            }
                                        }
                                        Item { Layout.fillWidth: false; Layout.preferredWidth: wkDayTotals.width; Layout.preferredHeight: 14 }
                                    }

                                    RowLayout {
                                        Layout.alignment: Qt.AlignRight; spacing: 4
                                        Text { text: "Less"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                        Repeater {
                                            model: [0, 1, 2, 3, 4, 5]
                                            Rectangle {
                                                required property int modelData
                                                width: 11; height: 11; radius: 3
                                                color: root.heatmapColorForLevel(modelData)
                                                border.width: modelData === 0 ? 1 : 0
                                                border.color: Qt.rgba(1, 1, 1, 0.10)
                                            }
                                        }
                                        Text { text: "More"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                    }
                                }

                                // Fixed-width right summary column (fixes squished heatmap!)
                                ColumnLayout {
                                    Layout.fillWidth: false
                                    Layout.minimumWidth: 164
                                    Layout.preferredWidth: 164
                                    Layout.maximumWidth: 164
                                    Layout.fillHeight: true
                                    spacing: 8

                                    Repeater {
                                        model: [
                                            { label: "Daily average", value: root.formatTime(root.averageSeconds), sub: root.weekAppsCount + " apps used", sz: 18 },
                                            { label: "Week total", value: root.formatTime(root.weekTotalSeconds), sub: root.deltaText(root.weekTotalSeconds, root.weekPrevTotal, "week"), sz: 18 },
                                            { label: "Peak hours", value: root.peakUsageStr, sub: "Best: " + root.shortDate(root.weekBestDay.date), sz: 13 }
                                        ]
                                        Rectangle {
                                            required property var modelData
                                            Layout.fillWidth: true; Layout.fillHeight: true
                                            radius: 12; color: root.cSurface0
                                            Column {
                                                anchors.centerIn: parent; width: parent.width - 14; spacing: 3
                                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: root.cText; font.family: root.fontMain; font.pixelSize: modelData.sz; font.weight: Font.Bold }
                                                Text { anchors.horizontalCenter: parent.horizontalCenter; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.sub; color: root.cAccent; font.family: root.fontMain; font.pixelSize: 9 }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Week analytics pills
                        RowLayout {
                            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 54; spacing: 10
                            Repeater {
                                model: [
                                    { label: "WEEKDAY AVG", value: root.formatTime(root.weekWeekdayAvg), col: root.cBlue },
                                    { label: "WEEKEND AVG", value: root.formatTime(root.weekWeekendAvg), col: root.cPeach },
                                    { label: "BUSIEST DAY", value: root.weekBestDay.seconds > 0 ? (root.shortDate(root.weekBestDay.date) + " · " + root.formatTime(root.weekBestDay.seconds)) : "—", col: root.cGreen }
                                ]
                                Rectangle {
                                    required property var modelData
                                    Layout.fillWidth: true; Layout.fillHeight: true; radius: 13; color: root.cMantle
                                    Column {
                                        anchors.centerIn: parent; spacing: 2
                                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9; font.letterSpacing: 1.2; font.weight: Font.Bold }
                                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.Bold }
                                    }
                                }
                            }
                        }

                        TodStrip { tod: root.weekTod; heading: "WEEK TIME OF DAY" }

                        Rectangle {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            radius: 16; color: root.cMantle; clip: true
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 12; spacing: 8
                                Text { text: "APPS THIS WEEK"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.4; font.weight: Font.Bold }
                                AppListControls { sourceList: root.weekApps }
                                ListView {
                                    id: weekAppList
                                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 120
                                    clip: true; spacing: 5; interactive: true; boundsBehavior: Flickable.StopAtBounds
                                    model: root.filteredSortedApps(root.weekApps)
                                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 4 }
                                    delegate: AppRow {}
                                }
                            }
                        }
                    }

                    // ═══════════════ MONTH VIEW ═══════════════
                    ColumnLayout {
                        anchors.fill: parent
                        visible: !root.isSettingsView && root.viewMode === "focus" && root.activeTab === "month"
                        spacing: 10

                        // 5 Monthly stat cards
                        RowLayout {
                            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 80; spacing: 8
                            Repeater {
                                model: [
                                    { label: "MONTH TOTAL", value: root.formatTime(root.monthTotal), sub: root.deltaText(root.monthTotal, root.monthPrevTotal, "month"), col: root.cAccent },
                                    { label: "ACTIVE AVG", value: root.formatTime(root.monthAvgActive), sub: root.monthActiveDays + " / " + root.monthDaysInMonth + " days", col: root.cBlue },
                                    { label: "BEST DAY", value: root.monthBestDay.seconds > 0 ? root.formatTime(root.monthBestDay.seconds) : "—", sub: root.shortDate(root.monthBestDay.date), col: root.cGreen },
                                    { label: "LONGEST STREAK", value: root.monthLongestStreak + " days", sub: "Current: " + root.streakCurrent + "d", col: root.cPeach },
                                    { label: "WD / WE AVG", value: root.formatTime(root.monthWeekdayAvg), sub: "WE: " + root.formatTime(root.monthWeekendAvg), col: root.cText }
                                ]
                                Rectangle {
                                    required property var modelData
                                    Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: root.cMantle
                                    Column {
                                        anchors.centerIn: parent; width: parent.width - 12; spacing: 3
                                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: root.fontMain; font.pixelSize: 16; font.weight: Font.Black }
                                        Text { anchors.horizontalCenter: parent.horizontalCenter; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.sub; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                    }
                                }
                            }
                        }

                        // Calendar grid + Daily trend bar chart
                        RowLayout {
                            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 226; spacing: 10

                            // Full Month Calendar Heatmap
                            Rectangle {
                                id: fullMonthCard
                                Layout.fillWidth: false; Layout.preferredWidth: 318; Layout.fillHeight: true
                                radius: 16; color: root.cMantle
                                property string hoverDate: ""
                                property int hoverSecs: 0

                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 12; spacing: 6
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text { text: "CALENDAR HEATMAP"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                                        Item { Layout.fillWidth: true }
                                        Text {
                                            text: fullMonthCard.hoverDate !== "" ? (root.shortDate(fullMonthCard.hoverDate) + " · " + root.formatTime(fullMonthCard.hoverSecs)) : ("Peak: " + root.monthPeakHour)
                                            color: root.cAccent; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                                        }
                                    }
                                    Grid {
                                        Layout.alignment: Qt.AlignHCenter; columns: 7; spacing: 5
                                        Repeater {
                                            model: ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
                                            Text { required property string modelData; width: 34; horizontalAlignment: Text.AlignHCenter; text: modelData; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                        }
                                    }
                                    Grid {
                                        Layout.alignment: Qt.AlignHCenter; columns: 7; spacing: 5
                                        Repeater {
                                            model: root.monthData
                                            Rectangle {
                                                required property var modelData
                                                width: 34; height: 27; radius: 6
                                                readonly property real tot: Number(modelData.total)
                                                readonly property bool valid: tot !== -1
                                                visible: valid
                                                color: root.heatmapColor(tot, root.maxMonth)
                                                border.width: modelData.is_target ? 1.5 : (tot <= 0 ? 1 : 0)
                                                border.color: modelData.is_target ? root.cText : Qt.rgba(1, 1, 1, 0.08)
                                                Text {
                                                    anchors.centerIn: parent
                                                    text: modelData.date ? String(Number(String(modelData.date).slice(8, 10))) : ""
                                                    color: root.heatmapTextColor(parent.tot, root.maxMonth)
                                                    font.family: root.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                                                }
                                                MouseArea {
                                                    anchors.fill: parent; hoverEnabled: true; enabled: parent.valid; cursorShape: Qt.PointingHandCursor
                                                    onEntered: { fullMonthCard.hoverDate = String(modelData.date || ""); fullMonthCard.hoverSecs = Math.max(0, Number(modelData.total) || 0); }
                                                    onExited: if (fullMonthCard.hoverDate === String(modelData.date || "")) { fullMonthCard.hoverDate = ""; fullMonthCard.hoverSecs = 0; }
                                                    onClicked: root.changeToDate(modelData.date)
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Daily Trend Bar Chart (all days of month)
                            Rectangle {
                                id: monthTrendCard
                                Layout.fillWidth: true; Layout.fillHeight: true
                                radius: 16; color: root.cMantle
                                property int hoverDayIdx: -1

                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 12; spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text { text: "DAILY TREND"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                                        Item { Layout.fillWidth: true }
                                        Text {
                                            text: monthTrendCard.hoverDayIdx >= 0 && root.monthSeries[monthTrendCard.hoverDayIdx]
                                                ? (root.shortDate(root.monthSeries[monthTrendCard.hoverDayIdx].date) + " · " + root.formatTime(root.monthSeries[monthTrendCard.hoverDayIdx].seconds))
                                                : (root.monthApps.length + " apps this month")
                                            color: root.cAccent; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                                        Repeater {
                                            model: root.monthSeries
                                            Item {
                                                required property var modelData
                                                required property int index
                                                Layout.fillWidth: true; Layout.fillHeight: true

                                                ColumnLayout {
                                                    anchors.fill: parent; spacing: 3
                                                    Item {
                                                        Layout.fillWidth: true; Layout.fillHeight: true
                                                        Rectangle {
                                                            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                                                            width: Math.max(4, parent.width - 2)
                                                            readonly property real val: Number(modelData.seconds) || 0
                                                            height: val > 0 ? Math.max(4, (val / root.maxMonthSeries) * parent.height) : 2
                                                            radius: 3
                                                            color: modelData.is_target ? root.cText
                                                                : (val > 0 ? (modelData.is_weekend ? root.cPeach : root.cAccent) : root.cSurface0)
                                                        }
                                                    }
                                                    Text {
                                                        Layout.alignment: Qt.AlignHCenter
                                                        text: (modelData.day === 1 || modelData.day % 5 === 0) ? String(modelData.day) : ""
                                                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 8
                                                    }
                                                }
                                                MouseArea {
                                                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                    onEntered: monthTrendCard.hoverDayIdx = index
                                                    onExited: if (monthTrendCard.hoverDayIdx === index) monthTrendCard.hoverDayIdx = -1
                                                    onClicked: root.changeToDate(modelData.date)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        TodStrip { tod: root.monthTod; heading: "MONTH TIME OF DAY" }

                        // Top apps this month
                        Rectangle {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            radius: 16; color: root.cMantle; clip: true
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 12; spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "APPS THIS MONTH"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.4; font.weight: Font.Bold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "Xd = active days"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                }
                                AppListControls { sourceList: root.monthApps }
                                ListView {
                                    id: monthAppList
                                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 120
                                    clip: true; spacing: 5; interactive: true; boundsBehavior: Flickable.StopAtBounds
                                    model: root.filteredSortedApps(root.monthApps)
                                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 4 }
                                    Text {
                                        anchors.centerIn: parent; visible: monthAppList.count === 0
                                        text: "No tracked app activity this month."
                                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 12
                                    }
                                    delegate: AppRow { showDays: true }
                                }
                            }
                        }
                    }

                    // ═══════════════ YEAR VIEW ═══════════════
                    ColumnLayout {
                        anchors.fill: parent
                        visible: !root.isSettingsView && root.viewMode === "focus" && root.activeTab === "year"
                        spacing: 10

                        // 5 Yearly stat cards
                        RowLayout {
                            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 78; spacing: 8
                            Repeater {
                                model: [
                                    { label: "YEAR TOTAL", value: root.formatTime(root.yearTotal), sub: root.deltaText(root.yearTotal, root.yearPrevTotal, "year"), col: root.cAccent },
                                    { label: "ACTIVE AVG", value: root.formatTime(root.yearAvgActive), sub: root.yearActiveDays + " / " + root.yearDaysInYear + " days", col: root.cBlue },
                                    { label: "BEST MONTH", value: root.yearBestMonth.seconds > 0 ? root.yearBestMonth.label : "—", sub: root.yearBestMonth.seconds > 0 ? root.formatTime(root.yearBestMonth.seconds) : "", col: root.cGreen },
                                    { label: "BEST DAY", value: root.yearBestDay.seconds > 0 ? root.formatTime(root.yearBestDay.seconds) : "—", sub: root.shortDate(root.yearBestDay.date), col: root.cPeach },
                                    { label: "LONGEST STREAK", value: root.yearLongestStreak + " days", sub: "WD: " + root.formatTime(root.yearWeekdayAvg) + " · WE: " + root.formatTime(root.yearWeekendAvg), col: root.cText }
                                ]
                                Rectangle {
                                    required property var modelData
                                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.fillHeight: true; radius: 14; color: root.cMantle
                                    ColumnLayout {
                                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; anchors.topMargin: 8; anchors.bottomMargin: 8; spacing: 2
                                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.label; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.value; color: modelData.col; font.family: root.fontMain; font.pixelSize: 16; font.weight: Font.Black }
                                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.sub; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                    }
                                }
                            }
                        }

                        // GitHub-style 53x7 Contribution Heatmap
                        Rectangle {
                            id: yearHeatCard
                            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 146
                            radius: 16; color: root.cMantle
                            property string hoverDate: ""
                            property int hoverSecs: 0

                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 12; spacing: 6
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "YEAR CONTRIBUTION HEATMAP"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                                    Item { Layout.fillWidth: true }
                                    Text {
                                        text: yearHeatCard.hoverDate !== ""
                                            ? (root.shortDate(yearHeatCard.hoverDate) + " · " + root.formatTime(yearHeatCard.hoverSecs))
                                            : (root.yearActiveDays + " active days in " + root.yearNum)
                                        color: root.cAccent; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                                    Repeater {
                                        model: root.yearHeatmap
                                        ColumnLayout {
                                            required property var modelData
                                            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                                            Repeater {
                                                model: modelData
                                                Rectangle {
                                                    required property var modelData
                                                    Layout.fillWidth: true; Layout.fillHeight: true
                                                    radius: 3
                                                    readonly property bool valid: !!modelData.valid
                                                    readonly property real secs: Number(modelData.seconds) || 0
                                                    readonly property bool isHovered: yearHeatCard.hoverDate === String(modelData.date || "") && valid
                                                    visible: valid
                                                    color: root.heatmapColor(secs, root.maxYearDay)
                                                    border.width: isHovered ? 1.5 : (secs <= 0 ? 1 : 0)
                                                    border.color: isHovered ? root.cText : Qt.rgba(1, 1, 1, 0.08)
                                                    MouseArea {
                                                        anchors.fill: parent; hoverEnabled: true; enabled: parent.valid; cursorShape: Qt.PointingHandCursor
                                                        onEntered: { yearHeatCard.hoverDate = String(modelData.date || ""); yearHeatCard.hoverSecs = Math.max(0, Number(modelData.seconds) || 0); }
                                                        onExited: if (yearHeatCard.hoverDate === String(modelData.date || "")) { yearHeatCard.hoverDate = ""; yearHeatCard.hoverSecs = 0; }
                                                        onClicked: root.changeToDate(modelData.date)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // 12-month bars + Day-of-week averages
                        RowLayout {
                            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 146; spacing: 10

                            Rectangle {
                                id: yearMonthsCard
                                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: root.cMantle
                                property int hoverIdx: -1
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 12; spacing: 6
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text { text: "MONTHLY TOTALS"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                                        Item { Layout.fillWidth: true }
                                        Text {
                                            text: yearMonthsCard.hoverIdx >= 0 && root.yearMonths[yearMonthsCard.hoverIdx]
                                                ? (root.yearMonths[yearMonthsCard.hoverIdx].label + " · " + root.formatTime(root.yearMonths[yearMonthsCard.hoverIdx].seconds) + " (" + root.yearMonths[yearMonthsCard.hoverIdx].active_days + "d)")
                                                : "Click a month to open"
                                            color: root.cAccent; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                                        }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true; Layout.fillHeight: true; spacing: 6
                                        Repeater {
                                            model: root.yearMonths
                                            Item {
                                                required property var modelData
                                                required property int index
                                                Layout.fillWidth: true; Layout.fillHeight: true
                                                ColumnLayout {
                                                    anchors.fill: parent; spacing: 3
                                                    Item {
                                                        Layout.fillWidth: true; Layout.fillHeight: true
                                                        Rectangle {
                                                            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                                                            width: Math.min(34, parent.width - 2)
                                                            readonly property real val: Number(modelData.seconds) || 0
                                                            height: val > 0 ? Math.max(4, (val / root.maxYearMonth) * parent.height) : 2
                                                            radius: 4
                                                            color: modelData.month === root.yearBestMonth.month ? root.cGreen : (val > 0 ? root.cAccent : root.cSurface0)
                                                        }
                                                    }
                                                    Text { Layout.alignment: Qt.AlignHCenter; text: modelData.label; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                                }
                                                MouseArea {
                                                    anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                                    onEntered: yearMonthsCard.hoverIdx = index
                                                    onExited: if (yearMonthsCard.hoverIdx === index) yearMonthsCard.hoverIdx = -1
                                                    onClicked: {
                                                        let d = root.parseIsoDate(modelData.date);
                                                        if (d && d.getTime() <= (new Date()).getTime()) {
                                                            root.activeDate = d;
                                                            root.activeTab = "month";
                                                            root.refreshStats();
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: false; Layout.preferredWidth: 264; Layout.fillHeight: true; radius: 16; color: root.cMantle
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 12; spacing: 6
                                    Text { text: "DAY OF WEEK AVG"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                                    RowLayout {
                                        Layout.fillWidth: true; Layout.fillHeight: true; spacing: 6
                                        Repeater {
                                            model: root.yearDowAvg
                                            ColumnLayout {
                                                required property var modelData
                                                required property int index
                                                Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                                                Item {
                                                    Layout.fillWidth: true; Layout.fillHeight: true
                                                    Rectangle {
                                                        anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
                                                        width: Math.min(24, parent.width - 2)
                                                        readonly property real val: Number(modelData.avg) || 0
                                                        height: val > 0 ? Math.max(4, (val / root.maxYearDow) * parent.height) : 2
                                                        radius: 4
                                                        color: index >= 5 ? root.cPeach : (val > 0 ? root.cBlue : root.cSurface0)
                                                    }
                                                }
                                                Text { Layout.alignment: Qt.AlignHCenter; text: modelData.day.slice(0, 2); color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        TodStrip { tod: root.yearTod; heading: "YEAR TIME OF DAY" }

                        // Top apps this year (scrollable)
                        Rectangle {
                            Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 150
                            radius: 16; color: root.cMantle; clip: true
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 12; spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: "APPS IN " + root.yearNum; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10; font.letterSpacing: 1.4; font.weight: Font.Bold }
                                    Item { Layout.fillWidth: true }
                                    Text { text: root.yearApps.length + " apps · scroll for more"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9 }
                                }
                                AppListControls { sourceList: root.yearApps }
                                ListView {
                                    id: yearAppList
                                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 110
                                    clip: true; spacing: 5; interactive: true; boundsBehavior: Flickable.StopAtBounds
                                    model: root.filteredSortedApps(root.yearApps)
                                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 4 }
                                    Text {
                                        anchors.centerIn: parent; visible: yearAppList.count === 0
                                        text: "No tracked app activity this year."
                                        color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 12
                                    }
                                    delegate: AppRow { showDays: true }
                                }
                            }
                        }
                    }

                    // ═══════════════ BATTERY SETTINGS VIEW ═══════════════
                    BatterySettingsView {
                        anchors.fill: parent
                        visible: root.isSettingsView && root.isBatteryMode
                        active: visible
                        cSurface0: root.cSurface0
                        cSurface1: root.cSurface1
                        cMantle: root.cMantle
                        cCrust: root.cCrust
                        cText: root.cText
                        cSubtext: root.cSubtext
                        cAccent: root.cAccent
                        cDanger: root.cRed
                        cSuccess: root.cGreen
                        cInfo: root.cBlue
                        cWarn: root.cPeach
                        fontMain: root.fontMain
                    }

                    // ═══════════════ SETTINGS VIEW ═══════════════
                    Flickable {
                        anchors.fill: parent
                        visible: root.isSettingsView && !root.isBatteryMode
                        contentHeight: settingsCol.implicitHeight + 16
                        clip: true

                        ColumnLayout {
                            id: settingsCol
                            width: parent.width
                            spacing: 10

                            // All-time overview card (fixed truncation!)
                            Rectangle {
                                Layout.fillWidth: true; height: 76; radius: 14; color: root.cMantle
                                RowLayout {
                                    anchors.fill: parent; anchors.leftMargin: 16; anchors.rightMargin: 16; anchors.topMargin: 12; anchors.bottomMargin: 12; spacing: 14
                                    Repeater {
                                        model: [
                                            { label: "ALL-TIME TRACKED", value: root.formatTime(root.allTimeTotal) },
                                            { label: "DAYS LOGGED", value: root.allTimeDays + " days" },
                                            { label: "CURRENT STREAK", value: root.streakCurrent + " days" },
                                            { label: "TOP APP", value: root.allTimeTopApp ? root.allTimeTopApp.name : "—" },
                                            { label: "DATABASE", value: root.formatDbSize(root.dbSizeKb) }
                                        ]
                                        ColumnLayout {
                                            required property var modelData
                                            Layout.fillWidth: true; Layout.minimumWidth: 0; spacing: 3
                                            Text {
                                                Layout.fillWidth: true; elide: Text.ElideRight
                                                text: modelData.label; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold
                                            }
                                            Text {
                                                Layout.fillWidth: true; elide: Text.ElideRight
                                                text: modelData.value; color: root.cAccent; font.family: root.fontMain; font.pixelSize: 14; font.weight: Font.Bold
                                            }
                                        }
                                    }
                                }
                            }

                            // Overall daily limit + presets
                            Rectangle {
                                Layout.fillWidth: true; height: 104; radius: 14; color: root.cMantle
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 8
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 2
                                            Text { text: "Overall daily limit"; color: root.cText; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.DemiBold }
                                            Text { text: "Sends a critical notification when total daily usage hits this target"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                        }
                                        Rectangle {
                                            width: 30; height: 30; radius: 8; color: root.cSurface0
                                            Text { anchors.centerIn: parent; text: "−"; color: root.cText; font.family: root.fontMain; font.pixelSize: 15 }
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.setOverallLimit(root.overallLimitSeconds - 900) }
                                        }
                                        Text {
                                            Layout.preferredWidth: 74; horizontalAlignment: Text.AlignHCenter
                                            text: root.overallLimitSeconds <= 0 ? "Off" : root.formatTime(root.overallLimitSeconds)
                                            color: root.overallLimitSeconds > 0 ? root.cAccent : root.cSubtext
                                            font.family: root.fontMain; font.pixelSize: 12; font.weight: Font.Bold
                                        }
                                        Rectangle {
                                            width: 30; height: 30; radius: 8; color: root.cSurface0
                                            Text { anchors.centerIn: parent; text: "+"; color: root.cText; font.family: root.fontMain; font.pixelSize: 15 }
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.setOverallLimit(root.overallLimitSeconds + 900) }
                                        }
                                    }
                                    RowLayout {
                                        spacing: 6
                                        Text { text: "Presets:"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                        Repeater {
                                            model: [
                                                { label: "Off", secs: 0 },
                                                { label: "2h", secs: 7200 },
                                                { label: "4h", secs: 14400 },
                                                { label: "6h", secs: 21600 },
                                                { label: "8h", secs: 28800 },
                                                { label: "10h", secs: 36000 }
                                            ]
                                            Rectangle {
                                                required property var modelData
                                                width: 46; height: 24; radius: 7
                                                color: root.overallLimitSeconds === modelData.secs ? root.cAccent : root.cSurface0
                                                Text {
                                                    anchors.centerIn: parent; text: modelData.label
                                                    color: root.overallLimitSeconds === modelData.secs ? root.cCrust : root.cText
                                                    font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Bold
                                                }
                                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.setOverallLimit(modelData.secs) }
                                            }
                                        }
                                    }
                                }
                            }

                            // Per-app limits with quick presets
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: Math.max(88, 66 + Object.keys(root.appLimits).length * 46)
                                radius: 14; color: root.cMantle
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 2
                                            Text { text: "Per-app daily limits"; color: root.cText; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.DemiBold }
                                            Text { text: "Set daily budgets for individual apps"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                        }
                                        Rectangle {
                                            width: 30; height: 30; radius: 8; color: root.cAccent
                                            Text { anchors.centerIn: parent; text: "+"; color: root.cCrust; font.family: root.fontMain; font.pixelSize: 16; font.weight: Font.Bold }
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.pickerQuery = ""; root.appPickerMode = "limit"; } }
                                        }
                                    }
                                    Text { visible: Object.keys(root.appLimits).length === 0; text: "No app limits set yet."; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11 }
                                    Repeater {
                                        model: Object.keys(root.appLimits)
                                        RowLayout {
                                            required property string modelData
                                            Layout.fillWidth: true; height: 38; spacing: 6
                                            Text { Layout.fillWidth: true; elide: Text.ElideRight; text: root.appDisplayName(modelData); color: root.cText; font.family: root.fontMain; font.pixelSize: 12; font.weight: Font.Medium }
                                            Repeater {
                                                model: [1800, 3600, 7200, 14400]
                                                Rectangle {
                                                    required property int modelData
                                                    property string appCls: parent.modelData
                                                    width: 36; height: 22; radius: 6
                                                    color: Number(root.appLimits[appCls]) === modelData ? root.cAccent : root.cSurface0
                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: modelData < 3600 ? "30m" : ((modelData / 3600) + "h")
                                                        color: Number(root.appLimits[parent.appCls]) === modelData ? root.cCrust : root.cSubtext
                                                        font.family: root.fontMain; font.pixelSize: 9; font.weight: Font.Bold
                                                    }
                                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.setAppLimit(parent.appCls, modelData) }
                                                }
                                            }
                                            Rectangle { width: 26; height: 26; radius: 7; color: root.cSurface0; Text { anchors.centerIn: parent; text: "−"; color: root.cText; font.family: root.fontMain; font.pixelSize: 14 } MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.setAppLimit(modelData, (Number(root.appLimits[modelData]) || 0) - 900) } }
                                            Text { Layout.preferredWidth: 52; horizontalAlignment: Text.AlignHCenter; text: root.formatTime(Number(root.appLimits[modelData]) || 0); color: root.cAccent; font.family: root.fontMain; font.pixelSize: 11; font.weight: Font.Bold }
                                            Rectangle { width: 26; height: 26; radius: 7; color: root.cSurface0; Text { anchors.centerIn: parent; text: "+"; color: root.cText; font.family: root.fontMain; font.pixelSize: 14 } MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.setAppLimit(modelData, (Number(root.appLimits[modelData]) || 0) + 900) } }
                                            Rectangle { width: 26; height: 26; radius: 7; color: root.cSurface0; Text { anchors.centerIn: parent; text: "✕"; color: root.cRed; font.family: root.fontMain; font.pixelSize: 11 } MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.setAppLimit(modelData, 0) } }
                                        }
                                    }
                                }
                            }

                            // Excluded apps
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: Math.max(88, 66 + root.excludedApps.length * 38)
                                radius: 14; color: root.cMantle
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true
                                        ColumnLayout {
                                            Layout.fillWidth: true; spacing: 2
                                            Text { text: "Excluded apps"; color: root.cText; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.DemiBold }
                                            Text { text: "Ignored by serpantinum-screentime daemon"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                        }
                                        Rectangle {
                                            width: 30; height: 30; radius: 8; color: root.cAccent
                                            Text { anchors.centerIn: parent; text: "+"; color: root.cCrust; font.family: root.fontMain; font.pixelSize: 16; font.weight: Font.Bold }
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.pickerQuery = ""; root.appPickerMode = "exclude"; } }
                                        }
                                    }
                                    Text { visible: root.excludedApps.length === 0; text: "No excluded apps."; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11 }
                                    Repeater {
                                        model: root.excludedApps
                                        RowLayout {
                                            required property string modelData
                                            Layout.fillWidth: true; height: 32; spacing: 8
                                            Text { Layout.fillWidth: true; elide: Text.ElideRight; text: root.appDisplayName(modelData); color: root.cText; font.family: root.fontMain; font.pixelSize: 12 }
                                            Rectangle { width: 26; height: 26; radius: 7; color: root.cSurface0; Text { anchors.centerIn: parent; text: "✕"; color: root.cRed; font.family: root.fontMain; font.pixelSize: 11 } MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.removeExcludedApp(modelData) } }
                                        }
                                    }
                                }
                            }

                            // Display & Tracking Preferences
                            Rectangle {
                                Layout.fillWidth: true; height: 158; radius: 14; color: root.cMantle
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 14; spacing: 10
                                    Text { text: "Display & tracking preferences"; color: root.cText; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.DemiBold }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 6
                                        Text { Layout.fillWidth: true; text: "Default view on open"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11 }
                                        Repeater {
                                            model: ["day", "week", "month", "year"]
                                            Rectangle {
                                                required property string modelData
                                                width: 54; height: 26; radius: 7
                                                color: root.prefDefaultTab === modelData ? root.cAccent : root.cSurface0
                                                Text { anchors.centerIn: parent; text: modelData.charAt(0).toUpperCase() + modelData.slice(1); color: root.prefDefaultTab === modelData ? root.cCrust : root.cText; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Bold }
                                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.prefDefaultTab = modelData; root.saveSettings(); } }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 6
                                        Text { Layout.fillWidth: true; text: "Auto-refresh interval"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11 }
                                        Repeater {
                                            model: [5, 15, 30, 60]
                                            Rectangle {
                                                required property int modelData
                                                width: 46; height: 26; radius: 7
                                                color: root.prefRefreshSec === modelData ? root.cAccent : root.cSurface0
                                                Text { anchors.centerIn: parent; text: modelData + "s"; color: root.prefRefreshSec === modelData ? root.cCrust : root.cText; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Bold }
                                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.prefRefreshSec = modelData; root.saveSettings(); } }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 12
                                        Text { Layout.fillWidth: true; text: "Time format & app icons"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 11 }
                                        Rectangle {
                                            width: 72; height: 26; radius: 7; color: root.pref24Hour ? root.cAccent : root.cSurface0
                                            Text { anchors.centerIn: parent; text: root.pref24Hour ? "24-hour" : "12-hour"; color: root.pref24Hour ? root.cCrust : root.cText; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Bold }
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.pref24Hour = !root.pref24Hour; root.saveSettings(); } }
                                        }
                                        Rectangle {
                                            width: 92; height: 26; radius: 7; color: root.prefShowIcons ? root.cAccent : root.cSurface0
                                            Text { anchors.centerIn: parent; text: root.prefShowIcons ? "Icons: On" : "Icons: Off"; color: root.prefShowIcons ? root.cCrust : root.cText; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Bold }
                                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.prefShowIcons = !root.prefShowIcons; root.saveSettings(); } }
                                        }
                                    }
                                }
                            }

                            // App Rename & Merge tool
                            Rectangle {
                                Layout.fillWidth: true; height: 126; radius: 14; color: root.cMantle
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                                    Text { text: "Rename or merge tracked apps"; color: root.cText; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.DemiBold }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 8
                                        Rectangle {
                                            Layout.fillWidth: true; height: 28; radius: 7; color: root.cSurface0
                                            TextInput {
                                                anchors.fill: parent; anchors.margins: 7; color: root.cText; font.family: root.fontMain; font.pixelSize: 10; clip: true
                                                text: root.renameClass; onTextChanged: root.renameClass = text
                                                Text { visible: parent.text === ""; text: "app_class (e.g. org.gnome.Nautilus)"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                            }
                                        }
                                        Rectangle {
                                            Layout.fillWidth: true; height: 28; radius: 7; color: root.cSurface0
                                            TextInput {
                                                anchors.fill: parent; anchors.margins: 7; color: root.cText; font.family: root.fontMain; font.pixelSize: 10; clip: true
                                                text: root.renameText; onTextChanged: root.renameText = text
                                                Text { visible: parent.text === ""; text: "New display name (e.g. Files)"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                            }
                                        }
                                        Rectangle {
                                            width: 78; height: 28; radius: 7; color: root.cAccent
                                            Text { anchors.centerIn: parent; text: "Rename"; color: root.cCrust; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Bold }
                                            MouseArea {
                                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    if (root.renameClass.trim() !== "" && root.renameText.trim() !== "") {
                                                        toolProc.command = ["python3", root.dbToolsScript, "rename", root.renameClass.trim(), root.renameText.trim()];
                                                        toolProc.running = true;
                                                        refreshTimerSoon.restart();
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true; spacing: 8
                                        Rectangle {
                                            Layout.fillWidth: true; height: 28; radius: 7; color: root.cSurface0
                                            TextInput {
                                                anchors.fill: parent; anchors.margins: 7; color: root.cText; font.family: root.fontMain; font.pixelSize: 10; clip: true
                                                text: root.mergeSrcClass; onTextChanged: root.mergeSrcClass = text
                                                Text { visible: parent.text === ""; text: "Source class to merge (e.g. antigravity)"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                            }
                                        }
                                        Rectangle {
                                            Layout.fillWidth: true; height: 28; radius: 7; color: root.cSurface0
                                            TextInput {
                                                anchors.fill: parent; anchors.margins: 7; color: root.cText; font.family: root.fontMain; font.pixelSize: 10; clip: true
                                                text: root.mergeDstClass; onTextChanged: root.mergeDstClass = text
                                                Text { visible: parent.text === ""; text: "Target class (e.g. antigravity-app)"; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
                                            }
                                        }
                                        Rectangle {
                                            width: 78; height: 28; radius: 7; color: root.cSurface1
                                            Text { anchors.centerIn: parent; text: "Merge"; color: root.cText; font.family: root.fontMain; font.pixelSize: 10; font.weight: Font.Bold }
                                            MouseArea {
                                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    if (root.mergeSrcClass.trim() !== "" && root.mergeDstClass.trim() !== "") {
                                                        toolProc.command = ["python3", root.dbToolsScript, "merge", root.mergeSrcClass.trim(), root.mergeDstClass.trim()];
                                                        toolProc.running = true;
                                                        refreshTimerSoon.restart();
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    Timer { id: refreshTimerSoon; interval: 800; repeat: false; onTriggered: root.refreshStats() }
                                }
                            }

                            // Data tools
                            Rectangle {
                                Layout.fillWidth: true; height: 92; radius: 14; color: root.cMantle
                                ColumnLayout {
                                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text { text: "Data tools"; color: root.cText; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.DemiBold }
                                        Item { Layout.fillWidth: true }
                                        Text { text: root.toolStatusMsg; color: root.cGreen; font.family: root.fontMain; font.pixelSize: 10 }
                                    }
                                    RowLayout {
                                        spacing: 8
                                        Rectangle {
                                            width: 126; height: 30; radius: 8; color: root.cSurface0
                                            Text { anchors.centerIn: parent; text: "Export CSV"; color: root.cText; font.family: root.fontMain; font.pixelSize: 11; font.weight: Font.DemiBold }
                                            MouseArea {
                                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    toolProc.command = [
                                                        "python3", "-c",
                                                        "import csv,os,sqlite3; src=os.path.expanduser('~/.local/state/quickshell/focustime/focustime.db'); dst=os.path.expanduser('~/Downloads/screentime_export.csv'); os.makedirs(os.path.dirname(dst),exist_ok=True); con=sqlite3.connect(f'file:{src}?mode=ro',uri=True); rows=con.execute('SELECT log_date,app_class,app_title,seconds FROM focus_log ORDER BY log_date DESC,seconds DESC').fetchall(); w=csv.writer(open(dst,'w',newline='')); w.writerow(['date','class','title','seconds']); w.writerows(rows); print(f'Exported {len(rows)} rows to ~/Downloads/screentime_export.csv')"
                                                    ];
                                                    toolProc.running = true;
                                                }
                                            }
                                        }
                                        Rectangle {
                                            width: 164; height: 30; radius: 8; color: root.cSurface0
                                            Text { anchors.centerIn: parent; text: "Reset today's alerts"; color: root.cText; font.family: root.fontMain; font.pixelSize: 11; font.weight: Font.DemiBold }
                                            MouseArea {
                                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    toolProc.command = ["sh", "-c", "rm -f ~/.local/state/quickshell/focustime/limit_notified.json && echo 'Alerts reset for today'"];
                                                    toolProc.running = true;
                                                }
                                            }
                                        }
                                        Rectangle {
                                            width: 132; height: 30; radius: 8; color: root.cSurface0
                                            Text { anchors.centerIn: parent; text: "Open DB folder"; color: root.cText; font.family: root.fontMain; font.pixelSize: 11; font.weight: Font.DemiBold }
                                            MouseArea {
                                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                                onClicked: {
                                                    toolProc.command = ["sh", "-c", "xdg-open ~/.local/state/quickshell/focustime >/dev/null 2>&1 & echo 'Opened DB folder'"];
                                                    toolProc.running = true;
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // ═══════════════ APP PICKER OVERLAY ═══════════════
                    Rectangle {
                        visible: root.appPickerMode !== ""
                        anchors.fill: parent; radius: 16; color: root.cCrust
                        border.width: 1; border.color: "#33e6eaf2"; z: 20

                        ColumnLayout {
                            anchors.fill: parent; anchors.margins: 16; spacing: 10
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: root.appPickerMode === "limit" ? "Add app limit (starts at 60 min)" : "Exclude app from tracking"
                                    color: root.cText; font.family: root.fontMain; font.pixelSize: 13; font.weight: Font.Bold
                                }
                                Rectangle {
                                    width: 28; height: 28; radius: 8; color: root.cSurface0
                                    Text { anchors.centerIn: parent; text: "✕"; color: root.cText; font.family: root.fontMain; font.pixelSize: 12 }
                                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.appPickerMode = ""; root.pickerQuery = ""; } }
                                }
                            }
                            Rectangle {
                                Layout.fillWidth: true; height: 34; radius: 9; color: root.cMantle
                                TextInput {
                                    anchors.fill: parent; anchors.margins: 9
                                    color: root.cText; font.family: root.fontMain; font.pixelSize: 12; clip: true
                                    text: root.pickerQuery
                                    onTextChanged: root.pickerQuery = text
                                    Text { visible: parent.text === ""; text: "Search tracked apps..."; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 12 }
                                }
                            }
                            ListView {
                                Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 4
                                model: root.filteredPickerApps()
                                delegate: Rectangle {
                                    required property var modelData
                                    width: ListView.view.width; height: 38; radius: 9
                                    color: pickMa.containsMouse ? root.cSurface0 : "transparent"
                                    MouseArea {
                                        id: pickMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (root.appPickerMode === "limit") root.setAppLimit(modelData.class, 3600);
                                            else root.addExcludedApp(modelData.class);
                                            root.appPickerMode = "";
                                            root.pickerQuery = "";
                                        }
                                    }
                                    RowLayout {
                                        anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 8
                                        Text { text: modelData.name; color: root.cText; font.family: root.fontMain; font.pixelSize: 12; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                                        Text { text: modelData.class; color: root.cSubtext; font.family: root.fontMain; font.pixelSize: 10 }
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
