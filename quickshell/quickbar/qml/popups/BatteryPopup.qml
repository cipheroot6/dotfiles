import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io

Item {
    id: root

    property bool active: false
    property bool externalSurface: false
    property string barFont: "JetBrainsMono Nerd Font Propo"

    // Monochrome frosted-glass palette matching quickbar rice
    readonly property color cBg: "#c810121a"
    readonly property color cCardBg: "#12ffffff"
    readonly property color cBarBg: "#1effffff"
    readonly property color cBorder: "#24e6eaf2"
    readonly property color cText: "#e6eaf2"
    readonly property color cMuted: "#9ca3b8"
    readonly property color cAccent: "#ffffff"
    readonly property color cOnAccent: "#10121a"

    implicitWidth: 480
    implicitHeight: 356
    width: implicitWidth
    height: implicitHeight

    // Live battery metrics
    property int cap: 0
    property string statusText: "Unknown"
    property bool acOnline: false
    property string modeLabel: "BALANCED"
    property string cycles: "—"
    property string remaining: "N/A"
    property string voltage: "—"
    property string wattage: "0.0W"
    property real systemWatts: -1
    property string health: "—"
    property string tempText: "—"

    readonly property string statusPillText: {
        const s = statusText.toLowerCase();
        if (s === "charging") return "CHARGING";
        if (s === "full") return "FULL";
        if (acOnline) return "PLUGGED";
        return "BATTERY";
    }

    readonly property string heroIcon: {
        if (acOnline || statusText === "Charging" || statusText === "Full") return "󱐋";
        const icons = ["󰁺", "󰁻", "󰁼", "󰁽", "󰁾", "󰁿", "󰂀", "󰂁", "󰂂", "󰁹"];
        return icons[Math.max(0, Math.min(9, Math.floor(cap / 10)))];
    }

    property real lastHourWh: 0
    property real lastHourAvgW: 0
    property int lastHourMins: 0
    property var lastHourSpark: []
    property string sharedProfileLabel: ""

    FileView {
        id: powerHistoryFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/power-history.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                if (parsed) {
                    if (typeof parsed.wh === "number") root.lastHourWh = parsed.wh;
                    if (typeof parsed.avgW === "number") root.lastHourAvgW = parsed.avgW;
                    if (typeof parsed.mins === "number") root.lastHourMins = parsed.mins;
                    if (Array.isArray(parsed.spark)) root.lastHourSpark = parsed.spark;
                    if (root.active) sparkCanvas.requestPaint();
                }
            } catch (e) {}
        }
    }

    FileView {
        id: sharedPowerProfileFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/power-profile.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                if (parsed && typeof parsed.label === "string" && parsed.label.length > 0) {
                    root.sharedProfileLabel = parsed.label.trim().toUpperCase();
                    root.modeLabel = root.sharedProfileLabel;
                }
            } catch (e) {}
        }
    }

    Process {
        id: batInfoProc
        command: ["sh", "-c",
            "B=/sys/class/power_supply/BAT0; " +
            "cap=$(cat $B/capacity 2>/dev/null || echo 0); " +
            "st=$(cat $B/status 2>/dev/null || echo Unknown); " +
            "ac=$(grep -h '^1$' /sys/class/power_supply/AC*/online /sys/class/power_supply/ucsi-source-psy-*/online 2>/dev/null | head -n1); " +
            "ac=${ac:-0}; " +
            "cyc=$(cat $B/cycle_count 2>/dev/null || echo '—'); " +
            "cur=$(cat $B/current_now 2>/dev/null || echo 0); " +
            "cur=${cur#-}; " +
            "cur=${cur:-0}; " +
            "volt=$(cat $B/voltage_now 2>/dev/null || echo 0); " +
            "cf=$(cat $B/charge_full 2>/dev/null || cat $B/energy_full 2>/dev/null || echo 0); " +
            "cfd=$(cat $B/charge_full_design 2>/dev/null || cat $B/energy_full_design 2>/dev/null || echo 0); " +
            "cn=$(cat $B/charge_now 2>/dev/null || cat $B/energy_now 2>/dev/null || echo 0); " +
            "w=$(awk -v c=$cur -v v=$volt 'BEGIN{if(c<0)c=-c; printf \"%.1fW\", (c*v)/1e12}'); " +
            "vw=$(awk -v v=$volt 'BEGIN{printf \"%.1fV\", v/1e6}'); " +
            "hp=$(awk -v f=$cf -v d=$cfd 'BEGIN{if(d>0) printf \"%d%%\", int((f/d)*100+0.5); else print \"—\"}'); " +
            "est='N/A'; " +
            "if [ \"$cur\" -gt 10000 ] 2>/dev/null; then " +
            "  if [ \"$st\" = Discharging ]; then est=$(awk -v n=$cn -v c=$cur 'BEGIN{h=n/c; printf \"%dh %dm\", int(h), int((h-int(h))*60)}'); " +
            "  elif [ \"$st\" = Charging ]; then est=$(awk -v f=$cf -v n=$cn -v c=$cur 'BEGIN{h=(f-n)/c; if(h<0)h=0; printf \"%dh %dm\", int(h), int((h-int(h))*60)}'); fi; " +
            "fi; " +
            "prof=$(powerprofilesctl get 2>/dev/null || true); " +
            "if [ -z \"$prof\" ]; then " +
            "  end_thr=$(cat $B/charge_control_end_threshold 2>/dev/null || echo 100); " +
            "  if [ \"$end_thr\" -lt 100 ] 2>/dev/null; then prof=\"LIMIT ${end_thr}%\"; else prof=\"STANDARD\"; fi; " +
            "fi; " +
            "t='—'; " +
            "if [ -r $B/temp ]; then " +
            "  t=$(awk '{printf \"%.1f°C\", $1/10}' $B/temp); " +
            "else " +
            "  for d in /sys/class/hwmon/hwmon*; do " +
            "    case $(cat \"$d/name\" 2>/dev/null) in dell_smm|coretemp|k10temp|acpitz) " +
            "      [ -r \"$d/temp1_input\" ] && t=$(awk '{printf \"%.1f°C\", $1/1000}' \"$d/temp1_input\") && break ;; " +
            "    esac; " +
            "  done; " +
            "fi; " +
            "printf '%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n' \"$cap\" \"$st\" \"$ac\" \"$prof\" \"$cyc\" \"$est\" \"$vw\" \"$w\" \"$hp\" && printf '%s\\n' \"$t\""
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const l = text.trim().split("\n");
                if (l.length >= 10) {
                    root.cap = parseInt(l[0], 10) || 0;
                    root.statusText = l[1].trim();
                    root.acOnline = l[2].trim() === "1";
                    root.modeLabel = root.sharedProfileLabel !== "" ? root.sharedProfileLabel : l[3].trim().toUpperCase();
                    root.cycles = l[4].trim();
                    root.remaining = l[5].trim();
                    root.voltage = l[6].trim();
                    root.wattage = l[7].trim();
                    root.health = l[8].trim();
                    root.tempText = l[9].trim();
                }
            }
        }
    }

    Timer {
        interval: 3000
        repeat: true
        running: root.active
        triggeredOnStart: true
        onTriggered: {
            if (!batInfoProc.running) batInfoProc.running = true;
        }
    }

    onActiveChanged: {
        if (active && !batInfoProc.running) batInfoProc.running = true;
    }

    Component.onCompleted: batInfoProc.running = true

    // Main frosted glass container
    Rectangle {
        anchors.fill: parent
        radius: 18
        color: root.externalSurface ? "transparent" : root.cBg
        border.width: root.externalSurface ? 0 : 1
        border.color: root.cBorder

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 12

            // ── TOP LABEL: ENERGY STATION ──
            Text {
                text: "ENERGY STATION"
                color: root.cMuted
                font.family: root.barFont
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 1.4
            }

            // ── HERO CARD: Icon + Big % + Status pill + Mode + Progress bar ──
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 112
                radius: 14
                color: root.cCardBg
                border.width: 1
                border.color: root.cBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 18
                    anchors.rightMargin: 18
                    spacing: 18

                    // Circular icon badge
                    Rectangle {
                        Layout.preferredWidth: 58
                        Layout.preferredHeight: 58
                        radius: 29
                        color: "#1affffff"
                        border.width: 1
                        border.color: root.cBorder

                        Text {
                            anchors.centerIn: parent
                            text: root.heroIcon
                            color: root.cAccent
                            font.family: root.barFont
                            font.pixelSize: 24
                        }
                    }

                    // Percentage, pill, mode label, progress bar
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Text {
                                text: root.cap + "%"
                                color: root.cAccent
                                font.family: root.barFont
                                font.pixelSize: 34
                                font.bold: true
                                lineHeight: 0.9
                            }

                            Rectangle {
                                height: 22
                                implicitWidth: pillLabel.implicitWidth + 22
                                radius: 11
                                color: root.cAccent

                                Text {
                                    id: pillLabel
                                    anchors.centerIn: parent
                                    text: root.statusPillText
                                    color: root.cOnAccent
                                    font.family: root.barFont
                                    font.pixelSize: 10
                                    font.bold: true
                                    font.letterSpacing: 0.6
                                }
                            }

                            Item { Layout.fillWidth: true }
                        }

                        Text {
                            text: root.modeLabel
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 9
                            font.bold: true
                            font.letterSpacing: 0.8
                        }

                        // Progress bar
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            height: 6
                            radius: 3
                            color: "#22ffffff"

                            Rectangle {
                                width: parent.width * Math.max(0, Math.min(1, root.cap / 100))
                                height: parent.height
                                radius: 3
                                color: root.cAccent
                                Behavior on width { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }
                            }
                        }
                    }
                }
            }

            // ── MIDDLE ROW: CYCLES & REMAINING ──
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12

                // Cycles card
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 14
                    color: root.cCardBg
                    border.width: 1
                    border.color: root.cBorder

                    Column {
                        anchors.centerIn: parent
                        spacing: 3

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "󰦖"
                            color: root.cAccent
                            font.family: root.barFont
                            font.pixelSize: 17
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: root.cycles
                            color: root.cText
                            font.family: root.barFont
                            font.pixelSize: 14
                            font.bold: true
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "CYCLES"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 8
                            font.bold: true
                            font.letterSpacing: 0.8
                        }
                    }
                }

                // Remaining card
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 14
                    color: root.cCardBg
                    border.width: 1
                    border.color: root.cBorder

                    Column {
                        anchors.centerIn: parent
                        spacing: 3

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "󰥔"
                            color: root.cAccent
                            font.family: root.barFont
                            font.pixelSize: 17
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: root.remaining
                            color: root.cText
                            font.family: root.barFont
                            font.pixelSize: 14
                            font.bold: true
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "REMAINING"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 8
                            font.bold: true
                            font.letterSpacing: 0.8
                        }
                    }
                }
            }

            // ── LAST 1H USAGE: Exact Wh + sparkline ──
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                radius: 12
                color: root.cCardBg
                border.width: 1
                border.color: root.cBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 12

                    Column {
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 2

                        Text {
                            text: "LAST 1H USED" + (root.lastHourMins > 0 && root.lastHourMins < 55 ? " (" + root.lastHourMins + "m)" : "")
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 8
                            font.bold: true
                            font.letterSpacing: 0.8
                        }

                        Row {
                            spacing: 8
                            Text {
                                text: root.lastHourMins > 0 ? (root.lastHourWh.toFixed(2) + " Wh") : "—"
                                color: root.cAccent
                                font.family: root.barFont
                                font.pixelSize: 15
                                font.bold: true
                            }
                            Text {
                                anchors.baseline: parent.children[0].baseline
                                text: root.lastHourMins > 0 ? (root.lastHourAvgW.toFixed(1) + "W avg") : "collecting..."
                                color: root.cMuted
                                font.family: root.barFont
                                font.pixelSize: 10
                            }
                        }
                    }

                    Canvas {
                        id: sparkCanvas
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        Layout.alignment: Qt.AlignVCenter
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            const pts = root.lastHourSpark || [];
                            if (pts.length < 2) return;
                            let maxV = 1.0;
                            for (let i = 0; i < pts.length; i++) {
                                if (pts[i] > maxV) maxV = pts[i];
                            }
                            maxV = Math.max(maxV * 1.12, 5.0);
                            const pad = 2;
                            const gw = Math.max(1, width - pad * 2);
                            const gh = Math.max(1, height - pad * 2);

                            ctx.beginPath();
                            for (let i = 0; i < pts.length; i++) {
                                const x = pad + (i / (pts.length - 1)) * gw;
                                const y = pad + gh - (pts[i] / maxV) * gh;
                                if (i === 0) ctx.moveTo(x, y);
                                else ctx.lineTo(x, y);
                            }
                            ctx.strokeStyle = "rgba(255, 255, 255, 0.78)";
                            ctx.lineWidth = 1.5;
                            ctx.lineJoin = "round";
                            ctx.lineCap = "round";
                            ctx.stroke();

                            ctx.lineTo(pad + gw, pad + gh);
                            ctx.lineTo(pad, pad + gh);
                            ctx.closePath();
                            ctx.fillStyle = "rgba(255, 255, 255, 0.12)";
                            ctx.fill();
                        }
                        Connections {
                            target: root
                            function onActiveChanged() {
                                if (root.active) sparkCanvas.requestPaint();
                            }
                            function onLastHourSparkChanged() {
                                if (root.active) sparkCanvas.requestPaint();
                            }
                        }
                    }
                }
            }

            // ── BOTTOM BAR: Voltage / Wattage / Health / Temp ──
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 38
                radius: 12
                color: root.cBarBg
                border.width: 1
                border.color: root.cBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14

                    Row {
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 4
                        Text { text: "Voltage:"; color: root.cMuted; font.family: root.barFont; font.pixelSize: 10 }
                        Text { text: root.voltage; color: root.cAccent; font.family: root.barFont; font.pixelSize: 11; font.bold: true }
                    }

                    Item { Layout.fillWidth: true }

                    Row {
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 4
                        Text { text: "Wattage:"; color: root.cMuted; font.family: root.barFont; font.pixelSize: 10 }
                        Text { text: (root.acOnline && (root.statusText === "Not charging" || root.statusText === "Full") && root.systemWatts >= 0) ? (root.systemWatts.toFixed(1) + "W") : root.wattage; color: root.cAccent; font.family: root.barFont; font.pixelSize: 11; font.bold: true }
                    }

                    Item { Layout.fillWidth: true }

                    Row {
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 4
                        Text { text: "Health:"; color: root.cMuted; font.family: root.barFont; font.pixelSize: 10 }
                        Text { text: root.health; color: root.cAccent; font.family: root.barFont; font.pixelSize: 11; font.bold: true }
                    }

                    Item { Layout.fillWidth: true }

                    Row {
                        Layout.alignment: Qt.AlignVCenter
                        spacing: 4
                        Text { text: "Temp:"; color: root.cMuted; font.family: root.barFont; font.pixelSize: 10 }
                        Text { text: root.tempText; color: root.cAccent; font.family: root.barFont; font.pixelSize: 11; font.bold: true }
                    }
                }
            }
        }
    }
}
