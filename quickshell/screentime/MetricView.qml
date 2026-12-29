import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io

Item {
    id: mv

    property string mode: "network" // "network" | "disk"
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

    readonly property var meta: analytics.meta || ({})
    readonly property string aLabel: String(meta.aLabel || (mode === "network" ? "Download" : "Read"))
    readonly property string bLabel: String(meta.bLabel || (mode === "network" ? "Upload" : "Write"))
    readonly property string aShort: String(meta.aShort || (mode === "network" ? "DL" : "R"))
    readonly property string bShort: String(meta.bShort || (mode === "network" ? "UL" : "W"))
    readonly property string rateUnit: String(meta.rateUnit || (mode === "network" ? "Mbps" : "MB/s"))
    readonly property var bandLabels: meta.bandLabels || (mode === "network" ? ["<0.5", "0.5–5", "5–25", "25+"] : ["<1", "1–10", "10–50", "50+"])
    readonly property string titleUpper: mode === "network" ? "NETWORK" : "DISK I/O"

    readonly property var live: analytics.live || ({})
    readonly property var lastHour: analytics.lastHour || ({})
    readonly property var dayData: analytics.day || ({})
    readonly property var weekData: analytics.week || ({})
    readonly property var monthData: analytics.month || ({})
    readonly property var yearData: analytics.year || ({})
    readonly property var allTime: analytics.allTime || ({})

    readonly property real dayTotalMb: Number(dayData.totalMb || 0)
    readonly property real dayPrevMb: Number(dayData.prevMb || 0)
    readonly property real dayAMb: Number(dayData.aMb || 0)
    readonly property real dayBMb: Number(dayData.bMb || 0)
    readonly property int dayAShare: dayTotalMb > 0 ? Math.round((dayAMb / dayTotalMb) * 100) : 0
    readonly property int dayBShare: dayTotalMb > 0 ? Math.max(0, 100 - dayAShare) : 0

    readonly property real weekTotalMb: Number(weekData.totalMb || 0)
    readonly property real monthTotalMb: Number(monthData.totalMb || 0)
    readonly property real monthAMb: Number(monthData.aMb || 0)
    readonly property real monthBMb: Number(monthData.bMb || 0)
    readonly property int monthAShare: monthTotalMb > 0 ? Math.round((monthAMb / monthTotalMb) * 100) : 0
    readonly property int monthBShare: monthTotalMb > 0 ? Math.max(0, 100 - monthAShare) : 0

    readonly property var weekHeatmapRows: weekData.heatmap || []
    readonly property real weekMaxHourMb: Math.max(0.1, Number(weekData.maxHourMb || 0))
    readonly property var monthDaysRaw: monthData.days || []
    readonly property int monthFirstWeekday: Number(monthData.firstWeekday || 0)
    readonly property real monthMaxDayMb: Math.max(0.1, Number(monthData.maxDayMb || 0))
    readonly property var topHoursList: dayData.topHours || []

    readonly property var monthGridModel: {
        const out = [];
        for (let i = 0; i < monthFirstWeekday; i++) out.push({ day: 0, label: "", date: "", mb: -1, avgRate: 0, peakRate: 0 });
        for (let i = 0; i < monthDaysRaw.length; i++) {
            const it = monthDaysRaw[i];
            out.push({
                day: Number(it.day),
                label: String(it.label || ""),
                date: String(it.date || ""),
                mb: Number(it.mb || 0),
                avgRate: Number(it.avgRate || 0),
                peakRate: Number(it.peakRate || 0)
            });
        }
        return out;
    }

    readonly property var yearWeekColumns: {
        const days = yearData.heatmap || [];
        if (days.length === 0) return [];
        const pad = Number(days[0].weekday || 0);
        const cells = [];
        for (let i = 0; i < pad; i++) cells.push({ valid: false, date: "", mb: 0 });
        for (let i = 0; i < days.length; i++) cells.push({ valid: true, date: String(days[i].date || ""), mb: Number(days[i].mb || 0) });
        while (cells.length % 7 !== 0) cells.push({ valid: false, date: "", mb: 0 });
        const cols = [];
        for (let w = 0; w < cells.length; w += 7) cols.push(cells.slice(w, w + 7));
        return cols;
    }
    readonly property real yearMaxDayMb: Math.max(0.1, Number(yearData.maxDayMb || 0))

    function heatmapLevel(val, maxVal) {
        if (!val || val <= 0) return 0;
        const r = Math.min(1.0, val / Math.max(maxVal || 0.1, 0.1));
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
    function heatmapColor(val, maxVal) { return heatmapColorForLevel(heatmapLevel(val, maxVal)); }
    function heatmapTextColor(val, maxVal) { return heatmapLevel(val, maxVal) >= 3 ? cCrust : cText; }

    function fmtSize(mb) {
        const v = Number(mb || 0);
        if (v >= 1024 * 1024) return (v / (1024 * 1024)).toFixed(2) + " TB";
        if (v >= 1024) return (v / 1024).toFixed(2) + " GB";
        if (v >= 10) return v.toFixed(1) + " MB";
        return v.toFixed(2) + " MB";
    }
    function fmtSizeShort(mb) {
        const v = Number(mb || 0);
        if (v >= 1024) return (v / 1024).toFixed(1) + "G";
        return v.toFixed(0) + "M";
    }
    function fmtRate(r) {
        const v = Number(r || 0);
        if (v >= 100) return v.toFixed(0) + " " + rateUnit;
        return v.toFixed(1) + " " + rateUnit;
    }
    function fmtHour12(h) {
        const hh = ((h % 24) + 24) % 24;
        const suffix = hh >= 12 ? "PM" : "AM";
        const disp = (hh % 12 === 0) ? 12 : (hh % 12);
        return disp + " " + suffix;
    }
    function fmtHourRange12(h) { return fmtHour12(h) + " - " + fmtHour12(h + 1); }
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
    function fmtDelta(cur, prev, unit) {
        if (prev <= 0 && cur <= 0) return "No previous " + unit;
        if (prev <= 0) return "First tracked " + unit;
        const pct = Math.round(((cur - prev) / prev) * 100);
        if (pct === 0) return "Same as prev " + unit;
        return (pct > 0 ? "+" : "") + pct + "% vs prev " + unit;
    }
    function plural(n, word) { return n + " " + word + (n === 1 ? "" : "s"); }
    function isoDate(d) {
        return d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0") + "-" + String(d.getDate()).padStart(2, "0");
    }

    function repaintCharts() {
        sparkCanvas.requestPaint();
        dayHourlyCanvas.requestPaint();
        weekBarsCanvas.requestPaint();
        monthTrendCanvas.requestPaint();
        healthTrendCanvas.requestPaint();
        yearBarsCanvas.requestPaint();
    }

    function refresh() {
        if (statsProc.running) statsProc.running = false;
        loading = true;
        statsProc.command = [
            "python3",
            Quickshell.env("HOME") + "/.config/quickshell/screentime/sys_monitor_analytics.py",
            mv.mode,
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
                mv.loading = false;
                try {
                    const obj = JSON.parse(String(text || "").trim() || "{}");
                    if (obj && typeof obj === "object") mv.analytics = obj;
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
        radius: 14; color: mv.cMantle
        implicitHeight: 52

        ColumnLayout {
            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 8; anchors.bottomMargin: 8; spacing: 6
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Text { text: todRoot.title; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                Item { Layout.fillWidth: true }
                Repeater {
                    model: [
                        { label: "Night", val: todRoot.n, col: mv.cInfo },
                        { label: "Morning", val: todRoot.m, col: mv.cSuccess },
                        { label: "Afternoon", val: todRoot.a, col: mv.cWarn },
                        { label: "Evening", val: todRoot.e, col: mv.cAccent }
                    ]
                    Row {
                        required property var modelData
                        spacing: 4
                        Rectangle { width: 7; height: 7; radius: 2; color: modelData.col; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            text: modelData.label + " " + (todRoot.hasAny ? Math.round((modelData.val / todRoot.sum) * 100) : 0) + "%"
                            color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 8; radius: 4; color: mv.cSurface0; clip: true
                Row {
                    anchors.fill: parent; visible: todRoot.hasAny
                    Rectangle { width: parent.width * (todRoot.n / todRoot.sum); height: parent.height; color: mv.cInfo }
                    Rectangle { width: parent.width * (todRoot.m / todRoot.sum); height: parent.height; color: mv.cSuccess }
                    Rectangle { width: parent.width * (todRoot.a / todRoot.sum); height: parent.height; color: mv.cWarn }
                    Rectangle { width: parent.width * (todRoot.e / todRoot.sum); height: parent.height; color: mv.cAccent }
                }
            }
        }
    }

    component BandsStrip: Rectangle {
        id: bRoot
        property var bands: ({})
        property string title: "RATE BANDS"
        readonly property int b0: Number(bands.idle || 0)
        readonly property int b1: Number(bands.light || 0)
        readonly property int b2: Number(bands.moderate || 0)
        readonly property int b3: Number(bands.heavy || 0)
        readonly property int tot: Math.max(1, b0 + b1 + b2 + b3)
        readonly property bool hasAny: (b0 + b1 + b2 + b3) > 0
        radius: 14; color: mv.cMantle
        implicitHeight: 52

        ColumnLayout {
            anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 8; anchors.bottomMargin: 8; spacing: 6
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Text { text: bRoot.title; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                Item { Layout.fillWidth: true }
                Repeater {
                    model: [
                        { label: mv.bandLabels[0], val: bRoot.b0, col: mv.cInfo },
                        { label: mv.bandLabels[1], val: bRoot.b1, col: mv.cSuccess },
                        { label: mv.bandLabels[2], val: bRoot.b2, col: mv.cWarn },
                        { label: mv.bandLabels[3], val: bRoot.b3, col: mv.cDanger }
                    ]
                    Row {
                        required property var modelData
                        spacing: 4
                        Rectangle { width: 7; height: 7; radius: 2; color: modelData.col; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: modelData.label + " (" + modelData.val + "h)"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true; Layout.preferredHeight: 8; radius: 4; color: mv.cSurface0; clip: true
                Row {
                    anchors.fill: parent; visible: bRoot.hasAny
                    Rectangle { width: parent.width * (bRoot.b0 / bRoot.tot); height: parent.height; color: mv.cInfo }
                    Rectangle { width: parent.width * (bRoot.b1 / bRoot.tot); height: parent.height; color: mv.cSuccess }
                    Rectangle { width: parent.width * (bRoot.b2 / bRoot.tot); height: parent.height; color: mv.cWarn }
                    Rectangle { width: parent.width * (bRoot.b3 / bRoot.tot); height: parent.height; color: mv.cDanger }
                }
            }
        }
    }

    // ═══════════════════════ DAY VIEW ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: mv.activeTab === "day"
        spacing: 8

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 92; spacing: 10

            // Left: Last 1h sparkline
            Rectangle {
                Layout.fillWidth: false; Layout.preferredWidth: 204; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 12; anchors.topMargin: 8; anchors.bottomMargin: 8; spacing: 2
                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: "Last 1h" + ((mv.lastHour.mins || 0) > 0 && (mv.lastHour.mins || 0) < 55 ? " (" + mv.lastHour.mins + "m)" : "")
                            color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.weight: Font.Bold
                        }
                        Item { Layout.fillWidth: true }
                        Text { text: mv.fmtSize(mv.lastHour.totalMb || 0); color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 12; font.weight: Font.Bold }
                    }
                    Canvas {
                        id: sparkCanvas
                        Layout.fillWidth: true; Layout.fillHeight: true
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            const pts = mv.lastHour.spark || [];
                            if (pts.length < 2) return;
                            let mn = pts[0], mx = pts[0];
                            for (let i = 1; i < pts.length; i++) {
                                if (pts[i] < mn) mn = pts[i];
                                if (pts[i] > mx) mx = pts[i];
                            }
                            const span = Math.max(0.5, mx - mn);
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
                        text: mv.fmtRate(mv.lastHour.avgRate || 0) + " avg · p95 " + mv.fmtRate(mv.lastHour.p95Rate || 0)
                        color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9
                    }
                }
            }

            // Center: Hero Day Total
            Rectangle {
                id: heroCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                readonly property real diff: mv.dayPrevMb > 0 ? (mv.dayTotalMb - mv.dayPrevMb) : 0
                ColumnLayout {
                    anchors.centerIn: parent; spacing: 2
                    Text { Layout.alignment: Qt.AlignHCenter; text: mv.fmtSize(mv.dayTotalMb); color: mv.cText; font.family: mv.fontMain; font.pixelSize: 30; font.weight: Font.Black }
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: mv.fmtDelta(mv.dayTotalMb, mv.dayPrevMb, "day") + "  ·  Avg " + mv.fmtRate(mv.dayData.avgRate || 0) + "  ·  Peak " + mv.fmtRate(mv.dayData.peakRate || 0)
                        color: (mv.dayPrevMb <= 0 || heroCard.diff === 0) ? mv.cSubtext : (heroCard.diff > 0 ? mv.cWarn : mv.cSuccess)
                        font.family: mv.fontMain; font.pixelSize: 10; font.weight: Font.Medium
                    }
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: mv.plural(Number(mv.dayData.activeHours || 0), "active hour") + "  ·  Avg " + mv.fmtSize(mv.dayData.avgHourlyMb || 0) + "/hr"
                        color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9
                    }
                }
            }

            // Right: Peak Hour
            Rectangle {
                Layout.fillWidth: false; Layout.preferredWidth: 182; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                Column {
                    anchors.centerIn: parent; spacing: 3
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Peak hour"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10 }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: mv.fmtPeakHour12(mv.dayData.peakHour); color: mv.cText; font.family: mv.fontMain; font.pixelSize: 14; font.weight: Font.Bold }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: Number(mv.dayData.peakHourMb || 0) > 0 ? mv.fmtSize(mv.dayData.peakHourMb) : "No usage yet"
                        color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: String(mv.live.primaryLabel || "—")
                        color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                    }
                }
            }
        }

        // 24-Hour Stacked Bar Chart
        Rectangle {
            id: dayHourlyCard
            Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: mv.cMantle
            property int hoverHour: -1
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 13; spacing: 5
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "HOURLY " + mv.titleUpper + " (MB)"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.1; font.weight: Font.Bold }
                    Row {
                        spacing: 10; Layout.leftMargin: 10
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.aShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: {
                            const idx = dayHourlyCard.hoverHour;
                            if (idx < 0) return mv.plural(Number(mv.dayData.activeHours || 0), "active hour") + " · Avg " + mv.fmtSize(mv.dayData.avgHourlyMb || 0) + "/hr";
                            const tot = Number((mv.dayData.hourly || [])[idx] || 0);
                            const a = Number((mv.dayData.hourlyA || [])[idx] || 0);
                            const b = Number((mv.dayData.hourlyB || [])[idx] || 0);
                            const r = Number((mv.dayData.hourlyAvgRate || [])[idx] || 0);
                            return mv.fmtHourRange12(idx) + " · " + mv.fmtSize(tot) + " (" + mv.aShort + ":" + mv.fmtSizeShort(a) + " / " + mv.bShort + ":" + mv.fmtSizeShort(b) + ") · " + mv.fmtRate(r);
                        }
                        color: mv.cAccent; font.family: mv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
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
                        const h = mv.dayData.hourly || [];
                        const ha = mv.dayData.hourlyA || [];
                        const hb = mv.dayData.hourlyB || [];
                        let maxV = 1.0;
                        for (let i = 0; i < 24; i++) if (Number(h[i] || 0) > maxV) maxV = Number(h[i]);
                        maxV = Math.ceil(maxV);
                        const padL = 42, padR = 6, padB = 18, padT = 8;
                        const gw = Math.max(10, width - padL - padR);
                        const gh = Math.max(10, height - padB - padT);
                        ctx.font = "9px '" + mv.fontMain + "'";
                        ctx.textAlign = "right";
                        [0, maxV * 0.5, maxV].forEach(tv => {
                            const ty = padT + gh - (tv / maxV) * gh;
                            ctx.strokeStyle = "rgba(255,255,255,0.06)"; ctx.lineWidth = 1;
                            ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                            ctx.fillStyle = "rgba(156,163,184,0.85)"; ctx.fillText(mv.fmtSizeShort(tv), padL - 5, ty + 3);
                        });
                        const slotW = gw / 24;
                        const barW = Math.max(5, slotW * 0.62);
                        ctx.textAlign = "center";
                        for (let i = 0; i < 24; i++) {
                            const v = Number(h[i] || 0);
                            const va = Number(ha[i] || 0);
                            const vb = Number(hb[i] || 0);
                            const x = padL + i * slotW + (slotW - barW) * 0.5;
                            const isHover = dayHourlyCard.hoverHour === i;
                            if (v <= 0) {
                                ctx.fillStyle = isHover ? "rgba(255,255,255,0.4)" : "rgba(255,255,255,0.10)";
                                ctx.beginPath(); ctx.roundedRect(x, padT + gh - 3, barW, 3, 2, 2); ctx.fill();
                            } else {
                                const totH = Math.max(5, (v / maxV) * gh);
                                if (isHover) {
                                    ctx.fillStyle = "#ffffff";
                                    ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, totH, 4, 4); ctx.fill();
                                } else {
                                    const aH = (va / v) * totH;
                                    const bH = totH - aH;
                                    if (va > 0) {
                                        ctx.fillStyle = "#a6e3a1";
                                        ctx.beginPath(); ctx.roundedRect(x, padT + gh - aH, barW, aH, vb > 0 ? 0 : 4, vb > 0 ? 0 : 4); ctx.fill();
                                    }
                                    if (vb > 0) {
                                        ctx.fillStyle = "rgba(137, 220, 235, 0.78)";
                                        ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, Math.max(2, bH), 4, 4); ctx.fill();
                                    }
                                }
                            }
                            if (i % 3 === 0 || i === 23) {
                                ctx.fillStyle = "rgba(156,163,184,0.9)";
                                ctx.fillText(mv.fmtHour12(i), padL + i * slotW + slotW * 0.5, height - 3);
                            }
                        }
                        const avgHr = Number(mv.dayData.avgHourlyMb || 0);
                        if (avgHr > 0 && avgHr <= maxV) {
                            const ay = padT + gh - (avgHr / maxV) * gh;
                            ctx.save(); ctx.setLineDash([4, 4]); ctx.strokeStyle = "rgba(249,226,175,0.55)"; ctx.lineWidth = 1;
                            ctx.beginPath(); ctx.moveTo(padL, ay); ctx.lineTo(width - padR, ay); ctx.stroke(); ctx.restore();
                        }
                    }
                    MouseArea {
                        anchors.fill: parent; hoverEnabled: true
                        onPositionChanged: m => {
                            const idx = Math.floor((m.x - 42) / Math.max(1, (width - 48) / 24));
                            dayHourlyCard.hoverHour = (idx >= 0 && idx < 24) ? idx : -1;
                            dayHourlyCanvas.requestPaint();
                        }
                        onExited: { dayHourlyCard.hoverHour = -1; dayHourlyCanvas.requestPaint(); }
                    }
                }
            }
        }

        // Middle 3-card insight strip (evenly distributed!)
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 92; spacing: 10

            // Top 3 Hours
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: mv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 10; anchors.bottomMargin: 10; spacing: 6
                    Text { text: "TOP ACTIVE HOURS"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                    Repeater {
                        model: mv.topHoursList.slice(0, 3)
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true; spacing: 8
                            Text { text: mv.fmtHour12(Number(modelData.hour)); color: mv.cText; font.family: mv.fontMain; font.pixelSize: 10; Layout.preferredWidth: 40 }
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 6; radius: 3; color: mv.cSurface0; clip: true
                                Rectangle { width: parent.width * Math.min(1, Number(modelData.pct || 0) / 100.0); height: parent.height; radius: 3; color: mv.cAccent }
                            }
                            Text { text: mv.fmtSizeShort(modelData.mb) + " (" + Number(modelData.avgRate).toFixed(1) + ")"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; horizontalAlignment: Text.AlignRight; Layout.preferredWidth: 74 }
                        }
                    }
                    Text { visible: mv.topHoursList.length === 0; text: "Collecting samples…"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10 }
                    Item { Layout.fillHeight: true }
                }
            }

            // Rate Bands
            Rectangle {
                id: dayBandsCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: mv.cMantle
                readonly property var bands: mv.dayData.bands || ({})
                readonly property int b0: Number(bands.idle || 0)
                readonly property int b1: Number(bands.light || 0)
                readonly property int b2: Number(bands.moderate || 0)
                readonly property int b3: Number(bands.heavy || 0)
                readonly property int tot: Math.max(1, b0 + b1 + b2 + b3)
                readonly property bool hasAny: (b0 + b1 + b2 + b3) > 0
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 10; anchors.bottomMargin: 10; spacing: 8
                    Text { text: "SPEED DISTRIBUTION (" + mv.rateUnit + ")"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 10; radius: 5; color: mv.cSurface0; clip: true
                        Row {
                            anchors.fill: parent; visible: dayBandsCard.hasAny
                            Rectangle { width: parent.width * (dayBandsCard.b0 / dayBandsCard.tot); height: parent.height; color: mv.cInfo }
                            Rectangle { width: parent.width * (dayBandsCard.b1 / dayBandsCard.tot); height: parent.height; color: mv.cSuccess }
                            Rectangle { width: parent.width * (dayBandsCard.b2 / dayBandsCard.tot); height: parent.height; color: mv.cWarn }
                            Rectangle { width: parent.width * (dayBandsCard.b3 / dayBandsCard.tot); height: parent.height; color: mv.cDanger }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true; columns: 2; rowSpacing: 4; columnSpacing: 12
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: mv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bandLabels[0] + ": " + dayBandsCard.b0 + "h"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: mv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bandLabels[1] + ": " + dayBandsCard.b1 + "h"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: mv.cWarn; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bandLabels[2] + ": " + dayBandsCard.b2 + "h"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                        Row { Layout.fillWidth: true; spacing: 5; Rectangle { width: 7; height: 7; radius: 2; color: mv.cDanger; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bandLabels[3] + ": " + dayBandsCard.b3 + "h"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                    }
                }
            }

            // Peak Rates & Samples
            Rectangle {
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: mv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 10; anchors.bottomMargin: 10; spacing: 6
                    Text { text: "PEAK THROUGHPUT"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                    GridLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true; columns: 2; rowSpacing: 4; columnSpacing: 12
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "PEAK " + mv.aShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                            Text { text: mv.fmtRate(mv.dayData.aPeak || 0); color: mv.cSuccess; font.family: mv.fontMain; font.pixelSize: 12; font.bold: true }
                        }
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "PEAK " + mv.bShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                            Text { text: mv.fmtRate(mv.dayData.bPeak || 0); color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 12; font.bold: true }
                        }
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "AVG TOTAL"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                            Text { text: mv.fmtRate(mv.dayData.avgRate || 0); color: mv.cWarn; font.family: mv.fontMain; font.pixelSize: 12; font.bold: true }
                        }
                        Column { Layout.fillWidth: true; spacing: 1
                            Text { text: "SAMPLES"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                            Text { text: String(Number(mv.dayData.samples || 0)); color: mv.cText; font.family: mv.fontMain; font.pixelSize: 12; font.bold: true }
                        }
                    }
                }
            }
        }

        TodStrip { Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 52; title: "TODAY TIME OF DAY"; tod: mv.dayData.tod || ({}) }

        // Bottom Source Split & Device Info Card
        Rectangle {
            id: devCard
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: devCard.hasSmart ? 174 : 108; radius: 16; color: mv.cMantle
            readonly property var smart: mv.live.smart || ({})
            readonly property bool hasSmart: mv.mode === "disk" && !!smart.available
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 13; spacing: 7
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: mv.titleUpper + (devCard.hasSmart ? " SPLIT & SSD HEALTH" : " SPLIT & DEVICE STATUS"); color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.1; font.weight: Font.Bold }
                    Item { Layout.fillWidth: true }
                    Text { text: String(mv.live.detailText || ""); color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; Layout.rightMargin: 8 }
                    Rectangle {
                        height: 18; radius: 5; color: mv.cSurface0
                        implicitWidth: devStTxt.implicitWidth + 12
                        Text { id: devStTxt; anchors.centerIn: parent; text: String(mv.live.status || "—"); color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 9; font.bold: true }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 9; radius: 5; color: mv.cSurface0; clip: true
                    Row {
                        anchors.fill: parent; visible: mv.dayTotalMb > 0
                        Rectangle { width: parent.width * (mv.dayAMb / Math.max(0.001, mv.dayTotalMb)); height: parent.height; color: mv.cSuccess }
                        Rectangle { width: parent.width * (mv.dayBMb / Math.max(0.001, mv.dayTotalMb)); height: parent.height; color: mv.cInfo }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true; spacing: 18
                    Row { spacing: 5; Rectangle { width: 8; height: 8; radius: 2; color: mv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.aLabel + ": " + mv.fmtSize(mv.dayAMb) + " (" + mv.dayAShare + "%)"; color: mv.cText; font.family: mv.fontMain; font.pixelSize: 11 } }
                    Row { spacing: 5; Rectangle { width: 8; height: 8; radius: 2; color: mv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bLabel + ": " + mv.fmtSize(mv.dayBMb) + " (" + mv.dayBShare + "%)"; color: mv.cText; font.family: mv.fontMain; font.pixelSize: 11 } }
                    Item { Layout.fillWidth: true }
                    Text { visible: devCard.hasSmart; text: String(devCard.smart.model || "") + (devCard.smart.firmware ? " · FW " + devCard.smart.firmware : ""); color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                    Text { visible: mv.mode === "network" && !!mv.live.vpn; text: "Physical iface only (no VPN double-count)"; color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 10 }
                }
                Rectangle {
                    visible: devCard.hasSmart
                    Layout.fillWidth: true; Layout.preferredHeight: 1; color: "#1affffff"
                }
                GridLayout {
                    visible: devCard.hasSmart
                    Layout.fillWidth: true; columns: 5; rowSpacing: 6; columnSpacing: 12
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "SSD HEALTH"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: Number(devCard.smart.healthPct || 0) + "% (" + Number(devCard.smart.percentUsed || 0) + "% used)"; color: Number(devCard.smart.healthPct || 0) < 40 ? mv.cDanger : (Number(devCard.smart.healthPct || 0) < 70 ? mv.cWarn : mv.cSuccess); font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "EST. LIFE LEFT"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text {
                            text: Number(devCard.smart.estYearsLeft || 0) > 0 ? ("~" + Number(devCard.smart.estYearsLeft).toFixed(1) + " yrs (" + Number(devCard.smart.dailyAvgHrs || 6).toFixed(1) + "h/d)") : "—"
                            color: mv.cSuccess; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true
                        }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "WRITTEN / EST. TBW"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text {
                            text: Number(devCard.smart.totalWrittenTb || 0).toFixed(1) + " / " + (Number(devCard.smart.estRatedTbw || 0) > 0 ? "~" + Number(devCard.smart.estRatedTbw) + " TB" : "—")
                            color: mv.cText; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true
                        }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "AVG WRITE / HR"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: Number(devCard.smart.avgWriteGbHr || 0).toFixed(1) + " GB/hr"; color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "TEMP"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: Number(devCard.smart.tempC || 0).toFixed(1) + "°C"; color: Number(devCard.smart.tempC || 0) >= 70 ? mv.cDanger : (Number(devCard.smart.tempC || 0) >= 55 ? mv.cWarn : mv.cInfo); font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "POWER-ON"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: Number(devCard.smart.powerOnHours || 0) + " hrs"; color: mv.cText; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "AVAIL SPARE"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: Number(devCard.smart.availSpare || 0) + "% (thr " + Number(devCard.smart.spareThresh || 0) + "%)"; color: Number(devCard.smart.availSpare || 0) <= Number(devCard.smart.spareThresh || 50) ? mv.cDanger : mv.cSuccess; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "UNSAFE OFF / CYC"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: Number(devCard.smart.unsafeShutdowns || 0) + " / " + Number(devCard.smart.powerCycles || 0); color: mv.cWarn; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "MEDIA ERRORS"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: String(Number(devCard.smart.mediaErrors || 0)); color: Number(devCard.smart.mediaErrors || 0) > 0 ? mv.cDanger : mv.cSuccess; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                    Column { Layout.fillWidth: true; spacing: 1
                        Text { text: "SELF-TEST"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        Text { text: String(devCard.smart.selftest || "—").toUpperCase(); color: String(devCard.smart.selftest || "").toLowerCase() === "success" ? mv.cSuccess : mv.cWarn; font.family: mv.fontMain; font.pixelSize: 11; font.bold: true }
                    }
                }
            }
        }
    }

    // ═══════════════════════ WEEK VIEW ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: mv.activeTab === "week"
        spacing: 9

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 268; spacing: 10

            Rectangle {
                id: weekHeatCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                readonly property real gap: 4
                property int hoverDay: -1
                property int hoverHour: -1
                function cellVal(d, h) {
                    const row = mv.weekHeatmapRows[d];
                    return (row && Array.isArray(row.hours) && row.hours[h]) ? Number(row.hours[h]) : 0;
                }
                function cellRate(d, h) {
                    const row = mv.weekHeatmapRows[d];
                    return (row && Array.isArray(row.hoursAvgRate) && row.hoursAvgRate[h]) ? Number(row.hoursAvgRate[h]) : 0;
                }

                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "7×24 HOURLY HEATMAP"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: {
                                if (weekHeatCard.hoverDay >= 0 && weekHeatCard.hoverHour >= 0) {
                                    const row = mv.weekHeatmapRows[weekHeatCard.hoverDay];
                                    return (row ? row.shortLabel : "") + " " + mv.fmtHourRange12(weekHeatCard.hoverHour) + " · " + mv.fmtSize(weekHeatCard.cellVal(weekHeatCard.hoverDay, weekHeatCard.hoverHour)) + " (" + mv.fmtRate(weekHeatCard.cellRate(weekHeatCard.hoverDay, weekHeatCard.hoverHour)) + ")";
                                }
                                return String(mv.weekData.range || "");
                            }
                            color: mv.cAccent; font.family: mv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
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
                                    readonly property bool isTarget: mv.weekHeatmapRows[index] ? !!mv.weekHeatmapRows[index].isTarget : false
                                    width: wkLabels.width; height: (wkLabels.height - weekHeatCard.gap * 6) / 7
                                    verticalAlignment: Text.AlignVCenter
                                    text: mv.weekHeatmapRows[index] ? String(mv.weekHeatmapRows[index].label || "") : ""
                                    color: (isTarget || weekHeatCard.hoverDay === index) ? mv.cText : mv.cSubtext
                                    font.family: mv.fontMain; font.pixelSize: 10; font.weight: (isTarget || weekHeatCard.hoverDay === index) ? Font.Bold : Font.Normal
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
                                    color: mv.heatmapColor(val, mv.weekMaxHourMb)
                                    border.width: (weekHeatCard.hoverDay === dIdx && weekHeatCard.hoverHour === hIdx) ? 1.5 : 1
                                    border.color: (weekHeatCard.hoverDay === dIdx && weekHeatCard.hoverHour === hIdx) ? mv.cText : (val > 0 ? "transparent" : Qt.rgba(1, 1, 1, 0.08))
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
                                    text: (mv.weekData.days && mv.weekData.days[index] && mv.weekData.days[index].mb > 0) ? mv.fmtSizeShort(mv.weekData.days[index].mb) : "0M"
                                    color: (mv.weekData.days && mv.weekData.days[index] && mv.weekData.days[index].mb > 0) ? mv.cText : mv.cSubtext
                                    font.family: mv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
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
                                    required property int modelData; width: parent.width / 5
                                    horizontalAlignment: modelData === 0 ? Text.AlignLeft : (modelData === 23 ? Text.AlignRight : Text.AlignHCenter)
                                    text: mv.fmtHour12(modelData); color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9
                                }
                            }
                        }
                        Row {
                            spacing: 3
                            Text { text: "Less"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                            Repeater { model: [0, 1, 2, 3, 4, 5]; Rectangle { required property int modelData; width: 9; height: 9; radius: 2; color: mv.heatmapColorForLevel(modelData) } }
                            Text { text: "More"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: false; Layout.preferredWidth: 196; Layout.fillHeight: true; spacing: 8
                Repeater {
                    model: [
                        { label: "WEEK TOTAL", value: mv.fmtSize(mv.weekTotalMb), sub: mv.fmtDelta(mv.weekTotalMb, Number(mv.weekData.prevMb || 0), "week"), col: mv.cText },
                        { label: "DAILY AVG", value: mv.fmtSize(mv.weekData.dailyAvgMb || 0), sub: "Median " + mv.fmtSizeShort(mv.weekData.medianDailyMb || 0) + " · " + mv.plural(Number(mv.weekData.activeDays || 0), "day"), col: mv.cAccent },
                        { label: "AVG / PEAK RATE", value: Number(mv.weekData.avgRate || 0).toFixed(1) + " / " + Number(mv.weekData.peakRate || 0).toFixed(1), sub: mv.rateUnit + " across week", col: mv.cInfo },
                        { label: "PEAK HOUR", value: mv.fmtPeakHour12(mv.weekData.peakHour), sub: mv.fmtRate(mv.weekData.peakHourAvgRate || 0) + " avg", col: mv.cWarn }
                    ]
                    Rectangle {
                        required property var modelData
                        Layout.fillWidth: true; Layout.fillHeight: true; radius: 13; color: mv.cMantle
                        Column { anchors.centerIn: parent; spacing: 1
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; font.letterSpacing: 0.9; font.weight: Font.Bold }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: mv.fontMain; font.pixelSize: 14; font.weight: Font.Black }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.sub; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 10

            Rectangle {
                id: weekBarsCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                property int hoverIdx: -1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "DAILY " + mv.titleUpper + " (MB)"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Row {
                            spacing: 8; Layout.leftMargin: 8
                            Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.aShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                            Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                        }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: {
                                const ds = mv.weekData.days || [];
                                if (weekBarsCard.hoverIdx < 0 || !ds[weekBarsCard.hoverIdx]) return "Avg " + mv.fmtSize(mv.weekData.dailyAvgMb || 0) + "/d";
                                const d = ds[weekBarsCard.hoverIdx];
                                return mv.fmtShortDate(d.date) + " · " + mv.fmtSize(d.mb) + " (" + mv.aShort + ":" + mv.fmtSizeShort(d.aMb) + " / " + mv.bShort + ":" + mv.fmtSizeShort(d.bMb) + ")";
                            }
                            color: mv.cAccent; font.family: mv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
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
                            const ds = mv.weekData.days || [];
                            if (ds.length === 0) return;
                            let maxV = 1.0;
                            for (let i = 0; i < ds.length; i++) if (Number(ds[i].mb || 0) > maxV) maxV = Number(ds[i].mb);
                            maxV = Math.ceil(maxV);
                            const padL = 42, padR = 6, padB = 18, padT = 8;
                            const gw = Math.max(10, width - padL - padR);
                            const gh = Math.max(10, height - padB - padT);
                            ctx.font = "9px '" + mv.fontMain + "'"; ctx.textAlign = "right";
                            [0, maxV * 0.5, maxV].forEach(tv => {
                                const ty = padT + gh - (tv / maxV) * gh;
                                ctx.strokeStyle = "rgba(255,255,255,0.06)"; ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                                ctx.fillStyle = "rgba(156,163,184,0.85)"; ctx.fillText(mv.fmtSizeShort(tv), padL - 5, ty + 3);
                            });
                            const slotW = gw / ds.length; const barW = Math.max(12, slotW * 0.55);
                            ctx.textAlign = "center";
                            for (let i = 0; i < ds.length; i++) {
                                const v = Number(ds[i].mb || 0), va = Number(ds[i].aMb || 0), vb = Number(ds[i].bMb || 0);
                                const x = padL + i * slotW + (slotW - barW) * 0.5; const isHover = weekBarsCard.hoverIdx === i;
                                if (v <= 0) {
                                    ctx.fillStyle = isHover ? "rgba(255,255,255,0.35)" : "rgba(255,255,255,0.10)";
                                    ctx.beginPath(); ctx.roundedRect(x, padT + gh - 3, barW, 3, 2, 2); ctx.fill();
                                } else {
                                    const totH = Math.max(5, (v / maxV) * gh);
                                    if (isHover) {
                                        ctx.fillStyle = "#ffffff"; ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, totH, 4, 4); ctx.fill();
                                    } else {
                                        const aH = (va / v) * totH; const bH = totH - aH;
                                        if (va > 0) { ctx.fillStyle = "#a6e3a1"; ctx.beginPath(); ctx.roundedRect(x, padT + gh - aH, barW, aH, vb > 0 ? 0 : 4, vb > 0 ? 0 : 4); ctx.fill(); }
                                        if (vb > 0) { ctx.fillStyle = "rgba(137,220,235,0.78)"; ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, Math.max(2, bH), 4, 4); ctx.fill(); }
                                    }
                                }
                                ctx.fillStyle = isHover ? "#ffffff" : "rgba(156,163,184,0.9)";
                                ctx.fillText(String(ds[i].label || ""), padL + i * slotW + slotW * 0.5, height - 3);
                            }
                            const avgD = Number(mv.weekData.dailyAvgMb || 0);
                            if (avgD > 0 && avgD <= maxV) {
                                const ay = padT + gh - (avgD / maxV) * gh;
                                ctx.save(); ctx.setLineDash([4, 4]); ctx.strokeStyle = "rgba(249,226,175,0.55)"; ctx.lineWidth = 1;
                                ctx.beginPath(); ctx.moveTo(padL, ay); ctx.lineTo(width - padR, ay); ctx.stroke(); ctx.restore();
                            }
                        }
                        MouseArea {
                            anchors.fill: parent; hoverEnabled: true
                            onPositionChanged: m => {
                                const n = Math.max(1, (mv.weekData.days || []).length);
                                const idx = Math.floor((m.x - 42) / Math.max(1, (width - 48) / n));
                                weekBarsCard.hoverIdx = (idx >= 0 && idx < n) ? idx : -1;
                                weekBarsCanvas.requestPaint();
                            }
                            onExited: { weekBarsCard.hoverIdx = -1; weekBarsCanvas.requestPaint(); }
                        }
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: false; Layout.preferredWidth: 320; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 13; spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "WEEK SPLIT"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text { text: Number(mv.weekData.aSharePct || 0) + "% " + mv.aShort + " · " + Number(mv.weekData.bSharePct || 0) + "% " + mv.bShort; color: mv.cText; font.family: mv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold }
                    }
                    Rectangle {
                        Layout.fillWidth: true; Layout.preferredHeight: 9; radius: 5; color: mv.cSurface0; clip: true
                        Row {
                            anchors.fill: parent; visible: mv.weekTotalMb > 0
                            Rectangle { width: parent.width * (Number(mv.weekData.aMb || 0) / Math.max(0.001, mv.weekTotalMb)); height: parent.height; color: mv.cSuccess }
                            Rectangle { width: parent.width * (Number(mv.weekData.bMb || 0) / Math.max(0.001, mv.weekTotalMb)); height: parent.height; color: mv.cInfo }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 14
                        Text { text: mv.aLabel + ": " + mv.fmtSize(mv.weekData.aMb || 0); color: mv.cSuccess; font.family: mv.fontMain; font.pixelSize: 9; font.bold: true }
                        Text { text: mv.bLabel + ": " + mv.fmtSize(mv.weekData.bMb || 0); color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 9; font.bold: true }
                    }
                    Text { text: "MOST ACTIVE DAYS"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold; Layout.topMargin: 2 }
                    Repeater {
                        model: {
                            const ds = (mv.weekData.days || []).filter(d => Number(d.mb || 0) > 0).slice();
                            ds.sort((a, b) => Number(b.mb || 0) - Number(a.mb || 0));
                            return ds.slice(0, 3);
                        }
                        RowLayout {
                            required property var modelData
                            Layout.fillWidth: true; spacing: 6
                            Text { text: mv.fmtShortDate(modelData.date); color: mv.cText; font.family: mv.fontMain; font.pixelSize: 9; Layout.preferredWidth: 46 }
                            Rectangle {
                                Layout.fillWidth: true; Layout.preferredHeight: 6; radius: 3; color: mv.cSurface0; clip: true
                                Rectangle { width: parent.width * Math.min(1, Number(modelData.mb || 0) / Math.max(0.01, Number(mv.weekData.worstMb || 1))); height: parent.height; radius: 3; color: mv.cAccent }
                            }
                            Text { text: mv.fmtSizeShort(modelData.mb); color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; horizontalAlignment: Text.AlignRight; Layout.preferredWidth: 48 }
                        }
                    }
                    Item { Layout.fillHeight: true }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 56; spacing: 9
            Repeater {
                model: [
                    { label: "WEEKDAY AVG", value: mv.fmtSize(mv.weekData.weekdayAvgMb || 0), col: mv.cInfo },
                    { label: "WEEKEND AVG", value: mv.fmtSize(mv.weekData.weekendAvgMb || 0), col: mv.cWarn },
                    { label: "LOWEST DAY", value: (mv.weekData.bestDay ? mv.fmtShortDate(mv.weekData.bestDay) + " · " : "") + mv.fmtSizeShort(mv.weekData.bestMb || 0), col: mv.cSuccess },
                    { label: "PEAK DAY", value: (mv.weekData.worstDay ? mv.fmtShortDate(mv.weekData.worstDay) + " · " : "") + mv.fmtSizeShort(mv.weekData.worstMb || 0), col: mv.cDanger }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.fillHeight: true; radius: 14; color: mv.cMantle
                    Column { anchors.centerIn: parent; spacing: 2
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: mv.fontMain; font.pixelSize: 13; font.weight: Font.Black }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 52; spacing: 10
            BandsStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "WEEK BANDS (" + mv.rateUnit + ")"; bands: mv.weekData.bands || ({}) }
            TodStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "WEEK TIME OF DAY"; tod: mv.weekData.tod || ({}) }
        }
    }

    // ═══════════════════════ MONTH VIEW ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: mv.activeTab === "month"
        spacing: 9

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 78; spacing: 8
            Repeater {
                model: [
                    { label: "30-DAY TOTAL", value: mv.fmtSize(mv.monthData.totalMb || 0), sub: mv.fmtDelta(mv.monthTotalMb, Number(mv.monthData.prevMb || 0), "30d"), col: mv.cAccent },
                    { label: "ACTIVE DAYS", value: String(mv.monthData.activeDays || 0), sub: "High usage: " + Number(mv.monthData.highDays || 0) + "d", col: mv.cInfo },
                    { label: "AVG RATE", value: mv.fmtRate(mv.monthData.avgRate || 0), sub: "Median " + mv.fmtSizeShort(mv.monthData.medianDailyMb || 0) + "/d", col: mv.cText },
                    { label: mv.aLabel.toUpperCase(), value: mv.fmtSize(mv.monthAMb), sub: mv.monthAShare + "% of total", col: mv.cSuccess },
                    { label: mv.bLabel.toUpperCase(), value: mv.fmtSize(mv.monthBMb), sub: mv.monthBShare + "% of total", col: mv.cWarn }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.fillHeight: true; radius: 14; color: mv.cMantle
                    Column {
                        anchors.centerIn: parent; width: parent.width - 12; spacing: 2
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.label; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.value; color: modelData.col; font.family: mv.fontMain; font.pixelSize: 16; font.weight: Font.Black }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.sub; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 274; spacing: 10

            Rectangle {
                id: fullMonthCard
                Layout.fillWidth: false; Layout.preferredWidth: 326; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                property string hoverLabel: ""
                property real hoverMb: 0
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 12; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "ROLLING 30-DAY HEATMAP"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: fullMonthCard.hoverLabel !== "" ? (fullMonthCard.hoverLabel + " · " + mv.fmtSize(fullMonthCard.hoverMb)) : (mv.monthData.label || "")
                            color: mv.cAccent; font.family: mv.fontMain; font.pixelSize: 9; font.weight: Font.DemiBold
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 5
                        Repeater {
                            model: ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
                            Text { required property string modelData; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: modelData; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                        }
                    }
                    GridLayout {
                        Layout.fillWidth: true; Layout.fillHeight: true; columns: 7; rowSpacing: 5; columnSpacing: 5
                        Repeater {
                            model: mv.monthGridModel
                            Rectangle {
                                required property var modelData
                                Layout.fillWidth: true; Layout.fillHeight: true; radius: 7
                                readonly property real dMb: Number(modelData.mb)
                                readonly property bool valid: dMb >= 0
                                opacity: valid ? 1.0 : 0.0
                                color: mv.heatmapColor(dMb, mv.monthMaxDayMb)
                                border.width: fullMonthCard.hoverLabel === modelData.label && valid ? 1.5 : (dMb <= 0 ? 1 : 0)
                                border.color: fullMonthCard.hoverLabel === modelData.label ? mv.cText : Qt.rgba(1, 1, 1, 0.08)
                                Text { anchors.centerIn: parent; text: modelData.day > 0 ? String(modelData.day) : ""; color: mv.heatmapTextColor(parent.dMb, mv.monthMaxDayMb); font.family: mv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold }
                                MouseArea {
                                    anchors.fill: parent; hoverEnabled: true; enabled: parent.valid
                                    onEntered: { fullMonthCard.hoverLabel = modelData.label; fullMonthCard.hoverMb = Math.max(0, dMb); }
                                    onExited: { fullMonthCard.hoverLabel = ""; fullMonthCard.hoverMb = 0; }
                                }
                            }
                        }
                    }
                    Row { Layout.alignment: Qt.AlignRight; spacing: 3
                        Text { text: "Less"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                        Repeater { model: [0, 1, 2, 3, 4, 5]; Rectangle { required property int modelData; width: 10; height: 10; radius: 2; color: mv.heatmapColorForLevel(modelData) } }
                        Text { text: "More"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; anchors.verticalCenter: parent.verticalCenter }
                    }
                }
            }

            Rectangle {
                id: monthTrendCard
                Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: mv.cMantle
                property int hoverIdx: -1
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 14; spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "DAILY TREND (MB)"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: (monthTrendCard.hoverIdx >= 0 && mv.monthDaysRaw[monthTrendCard.hoverIdx])
                                ? (mv.monthDaysRaw[monthTrendCard.hoverIdx].label + " · " + mv.fmtSize(mv.monthDaysRaw[monthTrendCard.hoverIdx].mb))
                                : (mv.plural(Number(mv.monthData.activeDays || 0), "active day") + " · Avg " + mv.fmtSize(mv.monthData.dailyAvgMb || 0) + "/d")
                            color: mv.cAccent; font.family: mv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                        }
                    }
                    Canvas {
                        id: monthTrendCanvas
                        Layout.fillWidth: true; Layout.fillHeight: true
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            const ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                            const ds = mv.monthDaysRaw || []; if (ds.length === 0) return;
                            let maxV = 1.0; for (let i = 0; i < ds.length; i++) if (Number(ds[i].mb || 0) > maxV) maxV = Number(ds[i].mb);
                            maxV = Math.ceil(maxV);
                            const padL = 42, padR = 6, padB = 18, padT = 8;
                            const gw = Math.max(10, width - padL - padR), gh = Math.max(10, height - padB - padT);
                            ctx.font = "9px '" + mv.fontMain + "'"; ctx.textAlign = "right";
                            [0, maxV * 0.5, maxV].forEach(tv => {
                                const ty = padT + gh - (tv / maxV) * gh;
                                ctx.strokeStyle = "rgba(255,255,255,0.06)"; ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                                ctx.fillStyle = "rgba(156,163,184,0.85)"; ctx.fillText(mv.fmtSizeShort(tv), padL - 5, ty + 3);
                            });
                            const slotW = gw / ds.length; const barW = Math.max(4, slotW * 0.65); ctx.textAlign = "center";
                            for (let i = 0; i < ds.length; i++) {
                                const v = Number(ds[i].mb || 0); const x = padL + i * slotW + (slotW - barW) * 0.5;
                                const bh = v > 0 ? Math.max(5, (v / maxV) * gh) : 3;
                                ctx.fillStyle = monthTrendCard.hoverIdx === i ? "#ffffff" : (v > 0 ? mv.heatmapColor(v, maxV) : "rgba(255,255,255,0.12)");
                                ctx.beginPath(); ctx.roundedRect(x, padT + gh - bh, barW, bh, 3, 3); ctx.fill();
                                if (i === 0 || i === ds.length - 1 || i % 7 === 0) { ctx.fillStyle = "rgba(156,163,184,0.9)"; ctx.fillText(String(ds[i].day), padL + i * slotW + slotW * 0.5, height - 3); }
                            }
                            const avgD = Number(mv.monthData.dailyAvgMb || 0);
                            if (avgD > 0 && avgD <= maxV) {
                                const ay = padT + gh - (avgD / maxV) * gh;
                                ctx.save(); ctx.setLineDash([4, 4]); ctx.strokeStyle = "rgba(249,226,175,0.55)"; ctx.lineWidth = 1;
                                ctx.beginPath(); ctx.moveTo(padL, ay); ctx.lineTo(width - padR, ay); ctx.stroke(); ctx.restore();
                            }
                        }
                        MouseArea {
                            anchors.fill: parent; hoverEnabled: true
                            onPositionChanged: m => {
                                const n = Math.max(1, mv.monthDaysRaw.length);
                                const idx = Math.floor((m.x - 42) / Math.max(1, (width - 48) / n));
                                monthTrendCard.hoverIdx = (idx >= 0 && idx < n) ? idx : -1; monthTrendCanvas.requestPaint();
                            }
                            onExited: { monthTrendCard.hoverIdx = -1; monthTrendCanvas.requestPaint(); }
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 54; spacing: 10
            BandsStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "30-DAY BANDS (" + mv.rateUnit + ")"; bands: mv.monthData.bands || ({}) }
            TodStrip { Layout.fillWidth: true; Layout.fillHeight: true; title: "30-DAY TIME OF DAY"; tod: mv.monthData.tod || ({}) }
        }

        Rectangle {
            id: monthSplitCard
            Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: mv.cMantle
            readonly property var hTrend: mv.monthData.healthTrend || []
            readonly property bool showHealth: mv.mode === "disk" && hTrend.length > 0
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 13; spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: monthSplitCard.showHealth ? "30-DAY SPLIT & SSD HEALTH HISTORY" : ("30-DAY " + mv.titleUpper + " SPLIT & HIGHLIGHTS"); color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.1; font.weight: Font.Bold }
                    Row {
                        visible: monthSplitCard.showHealth
                        spacing: 10; Layout.leftMargin: 10
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: "Health %"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cWarn; anchors.verticalCenter: parent.verticalCenter } Text { text: "Max Temp °C"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                    }
                    Item { Layout.fillWidth: true }
                    Text { text: mv.aLabel + ": " + mv.fmtSize(mv.monthAMb) + " (" + mv.monthAShare + "%)  ·  " + mv.bLabel + ": " + mv.fmtSize(mv.monthBMb) + " (" + mv.monthBShare + "%)"; color: mv.cText; font.family: mv.fontMain; font.pixelSize: 10 }
                }
                Rectangle {
                    Layout.fillWidth: true; Layout.preferredHeight: 8; radius: 4; color: mv.cSurface0; clip: true
                    Row { anchors.fill: parent; visible: mv.monthTotalMb > 0
                        Rectangle { width: parent.width * (mv.monthAMb / Math.max(0.001, mv.monthTotalMb)); height: parent.height; color: mv.cSuccess }
                        Rectangle { width: parent.width * (mv.monthBMb / Math.max(0.001, mv.monthTotalMb)); height: parent.height; color: mv.cInfo }
                    }
                }
                Canvas {
                    id: healthTrendCanvas
                    visible: monthSplitCard.showHealth
                    Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 44
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                        const pts = mv.monthData.healthTrend || [];
                        if (pts.length === 0) return;
                        const padL = 34, padR = 34, padT = 6, padB = 6;
                        const gw = Math.max(10, width - padL - padR), gh = Math.max(8, height - padT - padB);
                        let minH = 100, maxH = 0, maxT = 50;
                        for (let i = 0; i < pts.length; i++) {
                            const h = Number(pts[i].healthPct || 0);
                            const t = Number(pts[i].tempMax || 0);
                            if (h > 0) { if (h < minH) minH = h; if (h > maxH) maxH = h; }
                            if (t > maxT) maxT = t;
                        }
                        minH = Math.max(0, Math.floor(minH - 2)); maxH = Math.min(100, Math.ceil(maxH + 2));
                        const hSpan = Math.max(4, maxH - minH);
                        const tSpan = Math.max(20, maxT - 20);
                        ctx.font = "9px '" + mv.fontMain + "'";
                        ctx.textAlign = "right"; ctx.fillStyle = "#a6e3a1";
                        ctx.fillText(maxH + "%", padL - 4, padT + 7);
                        ctx.textAlign = "left"; ctx.fillStyle = "#f9e2af";
                        ctx.fillText(Math.ceil(maxT) + "°", width - padR + 4, padT + 7);
                        if (pts.length === 1) {
                            const cx = padL + gw * 0.5;
                            if (Number(pts[0].healthPct || 0) > 0) {
                                const hy = padT + gh - ((Number(pts[0].healthPct) - minH) / hSpan) * gh;
                                ctx.fillStyle = "#a6e3a1"; ctx.beginPath(); ctx.arc(cx, hy, 4, 0, Math.PI * 2); ctx.fill();
                            }
                            if (Number(pts[0].tempMax || 0) > 0) {
                                const ty = padT + gh - ((Number(pts[0].tempMax) - 20) / tSpan) * gh;
                                ctx.fillStyle = "#f9e2af"; ctx.beginPath(); ctx.arc(cx, ty, 4, 0, Math.PI * 2); ctx.fill();
                            }
                        } else {
                            let hStarted = false;
                            ctx.lineWidth = 2; ctx.strokeStyle = "#a6e3a1"; ctx.beginPath();
                            for (let i = 0; i < pts.length; i++) {
                                const h = Number(pts[i].healthPct || 0);
                                if (h <= 0) continue;
                                const x = padL + (i / (pts.length - 1)) * gw;
                                const y = padT + gh - ((h - minH) / hSpan) * gh;
                                if (!hStarted) { ctx.moveTo(x, y); hStarted = true; } else ctx.lineTo(x, y);
                            }
                            if (hStarted) ctx.stroke();

                            let tStarted = false;
                            ctx.lineWidth = 1.6; ctx.strokeStyle = "#f9e2af"; ctx.beginPath();
                            for (let i = 0; i < pts.length; i++) {
                                const t = Number(pts[i].tempMax || 0);
                                if (t <= 0) continue;
                                const x = padL + (i / (pts.length - 1)) * gw;
                                const y = padT + gh - ((t - 20) / tSpan) * gh;
                                if (!tStarted) { ctx.moveTo(x, y); tStarted = true; } else ctx.lineTo(x, y);
                            }
                            if (tStarted) ctx.stroke();
                        }
                    }
                }
                Item { Layout.fillHeight: true; visible: !monthSplitCard.showHealth }
                RowLayout {
                    Layout.fillWidth: true; spacing: 14
                    Text { text: "Weekday: " + mv.fmtSize(mv.monthData.weekdayAvgMb || 0) + "/d"; color: mv.cInfo; font.family: mv.fontMain; font.pixelSize: 10; font.bold: true }
                    Text { text: "Weekend: " + mv.fmtSize(mv.monthData.weekendAvgMb || 0) + "/d"; color: mv.cWarn; font.family: mv.fontMain; font.pixelSize: 10; font.bold: true }
                    Text { text: "Peak: " + (mv.monthData.worstDay ? mv.fmtShortDate(mv.monthData.worstDay) + " · " : "") + mv.fmtSize(mv.monthData.worstMb || 0); color: mv.cDanger; font.family: mv.fontMain; font.pixelSize: 10 }
                    Item { Layout.fillWidth: true }
                    Text {
                        visible: monthSplitCard.showHealth
                        text: {
                            if (!monthSplitCard.showHealth) return "";
                            const last = monthSplitCard.hTrend[monthSplitCard.hTrend.length - 1];
                            if (!last) return "";
                            return "Health: " + Number(last.healthPct || 0) + "% · Max Temp: " + Number(last.tempMax || 0).toFixed(1) + "°C";
                        }
                        color: mv.cSuccess; font.family: mv.fontMain; font.pixelSize: 10; font.bold: true
                    }
                    Text { visible: !monthSplitCard.showHealth; text: "Streak: " + Number(mv.allTime.streak || 0) + "d (best " + Number(mv.allTime.bestStreak || 0) + "d)  ·  All-time: " + mv.fmtSize(mv.allTime.totalMb || 0); color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10 }
                }
            }
        }
    }

    // ═══════════════════════ YEAR VIEW ═══════════════════════
    ColumnLayout {
        anchors.fill: parent
        visible: mv.activeTab === "year"
        spacing: 9

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 76; spacing: 8
            Repeater {
                model: [
                    { label: "365-DAY TOTAL", value: mv.fmtSize(mv.yearData.totalMb || 0), sub: mv.plural(Number(mv.yearData.activeDays || 0), "active day"), col: mv.cAccent },
                    { label: "DAILY AVG", value: mv.fmtSize(mv.allTime.avgDailyMb || 0), sub: "Avg rate " + mv.fmtRate(mv.yearData.avgRate || 0), col: mv.cInfo },
                    { label: mv.aLabel.toUpperCase(), value: mv.fmtSize(mv.yearData.aMb || 0), sub: Number(mv.yearData.aSharePct || 0) + "% of total", col: mv.cSuccess },
                    { label: mv.bLabel.toUpperCase(), value: mv.fmtSize(mv.yearData.bMb || 0), sub: Number(mv.yearData.bSharePct || 0) + "% of total", col: mv.cWarn },
                    { label: "ALL-TIME PEAK", value: mv.fmtRate(mv.allTime.peakRate || 0), sub: mv.plural(Number(mv.allTime.daysTracked || 0), "day") + " tracked", col: mv.cDanger }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.fillHeight: true; radius: 14; color: mv.cMantle
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 8; spacing: 2
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.label; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; font.letterSpacing: 1.0; font.weight: Font.Bold }
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.value; color: modelData.col; font.family: mv.fontMain; font.pixelSize: 16; font.weight: Font.Black }
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.sub; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 }
                    }
                }
            }
        }

        Rectangle {
            id: yearHeatCard
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 146; radius: 16; color: mv.cMantle
            property string hoverDate: ""
            property real hoverMb: 0
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "ROLLING 365-DAY HEATMAP"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                    Item { Layout.fillWidth: true }
                    Text { text: yearHeatCard.hoverDate !== "" ? (mv.fmtShortDate(yearHeatCard.hoverDate) + " · " + mv.fmtSize(yearHeatCard.hoverMb)) : (mv.yearData.year || ""); color: mv.cAccent; font.family: mv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold }
                }
                RowLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                    Repeater {
                        model: mv.yearWeekColumns
                        ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 3
                            Repeater {
                                model: modelData
                                Rectangle {
                                    required property var modelData; Layout.fillWidth: true; Layout.fillHeight: true; radius: 3
                                    readonly property bool valid: !!modelData.valid
                                    readonly property real dMb: Number(modelData.mb || 0)
                                    visible: valid
                                    color: mv.heatmapColor(dMb, mv.yearMaxDayMb)
                                    border.width: (yearHeatCard.hoverDate === String(modelData.date || "") && valid) ? 1.5 : (dMb <= 0 ? 1 : 0)
                                    border.color: (yearHeatCard.hoverDate === String(modelData.date || "") && valid) ? mv.cText : Qt.rgba(1, 1, 1, 0.08)
                                    MouseArea { anchors.fill: parent; hoverEnabled: true; enabled: parent.valid; onEntered: { yearHeatCard.hoverDate = String(modelData.date || ""); yearHeatCard.hoverMb = parent.dMb; } onExited: { yearHeatCard.hoverDate = ""; yearHeatCard.hoverMb = 0; } }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            id: yearBarsCard
            Layout.fillWidth: true; Layout.fillHeight: true; radius: 16; color: mv.cMantle
            property int hoverIdx: -1
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 14; spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "ROLLING 12-MONTH TOTALS (MB)"; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 10; font.letterSpacing: 1.2; font.weight: Font.Bold }
                    Row {
                        spacing: 10; Layout.leftMargin: 10
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cSuccess; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.aShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                        Row { spacing: 4; Rectangle { width: 7; height: 7; radius: 2; color: mv.cInfo; anchors.verticalCenter: parent.verticalCenter } Text { text: mv.bShort; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9 } }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: {
                            const ms = mv.yearData.months || [];
                            if (yearBarsCard.hoverIdx < 0 || !ms[yearBarsCard.hoverIdx]) return "Hover a month for breakdown";
                            const m = ms[yearBarsCard.hoverIdx];
                            return String(m.fullLabel || m.label) + " · " + mv.fmtSize(m.mb) + " (" + mv.aShort + ":" + mv.fmtSizeShort(m.aMb) + " / " + mv.bShort + ":" + mv.fmtSizeShort(m.bMb) + ")";
                        }
                        color: mv.cAccent; font.family: mv.fontMain; font.pixelSize: 10; font.weight: Font.DemiBold
                    }
                }
                Canvas {
                    id: yearBarsCanvas
                    Layout.fillWidth: true; Layout.fillHeight: true
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const ctx = getContext("2d"); ctx.clearRect(0, 0, width, height);
                        const ms = mv.yearData.months || []; if (ms.length === 0) return;
                        let maxV = 1.0; for (let i = 0; i < ms.length; i++) if (Number(ms[i].mb || 0) > maxV) maxV = Number(ms[i].mb);
                        maxV = Math.ceil(maxV);
                        const padL = 44, padR = 6, padB = 18, padT = 8;
                        const gw = Math.max(10, width - padL - padR), gh = Math.max(10, height - padB - padT);
                        ctx.font = "9px '" + mv.fontMain + "'"; ctx.textAlign = "right";
                        [0, maxV * 0.5, maxV].forEach(tv => {
                            const ty = padT + gh - (tv / maxV) * gh;
                            ctx.strokeStyle = "rgba(255,255,255,0.06)"; ctx.beginPath(); ctx.moveTo(padL, ty); ctx.lineTo(width - padR, ty); ctx.stroke();
                            ctx.fillStyle = "rgba(156,163,184,0.85)"; ctx.fillText(mv.fmtSizeShort(tv), padL - 5, ty + 3);
                        });
                        const slotW = gw / ms.length; const barW = Math.max(8, slotW * 0.58); ctx.textAlign = "center";
                        for (let i = 0; i < ms.length; i++) {
                            const v = Number(ms[i].mb || 0), va = Number(ms[i].aMb || 0), vb = Number(ms[i].bMb || 0);
                            const x = padL + i * slotW + (slotW - barW) * 0.5; const isHover = yearBarsCard.hoverIdx === i;
                            if (v <= 0) {
                                ctx.fillStyle = "rgba(255,255,255,0.12)"; ctx.beginPath(); ctx.roundedRect(x, padT + gh - 3, barW, 3, 2, 2); ctx.fill();
                            } else {
                                const totH = Math.max(5, (v / maxV) * gh);
                                if (isHover) { ctx.fillStyle = "#ffffff"; ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, totH, 4, 4); ctx.fill(); }
                                else {
                                    const aH = (va / v) * totH; const bH = totH - aH;
                                    if (va > 0) { ctx.fillStyle = "#a6e3a1"; ctx.beginPath(); ctx.roundedRect(x, padT + gh - aH, barW, aH, vb > 0 ? 0 : 4, vb > 0 ? 0 : 4); ctx.fill(); }
                                    if (vb > 0) { ctx.fillStyle = "rgba(137,220,235,0.78)"; ctx.beginPath(); ctx.roundedRect(x, padT + gh - totH, barW, Math.max(2, bH), 4, 4); ctx.fill(); }
                                }
                            }
                            ctx.fillStyle = isHover ? "#ffffff" : "rgba(156,163,184,0.9)";
                            ctx.fillText(String(ms[i].label || ""), padL + i * slotW + slotW * 0.5, height - 3);
                        }
                    }
                    MouseArea {
                        anchors.fill: parent; hoverEnabled: true
                        onPositionChanged: m => {
                            const n = Math.max(1, (mv.yearData.months || []).length);
                            const idx = Math.floor((m.x - 44) / Math.max(1, (width - 50) / n));
                            yearBarsCard.hoverIdx = (idx >= 0 && idx < n) ? idx : -1; yearBarsCanvas.requestPaint();
                        }
                        onExited: { yearBarsCard.hoverIdx = -1; yearBarsCanvas.requestPaint(); }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: false; Layout.preferredHeight: 58; spacing: 8
            Repeater {
                model: mv.mode === "disk" ? [
                    { label: "LOWEST MONTH", value: mv.yearData.bestMonth ? (mv.yearData.bestMonth + " · " + mv.fmtSizeShort(mv.yearData.bestMonthMb)) : "—", col: mv.cSuccess },
                    { label: "PEAK MONTH", value: mv.yearData.worstMonth ? (mv.yearData.worstMonth + " · " + mv.fmtSizeShort(mv.yearData.worstMonthMb)) : "—", col: mv.cWarn },
                    { label: "PEAK DAY", value: mv.yearData.peakDay ? (mv.fmtShortDate(mv.yearData.peakDay) + " · " + mv.fmtSizeShort(mv.yearData.peakDayMb)) : "—", col: mv.cDanger },
                    { label: "SSD HEALTH", value: Number(mv.yearData.healthEnd || 0) > 0 ? (Number(mv.yearData.healthEnd) + "%" + (Number(mv.yearData.healthDelta || 0) !== 0 ? " (" + (mv.yearData.healthDelta > 0 ? "+" : "") + mv.yearData.healthDelta + "%)" : "")) : "—", col: mv.cSuccess },
                    { label: "MAX SSD TEMP", value: Number(mv.yearData.tempMax || 0) > 0 ? (Number(mv.yearData.tempMax).toFixed(1) + "°C") : "—", col: mv.cInfo }
                ] : [
                    { label: "LOWEST MONTH", value: mv.yearData.bestMonth ? (mv.yearData.bestMonth + " · " + mv.fmtSizeShort(mv.yearData.bestMonthMb)) : "—", col: mv.cSuccess },
                    { label: "PEAK MONTH", value: mv.yearData.worstMonth ? (mv.yearData.worstMonth + " · " + mv.fmtSizeShort(mv.yearData.worstMonthMb)) : "—", col: mv.cWarn },
                    { label: "PEAK DAY", value: mv.yearData.peakDay ? (mv.fmtShortDate(mv.yearData.peakDay) + " · " + mv.fmtSizeShort(mv.yearData.peakDayMb)) : "—", col: mv.cDanger },
                    { label: "BEST STREAK", value: mv.plural(Number(mv.allTime.bestStreak || 0), "day"), col: mv.cInfo },
                    { label: "AVG / DAY", value: mv.fmtSize(mv.allTime.avgDailyMb || 0), col: mv.cText }
                ]
                Rectangle {
                    required property var modelData
                    Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.fillHeight: true; radius: 14; color: mv.cMantle
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 8; spacing: 2
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.label; color: mv.cSubtext; font.family: mv.fontMain; font.pixelSize: 9; font.letterSpacing: 0.9; font.weight: Font.Bold }
                        Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: modelData.value; color: modelData.col; font.family: mv.fontMain; font.pixelSize: 12; font.weight: Font.Black }
                    }
                }
            }
        }
    }
}
