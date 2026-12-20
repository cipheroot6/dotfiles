import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io

Item {
    id: root

    property bool active: false
    property bool externalSurface: false
    property string barFont: "JetBrainsMono Nerd Font Propo"

    // Persisted user settings
    property string location: "pune"
    property bool useFahrenheit: false
    property bool useMph: false
    property bool settingsOpen: false
    readonly property string configPath: Quickshell.env("HOME") + "/.local/state/quickbar/weather_config.json"

    // Monochrome frosted-glass palette matching quickbar rice
    readonly property color cBg: "#c810121a"
    readonly property color cBorder: "#24e6eaf2"
    readonly property color cCard: "#16ffffff"
    readonly property color cCardActive: "#2effffff"
    readonly property color cText: "#e6eaf2"
    readonly property color cMuted: "#9ca3b8"
    readonly property color cAccent: "#ffffff"
    readonly property color cOnAccent: "#10121a"

    implicitWidth: 656
    implicitHeight: 318
    width: implicitWidth
    height: implicitHeight

    // Weather state
    property string city: "Pune"
    property var currentCond: null
    property var days: []
    property int selectedDay: 0
    property int selectedHour: 0
    property bool userPickedHour: false
    property bool forceRefresh: false
    property bool isLoading: false

    // Live clock
    property string clockText: "00:00:00"
    property string dateText: ""

    function updateClock() {
        const d = new Date();
        const pad = (n) => String(n).padStart(2, "0");
        clockText = pad(d.getHours()) + ":" + pad(d.getMinutes()) + ":" + pad(d.getSeconds());
        const weekdays = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
        const months = ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"];
        dateText = weekdays[d.getDay()] + ", " + months[d.getMonth()] + " " + pad(d.getDate());
    }

    function fmtTemp(obj, keyC, keyF) {
        if (!obj) return "--";
        return root.useFahrenheit ? String(obj[keyF]) : String(obj[keyC]);
    }

    function fmtWind(obj) {
        if (!obj) return "--";
        return root.useMph ? (obj.windMph + " mph") : (obj.windKmph + " km/h");
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.active
        triggeredOnStart: true
        onTriggered: root.updateClock()
    }

    function iconForCode(code, hourStr) {
        const c = parseInt(code, 10) || 113;
        const h = parseInt((hourStr || "12").split(":")[0], 10);
        const night = h < 6 || h >= 19;
        if (c === 113) return night ? "󰖔" : "󰖙";
        if (c === 116) return night ? "󰼱" : "󰖕";
        if (c === 119 || c === 122) return "󰖐";
        if (c === 143 || c === 248 || c === 260) return "󰖑";
        if (c >= 176 && c <= 200) return "󰖗";
        if (c >= 227 && c <= 230) return "󰖘";
        if (c >= 263 && c <= 314) return "󰖗";
        if (c >= 317 && c <= 338) return "󰖘";
        if (c >= 353 && c <= 365) return "󰖖";
        if (c >= 386) return "󰖓";
        return "󰖐";
    }

    readonly property var currentDayObj: (days.length > 0 && selectedDay >= 0 && selectedDay < days.length) ? days[selectedDay] : null
    readonly property var hourlyList: currentDayObj ? currentDayObj.hourly : []
    readonly property var activeHourObj: {
        if (selectedDay === 0 && !userPickedHour && currentCond) return currentCond;
        return (hourlyList.length > 0 && selectedHour >= 0 && selectedHour < hourlyList.length) ? hourlyList[selectedHour] : null;
    }

    // Load saved settings
    Process {
        id: configLoadProc
        command: ["sh", "-c", "cat \"$1\" 2>/dev/null || echo ''", "_", root.configPath]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const raw = text.trim();
                if (raw) {
                    try {
                        const cfg = JSON.parse(raw);
                        if (typeof cfg.location === "string") root.location = cfg.location;
                        if (typeof cfg.useFahrenheit === "boolean") root.useFahrenheit = cfg.useFahrenheit;
                        if (typeof cfg.useMph === "boolean") root.useMph = cfg.useMph;
                    } catch (e) {}
                }
                locInput.text = root.location;
                root.fetchWeather(false);
            }
        }
    }

    Process { id: configSaveProc }

    function saveConfig() {
        const payload = JSON.stringify({
            location: root.location,
            useFahrenheit: root.useFahrenheit,
            useMph: root.useMph
        });
        configSaveProc.running = false;
        configSaveProc.command = ["sh", "-c", "mkdir -p \"$(dirname \"$1\")\" && printf '%s\\n' \"$2\" > \"$1\"", "_", root.configPath, payload];
        configSaveProc.running = true;
    }

    function fetchWeather(force) {
        root.forceRefresh = force === true;
        root.isLoading = true;
        const loc = (root.location || "").trim();
        const urlLoc = (loc === "" || loc.toLowerCase() === "auto") ? "" : encodeURIComponent(loc);
        weatherFetchProc.running = false;
        weatherFetchProc.command = ["sh", "-c",
            "CACHE=/tmp/quickbar-weather-j1.json; " +
            "TTL=900; NOW=$(date +%s); FORCE=\"$2\"; " +
            "if [ \"$FORCE\" != \"1\" ] && [ -s \"$CACHE\" ]; then AGE=$((NOW - $(stat -c %Y \"$CACHE\"))); else AGE=$TTL; fi; " +
            "if [ \"$AGE\" -ge \"$TTL\" ]; then " +
            "  curl -sf --max-time 6 \"https://wttr.in/${1}?format=j1\" -o \"$CACHE.tmp\" && mv -f \"$CACHE.tmp\" \"$CACHE\"; " +
            "fi; " +
            "cat \"$CACHE\" 2>/dev/null || true",
            "_", urlLoc, force ? "1" : "0"
        ];
        weatherFetchProc.running = true;
    }

    Process {
        id: weatherFetchProc
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                root.isLoading = false;
                root.parseWeatherJson(text);
            }
        }
    }

    function pickTopChance(h) {
        if (!h) return { icon: "󰖗", value: "0%", label: "Rain" };
        const items = [
            { key: "chanceofrain",     icon: "󰖗", label: "Rain" },
            { key: "chanceofthunder",  icon: "󰖓", label: "Thunder" },
            { key: "chanceofsnow",     icon: "󰖘", label: "Snow" },
            { key: "chanceoffog",      icon: "󰖑", label: "Fog" },
            { key: "chanceofwindy",    icon: "", label: "Windy" },
            { key: "chanceofovercast", icon: "󰖐", label: "Cloudy" },
            { key: "chanceofhightemp", icon: "󰔏", label: "Hot" }
        ];
        let best = { icon: "󰖗", val: -1, label: "Rain" };
        for (let i = 0; i < items.length; i++) {
            const v = parseInt(h[items[i].key] || "0", 10) || 0;
            if (v > best.val) {
                best = { icon: items[i].icon, val: v, label: items[i].label };
            }
        }
        return { icon: best.icon, value: best.val + "%", label: best.label };
    }

    function parseWeatherJson(raw) {
        const s = String(raw || "").trim();
        if (!s) return;
        try {
            const d = JSON.parse(s);
            if (d.nearest_area && d.nearest_area[0] && d.nearest_area[0].areaName && d.nearest_area[0].areaName[0]) {
                city = d.nearest_area[0].areaName[0].value;
            }
            if (d.current_condition && d.current_condition[0]) {
                const cc = d.current_condition[0];
                const nowIdx = Math.max(0, Math.min(7, Math.floor(new Date().getHours() / 3)));
                const nowH = (d.weather && d.weather[0] && d.weather[0].hourly && d.weather[0].hourly[nowIdx]) ? d.weather[0].hourly[nowIdx] : null;
                currentCond = {
                    time: "NOW",
                    tempC: cc.temp_C !== undefined ? String(cc.temp_C) : "--",
                    tempF: cc.temp_F !== undefined ? String(cc.temp_F) : "--",
                    feelsC: cc.FeelsLikeC !== undefined ? String(cc.FeelsLikeC) : "--",
                    feelsF: cc.FeelsLikeF !== undefined ? String(cc.FeelsLikeF) : "--",
                    humid: cc.humidity !== undefined ? String(cc.humidity) : "--",
                    windKmph: cc.windspeedKmph !== undefined ? String(cc.windspeedKmph) : "--",
                    windMph: cc.windspeedMiles !== undefined ? String(cc.windspeedMiles) : "--",
                    topChance: root.pickTopChance(nowH),
                    code: cc.weatherCode || "113",
                    desc: (cc.weatherDesc && cc.weatherDesc[0]) ? cc.weatherDesc[0].value.trim() : ""
                };
            }
            const weekdayNames = ["SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"];
            const outDays = [];
            const wlist = d.weather || [];
            for (let i = 0; i < wlist.length; i++) {
                const w = wlist[i];
                const dateStr = w.date || "";
                const parts = dateStr.split("-");
                let wd = "DAY " + (i + 1);
                if (parts.length === 3) {
                    const dt = new Date(parseInt(parts[0], 10), parseInt(parts[1], 10) - 1, parseInt(parts[2], 10));
                    wd = weekdayNames[dt.getDay()];
                }
                const hrs = [];
                const hlist = w.hourly || [];
                for (let j = 0; j < hlist.length; j++) {
                    const h = hlist[j];
                    const tnum = parseInt(h.time || "0", 10);
                    const hh = String(Math.floor(tnum / 100)).padStart(2, "0") + ":00";
                    hrs.push({
                        time: hh,
                        tempC: h.tempC !== undefined ? String(h.tempC) : "--",
                        tempF: h.tempF !== undefined ? String(h.tempF) : "--",
                        feelsC: h.FeelsLikeC !== undefined ? String(h.FeelsLikeC) : "--",
                        feelsF: h.FeelsLikeF !== undefined ? String(h.FeelsLikeF) : "--",
                        humid: h.humidity !== undefined ? String(h.humidity) : "--",
                        windKmph: h.windspeedKmph !== undefined ? String(h.windspeedKmph) : "--",
                        windMph: h.windspeedMiles !== undefined ? String(h.windspeedMiles) : "--",
                        topChance: root.pickTopChance(h),
                        code: h.weatherCode || "113",
                        desc: (h.weatherDesc && h.weatherDesc[0]) ? h.weatherDesc[0].value.trim() : ""
                    });
                }
                outDays.push({
                    date: dateStr,
                    weekday: wd,
                    minC: w.mintempC !== undefined ? String(w.mintempC) : "--",
                    minF: w.mintempF !== undefined ? String(w.mintempF) : "--",
                    maxC: w.maxtempC !== undefined ? String(w.maxtempC) : "--",
                    maxF: w.maxtempF !== undefined ? String(w.maxtempF) : "--",
                    hourly: hrs
                });
            }
            days = outDays;
            if (selectedDay >= days.length) selectedDay = 0;
            if (selectedDay === 0) {
                const curH = new Date().getHours();
                selectedHour = Math.max(0, Math.min(7, Math.floor(curH / 3)));
            } else {
                selectedHour = 4;
            }
        } catch (e) {}
    }

    onActiveChanged: {
        if (active) {
            updateClock();
            settingsOpen = false;
            selectedDay = 0;
            userPickedHour = false;
            orbitCanvas.requestPaint();
        }
    }

    Component.onCompleted: {
        updateClock();
        configLoadProc.running = true;
    }

    // Main frosted glass container
    Rectangle {
        anchors.fill: parent
        radius: 18
        color: root.externalSurface ? "transparent" : root.cBg
        border.width: root.externalSurface ? 0 : 1
        border.color: root.cBorder

        RowLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 16

            // ── LEFT: 3D rotating elliptical orbital ring ──
            Item {
                id: orbitArea
                Layout.preferredWidth: 382
                Layout.minimumWidth: 382
                Layout.fillWidth: false
                Layout.fillHeight: true

                readonly property real cx: width / 2
                readonly property real cy: height / 2
                readonly property real rx: 154
                readonly property real ry: 96
                property real orbitAngle: 0
                property bool anyCardHovered: false

                FrameAnimation {
                    running: root.active && !orbitArea.anyCardHovered && !root.settingsOpen
                    onTriggered: {
                        // Gentle smooth 3D rotation (full revolution ~55 seconds)
                        orbitArea.orbitAngle = (orbitArea.orbitAngle + Math.min(frameTime, 0.1) * (Math.PI * 2 / 55.0)) % (Math.PI * 2);
                    }
                }

                // Dashed elliptical 3D orbit ring
                Canvas {
                    id: orbitCanvas
                    anchors.fill: parent
                    onPaint: {
                        const ctx = getContext("2d");
                        ctx.clearRect(0, 0, width, height);
                        ctx.save();
                        ctx.strokeStyle = "rgba(230, 234, 242, 0.18)";
                        ctx.lineWidth = 1.2;
                        ctx.setLineDash([7, 7]);
                        ctx.beginPath();
                        ctx.ellipse(orbitArea.cx - orbitArea.rx, orbitArea.cy - orbitArea.ry, orbitArea.rx * 2, orbitArea.ry * 2);
                        ctx.stroke();
                        ctx.restore();
                    }
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                }

                // Center live clock + date
                Column {
                    z: 50
                    anchors.centerIn: parent
                    spacing: 2

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: root.clockText
                        color: root.cAccent
                        font.family: root.barFont
                        font.pixelSize: 26
                        font.bold: true
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: root.dateText
                        color: root.cMuted
                        font.family: root.barFont
                        font.pixelSize: 10
                        font.weight: Font.DemiBold
                    }
                }

                // 8 hourly forecast cards smoothly orbiting in 3D perspective
                Repeater {
                    model: root.hourlyList
                    delegate: Rectangle {
                        id: hourCard
                        required property int index
                        required property var modelData

                        readonly property real angleRad: orbitArea.orbitAngle + (index * 45) * Math.PI / 180
                        // depth: -1 (back/top) to +1 (front/bottom)
                        readonly property real depth: Math.sin(angleRad)
                        readonly property real depthNorm: (depth + 1.0) / 2.0
                        readonly property real depthScale: 0.78 + depthNorm * 0.30
                        readonly property real depthOpacity: 0.48 + depthNorm * 0.52
                        readonly property bool isSelected: root.selectedHour === index

                        width: 48
                        height: 62
                        radius: 10
                        z: Math.round(depthNorm * 100) + (isSelected ? 10 : 0)
                        x: orbitArea.cx + Math.cos(angleRad) * orbitArea.rx - width / 2
                        y: orbitArea.cy + Math.sin(angleRad) * orbitArea.ry - height / 2

                        color: isSelected ? root.cCardActive : (hourMa.containsMouse ? "#28ffffff" : "#aa151722")
                        border.width: 1
                        border.color: isSelected ? "#77ffffff" : root.cBorder
                        scale: (isSelected ? 1.06 : (hourMa.containsMouse ? 1.05 : 1.0)) * depthScale
                        opacity: isSelected ? Math.max(0.85, depthOpacity) : depthOpacity

                        Behavior on color { ColorAnimation { duration: 140 } }

                        Column {
                            anchors.centerIn: parent
                            spacing: 2

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: hourCard.modelData.time
                                color: hourCard.isSelected ? root.cAccent : root.cMuted
                                font.family: root.barFont
                                font.pixelSize: 8
                                font.bold: true
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: root.iconForCode(hourCard.modelData.code, hourCard.modelData.time)
                                color: hourCard.isSelected ? root.cAccent : root.cText
                                font.family: root.barFont
                                font.pixelSize: 15
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: root.fmtTemp(hourCard.modelData, "tempC", "tempF") + "°"
                                color: hourCard.isSelected ? root.cAccent : root.cText
                                font.family: root.barFont
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }

                        MouseArea {
                            id: hourMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: orbitArea.anyCardHovered = true
                            onExited: orbitArea.anyCardHovered = false
                            onClicked: {
                                root.selectedHour = hourCard.index;
                                root.userPickedHour = true;
                            }
                        }
                    }
                }
            }

            // Subtle vertical divider
            Rectangle {
                Layout.fillHeight: true
                Layout.topMargin: 8
                Layout.bottomMargin: 8
                width: 1
                color: root.cBorder
            }

            // ── RIGHT: Weather details OR inline Settings view ──
            Item {
                Layout.preferredWidth: 214
                Layout.minimumWidth: 214
                Layout.maximumWidth: 214
                Layout.fillWidth: false
                Layout.fillHeight: true

                // Header bar (shared: day switcher or Settings title + gear toggle)
                RowLayout {
                    id: rightHeader
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 26
                    spacing: 6

                    Rectangle {
                        visible: !root.settingsOpen
                        width: 24; height: 24; radius: 7
                        color: prevDayMa.containsMouse ? root.cCardActive : root.cCard
                        border.width: 1; border.color: root.cBorder
                        Text { anchors.centerIn: parent; text: "‹"; color: root.cText; font.pixelSize: 15; font.bold: true }
                        MouseArea {
                            id: prevDayMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.days.length > 0) {
                                    root.selectedDay = (root.selectedDay - 1 + root.days.length) % root.days.length;
                                    root.userPickedHour = (root.selectedDay !== 0);
                                }
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: root.settingsOpen ? Text.AlignLeft : Text.AlignHCenter
                        text: root.settingsOpen ? "Settings" : (root.currentDayObj ? root.currentDayObj.weekday : "TODAY")
                        color: root.cText
                        font.family: root.barFont
                        font.pixelSize: 11
                        font.bold: true
                    }

                    Rectangle {
                        visible: !root.settingsOpen
                        width: 24; height: 24; radius: 7
                        color: nextDayMa.containsMouse ? root.cCardActive : root.cCard
                        border.width: 1; border.color: root.cBorder
                        Text { anchors.centerIn: parent; text: "›"; color: root.cText; font.pixelSize: 15; font.bold: true }
                        MouseArea {
                            id: nextDayMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.days.length > 0) {
                                    root.selectedDay = (root.selectedDay + 1) % root.days.length;
                                    root.userPickedHour = (root.selectedDay !== 0);
                                }
                            }
                        }
                    }

                    // Small settings gear toggle
                    Rectangle {
                        width: 24; height: 24; radius: 7
                        color: root.settingsOpen ? root.cAccent : (gearMa.containsMouse ? root.cCardActive : root.cCard)
                        border.width: 1; border.color: root.settingsOpen ? root.cAccent : root.cBorder
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Text {
                            anchors.centerIn: parent
                            text: root.settingsOpen ? "󰅖" : "󰒓"
                            color: root.settingsOpen ? root.cOnAccent : root.cText
                            font.family: root.barFont
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: gearMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.settingsOpen = !root.settingsOpen;
                                if (root.settingsOpen) {
                                    locInput.text = root.location;
                                    locInput.forceActiveFocus();
                                }
                            }
                        }
                    }
                }

                // ── Normal weather details view ──
                ColumnLayout {
                    visible: !root.settingsOpen
                    anchors.top: rightHeader.bottom
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: 10
                    spacing: 8

                    Item { Layout.fillHeight: true }

                    // Big temperature
                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignRight
                        text: root.fmtTemp(root.activeHourObj, "tempC", "tempF") + (root.useFahrenheit ? "°F" : "°C")
                        color: root.cAccent
                        font.family: root.barFont
                        font.pixelSize: 40
                        font.bold: true
                    }

                    // City + condition
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            text: root.city
                            color: root.cText
                            font.family: root.barFont
                            font.pixelSize: 12
                            font.bold: true
                        }

                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideRight
                            text: root.isLoading ? "Updating..." : (root.activeHourObj ? root.activeHourObj.desc : "Loading...")
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 10
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            horizontalAlignment: Text.AlignRight
                            text: "↓ " + root.fmtTemp(root.currentDayObj, "minC", "minF") + "°   ↑ " + root.fmtTemp(root.currentDayObj, "maxC", "maxF") + "°"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                    }

                    Item { Layout.fillHeight: true }

                    // 2×2 metric grid
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        rowSpacing: 6
                        columnSpacing: 6

                        Repeater {
                            model: {
                                const tc = (root.activeHourObj && root.activeHourObj.topChance)
                                    ? root.activeHourObj.topChance
                                    : { icon: "󰖗", value: "0%", label: "Rain" };
                                return [
                                    { icon: "", value: root.fmtWind(root.activeHourObj), label: "Wind" },
                                    { icon: "󰖎", value: (root.activeHourObj ? root.activeHourObj.humid : "--") + "%", label: "Humid" },
                                    { icon: tc.icon, value: tc.value, label: tc.label },
                                    { icon: "󰔏", value: root.fmtTemp(root.activeHourObj, "feelsC", "feelsF") + "°", label: "Feels" }
                                ];
                            }
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 42
                                radius: 9
                                color: root.cCard
                                border.width: 1
                                border.color: root.cBorder

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    spacing: 6

                                    Text {
                                        text: modelData.icon
                                        color: root.cAccent
                                        font.family: root.barFont
                                        font.pixelSize: 14
                                    }

                                    Column {
                                        spacing: 0
                                        Text {
                                            text: modelData.value
                                            color: root.cText
                                            font.family: root.barFont
                                            font.pixelSize: 10
                                            font.bold: true
                                        }
                                        Text {
                                            text: modelData.label
                                            color: root.cMuted
                                            font.family: root.barFont
                                            font.pixelSize: 9
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // ── Inline Settings view ──
                ColumnLayout {
                    visible: root.settingsOpen
                    anchors.top: rightHeader.bottom
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.topMargin: 12
                    spacing: 10

                    // Location input
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Text {
                            text: "Location (or auto)"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 10
                            font.bold: true
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            height: 30
                            radius: 8
                            color: "#1effffff"
                            border.width: 1
                            border.color: locInput.activeFocus ? "#66ffffff" : root.cBorder

                            TextInput {
                                id: locInput
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                verticalAlignment: TextInput.AlignVCenter
                                color: root.cText
                                font.family: root.barFont
                                font.pixelSize: 11
                                selectByMouse: true
                                clip: true
                                onAccepted: {
                                    root.location = text.trim();
                                    root.saveConfig();
                                    root.fetchWeather(true);
                                    root.settingsOpen = false;
                                }
                            }
                        }
                    }

                    // Temperature unit toggle (°C / °F)
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Text {
                            text: "Temperature"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 10
                            font.bold: true
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Rectangle {
                                Layout.fillWidth: true; height: 28; radius: 7
                                color: !root.useFahrenheit ? root.cAccent : root.cCard
                                border.width: 1; border.color: !root.useFahrenheit ? root.cAccent : root.cBorder
                                Text { anchors.centerIn: parent; text: "°C"; color: !root.useFahrenheit ? root.cOnAccent : root.cText; font.family: root.barFont; font.pixelSize: 11; font.bold: true }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.useFahrenheit = false; root.saveConfig(); } }
                            }

                            Rectangle {
                                Layout.fillWidth: true; height: 28; radius: 7
                                color: root.useFahrenheit ? root.cAccent : root.cCard
                                border.width: 1; border.color: root.useFahrenheit ? root.cAccent : root.cBorder
                                Text { anchors.centerIn: parent; text: "°F"; color: root.useFahrenheit ? root.cOnAccent : root.cText; font.family: root.barFont; font.pixelSize: 11; font.bold: true }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.useFahrenheit = true; root.saveConfig(); } }
                            }
                        }
                    }

                    // Wind speed toggle (km/h / mph)
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Text {
                            text: "Wind unit"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 10
                            font.bold: true
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Rectangle {
                                Layout.fillWidth: true; height: 28; radius: 7
                                color: !root.useMph ? root.cAccent : root.cCard
                                border.width: 1; border.color: !root.useMph ? root.cAccent : root.cBorder
                                Text { anchors.centerIn: parent; text: "km/h"; color: !root.useMph ? root.cOnAccent : root.cText; font.family: root.barFont; font.pixelSize: 10; font.bold: true }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.useMph = false; root.saveConfig(); } }
                            }

                            Rectangle {
                                Layout.fillWidth: true; height: 28; radius: 7
                                color: root.useMph ? root.cAccent : root.cCard
                                border.width: 1; border.color: root.useMph ? root.cAccent : root.cBorder
                                Text { anchors.centerIn: parent; text: "mph"; color: root.useMph ? root.cOnAccent : root.cText; font.family: root.barFont; font.pixelSize: 10; font.bold: true }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.useMph = true; root.saveConfig(); } }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    // Save & Refresh buttons
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Rectangle {
                            Layout.fillWidth: true; height: 30; radius: 8
                            color: saveMa.containsMouse ? "#e6eaf2" : root.cAccent
                            Text { anchors.centerIn: parent; text: "Apply"; color: root.cOnAccent; font.family: root.barFont; font.pixelSize: 11; font.bold: true }
                            MouseArea {
                                id: saveMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.location = locInput.text.trim();
                                    root.saveConfig();
                                    root.fetchWeather(true);
                                    root.settingsOpen = false;
                                }
                            }
                        }

                        Rectangle {
                            width: 34; height: 30; radius: 8
                            color: refMa.containsMouse ? root.cCardActive : root.cCard
                            border.width: 1; border.color: root.cBorder
                            Text { anchors.centerIn: parent; text: "󰑐"; color: root.cText; font.family: root.barFont; font.pixelSize: 13 }
                            MouseArea {
                                id: refMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.fetchWeather(true)
                            }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: "Source: wttr.in (cached 15m)"
                        color: root.cMuted
                        font.family: root.barFont
                        font.pixelSize: 8
                    }
                }
            }
        }
    }
}
