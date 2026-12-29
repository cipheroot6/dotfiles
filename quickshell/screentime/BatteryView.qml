import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Quickshell
import Quickshell.Io

Item {
    id: bv

    property string activeTab: "day" // "day" | "week" | "month" | "year"
    property date activeDate: new Date()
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

    property var analytics: ({})
    property bool loading: false

    readonly property var live: analytics.live || ({})
    readonly property var lastHour: analytics.lastHour || ({})
    readonly property var dayData: analytics.day || ({})
    readonly property var weekData: analytics.week || ({})
    readonly property var monthData: analytics.month || ({})
    readonly property var yearData: analytics.year || ({})
    readonly property var allTime: analytics.allTime || ({})

    readonly property real dayTotalWh: Number(dayData.totalWh || 0)
    readonly property real dayPrevWh: Number(dayData.prevWh || 0)
    readonly property real dayAvgW: Number(dayData.avgW || 0)
    readonly property real dayPeakW: Number(dayData.peakW || 0)
    readonly property real dayBatWh: Number(dayData.batWh || 0)
    readonly property real dayAcWh: Number(dayData.acWh || 0)
    readonly property real dayBatShare: dayTotalWh > 0 ? Math.round((dayBatWh / dayTotalWh) * 100) : 0
    readonly property real dayAcShare: dayTotalWh > 0 ? Math.max(0, 100 - dayBatShare) : 0

    readonly property real monthBatWh: Number(monthData.batWh || 0)
    readonly property real monthAcWh: Number(monthData.acWh || 0)
    readonly property real monthTotalWh: Number(monthData.totalWh || 0)
    readonly property real monthBatShare: monthTotalWh > 0 ? Math.round((monthBatWh / monthTotalWh) * 100) : 0
    readonly property real monthAcShare: monthTotalWh > 0 ? Math.max(0, 100 - monthBatShare) : 0

    readonly property var weekHeatmapRows: weekData.heatmap || []
    readonly property real weekMaxHourWh: Math.max(0.01, Number(weekData.maxHourWh || 0))
    readonly property real weekTotalWh: Number(weekData.totalWh || 0)

    readonly property var monthDaysRaw: monthData.days || []
    readonly property int monthFirstWeekday: Number(monthData.firstWeekday || 0)
    readonly property real monthMaxDayWh: Math.max(0.01, Number(monthData.maxDayWh || 0))

    readonly property var topHoursList: dayData.topHours || []
    readonly property var activeHoursList: {
        const h = dayData.hourly || [];
        const avg = dayData.hourlyAvgW || [];
        const out = [];
        for (let i = 0; i < 24; i++) {
            const wh = Number(h[i] || 0);
            if (wh > 0) {
                out.push({
                    hour: i,
                    wh: wh,
                    avgW: Number(avg[i] || 0),
                    pct: dayTotalWh > 0 ? (wh / dayTotalWh) * 100.0 : 0
                });
            }
        }
        out.sort((a, b) => b.wh - a.wh);
        return out;
    }

    // Rolling 30-day calendar grid padded to Mon-Sun
    readonly property var monthGridModel: {
        const out = [];
        for (let i = 0; i < monthFirstWeekday; i++) out.push({ day: 0, label: "", date: "", wh: -1, avgW: 0, peakW: 0, batWh: 0, acWh: 0 });
        for (let i = 0; i < monthDaysRaw.length; i++) {
            const it = monthDaysRaw[i];
            out.push({
                day: Number(it.day),
                label: String(it.label || ""),
                date: String(it.date || ""),
                wh: Number(it.wh || 0),
                avgW: Number(it.avgW || 0),
                peakW: Number(it.peakW || 0),
                batWh: Number(it.batWh || 0),
                acWh: Number(it.acWh || 0)
            });
        }
        return out;
    }

    // Rolling 365-day heatmap columns grouped by week
    readonly property var yearWeekColumns: {
        const days = yearData.heatmap || [];
        if (days.length === 0) return [];
        const pad = Number(days[0].weekday || 0);
        const cells = [];
        for (let i = 0; i < pad; i++) cells.push({ valid: false, date: "", wh: 0 });
        for (let i = 0; i < days.length; i++) cells.push({ valid: true, date: String(days[i].date || ""), wh: Number(days[i].wh || 0) });
        while (cells.length % 7 !== 0) cells.push({ valid: false, date: "", wh: 0 });
        const cols = [];
        for (let w = 0; w < cells.length; w += 7) cols.push(cells.slice(w, w + 7));
        return cols;
    }
    readonly property real yearMaxDayWh: Math.max(0.01, Number(yearData.maxDayWh || 0))

    function heatmapLevel(val, maxVal) {
        if (!val || val <= 0) return 0;
        const r = Math.min(1.0, val / Math.max(maxVal || 0.01, 0.01));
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
        return heatmapLevel(val, maxVal) >= 3 ? cCrust : cText;
    }

    function fmtHour12(h) {
        const hh = ((h % 24) + 24) % 24;
        const suffix = hh >= 12 ? "PM" : "AM";
        const disp = (hh % 12 === 0) ? 12 : (hh % 12);
        return disp + " " + suffix;
    }
    function fmtHourRange12(h) {
        return fmtHour12(h) + " - " + fmtHour12(h + 1);
    }
    function fmtPeakHour12(raw) {
        if (!raw || raw === "—") return "—";
        const idx = parseInt(String(raw).slice(0, 2), 10);
        if (isNaN(idx)) return raw;
        return fmtHourRange12(idx);
    }
    function fmtShortDate(iso) {
        if (!iso || iso.length < 10) return "—";
        const months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
        const m = parseInt(iso.slice(5, 7), 10) - 1;
        const d = parseInt(iso.slice(8, 10), 10);
        if (isNaN(m) || isNaN(d) || m < 0 || m > 11) return iso;
        return d + " " + months[m];
    }
    function fmtEnergy(wh) {
        const v = Number(wh || 0);
        if (v >= 1000) return (v / 1000.0).toFixed(2) + " kWh";
        return v.toFixed(1) + " Wh";
    }
    function fmtDelta(cur, prev, unit) {
        if (prev <= 0 && cur <= 0) return "No previous " + unit;
        if (prev <= 0) return "First tracked " + unit;
        const pct = Math.round(((cur - prev) / prev) * 100);
        if (pct === 0) return "Same as prev " + unit;
        return (pct > 0 ? "+" : "") + pct + "% vs prev " + unit;
    }
    function plural(n, word) {
        return n + " " + word + (n === 1 ? "" : "s");
    }
    function isoDate(d) {
        return d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0") + "-" + String(d.getDate()).padStart(2, "0");
    }

    function repaintCharts() {
        lastHourSparkCanvas.requestPaint();
        dayHourlyCanvas.requestPaint();
        weekBarsCanvas.requestPaint();
        monthTrendCanvas.requestPaint();
        yearBarsCanvas.requestPaint();
    }

    function refresh() {
        if (statsProc.running) statsProc.running = false;
        loading = true;
        statsProc.command = [
            "python3",
            Quickshell.env("HOME") + "/.config/quickshell/screentime/battery_analytics.py",
            isoDate(activeDate)
        ];
        statsProc.running = true;
    }

    onActiveChanged: { if (active) refresh(); }
    onActiveDateChanged: { if (active) refresh(); }
    onActiveTabChanged: { if (active) repaintCharts(); }
    onAnalyticsChanged: repaintCharts()

    Process {
        id: statsProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                bv.loading = false;
                try {
                    const obj = JSON.parse(String(text || "").trim() || "{}");
                    if (obj && typeof obj === "object") bv.analytics = obj;
                } catch (e) {}
            }
        }
    }

    component TodStrip: Rectangle {
        id: todRoot
        property var tod: ({})
        property string title: "TIME OF DAY"
        readonly property real n: Number(tod.night || 0)
        readonly property real m: Number(tod.morning || 0)
        readonly property real a: Number(tod.afternoon || 0)
        readonly property real e: Number(tod.evening || 0)
        readonly property real sum: Math.max(0.0001, n + m + a + e)
        readonly property bool hasAny: (n + m + a + e) > 0
        radius: 14; color: bv.cMantle
        implicitHeight: 54

        ColumnLayout {
            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 9; anchors.bottomMargin: 9; spacing: 6
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Text { text: todRoot.title; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                Item { Layout.fillWidth: true }
                Repeater {
                    model: [
                        { label: "Night", val: todRoot.n, col: bv.cInfo },
                        { label: "Morning", val: todRoot.m, col: bv.cSuccess },
                        { label: "Afternoon", val: todRoot.a, col: bv.cWarn },
                        { label: "Evening", val: todRoot.e, col: bv.cAccent }
                    ]
                    Row {
                        required property var modelData
                        spacing: 4
                        Rectangle { width: 7; height: 7; radius: 2; color: modelData.col; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            text: modelData.label + " " + (todRoot.hasAny ? Math.round((modelData.val / todRoot.sum) * 100) : 0) + "%"
                            color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true; height: 8; radius: 4; color: bv.cSurface0; clip: true
                Row {
                    anchors.fill: parent; visible: todRoot.hasAny
                    Rectangle { width: parent.width * (todRoot.n / todRoot.sum); height: parent.height; color: bv.cInfo }
                    Rectangle { width: parent.width * (todRoot.m / todRoot.sum); height: parent.height; color: bv.cSuccess }
                    Rectangle { width: parent.width * (todRoot.a / todRoot.sum); height: parent.height; color: bv.cWarn }
                    Rectangle { width: parent.width * (todRoot.e / todRoot.sum); height: parent.height; color: bv.cAccent }
                }
            }
        }
    }

    component PowerBandsStrip: Rectangle {
        id: pbRoot
        property var bands: ({})
        property string title: "POWER BANDS"
        readonly property int bIdle: Number(bands.idle || 0)
        readonly property int bLight: Number(bands.light || 0)
        readonly property int bMod: Number(bands.moderate || 0)
        readonly property int bHeavy: Number(bands.heavy || 0)
        readonly property int total: Math.max(1, bIdle + bLight + bMod + bHeavy)
        readonly property bool hasAny: (bIdle + bLight + bMod + bHeavy) > 0
        radius: 14; color: bv.cMantle
        implicitHeight: 54

        ColumnLayout {
            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 9; anchors.bottomMargin: 9; spacing: 6
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Text { text: pbRoot.title; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                Item { Layout.fillWidth: true }
                Repeater {
                    model: [
                        { label: "<6W", val: pbRoot.bIdle, col: bv.cInfo },
                        { label: "6-12", val: pbRoot.bLight, col: bv.cSuccess },
                        { label: "12-18", val: pbRoot.bMod, col: bv.cWarn },
                        { label: "18W+", val: pbRoot.bHeavy, col: bv.cDanger }
                    ]
                    Row {
                        required property var modelData
                        spacing: 4
                        Rectangle { width: 7; height: 7; radius: 2; color: modelData.col; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            text: modelData.label + " (" + modelData.val + "h)"
                            color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true; height: 8; radius: 4; color: bv.cSurface0; clip: true
                Row {
                    anchors.fill: parent; visible: pbRoot.hasAny
                    Rectangle { width: parent.width * (pbRoot.bIdle / pbRoot.total); height: parent.height; color: bv.cInfo }
                    Rectangle { width: parent.width * (pbRoot.bLight / pbRoot.total); height: parent.height; color: bv.cSuccess }
                    Rectangle { width: parent.width * (pbRoot.bMod / pbRoot.total); height: parent.height; color: bv.cWarn }
                    Rectangle { width: parent.width * (pbRoot.bHeavy / pbRoot.total); height: parent.height; color: bv.cDanger }
                }
            }
        }
    }

    // ═══════════════════════ DAY VIEW ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: bv.activeTab === "day"
        spacing: 8

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 92; spacing: 10

            // Left: Last 1h with live sparkline & min/max/p95
            Rectangle {
                Layout.fillWidth: false; Layout.preferredWidth: 204; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; anchors.topMargin: 8; anchors.bottomMargin: 8; spacing: 2
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: "Last 1h" + ((bv.lastHour.mins || 0) > 0 && (bv.lastHour.mins || 0) < 55 ? " (" + bv.lastHour.mins + "m)" : "")
                            color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.weight: Font.Bold
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: Number(bv.lastHour.wh || 0).toFixed(2) + " Wh"
                            color: bv.cInfo; font.family: bv.fontMain; font.pixelSize: 12; font.weight: Font.Bold
                        }
                    }
                    Canvas {
                        id: lastHourSparkCanvas
                        Layout.fillWidth: true; Layout.fillHeight: true
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            const pts = bv.lastHour.spark || [];
                            if (pts.length < 2) return;
                            let mn = pts[0], mx = pts[0];
                            for (let i = 1; i < pts.length; i++) {
                                if (pts[i] < mn) mn = pts[i];
                                if (pts[i] > mx) mx = pts[i];
                            }
                            const span = Math.max(2.0, mx - mn);
                            const padY = 3;
                            const gh = Math.max(4, height - padY * 2);
                            ctx.beginPath();
                            for (let i = 0; i < pts.length; i++) {
                                const x = (i / (pts.length - 1)) * width;
                                const y = padY + gh - ((pts[i] - mn) / span) * gh;
                                if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
                            }
                            ctx.strokeStyle = "#89dceb";
                            ctx.lineWidth = 1.6;
                            ctx.stroke();

                            ctx.lineTo(width, height);
                            ctx.lineTo(0, height);
                            ctx.closePath();
                            ctx.fillStyle = "rgba(137, 220, 235, 0.14)";
                            ctx.fill();
                        }
                    }
                    Text {
                        Layout.fillWidth: true; elide: Text.ElideRight
                        text: Number(bv.lastHour.avgW || 0).toFixed(1) + "W avg  ·  " + Number(bv.lastHour.minW || 0).toFixed(1) + "–" + Number(bv.lastHour.maxW || 0).toFixed(1) + "W  ·  p95 " + Number(bv.lastHour.p95W || 0).toFixed(1) + "W"
                        color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9
                    }
                }
            }

            // Center: Hero Day Total Wh
            Rectangle {
                id: dayHeroCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                readonly property real diff: bv.dayPrevWh > 0 ? (bv.dayTotalWh - bv.dayPrevWh) : 0
                ColumnLayout {
                    anchors.centerIn: parent; spacing: 2
                    Text { Layout.alignment: Qt.AlignHCenter; text: bv.dayTotalWh.toFixed(2) + " Wh"; color: bv.cText; font.family: bv.fontMain; font.pixelSize: 30; font.weight: Font.Black }
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter; spacing: 4
                        Text {
                            visible: bv.dayPrevWh > 0 && dayHeroCard.diff !== 0
                            text: dayHeroCard.diff > 0 ? "󰁝" : "󰁅"
                            color: dayHeroCard.diff > 0 ? bv.cWarn : bv.cSuccess
                            font.family: bv.fontMain; font.pixelSize: 13
                        }
                        Text {
                            text: bv.fmtDelta(bv.dayTotalWh, bv.dayPrevWh, "day") + "  ·  Avg " + bv.dayAvgW.toFixed(1) + "W  ·  Peak " + bv.dayPeakW.toFixed(1) + "W"
                            color: (bv.dayPrevWh <= 0 || dayHeroCard.diff === 0) ? bv.cSubtext : (dayHeroCard.diff > 0 ? bv.cWarn : bv.cSuccess)
                            font.family: bv.fontMain; font.pixelSize: 10; font.weight: Font.Medium
                        }
                    }
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: bv.plural(Number(bv.dayData.activeHours || 0), "active hour") + "  ·  Avg " + Number(bv.dayData.avgHourlyWh || 0).toFixed(2) + " Wh/hr  ·  " + Number(bv.dayData.totalCycles || 0).toFixed(2) + "× full cap"
                        color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9
                    }
                }
            }

            // Right: Peak Hour & Battery % range
            Rectangle {
                Layout.fillWidth: false; Layout.preferredWidth: 182; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                Column {
                    anchors.centerIn: parent; spacing: 3
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Peak hour"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10 }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: bv.fmtPeakHour12(bv.dayData.peakHour); color: bv.cText; font.family: bv.fontMain; font.pixelSize: 14; font.weight: Font.Bold }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: Number(bv.dayData.peakHourWh || 0) > 0 ? (Number(bv.dayData.peakHourWh).toFixed(2) + " Wh used") : "No usage yet"
                        color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: Number(bv.dayData.batPctMax || 0) > 0
                        text: "SOC: " + Number(bv.dayData.batPctMin || 0) + "%–" + Number(bv.dayData.batPctMax || 0) + "%" + (Number(bv.dayData.batPctSwing || 0) > 0 ? " (Δ" + bv.dayData.batPctSwing + "%)" : "")
                        color: bv.cInfo; font.family: bv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                    }
                }
            }
        }

        // 24-Hour Stacked Battery/AC Energy Chart with Avg reference line
        Rectangle {
            id: dayHourlyCard
            Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: bv.cMantle
            property int hoverHour: -1
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 13; spacing: 5
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "HOURLY ENERGY (Wh)"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.1; font.weight: Font.Bold }
                    Row {
                        spacing: 10; Layout.leftMargin: 10
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: bv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: "Bat"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: bv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: "AC"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: {
                            const idx = dayHourlyCard.hoverHour;
                            if (idx < 0) return bv.plural(bv.activeHoursList.length, "active hour") + " today  ·  Avg " + Number(bv.dayData.avgHourlyWh || 0).toFixed(2) + " Wh/hr";
                            const tot = Number((bv.dayData.hourly || [])[idx] || 0);
                            const bat = Number((bv.dayData.hourlyBat || [])[idx] || 0);
                            const ac = Number((bv.dayData.hourlyAc || [])[idx] || 0);
                            const w = Number((bv.dayData.hourlyAvgW || [])[idx] || 0);
                            const bp = Number((bv.dayData.hourlyBatPct || [])[idx] || 0);
                            return bv.fmtHourRange12(idx) + "  ·  " + tot.toFixed(2) + " Wh (B:" + bat.toFixed(1) + " / AC:" + ac.toFixed(1) + ")  ·  " + w.toFixed(1) + "W" + (bp > 0 ? "  ·  " + bp + "%" : "");
                        }
                        color: bv.cAccent; font.family: bv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                    }
                }
                Canvas {
                    id: dayHourlyCanvas
                    Layout.fillWidth: true; Layout.fillHeight: true
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.clearRect(0, 0, width, height);
                        const h = bv.dayData.hourly || [];
                        const hb = bv.dayData.hourlyBat || [];
                        const ha = bv.dayData.hourlyAc || [];
                        let maxV = 0.5;
                        for (let i = 0; i < 24; i++) if (Number(h[i] || 0) > maxV) maxV = Number(h[i]);
                        maxV = Math.ceil(maxV * 2) / 2;
                        const padL = 38, padR = 6, padB = 18, padT = 8;
                        const gw = Math.max(10, width - padL - padR);
                        const gh = Math.max(10, height - padB - padT);
                        ctx.font = "9px '" + bv.fontMain + "'";

                        // Y-axis gridlines & labels
                        ctx.textAlign = "right";
                        const ticks = [0, maxV * 0.5, maxV];
                        for (let t = 0; t < ticks.length; t++) {
                            const tv = ticks[t];
                            const ty = padT + gh - (tv / maxV) * gh;
                            ctx.strokeStyle = "rgba(255, 255, 255, 0.06)";
                            ctx.lineWidth = 1;
                            ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                            ctx.fillStyle = "rgba(156, 163, 184, 0.85)";
                            ctx.fillText(tv.toFixed(1) + "Wh", padL - 5, ty + 3);
                        }

                        // Bars (stacked Bat + AC) + X-axis 12h labels
                        const slotW = gw / 24;
                        const barW = Math.max(5, slotW * 0.62);
                        ctx.textAlign = "center";
                        for (let i = 0; i < 24; i++) {
                            const v = Number(h[i] || 0);
                            const vb = Number(hb[i] || 0);
                            const va = Number(ha[i] || 0);
                            const x = padL + i * slotW + (slotW - barW) * 0.5;
                            const isHover = dayHourlyCard.hoverHour === i;
                            if (v <= 0) {
                                ctx.fillStyle = isHover ? "rgba(255,255,255,0.45)" : "rgba(255, 255, 255, 0.10)";
                                ctx.beginPath(); ctx.roundedRect(x, padT + gh - 3, barW, 3, 2, 2); ctx.fill();
                            } else {
                                const totH = Math.max(5, (v / maxV) * gh);
                                const batH = (vb / v) * totH;
                                const acH = totH - batH;
                                if (isHover) {
                                    ctx.fillStyle = "#ffffff";
                                    ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, totH, 4, 4); ctx.fill();
                                } else {
                                    if (vb > 0) {
                                        ctx.fillStyle = "#a6e3a1";
                                        ctx.beginPath(); ctx.roundedRect(x, padT + gh - batH, barW, batH, va > 0 ? 0 : 4, va > 0 ? 0 : 4); ctx.fill();
                                    }
                                    if (va > 0) {
                                        ctx.fillStyle = "rgba(137, 220, 235, 0.78)";
                                        ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, Math.max(2, acH), 4, 4); ctx.fill();
                                    }
                                }
                            }
                            if (i % 3 === 0 || i === 23) {
                                ctx.fillStyle = "rgba(156, 163, 184, 0.9)";
                                ctx.fillText(bv.fmtHour12(i), padL + i * slotW + slotW * 0.5, height - 3);
                            }
                        }

                        // Dashed average hourly Wh reference line
                        const avgHr = Number(bv.dayData.avgHourlyWh || 0);
                        if (avgHr > 0 && avgHr <= maxV) {
                            const ay = padT + gh - (avgHr / maxV) * gh;
                            ctx.save();
                            ctx.setLineDash([4, 4]);
                            ctx.strokeStyle = "rgba(249, 226, 175, 0.55)";
                            ctx.lineWidth = 1;
                            ctx.beginPath(); ctx.moveTo(padL, ay); ctx.lineTo(width - padR, ay); ctx.stroke();
                            ctx.restore();
                        }
                    }
                    MouseArea {
                        anchors.fill: parent; hoverEnabled: true
                        onPositionChanged: m => {
                            const idx = Math.floor((m.x - 38) / Math.max(1, (width - 44) / 24));
                            dayHourlyCard.hoverHour = (idx >= 0 && idx < 24) ? idx : -1;
                            dayHourlyCanvas.requestPaint();
                        }
                        onExited: { dayHourlyCard.hoverHour = -1; dayHourlyCanvas.requestPaint(); }
                    }
                }
            }
        }

        // Middle 3-card insight strip: Top Drain Hours | Power Bands | Runtime & Charge
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 92; spacing: 10

            // Top 3 Drain Hours
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: bv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 10; anchors.bottomMargin: 10; spacing: 6
                    Text { text: "TOP DRAIN HOURS"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                    Repeater {
                        model: bv.topHoursList.slice(0, 3)
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true; spacing: 8
                            Text { text: bv.fmtHour12(Number(modelData.hour)); color: bv.cText; font.family: bv.fontMain; font.pixelSize: 10; Layout.preferredWidth: 40 }
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 6; radius: 3; color: bv.cSurface0; clip: true
                                Rectangle {
                                    width: parent.width * Math.min(1, Number(modelData.pct || 0) / 100.0)
                                    height: parent.height; radius: 3; color: bv.cAccent
                                }
                            }
                            Text { text: Number(modelData.wh).toFixed(1) + "Wh (" + Number(modelData.avgW).toFixed(0) + "W)"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; horizontalAlignment: Text.AlignRight; Layout.preferredWidth: 74 }
                        }
                    }
                    Text {
                        visible: bv.topHoursList.length === 0
                        text: "No hourly data yet"
                        color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10
                    }
                    Item { Layout.fillHeight: true }
                }
            }

            // Power Bands Distribution
            Rectangle {
                id: dayBandsCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: bv.cMantle
                readonly property var bands: bv.dayData.bands || ({})
                readonly property int bIdle: Number(bands.idle || 0)
                readonly property int bLight: Number(bands.light || 0)
                readonly property int bMod: Number(bands.moderate || 0)
                readonly property int bHeavy: Number(bands.heavy || 0)
                readonly property int tot: Math.max(1, bIdle + bLight + bMod + bHeavy)
                readonly property bool hasAny: (bIdle + bLight + bMod + bHeavy) > 0
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 10; anchors.bottomMargin: 10; spacing: 8
                    Text { text: "POWER DISTRIBUTION"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 10; radius: 5; color: bv.cSurface0; clip: true
                        Row {
                            anchors.fill: parent; visible: dayBandsCard.hasAny
                            Rectangle { width: parent.width * (dayBandsCard.bIdle / dayBandsCard.tot); height: parent.height; color: bv.cInfo }
                            Rectangle { width: parent.width * (dayBandsCard.bLight / dayBandsCard.tot); height: parent.height; color: bv.cSuccess }
                            Rectangle { width: parent.width * (dayBandsCard.bMod / dayBandsCard.tot); height: parent.height; color: bv.cWarn }
                            Rectangle { width: parent.width * (dayBandsCard.bHeavy / dayBandsCard.tot); height: parent.height; color: bv.cDanger }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true; columns: 2; rowSpacing: 4; columnSpacing: 12
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: bv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: "Idle <6W: " + dayBandsCard.bIdle + "h"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: bv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: "Light 6–12W: " + dayBandsCard.bLight + "h"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: bv.cWarn; anchors.verticalCenter: parent.verticalCenter } Text { text: "Mod 12–18W: " + dayBandsCard.bMod + "h"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: bv.cDanger; anchors.verticalCenter: parent.verticalCenter } Text { text: "Heavy 18W+: " + dayBandsCard.bHeavy + "h"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                    }
                }
            }

            // Runtime & Cycle Estimates
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: bv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 10; anchors.bottomMargin: 10; spacing: 6
                    Text { text: "RUNTIME & CYCLES"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                    GridLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true; columns: 2; rowSpacing: 4; columnSpacing: 12
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "AT AVG LOAD"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 }
                            Text { text: Number(bv.dayData.estRuntimeHrs || 0) > 0 ? (Number(bv.dayData.estRuntimeHrs).toFixed(1) + " hrs") : "—"; color: bv.cInfo; font.family: bv.fontMain; font.pixelSize: 13; font.bold: true }
                        }
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "AT PEAK LOAD"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 }
                            Text { text: Number(bv.dayData.estPeakHrs || 0) > 0 ? (Number(bv.dayData.estPeakHrs).toFixed(1) + " hrs") : "—"; color: bv.cWarn; font.family: bv.fontMain; font.pixelSize: 13; font.bold: true }
                        }
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "BAT CYCLES"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 }
                            Text { text: Number(bv.dayData.equivCycles || 0).toFixed(2) + " eq"; color: bv.cSuccess; font.family: bv.fontMain; font.pixelSize: 12; font.bold: true }
                        }
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "SAMPLES"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 }
                            Text { text: String(Number(bv.dayData.samples || 0)); color: bv.cText; font.family: bv.fontMain; font.pixelSize: 12; font.bold: true }
                        }
                    }
                }
            }
        }

        TodStrip {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 52
            title: "TODAY TIME OF DAY"
            tod: bv.dayData.tod || ({})
        }

        // Full-width Power Source & Battery Diagnostics Card
        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 108; radius: 16; color: bv.cMantle
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 13; spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "POWER SOURCE & BATTERY HEALTH"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.1; font.weight: Font.Bold }
                    Item { Layout.fillWidth: true }
                    Text {
                        visible: Number(bv.live.voltageV || 0) > 0
                        text: Number(bv.live.voltageV || 0).toFixed(2) + "V · " + Number(bv.live.currentA || 0).toFixed(2) + "A" + (Number(bv.live.chargeLimit || 0) > 0 ? " · Limit " + bv.live.chargeLimit + "%" : "")
                        color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; Layout.rightMargin: 8
                    }
                    Rectangle {
                        height: 18; radius: 5; color: bv.cSurface0
                        implicitWidth: stTxt.implicitWidth + 12
                        Text { id: stTxt; anchors.centerIn: parent; text: String(bv.live.status || "Unknown").toUpperCase(); color: bv.cInfo; font.family: bv.fontMain; font.pixelSize: 9; font.bold: true }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true; height: 10; radius: 5; color: bv.cSurface0; clip: true
                    Row {
                        anchors.fill: parent; visible: bv.dayTotalWh > 0
                        Rectangle { width: parent.width * (bv.dayBatWh / Math.max(0.001, bv.dayTotalWh)); height: parent.height; color: bv.cSuccess }
                        Rectangle { width: parent.width * (bv.dayAcWh / Math.max(0.001, bv.dayTotalWh)); height: parent.height; color: bv.cInfo }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; spacing: 18
                    Row { spacing: 5
                        Rectangle { width: 8; height: 8; radius: 2; color: bv.cSuccess; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: "Battery: " + bv.dayBatWh.toFixed(2) + " Wh (" + bv.dayBatShare + "%)"; color: bv.cText; font.family: bv.fontMain; font.pixelSize: 11 }
                    }
                    Row { spacing: 5
                        Rectangle { width: 8; height: 8; radius: 2; color: bv.cInfo; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: "AC: " + bv.dayAcWh.toFixed(2) + " Wh (" + bv.dayAcShare + "%)"; color: bv.cText; font.family: bv.fontMain; font.pixelSize: 11 }
                    }
                    Item { Layout.fillWidth: true }
                    Text { text: "Health: "; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 11 }
                    Text { text: (bv.live.health || 0) + "%"; color: (bv.live.health || 0) < 50 ? bv.cDanger : bv.cSuccess; font.family: bv.fontMain; font.pixelSize: 11; font.bold: true }
                    Text { text: "·  Cap: " + Number(bv.live.fullWh || 0).toFixed(1) + " / " + Number(bv.live.designWh || 0).toFixed(1) + " Wh"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 11 }
                    Text {
                        visible: Number(bv.live.lostWh || 0) > 0
                        text: "(−" + Number(bv.live.lostWh || 0).toFixed(1) + " wear)"
                        color: bv.cDanger; font.family: bv.fontMain; font.pixelSize: 10
                    }
                }
            }
        }
    }

    // ═══════════════════════ WEEK VIEW ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: bv.activeTab === "week"
        spacing: 9

        // Top: 7×24 rolling heatmap card + 4 compact summary cards
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 268; spacing: 10

            Rectangle {
                id: weekHeatCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                readonly property real gap: 4
                property int hoverDay: -1
                property int hoverHour: -1
                function cellVal(d, h) {
                    const row = bv.weekHeatmapRows[d];
                    return (row && Array.isArray(row.hours) && row.hours[h]) ? Number(row.hours[h]) : 0;
                }
                function cellAvgW(d, h) {
                    const row = bv.weekHeatmapRows[d];
                    return (row && Array.isArray(row.hoursAvgW) && row.hoursAvgW[h]) ? Number(row.hoursAvgW[h]) : 0;
                }

                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "7×24 HOURLY HEATMAP"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: {
                                if (weekHeatCard.hoverDay >= 0 && weekHeatCard.hoverHour >= 0) {
                                    const row = bv.weekHeatmapRows[weekHeatCard.hoverDay];
                                    const lbl = row ? row.shortLabel : "";
                                    const v = weekHeatCard.cellVal(weekHeatCard.hoverDay, weekHeatCard.hoverHour);
                                    const w = weekHeatCard.cellAvgW(weekHeatCard.hoverDay, weekHeatCard.hoverHour);
                                    return lbl + " " + bv.fmtHourRange12(weekHeatCard.hoverHour) + " · " + v.toFixed(2) + " Wh" + (w > 0 ? " (" + w.toFixed(1) + "W)" : "");
                                }
                                return String(bv.weekData.range || "");
                            }
                            color: bv.cAccent; font.family: bv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true; spacing: 8
                        Column {
                            id: wkLabels; Layout.fillWidth: false; Layout.preferredWidth: 66; Layout.fillHeight: true; spacing: weekHeatCard.gap
                            Repeater {
                                model: 7
                                Text {
                                    required property int index
                                    readonly property bool isTarget: bv.weekHeatmapRows[index] ? !!bv.weekHeatmapRows[index].isTarget : false
                                    width: wkLabels.width; height: (wkLabels.height - weekHeatCard.gap * 6) / 7
                                    verticalAlignment: Text.AlignVCenter
                                    text: bv.weekHeatmapRows[index] ? String(bv.weekHeatmapRows[index].label || "") : ""
                                    color: (isTarget || weekHeatCard.hoverDay === index) ? bv.cText : bv.cSubtext
                                    font.family: bv.fontMain; font.pixelSize: 10
                                    font.weight: (isTarget || weekHeatCard.hoverDay === index) ? Font.Bold : Font.Normal
                                }
                            }
                        }
                        Item {
                            id: wkGrid; Layout.fillWidth: true; Layout.fillHeight: true
                            readonly property real cellW: (width - weekHeatCard.gap * 23) / 24
                            readonly property real cellH: (height - weekHeatCard.gap * 6) / 7
                            Repeater {
                                model: 168
                                Rectangle {
                                    required property int index
                                    readonly property int dIdx: Math.floor(index / 24)
                                    readonly property int hIdx: index % 24
                                    readonly property real val: weekHeatCard.cellVal(dIdx, hIdx)
                                    x: hIdx * (wkGrid.cellW + weekHeatCard.gap); y: dIdx * (wkGrid.cellH + weekHeatCard.gap)
                                    width: Math.max(2, wkGrid.cellW); height: Math.max(2, wkGrid.cellH); radius: Math.min(width, height) * 0.25
                                    color: bv.heatmapColor(val, bv.weekMaxHourWh)
                                    border.width: (weekHeatCard.hoverDay === dIdx && weekHeatCard.hoverHour === hIdx) ? 1.5 : 1
                                    border.color: (weekHeatCard.hoverDay === dIdx && weekHeatCard.hoverHour === hIdx) ? bv.cText : (val > 0 ? "transparent" : Qt.rgba(1, 1, 1, 0.08))
                                }
                            }
                            MouseArea {
                                anchors.fill: parent; hoverEnabled: true
                                function upd(mx, my) {
                                    const h = Math.floor(mx / (wkGrid.cellW + weekHeatCard.gap));
                                    const d = Math.floor(my / (wkGrid.cellH + weekHeatCard.gap));
                                    weekHeatCard.hoverHour = (h >= 0 && h < 24) ? h : -1;
                                    weekHeatCard.hoverDay = (d >= 0 && d < 7) ? d : -1;
                                }
                                onPositionChanged: m => upd(m.x, m.y)
                                onEntered: upd(mouseX, mouseY)
                                onExited: { weekHeatCard.hoverHour = -1; weekHeatCard.hoverDay = -1; }
                            }
                        }
                        Column {
                            id: wkTotals; Layout.fillWidth: false; Layout.preferredWidth: 46; Layout.fillHeight: true; spacing: weekHeatCard.gap
                            Repeater {
                                model: 7
                                Text {
                                    required property int index; width: wkTotals.width; height: (wkTotals.height - weekHeatCard.gap * 6) / 7
                                    verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignRight
                                    text: (bv.weekData.days && bv.weekData.days[index] && bv.weekData.days[index].wh > 0) ? (Number(bv.weekData.days[index].wh).toFixed(1) + "Wh") : "0Wh"
                                    color: (bv.weekData.days && bv.weekData.days[index] && bv.weekData.days[index].wh > 0) ? bv.cText : bv.cSubtext
                                    font.family: bv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Row {
                            Layout.fillWidth: true; Layout.leftMargin: 74; Layout.rightMargin: 12
                            Repeater {
                                model: [0, 6, 12, 18, 23]
                                Text {
                                    required property int modelData
                                    width: parent.width / 5
                                    horizontalAlignment: modelData === 0 ? Text.AlignLeft : (modelData === 23 ? Text.AlignRight : Text.AlignHCenter)
                                    text: bv.fmtHour12(modelData)
                                    color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9
                                }
                            }
                        }
                        Row {
                            spacing: 3
                            Text { text: "Less"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                            Repeater { model: [0, 1, 2, 3, 4, 5]; Rectangle { required property int modelData; width: 9; height: 9; radius: 2; color: bv.heatmapColorForLevel(modelData) } }
                            Text { text: "More"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }
                }
            }

            // Right: 4 stacked summary cards
            ColumnLayout {
                Layout.fillWidth: false; Layout.preferredWidth: 196; Layout.fillHeight: true; spacing: 8
                Repeater {
                    model: [
                        { label: "WEEK TOTAL", value: bv.weekTotalWh.toFixed(1) + " Wh", sub: bv.fmtDelta(bv.weekTotalWh, Number(bv.weekData.prevWh || 0), "week"), col: bv.cText },
                        { label: "DAILY AVG", value: Number(bv.weekData.dailyAvgWh || 0).toFixed(1) + " Wh", sub: "Median " + Number(bv.weekData.medianDailyWh || 0).toFixed(1) + " · " + bv.plural(Number(bv.weekData.activeDays || 0), "day"), col: bv.cAccent },
                        { label: "AVG / PEAK POWER", value: Number(bv.weekData.avgW || 0).toFixed(1) + "W / " + Number(bv.weekData.peakW || 0).toFixed(1) + "W", sub: Number(bv.weekData.equivCycles || 0).toFixed(2) + " eq bat cycles", col: bv.cInfo },
                        { label: "PEAK HOUR", value: bv.fmtPeakHour12(bv.weekData.peakHour), sub: Number(bv.weekData.peakHourAvgW || 0).toFixed(1) + "W avg across week", col: bv.cWarn }
                    ]
                    Rectangle {
                        required property var modelData
                        Layout.fillWidth: true; Layout.fillHeight: true; radius: 13; color: bv.cMantle
                        Column { anchors.centerIn: parent; spacing: 1
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; font.letterSpacing: 0.9; font.weight: Font.Bold }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: bv.fontMain; font.pixelSize: 14; font.weight: Font.Black }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.sub; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 }
                        }
                    }
                }
            }
        }

        // Middle: Daily Stacked Bar Chart + Source Split & Active Days Ranking
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 10

            // Left: 7-day stacked Battery/AC bar chart
            Rectangle {
                id: weekBarsCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                property int hoverIdx: -1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "DAILY ENERGY (Wh)"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Row {
                            spacing: 8; Layout.leftMargin: 8
                            Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: bv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: "Bat"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                            Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: bv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: "AC"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: {
                                const ds = bv.weekData.days || [];
                                if (weekBarsCard.hoverIdx < 0 || !ds[weekBarsCard.hoverIdx])
                                    return "Avg " + Number(bv.weekData.dailyAvgWh || 0).toFixed(1) + " Wh/d";
                                const d = ds[weekBarsCard.hoverIdx];
                                return bv.fmtShortDate(d.date) + " · " + Number(d.wh || 0).toFixed(2) + " Wh (B:" + Number(d.batWh || 0).toFixed(1) + " / AC:" + Number(d.acWh || 0).toFixed(1) + ") · " + Number(d.avgW || 0).toFixed(1) + "W";
                            }
                            color: bv.cAccent; font.family: bv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                        }
                    }
                    Canvas {
                        id: weekBarsCanvas
                        Layout.fillWidth: true; Layout.fillHeight: true
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            const ds = bv.weekData.days || [];
                            if (ds.length === 0) return;
                            let maxV = 1.0;
                            for (let i = 0; i < ds.length; i++) if (Number(ds[i].wh || 0) > maxV) maxV = Number(ds[i].wh);
                            maxV = Math.ceil(maxV);
                            const padL = 36, padR = 6, padB = 18, padT = 8;
                            const gw = Math.max(10, width - padL - padR);
                            const gh = Math.max(10, height - padB - padT);
                            ctx.font = "9px '" + bv.fontMain + "'";
                            ctx.textAlign = "right";
                            [0, maxV * 0.5, maxV].forEach(tv => {
                                const ty = padT + gh - (tv / maxV) * gh;
                                ctx.strokeStyle = "rgba(255,255,255,0.06)"; ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                                ctx.fillStyle = "rgba(156,163,184,0.85)"; ctx.fillText(tv.toFixed(0) + "Wh", padL - 5, ty + 3);
                            });
                            const slotW = gw / ds.length;
                            const barW = Math.max(12, slotW * 0.55);
                            ctx.textAlign = "center";
                            for (let i = 0; i < ds.length; i++) {
                                const v = Number(ds[i].wh || 0);
                                const vb = Number(ds[i].batWh || 0);
                                const va = Number(ds[i].acWh || 0);
                                const x = padL + i * slotW + (slotW - barW) * 0.5;
                                const isHover = weekBarsCard.hoverIdx === i;
                                if (v <= 0) {
                                    ctx.fillStyle = isHover ? "rgba(255,255,255,0.35)" : "rgba(255,255,255,0.10)";
                                    ctx.beginPath(); ctx.roundedRect(x, padT + gh - 3, barW, 3, 2, 2); ctx.fill();
                                } else {
                                    const totH = Math.max(5, (v / maxV) * gh);
                                    if (isHover) {
                                        ctx.fillStyle = "#ffffff";
                                        ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, totH, 4, 4); ctx.fill();
                                    } else {
                                        const batH = (vb / v) * totH;
                                        const acH = totH - batH;
                                        if (vb > 0) {
                                            ctx.fillStyle = "#a6e3a1";
                                            ctx.beginPath(); ctx.roundedRect(x, padT + gh - batH, barW, batH, va > 0 ? 0 : 4, va > 0 ? 0 : 4); ctx.fill();
                                        }
                                        if (va > 0) {
                                            ctx.fillStyle = "rgba(137, 220, 235, 0.78)";
                                            ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, Math.max(2, acH), 4, 4); ctx.fill();
                                        }
                                    }
                                }
                                ctx.fillStyle = isHover ? "#ffffff" : "rgba(156,163,184,0.9)";
                                ctx.fillText(String(ds[i].label || ""), padL + i * slotW + slotW * 0.5, height - 3);
                            }
                            const avgD = Number(bv.weekData.dailyAvgWh || 0);
                            if (avgD > 0 && avgD <= maxV) {
                                const ay = padT + gh - (avgD / maxV) * gh;
                                ctx.save();
                                ctx.setLineDash([4, 4]);
                                ctx.strokeStyle = "rgba(249, 226, 175, 0.55)";
                                ctx.lineWidth = 1;
                                ctx.beginPath(); ctx.moveTo(padL, ay); ctx.lineTo(width - padR, ay); ctx.stroke();
                                ctx.restore();
                            }
                        }
                        MouseArea {
                            anchors.fill: parent; hoverEnabled: true
                            onPositionChanged: m => {
                                const n = Math.max(1, (bv.weekData.days || []).length);
                                const idx = Math.floor((m.x - 36) / Math.max(1, (width - 42) / n));
                                weekBarsCard.hoverIdx = (idx >= 0 && idx < n) ? idx : -1;
                                weekBarsCanvas.requestPaint();
                            }
                            onExited: { weekBarsCard.hoverIdx = -1; weekBarsCanvas.requestPaint(); }
                        }
                    }
                }
            }

            // Right: Source Split + Top Days in Week
            Rectangle {
                Layout.fillWidth: false; Layout.preferredWidth: 320; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13; spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "WEEK SOURCE SPLIT"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: Number(bv.weekData.batSharePct || 0) + "% Bat · " + Number(bv.weekData.acSharePct || 0) + "% AC"
                            color: bv.cText; font.family: bv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                        }
                    }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 9; radius: 5; color: bv.cSurface0; clip: true
                        Row {
                            anchors.fill: parent; visible: bv.weekTotalWh > 0
                            Rectangle { width: parent.width * (Number(bv.weekData.batWh || 0) / Math.max(0.001, bv.weekTotalWh)); height: parent.height; color: bv.cSuccess }
                            Rectangle { width: parent.width * (Number(bv.weekData.acWh || 0) / Math.max(0.001, bv.weekTotalWh)); height: parent.height; color: bv.cInfo }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 14
                        Text { text: "Battery: " + Number(bv.weekData.batWh || 0).toFixed(1) + " Wh"; color: bv.cSuccess; font.family: bv.fontMain; font.pixelSize: 9; font.bold: true }
                        Text { text: "AC: " + Number(bv.weekData.acWh || 0).toFixed(1) + " Wh"; color: bv.cInfo; font.family: bv.fontMain; font.pixelSize: 9; font.bold: true }
                    }
                    Text { text: "MOST ACTIVE DAYS"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold; Layout.topMargin: 2 }
                    Repeater {
                        model: {
                            const ds = (bv.weekData.days || []).filter(d => Number(d.wh || 0) > 0).slice();
                            ds.sort((a, b) => Number(b.wh || 0) - Number(a.wh || 0));
                            return ds.slice(0, 3);
                        }
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true; spacing: 6
                            Text { text: bv.fmtShortDate(modelData.date); color: bv.cText; font.family: bv.fontMain; font.pixelSize: 9; Layout.preferredWidth: 46 }
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 6; radius: 3; color: bv.cSurface0; clip: true
                                Rectangle {
                                    width: parent.width * Math.min(1, Number(modelData.wh || 0) / Math.max(0.01, Number(bv.weekData.worstWh || 1)))
                                    height: parent.height; radius: 3; color: bv.cAccent
                                }
                            }
                            Text { text: Number(modelData.wh).toFixed(1) + "Wh"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; horizontalAlignment: Text.AlignRight; Layout.preferredWidth: 48 }
                        }
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }

        // 4-card strip: Weekday vs Weekend vs Lowest vs Peak Day
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 56; spacing: 9
            Repeater {
                model: [
                    { label: "WEEKDAY AVG", value: Number(bv.weekData.weekdayAvgWh || 0).toFixed(1) + " Wh", col: bv.cInfo },
                    { label: "WEEKEND AVG", value: Number(bv.weekData.weekendAvgWh || 0).toFixed(1) + " Wh", col: bv.cWarn },
                    { label: "LOWEST DAY", value: (bv.weekData.bestDay ? bv.fmtShortDate(bv.weekData.bestDay) + " · " : "") + Number(bv.weekData.bestWh || 0).toFixed(1) + " Wh", col: bv.cSuccess },
                    { label: "PEAK DAY", value: (bv.weekData.worstDay ? bv.fmtShortDate(bv.weekData.worstDay) + " · " : "") + Number(bv.weekData.worstWh || 0).toFixed(1) + " Wh", col: bv.cDanger }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: bv.cMantle
                    Column { anchors.centerIn: parent; spacing: 2
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: bv.fontMain; font.pixelSize: 13; font.weight: Font.Black }
                    }
                }
            }
        }

        // Bottom dual strip: Power Bands + Time of Day
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 52; spacing: 10
            PowerBandsStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "WEEK POWER BANDS"; bands: bv.weekData.bands || ({}) }
            TodStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "WEEK TIME OF DAY"; tod: bv.weekData.tod || ({}) }
        }
    }

    // ═══════════════════════ MONTH VIEW (ROLLING 30 DAYS) ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: bv.activeTab === "month"
        spacing: 9

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 78; spacing: 8
            Repeater {
                model: [
                    { label: "30-DAY TOTAL", value: bv.fmtEnergy(bv.monthData.totalWh || 0), sub: bv.fmtDelta(Number(bv.monthData.totalWh || 0), Number(bv.monthData.prevWh || 0), "30d"), col: bv.cAccent },
                    { label: "ACTIVE DAYS", value: String(bv.monthData.activeDays || 0), sub: "High drain: " + Number(bv.monthData.highDrainDays || 0) + "d", col: bv.cInfo },
                    { label: "AVG POWER", value: Number(bv.monthData.avgW || 0).toFixed(1) + " W", sub: "Median " + Number(bv.monthData.medianDailyWh || 0).toFixed(1) + " Wh/d", col: bv.cText },
                    { label: "BATTERY WH", value: Number(bv.monthData.batWh || 0).toFixed(1) + " Wh", sub: bv.monthBatShare + "% · " + Number(bv.monthData.equivCycles || 0).toFixed(1) + " cyc", col: bv.cSuccess },
                    { label: "AC WH", value: Number(bv.monthData.acWh || 0).toFixed(1) + " Wh", sub: bv.monthAcShare + "% on AC", col: bv.cWarn }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.fillHeight: true; radius: 14; color: bv.cMantle
                    Column {
                        anchors.centerIn: parent; width: parent.width - 12; spacing: 2
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: bv.fontMain; font.pixelSize: 16; font.weight: Font.Black }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.sub; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 274; spacing: 10

            // Rolling 30-day heatmap
            Rectangle {
                id: fullMonthCard
                Layout.fillWidth: false; Layout.preferredWidth: 326; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                property string hoverLabel: ""
                property real hoverWh: 0
                property real hoverAvgW: 0
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 12; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "ROLLING 30-DAY HEATMAP"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: fullMonthCard.hoverLabel !== ""
                                ? (fullMonthCard.hoverLabel + " · " + fullMonthCard.hoverWh.toFixed(1) + "Wh" + (fullMonthCard.hoverAvgW > 0 ? " (" + fullMonthCard.hoverAvgW.toFixed(1) + "W)" : ""))
                                : (bv.monthData.label || "")
                            color: bv.cAccent; font.family: bv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 5
                        Repeater {
                            model: ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
                            Text {
                                required property string modelData
                                Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter
                                text: modelData; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9
                            }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true
                        columns: 7; rowSpacing: 5; columnSpacing: 5
                        Repeater {
                            model: bv.monthGridModel
                            Rectangle {
                                required property var modelData
                                Layout.fillWidth: true; Layout.fillHeight: true; radius: 7
                                readonly property real dWh: Number(modelData.wh)
                                readonly property bool valid: dWh >= 0
                                opacity: valid ? 1.0 : 0.0
                                color: bv.heatmapColor(dWh, bv.monthMaxDayWh)
                                border.width: fullMonthCard.hoverLabel === modelData.label && valid ? 1.5 : (dWh <= 0 ? 1 : 0)
                                border.color: fullMonthCard.hoverLabel === modelData.label ? bv.cText : Qt.rgba(1, 1, 1, 0.08)
                                Text { anchors.centerIn: parent; text: modelData.day > 0 ? String(modelData.day) : ""; color: bv.heatmapTextColor(parent.dWh, bv.monthMaxDayWh); font.family: bv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold }
                                MouseArea {
                                    anchors.fill: parent; hoverEnabled: true; enabled: parent.valid
                                    onEntered: { fullMonthCard.hoverLabel = modelData.label; fullMonthCard.hoverWh = Math.max(0, dWh); fullMonthCard.hoverAvgW = Number(modelData.avgW || 0); }
                                    onExited: { fullMonthCard.hoverLabel = ""; fullMonthCard.hoverWh = 0; fullMonthCard.hoverAvgW = 0; }
                                }
                            }
                        }
                    }
                    Row { Layout.alignment: Qt.AlignRight; spacing: 3
                        Text { text: "Less"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                        Repeater { model: [0, 1, 2, 3, 4, 5]; Rectangle { required property int modelData; width: 10; height: 10; radius: 2; color: bv.heatmapColorForLevel(modelData) } }
                        Text { text: "More"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }

            // Daily Trend Canvas with dashed average reference line
            Rectangle {
                id: monthTrendCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: bv.cMantle
                property int hoverIdx: -1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "DAILY TREND (Wh)"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: {
                                if (monthTrendCard.hoverIdx < 0 || !bv.monthDaysRaw[monthTrendCard.hoverIdx])
                                    return bv.plural(Number(bv.monthData.activeDays || 0), "active day") + " · Avg " + Number(bv.monthData.dailyAvgWh || 0).toFixed(1) + " Wh/d";
                                const d = bv.monthDaysRaw[monthTrendCard.hoverIdx];
                                return d.label + " · " + Number(d.wh || 0).toFixed(2) + " Wh" + (Number(d.avgW || 0) > 0 ? " (" + Number(d.avgW).toFixed(1) + "W avg, " + Number(d.peakW || 0).toFixed(1) + "W pk)" : "");
                            }
                            color: bv.cAccent; font.family: bv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                        }
                    }
                    Canvas {
                        id: monthTrendCanvas
                        Layout.fillWidth: true; Layout.fillHeight: true
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            const ds = bv.monthDaysRaw || [];
                            if (ds.length === 0) return;
                            let maxV = 1.0;
                            for (let i = 0; i < ds.length; i++) if (Number(ds[i].wh || 0) > maxV) maxV = Number(ds[i].wh);
                            maxV = Math.ceil(maxV);
                            const padL = 36, padR = 6, padB = 18, padT = 8;
                            const gw = Math.max(10, width - padL - padR);
                            const gh = Math.max(10, height - padB - padT);
                            ctx.font = "9px '" + bv.fontMain + "'";
                            ctx.textAlign = "right";
                            [0, maxV * 0.5, maxV].forEach(tv => {
                                const ty = padT + gh - (tv / maxV) * gh;
                                ctx.strokeStyle = "rgba(255,255,255,0.06)"; ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                                ctx.fillStyle = "rgba(156,163,184,0.85)"; ctx.fillText(tv.toFixed(0) + "Wh", padL - 5, ty + 3);
                            });
                            const slotW = gw / ds.length;
                            const barW = Math.max(4, slotW * 0.65);
                            ctx.textAlign = "center";
                            for (let i = 0; i < ds.length; i++) {
                                const v = Number(ds[i].wh || 0);
                                const x = padL + i * slotW + (slotW - barW) * 0.5;
                                const bh = v > 0 ? Math.max(5, (v / maxV) * gh) : 3;
                                ctx.fillStyle = monthTrendCard.hoverIdx === i ? "#ffffff" : (v > 0 ? bv.heatmapColor(v, maxV) : "rgba(255,255,255,0.12)");
                                ctx.beginPath(); ctx.roundedRect(x, padT + gh - bh, barW, bh, 3, 3); ctx.fill();
                                if (i === 0 || i === ds.length - 1 || i % 7 === 0) {
                                    ctx.fillStyle = "rgba(156,163,184,0.9)";
                                    ctx.fillText(String(ds[i].day), padL + i * slotW + slotW * 0.5, height - 3);
                                }
                            }
                            const avgD = Number(bv.monthData.dailyAvgWh || 0);
                            if (avgD > 0 && avgD <= maxV) {
                                const ay = padT + gh - (avgD / maxV) * gh;
                                ctx.save();
                                ctx.setLineDash([4, 4]);
                                ctx.strokeStyle = "rgba(249, 226, 175, 0.55)";
                                ctx.lineWidth = 1;
                                ctx.beginPath(); ctx.moveTo(padL, ay); ctx.lineTo(width - padR, ay); ctx.stroke();
                                ctx.restore();
                            }
                        }
                        MouseArea {
                            anchors.fill: parent; hoverEnabled: true
                            onPositionChanged: m => {
                                const n = Math.max(1, bv.monthDaysRaw.length);
                                const idx = Math.floor((m.x - 36) / Math.max(1, (width - 42) / n));
                                monthTrendCard.hoverIdx = (idx >= 0 && idx < n) ? idx : -1;
                                monthTrendCanvas.requestPaint();
                            }
                            onExited: { monthTrendCard.hoverIdx = -1; monthTrendCanvas.requestPaint(); }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 54; spacing: 10
            PowerBandsStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "30-DAY POWER BANDS"; bands: bv.monthData.bands || ({}) }
            TodStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "30-DAY TIME OF DAY"; tod: bv.monthData.tod || ({}) }
        }

        Rectangle {
            Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: bv.cMantle
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 14; spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "30-DAY POWER SOURCE & HIGHLIGHTS"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.1; font.weight: Font.Bold }
                    Item { Layout.fillWidth: true }
                    Text { text: "Battery: " + bv.monthBatWh.toFixed(2) + " Wh (" + bv.monthBatShare + "%)  ·  AC: " + bv.monthAcWh.toFixed(2) + " Wh (" + bv.monthAcShare + "%)"; color: bv.cText; font.family: bv.fontMain; font.pixelSize: 11 }
                }
                Rectangle {
                    Layout.fillWidth: true; height: 10; radius: 5; color: bv.cSurface0; clip: true
                    Row { anchors.fill: parent; visible: bv.monthTotalWh > 0
                        Rectangle { width: parent.width * (bv.monthBatWh / Math.max(0.001, bv.monthTotalWh)); height: parent.height; color: bv.cSuccess }
                        Rectangle { width: parent.width * (bv.monthAcWh / Math.max(0.001, bv.monthTotalWh)); height: parent.height; color: bv.cInfo }
                    }
                }
                Item { Layout.fillHeight: true }
                RowLayout {
                    Layout.fillWidth: true; spacing: 16
                    Text { text: "Weekday: " + Number(bv.monthData.weekdayAvgWh || 0).toFixed(1) + " Wh/d"; color: bv.cInfo; font.family: bv.fontMain; font.pixelSize: 11; font.bold: true }
                    Text { text: "Weekend: " + Number(bv.monthData.weekendAvgWh || 0).toFixed(1) + " Wh/d"; color: bv.cWarn; font.family: bv.fontMain; font.pixelSize: 11; font.bold: true }
                    Text { text: "Peak: " + (bv.monthData.worstDay ? bv.fmtShortDate(bv.monthData.worstDay) + " · " : "") + Number(bv.monthData.worstWh || 0).toFixed(1) + " Wh"; color: bv.cDanger; font.family: bv.fontMain; font.pixelSize: 11 }
                    Item { Layout.fillWidth: true }
                    Text { text: "Streak: " + Number(bv.allTime.streak || 0) + "d (best " + Number(bv.allTime.bestStreak || 0) + "d)  ·  All-time: " + bv.fmtEnergy(bv.allTime.totalWh || 0); color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 11 }
                }
            }
        }
    }

    // ═══════════════════════ YEAR VIEW (ROLLING 365 DAYS) ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: bv.activeTab === "year"
        spacing: 9

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 76; spacing: 8
            Repeater {
                model: [
                    { label: "365-DAY TOTAL", value: bv.fmtEnergy(bv.yearData.totalWh || 0), sub: bv.plural(Number(bv.yearData.activeDays || 0), "active day"), col: bv.cAccent },
                    { label: "DAILY AVG", value: Number(bv.allTime.avgDailyWh || 0).toFixed(1) + " Wh", sub: "Avg power " + Number(bv.yearData.avgW || 0).toFixed(1) + "W", col: bv.cInfo },
                    { label: "BATTERY WH", value: bv.fmtEnergy(bv.yearData.batWh || 0), sub: Number(bv.yearData.batSharePct || 0) + "% discharging", col: bv.cSuccess },
                    { label: "AC WH", value: bv.fmtEnergy(bv.yearData.acWh || 0), sub: Number(bv.yearData.acSharePct || 0) + "% plugged", col: bv.cWarn },
                    { label: "ALL-TIME PEAK", value: Number(bv.allTime.peakW || 0).toFixed(1) + " W", sub: bv.plural(Number(bv.allTime.daysTracked || 0), "day") + " tracked", col: bv.cDanger }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.fillHeight: true; radius: 14; color: bv.cMantle
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 8; spacing: 2
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.label; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.value; color: modelData.col; font.family: bv.fontMain; font.pixelSize: 16; font.weight: Font.Black }
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.sub; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 }
                    }
                }
            }
        }

        Rectangle {
            id: yearHeatCard
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 146; radius: 16; color: bv.cMantle
            property string hoverDate: ""
            property real hoverWh: 0
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "ROLLING 365-DAY HEATMAP"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                    Item { Layout.fillWidth: true }
                    Text { text: yearHeatCard.hoverDate !== "" ? (bv.fmtShortDate(yearHeatCard.hoverDate) + " · " + yearHeatCard.hoverWh.toFixed(2) + " Wh") : (bv.yearData.year || ""); color: bv.cAccent; font.family: bv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                    Repeater {
                        model: bv.yearWeekColumns
                        ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                            Repeater {
                                model: modelData
                                Rectangle {
                                    required property var modelData; Layout.fillWidth: true; Layout.fillHeight: true; radius: 3
                                    readonly property bool valid: !!modelData.valid
                                    readonly property real dWh: Number(modelData.wh || 0)
                                    visible: valid
                                    color: bv.heatmapColor(dWh, bv.yearMaxDayWh)
                                    border.width: (yearHeatCard.hoverDate === String(modelData.date || "") && valid) ? 1.5 : (dWh <= 0 ? 1 : 0)
                                    border.color: (yearHeatCard.hoverDate === String(modelData.date || "") && valid) ? bv.cText : Qt.rgba(1, 1, 1, 0.08)
                                    MouseArea { anchors.fill: parent; hoverEnabled: true; enabled: parent.valid; onEntered: { yearHeatCard.hoverDate = String(modelData.date || ""); yearHeatCard.hoverWh = parent.dWh; } onExited: { yearHeatCard.hoverDate = ""; yearHeatCard.hoverWh = 0; } }
                                }
                            }
                        }
                    }
                }
            }
        }

        // 12-Month Stacked Bat/AC Bars with hover tooltip
        Rectangle {
            id: yearBarsCard
            Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: bv.cMantle
            property int hoverIdx: -1
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 14; spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "ROLLING 12-MONTH TOTALS (Wh)"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                    Row {
                        spacing: 10; Layout.leftMargin: 10
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: bv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: "Bat"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: bv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: "AC"; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9 } }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: {
                            const ms = bv.yearData.months || [];
                            if (yearBarsCard.hoverIdx < 0 || !ms[yearBarsCard.hoverIdx]) return "Hover a month for breakdown";
                            const m = ms[yearBarsCard.hoverIdx];
                            return String(m.fullLabel || m.label) + " · " + bv.fmtEnergy(m.wh) + " (B:" + Number(m.batWh || 0).toFixed(0) + " / AC:" + Number(m.acWh || 0).toFixed(0) + ") · " + Number(m.avgW || 0).toFixed(1) + "W avg";
                        }
                        color: bv.cAccent; font.family: bv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                    }
                }
                Canvas {
                    id: yearBarsCanvas
                    Layout.fillWidth: true; Layout.fillHeight: true
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.clearRect(0, 0, width, height);
                        const ms = bv.yearData.months || [];
                        if (ms.length === 0) return;
                        let maxV = 1.0;
                        for (let i = 0; i < ms.length; i++) if (Number(ms[i].wh || 0) > maxV) maxV = Number(ms[i].wh);
                        maxV = Math.ceil(maxV);
                        const padL = 42, padR = 6, padB = 18, padT = 8;
                        const gw = Math.max(10, width - padL - padR);
                        const gh = Math.max(10, height - padB - padT);
                        ctx.font = "9px '" + bv.fontMain + "'";
                        ctx.textAlign = "right";
                        [0, maxV * 0.5, maxV].forEach(tv => {
                            const ty = padT + gh - (tv / maxV) * gh;
                            ctx.strokeStyle = "rgba(255,255,255,0.06)"; ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                            ctx.fillStyle = "rgba(156,163,184,0.85)"; ctx.fillText(tv.toFixed(0) + "Wh", padL - 5, ty + 3);
                        });
                        const slotW = gw / ms.length;
                        const barW = Math.max(8, slotW * 0.58);
                        ctx.textAlign = "center";
                        for (let i = 0; i < ms.length; i++) {
                            const v = Number(ms[i].wh || 0);
                            const vb = Number(ms[i].batWh || 0);
                            const va = Number(ms[i].acWh || 0);
                            const x = padL + i * slotW + (slotW - barW) * 0.5;
                            const isHover = yearBarsCard.hoverIdx === i;
                            if (v <= 0) {
                                ctx.fillStyle = "rgba(255,255,255,0.12)";
                                ctx.beginPath(); ctx.roundedRect(x, padT + gh - 3, barW, 3, 2, 2); ctx.fill();
                            } else {
                                const totH = Math.max(5, (v / maxV) * gh);
                                if (isHover) {
                                    ctx.fillStyle = "#ffffff";
                                    ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, totH, 4, 4); ctx.fill();
                                } else {
                                    const batH = (vb / v) * totH;
                                    const acH = totH - batH;
                                    if (vb > 0) {
                                        ctx.fillStyle = "#a6e3a1";
                                        ctx.beginPath(); ctx.roundedRect(x, padT + gh - batH, barW, batH, va > 0 ? 0 : 4, va > 0 ? 0 : 4); ctx.fill();
                                    }
                                    if (va > 0) {
                                        ctx.fillStyle = "rgba(137, 220, 235, 0.78)";
                                        ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, Math.max(2, acH), 4, 4); ctx.fill();
                                    }
                                }
                            }
                            ctx.fillStyle = isHover ? "#ffffff" : "rgba(156,163,184,0.9)";
                            ctx.fillText(String(ms[i].label || ""), padL + i * slotW + slotW * 0.5, height - 3);
                        }
                    }
                    MouseArea {
                        anchors.fill: parent; hoverEnabled: true
                        onPositionChanged: m => {
                            const n = Math.max(1, (bv.yearData.months || []).length);
                            const idx = Math.floor((m.x - 42) / Math.max(1, (width - 48) / n));
                            yearBarsCard.hoverIdx = (idx >= 0 && idx < n) ? idx : -1;
                            yearBarsCanvas.requestPaint();
                        }
                        onExited: { yearBarsCard.hoverIdx = -1; yearBarsCanvas.requestPaint(); }
                    }
                }
            }
        }

        // Bottom 5-card Year Highlights strip
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 58; spacing: 8
            Repeater {
                model: [
                    { label: "LOWEST MONTH", value: bv.yearData.bestMonth ? (bv.yearData.bestMonth + " · " + bv.fmtEnergy(bv.yearData.bestMonthWh)) : "—", col: bv.cSuccess },
                    { label: "PEAK MONTH", value: bv.yearData.worstMonth ? (bv.yearData.worstMonth + " · " + bv.fmtEnergy(bv.yearData.worstMonthWh)) : "—", col: bv.cWarn },
                    { label: "PEAK DAY", value: bv.yearData.peakDay ? (bv.fmtShortDate(bv.yearData.peakDay) + " · " + Number(bv.yearData.peakDayWh || 0).toFixed(1) + " Wh") : "—", col: bv.cDanger },
                    { label: "BEST STREAK", value: bv.plural(Number(bv.allTime.bestStreak || 0), "day"), col: bv.cInfo },
                    { label: "EQUIV. CYCLES", value: Number(bv.yearData.equivCycles || 0).toFixed(1) + " cyc", col: bv.cText }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.fillHeight: true; radius: 14; color: bv.cMantle
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 8; spacing: 2
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.label; color: bv.cSubtext; font.family: bv.fontMain; font.pixelSize: 9; font.letterSpacing: 0.9; font.weight: Font.Bold }
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.value; color: modelData.col; font.family: bv.fontMain; font.pixelSize: 12; font.weight: Font.Black }
                    }
                }
            }
        }
    }
}
