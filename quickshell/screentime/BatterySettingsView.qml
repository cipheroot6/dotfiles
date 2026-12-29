import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io

Item {
    id: bs

    property bool active: false
    property color cSurface0: "#1a1e2a"
    property color cSurface1: "#252a3a"
    property color cMantle: "#131722"
    property color cCrust: "#0a0c12"
    property color cText: "#f4f7ff"
    property color cSubtext: "#9ca3b8"
    property color cAccent: "#ffffff"
    property color cDanger: "#f38ba8"
    property color cSuccess: "#a6e3a1"
    property color cInfo: "#89dceb"
    property color cWarn: "#f9e2af"
    property string fontMain: "JetBrainsMono Nerd Font Propo"

    // Live hardware telemetry
    property string dbInfo: "Checking..."
    property string batStatus: "Unknown"
    property string batCap: "—"
    property string batHealth: "—"
    property int batHealthNum: 0
    property string batCycles: "—"
    property string batLimit: "—"
    property string batVolt: "—"
    property string batTemp: "—"
    property string cpuGov: "—"
    property string cpuEpp: "—"
    property string cpuTurbo: "—"
    property string cpuOnline: "—"
    property string pcieAspm: "—"
    property bool hasPerfHelper: false
    property bool hasSaverHelper: false

    // Persisted battery preferences (~/.local/state/quickshell/battery-settings.json)
    property int lowThreshold: 20
    property int critThreshold: 10
    property string defaultTab: "day"
    property int refreshSecs: 30
    property bool showAcInDay: true
    property bool lowBatRipple: true

    property string statusMsg: ""
    property string activeProfile: "power-saver"
    property bool confirmResetToday: false
    property bool confirmResetAll: false

    readonly property string dbDir: Quickshell.env("HOME") + "/.local/state/quickshell/battery"
    readonly property string profileJsonPath: Quickshell.env("HOME") + "/.local/state/quickshell/power-profile.json"
    readonly property string settingsJsonPath: Quickshell.env("HOME") + "/.local/state/quickshell/battery-settings.json"

    function saveSettings() {
        const payload = JSON.stringify({
            lowThreshold: lowThreshold,
            critThreshold: critThreshold,
            defaultTab: defaultTab,
            refreshSecs: refreshSecs,
            showAcInDay: showAcInDay,
            lowBatRipple: lowBatRipple
        });
        Quickshell.execDetached([
            "sh", "-c",
            "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1.tmp\" && mv -f \"$1.tmp\" \"$1\"",
            "sh", bs.settingsJsonPath, payload
        ]);
        bs.statusMsg = "Saved";
    }

    function refreshInfo() {
        if (infoProc.running) infoProc.running = false;
        infoProc.running = true;
    }

    function setPowerProfile(next) {
        activeProfile = next;
        const label = next === "performance" ? "Performance" : (next === "ultra-saver" ? "Battery Saver" : "Balanced");
        const payload = JSON.stringify({ profile: next, label: label });
        Quickshell.execDetached([
            "sh", "-c",
            "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1.tmp\" && mv -f \"$1.tmp\" \"$1\"",
            "sh", bs.profileJsonPath, payload
        ]);
        if (next === "ultra-saver") {
            Quickshell.execDetached(["sh", "-c", "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-perf.active\" ]; then ULTRA_PERF_GUI=1 \"$HOME/.local/bin/ultra-perf\" off >/dev/null 2>&1 || true; fi; ULTRA_SAVER_GUI=1 \"$HOME/.local/bin/ultra-saver\" on >/dev/null 2>&1 || true"]);
        } else if (next === "performance") {
            Quickshell.execDetached(["sh", "-c", "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-saver.active\" ]; then ULTRA_SAVER_GUI=1 \"$HOME/.local/bin/ultra-saver\" off >/dev/null 2>&1 || true; fi; ULTRA_PERF_GUI=1 \"$HOME/.local/bin/ultra-perf\" on >/dev/null 2>&1 || true"]);
        } else {
            Quickshell.execDetached(["sh", "-c", "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-saver.active\" ]; then ULTRA_SAVER_GUI=1 \"$HOME/.local/bin/ultra-saver\" off >/dev/null 2>&1 || true; fi; if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-perf.active\" ]; then ULTRA_PERF_GUI=1 \"$HOME/.local/bin/ultra-perf\" off >/dev/null 2>&1 || true; fi; powerprofilesctl set power-saver >/dev/null 2>&1 || true"]);
        }
        bs.statusMsg = "Switched to " + label;
        refreshDelay.restart();
    }

    onActiveChanged: {
        if (active) {
            confirmResetToday = false;
            confirmResetAll = false;
            statusMsg = "";
            refreshInfo();
        }
    }

    Timer {
        id: refreshDelay
        interval: 900
        repeat: false
        onTriggered: bs.refreshInfo()
    }

    FileView {
        path: bs.profileJsonPath
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const p = JSON.parse(String(text() || "").trim() || "{}");
                if (p && typeof p.profile === "string") bs.activeProfile = p.profile;
            } catch (e) {}
        }
    }

    FileView {
        path: bs.settingsJsonPath
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const p = JSON.parse(String(text() || "").trim() || "{}");
                if (!p) return;
                if (typeof p.lowThreshold === "number") bs.lowThreshold = p.lowThreshold;
                if (typeof p.critThreshold === "number") bs.critThreshold = p.critThreshold;
                if (typeof p.defaultTab === "string") bs.defaultTab = p.defaultTab;
                if (typeof p.refreshSecs === "number") bs.refreshSecs = p.refreshSecs;
                if (typeof p.showAcInDay === "boolean") bs.showAcInDay = p.showAcInDay;
                if (typeof p.lowBatRipple === "boolean") bs.lowBatRipple = p.lowBatRipple;
            } catch (e) {}
        }
    }

    Process {
        id: infoProc
        command: ["python3", "-c",
            "import os, re, sqlite3\n" +
            "db=os.path.expanduser('~/.local/state/quickshell/battery/battery.db')\n" +
            "if os.path.exists(db):\n" +
            "    kb=round(os.path.getsize(db)/1024,1)\n" +
            "    con=sqlite3.connect(f'file:{db}?mode=ro',uri=True)\n" +
            "    days=con.execute('SELECT COUNT(*) FROM power_daily').fetchone()[0]\n" +
            "    hrs=con.execute('SELECT COUNT(*) FROM power_hourly').fetchone()[0]\n" +
            "    con.close()\n" +
            "    print(f'{kb} KB · {days}d · {hrs}h')\n" +
            "else:\n" +
            "    print('No DB yet')\n" +
            "bat='/sys/class/power_supply/BAT0'\n" +
            "def rd(p,d='—'):\n" +
            "    try: return open(p).read().strip()\n" +
            "    except: return d\n" +
            "print(rd(bat+'/status'))\n" +
            "print(rd(bat+'/cycle_count'))\n" +
            "lim=rd(bat+'/charge_control_end_threshold')\n" +
            "print(lim+'%' if lim!='—' else 'Default')\n" +
            "try:\n" +
            "    cf=float(rd(bat+'/charge_full','0')); cfd=float(rd(bat+'/charge_full_design','0')); vmin=float(rd(bat+'/voltage_min_design','0'))\n" +
            "    print(f'{(cf*vmin)/1e12:.1f} / {(cfd*vmin)/1e12:.1f} Wh')\n" +
            "    hp=round(cf/cfd*100) if cfd>0 else 0\n" +
            "    print(f'{hp}%')\n" +
            "    print(str(hp))\n" +
            "except: print('—'); print('—'); print('0')\n" +
            "try: print(f\"{float(rd(bat+'/voltage_now','0'))/1e6:.2f} V\")\n" +
            "except: print('—')\n" +
            "temp='—'\n" +
            "for h in sorted(os.listdir('/sys/class/hwmon')):\n" +
            "    nm=rd(f'/sys/class/hwmon/{h}/name','')\n" +
            "    if nm in ('coretemp','k10temp','zenpower'):\n" +
            "        try: temp=f\"{float(rd(f'/sys/class/hwmon/{h}/temp1_input'))/1000:.0f}°C\"; break\n" +
            "        except: pass\n" +
            "print(temp)\n" +
            "print(rd('/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor'))\n" +
            "print(rd('/sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference'))\n" +
            "nt=rd('/sys/devices/system/cpu/intel_pstate/no_turbo','?')\n" +
            "print('Off' if nt=='1' else ('On' if nt=='0' else '—'))\n" +
            "print(rd('/sys/devices/system/cpu/online'))\n" +
            "aspm=rd('/sys/module/pcie_aspm/parameters/policy','—')\n" +
            "m=re.search(r'\\[([^\\]]+)\\]',aspm)\n" +
            "print(m.group(1) if m else aspm)\n" +
            "print('1' if os.access('/usr/local/sbin/ultra-perf-helper',os.X_OK) else '0')\n" +
            "print('1' if os.access('/usr/local/sbin/ultra-saver-helper',os.X_OK) else '0')\n"
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const l = String(text || "").trim().split("\n");
                if (l.length >= 16) {
                    bs.dbInfo = l[0];
                    bs.batStatus = l[1];
                    bs.batCycles = l[2];
                    bs.batLimit = l[3];
                    bs.batCap = l[4];
                    bs.batHealth = l[5];
                    bs.batHealthNum = parseInt(l[6], 10) || 0;
                    bs.batVolt = l[7];
                    bs.batTemp = l[8];
                    bs.cpuGov = l[9];
                    bs.cpuEpp = l[10];
                    bs.cpuTurbo = l[11];
                    bs.cpuOnline = l[12];
                    bs.pcieAspm = l[13];
                    bs.hasPerfHelper = l[14] === "1";
                    bs.hasSaverHelper = l[15] === "1";
                }
            }
        }
    }

    Process {
        id: toolProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                bs.statusMsg = String(text || "").trim();
                bs.refreshInfo();
            }
        }
    }

    // Reusable pill selector
    component PillRow: Row {
        id: pr
        property var options: []
        property var currentValue: null
        signal picked(var value)
        spacing: 6
        Repeater {
            model: pr.options
            Rectangle {
                required property var modelData
                readonly property bool sel: String(pr.currentValue) === String(modelData.id)
                width: prTxt.implicitWidth + 18; height: 28; radius: 8
                color: sel ? bs.cAccent : (pMa.containsMouse ? bs.cSurface1 : bs.cSurface0)
                Text {
                    id: prTxt; anchors.centerIn: parent; text: modelData.label
                    color: sel ? bs.cCrust : bs.cText
                    font.family: bs.fontMain; font.pixelSize: 11; font.weight: sel ? Font.Bold : Font.Normal
                }
                MouseArea { id: pMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pr.picked(modelData.id) }
            }
        }
    }

    // Reusable toggle switch
    component ToggleSwitch: Rectangle {
        id: sw
        property bool checked: false
        signal toggled()
        width: 42; height: 24; radius: 12
        color: checked ? bs.cAccent : bs.cSurface0
        Behavior on color { ColorAnimation { duration: 150 } }
        Rectangle {
            width: 18; height: 18; radius: 9; anchors.verticalCenter: parent.verticalCenter
            x: sw.checked ? parent.width - width - 3 : 3
            color: sw.checked ? bs.cCrust : bs.cSubtext
            Behavior on x { NumberAnimation { duration: 150; easing.type: Easing.OutCubic } }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sw.toggled() }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: mainCol.implicitHeight + 16
        clip: true

        ColumnLayout {
            id: mainCol
            width: parent.width
            spacing: 12

            // ── 1. POWER PROFILE ──
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 116; radius: 16; color: bs.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 16; spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "POWER PROFILE"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 10
                        Repeater {
                            model: [
                                { id: "performance", label: "Performance", sub: "Turbo · 450–1350MHz GPU" },
                                { id: "power-saver", label: "Balanced", sub: "Everyday · all cores" },
                                { id: "ultra-saver", label: "Battery Saver", sub: "2 CPUs · 300MHz · 10% dim" }
                            ]
                            Rectangle {
                                required property var modelData
                                readonly property bool isSel: bs.activeProfile === modelData.id
                                Layout.fillWidth: true; Layout.preferredHeight: 56; radius: 12
                                color: isSel ? bs.cAccent : bs.cSurface0
                                Column {
                                    anchors.centerIn: parent; spacing: 2
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: isSel ? bs.cCrust : bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.weight: Font.Bold }
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.sub; color: isSel ? bs.cCrust : bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; opacity: isSel ? 0.78 : 1.0 }
                                }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: bs.setPowerProfile(modelData.id) }
                            }
                        }
                    }
                }
            }

            // ── 2. ALERTS & TRACKING PREFERENCES ──
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 176; radius: 16; color: bs.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 16; spacing: 12
                    Text { text: "ALERTS & PREFERENCES"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }

                    RowLayout {
                        Layout.fillWidth: true
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "Low battery warning"; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.weight: Font.DemiBold }
                            Text { text: "Threshold for standard low-battery alert"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10 }
                        }
                        PillRow {
                            options: [{ id: 15, label: "15%" }, { id: 20, label: "20%" }, { id: 25, label: "25%" }, { id: 30, label: "30%" }]
                            currentValue: bs.lowThreshold
                            onPicked: v => { bs.lowThreshold = Number(v); bs.saveSettings(); }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "Critical battery alert"; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.weight: Font.DemiBold }
                            Text { text: "Urgent ripple & warning when battery hits this level"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10 }
                        }
                        PillRow {
                            options: [{ id: 5, label: "5%" }, { id: 10, label: "10%" }, { id: 15, label: "15%" }]
                            currentValue: bs.critThreshold
                            onPicked: v => { bs.critThreshold = Number(v); bs.saveSettings(); }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "Default battery view"; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.weight: Font.DemiBold }
                            Text { text: "Preferred timeframe when opening battery analytics"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10 }
                        }
                        PillRow {
                            options: [{ id: "day", label: "Day" }, { id: "week", label: "Week" }, { id: "month", label: "Month" }, { id: "year", label: "Year" }]
                            currentValue: bs.defaultTab
                            onPicked: v => { bs.defaultTab = String(v); bs.saveSettings(); }
                        }
                    }
                }
            }

            // ── 3. LIVE HARDWARE & TELEMETRY ──
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 178; radius: 16; color: bs.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 16; spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "LIVE HARDWARE & TELEMETRY"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            height: 24; width: 72; radius: 7
                            color: refMa.containsMouse ? bs.cSurface1 : bs.cSurface0
                            Text { anchors.centerIn: parent; text: "󰑐 Refresh"; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 10 }
                            MouseArea { id: refMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: bs.refreshInfo() }
                        }
                    }
                    // Visual battery health bar
                    RowLayout {
                        Layout.fillWidth: true; spacing: 10
                        Text { text: "Health: " + bs.batHealth; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 11; font.bold: true; Layout.preferredWidth: 102 }
                        Rectangle {
                            Layout.fillWidth: true; height: 8; radius: 4; color: bs.cSurface0; clip: true
                            Rectangle {
                                width: parent.width * Math.min(1, Math.max(0, bs.batHealthNum / 100.0))
                                height: parent.height; radius: 4
                                color: bs.batHealthNum < 40 ? bs.cWarn : (bs.batHealthNum < 70 ? bs.cInfo : bs.cSuccess)
                            }
                        }
                        Text { text: bs.batCap; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10 }
                    }
                    GridLayout {
                        Layout.fillWidth: true; columns: 5; rowSpacing: 10; columnSpacing: 12
                        Column { spacing: 2; Text { text: "STATUS"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.batStatus; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "VOLTAGE"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.batVolt; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "CPU TEMP"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.batTemp; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "CYCLES"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.batCycles; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "CHARGE LIMIT"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.batLimit; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "GOVERNOR"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.cpuGov; color: bs.cInfo; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "EPP"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.cpuEpp; color: bs.cInfo; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "TURBO"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.cpuTurbo; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "ONLINE CPUS"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.cpuOnline; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                        Column { spacing: 2; Text { text: "PCIE ASPM"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 9; font.bold: true } Text { text: bs.pcieAspm; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 12; font.bold: true } }
                    }
                }
            }

            // ── 4. DATA & MAINTENANCE ──
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 118; radius: 16; color: bs.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 16; spacing: 10
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "DATA & MAINTENANCE"; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                        Text { text: "  ·  " + bs.dbInfo; color: bs.cSubtext; font.family: bs.fontMain; font.pixelSize: 10 }
                        Item { Layout.fillWidth: true }
                        Text { visible: bs.statusMsg !== ""; text: bs.statusMsg; color: bs.cSuccess; font.family: bs.fontMain; font.pixelSize: 10; font.bold: true }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        Rectangle {
                            Layout.fillWidth: true; Layout.preferredHeight: 40; radius: 10
                            color: expMa.containsMouse ? bs.cSurface1 : bs.cSurface0
                            Text { anchors.centerIn: parent; text: "󰈛  Export CSV"; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 11; font.weight: Font.DemiBold }
                            MouseArea {
                                id: expMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    toolProc.command = ["python3", "-c",
                                        "import csv,os,sqlite3; src=os.path.expanduser('~/.local/state/quickshell/battery/battery.db'); dst=os.path.expanduser('~/Downloads/battery_usage_export.csv'); os.makedirs(os.path.dirname(dst),exist_ok=True); con=sqlite3.connect(f'file:{src}?mode=ro',uri=True); rows=con.execute('SELECT log_date,round(wh,3),round(bat_wh,3),round(ac_wh,3),samples,round(w_sum/MAX(1,samples),2),round(w_max,2) FROM power_daily ORDER BY log_date DESC').fetchall(); w=csv.writer(open(dst,'w',newline='')); w.writerow(['date','total_wh','battery_wh','ac_wh','samples','avg_w','peak_w']); w.writerows(rows); print(f'Exported {len(rows)} day(s) to ~/Downloads/battery_usage_export.csv')"
                                    ];
                                    toolProc.running = true;
                                }
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true; Layout.preferredHeight: 40; radius: 10
                            color: openMa.containsMouse ? bs.cSurface1 : bs.cSurface0
                            Text { anchors.centerIn: parent; text: "󰉋  Open DB Folder"; color: bs.cText; font.family: bs.fontMain; font.pixelSize: 11; font.weight: Font.DemiBold }
                            MouseArea {
                                id: openMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    toolProc.command = ["sh", "-c", "mkdir -p ~/.local/state/quickshell/battery && xdg-open ~/.local/state/quickshell/battery >/dev/null 2>&1 & echo 'Opened DB folder'"];
                                    toolProc.running = true;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
