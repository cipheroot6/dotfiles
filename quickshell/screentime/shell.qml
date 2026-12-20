import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Layouts

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cBase: "#8010121a"
    property color cMantle: "#40161924"
    property color cCrust: "#0d0f17"
    property color cSurface0: "#1affffff"
    property color cSurface1: "#28ffffff"
    property color cText: "#e6eaf2"
    property color cSubtext: "#9ca3b8"
    property color cBlue: "#ffffff"
    property color cMauve: "#d4d4d8"
    property color cGreen: "#e4e4e7"
    property color cPeach: "#9ca3b8"
    property color cRed: "#d4d4d8"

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
                if (th.subtext) { root.cSubtext = th.subtext; root.cPeach = th.subtext; }
                if (th.accent) root.cBlue = th.accent;
                if (th.dim) { root.cMauve = th.dim; root.cRed = th.dim; }
            } catch (e) {}
        }
    }

    property date activeDate: new Date()
    property string activeTab: "daily" // "daily" | "weekly"
    property string selectedAppClass: ""
    property string selectedAppName: ""

    property int totalSeconds: 0
    property int averageSeconds: 0
    property int yesterdaySeconds: 0
    property string currentApp: ""
    property string peakUsageStr: "N/A"
    property string weekRange: ""
    property var apps: []
    property var weekApps: []
    property var weekData: []
    property var hourly24: []
    property real maxHourly: 1
    property real maxWeek: 1
    property int weekTotalSeconds: 0

    function isoDate(d) {
        let local = new Date(d.getTime() - d.getTimezoneOffset() * 60000);
        return local.toISOString().slice(0, 10);
    }

    function isToday() {
        return isoDate(activeDate) === isoDate(new Date());
    }

    function formatTime(secs) {
        let s = Math.max(0, Math.floor(Number(secs) || 0));
        let h = Math.floor(s / 3600);
        let m = Math.floor((s % 3600) / 60);
        if (h > 0) return h + "h " + m + "m";
        if (m > 0) return m + "m";
        return s + "s";
    }

    function shiftDay(delta) {
        let d = new Date(activeDate.getTime());
        d.setDate(d.getDate() + delta);
        if (d.getTime() <= new Date().getTime() || delta < 0) {
            activeDate = d;
            refreshStats();
        }
    }

    function refreshStats() {
        let bin = Quickshell.env("HOME") + "/.local/bin/serpantinum-core";
        let cmd = [bin, "screentime", "stats", isoDate(activeDate)];
        if (selectedAppClass !== "") {
            cmd.push("--app");
            cmd.push(selectedAppClass);
        }
        statsProc.command = cmd;
        statsProc.running = true;
    }

    function parseStats(raw) {
        try {
            let data = JSON.parse(raw);
            totalSeconds = Number(data.total) || 0;
            averageSeconds = Number(data.average) || 0;
            yesterdaySeconds = Number(data.yesterday) || 0;
            currentApp = String(data.current || "");
            peakUsageStr = String(data.peak_usage_str || "N/A");
            weekRange = String(data.week_range || "");
            apps = Array.isArray(data.apps) ? data.apps : [];
            weekApps = Array.isArray(data.week_apps) ? data.week_apps : [];
            weekData = Array.isArray(data.week) ? data.week : [];

            let rawH = Array.isArray(data.hourly) ? data.hourly : [];
            let h24 = [];
            let maxH = 1;
            for (let h = 0; h < 24; h++) {
                let v = (Number(rawH[h * 2]) || 0) + (Number(rawH[h * 2 + 1]) || 0);
                h24.push(v);
                if (v > maxH) maxH = v;
            }
            hourly24 = h24;
            maxHourly = maxH;

            let maxW = 1;
            let wkSum = 0;
            for (let i = 0; i < weekData.length; i++) {
                let t = Number(weekData[i].total) || 0;
                wkSum += t;
                if (t > maxW) maxW = t;
            }
            maxWeek = maxW;
            weekTotalSeconds = wkSum;
        } catch (e) {
            console.log("screentime parse error:", e);
        }
    }

    Process {
        id: statsProc
        stdout: StdioCollector {
            onStreamFinished: root.parseStats(text.trim())
        }
    }

    Timer {
        interval: 5000
        running: true
        repeat: true
        onTriggered: root.refreshStats()
    }

    Component.onCompleted: refreshStats()

    PanelWindow {
        id: win
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"
        WlrLayershell.namespace: "qs-overlay"
        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive

        // Dimmed backdrop (click to close)
        Rectangle {
            anchors.fill: parent
            color: "#22000000"
            MouseArea {
                anchors.fill: parent
                onClicked: Qt.quit()
            }
        }

        // Main card
        Rectangle {
            id: card
            anchors.centerIn: parent
            width: Math.min(760, parent.width - 64)
            height: Math.min(620, parent.height - 64)
            radius: 28
            color: root.cBase
            border.width: 1
            border.color: "#24e6eaf2"
            focus: true

            Keys.onEscapePressed: {
                if (root.selectedAppClass !== "") {
                    root.selectedAppClass = "";
                    root.selectedAppName = "";
                    root.refreshStats();
                } else {
                    Qt.quit();
                }
            }

            // Swallow clicks inside card
            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 24
                spacing: 16

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    ColumnLayout {
                        spacing: 2
                        Text {
                            text: root.selectedAppName !== "" ? ("Screen Time · " + root.selectedAppName) : "Screen Time"
                            color: root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 22
                            font.weight: Font.Bold
                        }
                        Text {
                            text: root.activeTab === "daily"
                                ? (root.isToday() ? "Today · " + root.isoDate(root.activeDate) : root.isoDate(root.activeDate))
                                : ("Week · " + root.weekRange)
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Date nav
                    RowLayout {
                        spacing: 6
                        Rectangle {
                            width: 32; height: 32; radius: 10
                            color: prevMouse.containsMouse ? root.cSurface1 : root.cSurface0
                            Text { anchors.centerIn: parent; text: "‹"; color: root.cText; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 18 }
                            MouseArea {
                                id: prevMouse; anchors.fill: parent; hoverEnabled: true
                                onClicked: root.shiftDay(-1)
                            }
                        }
                        Rectangle {
                            height: 32; width: 64; radius: 10
                            color: todayMouse.containsMouse ? root.cSurface1 : root.cSurface0
                            Text { anchors.centerIn: parent; text: "Today"; color: root.cText; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12; font.weight: Font.DemiBold }
                            MouseArea {
                                id: todayMouse; anchors.fill: parent; hoverEnabled: true
                                onClicked: { root.activeDate = new Date(); root.refreshStats(); }
                            }
                        }
                        Rectangle {
                            width: 32; height: 32; radius: 10
                            opacity: root.isToday() ? 0.4 : 1.0
                            color: nextMouse.containsMouse && !root.isToday() ? root.cSurface1 : root.cSurface0
                            Text { anchors.centerIn: parent; text: "›"; color: root.cText; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 18 }
                            MouseArea {
                                id: nextMouse; anchors.fill: parent; hoverEnabled: true
                                enabled: !root.isToday()
                                onClicked: root.shiftDay(1)
                            }
                        }
                    }

                    // Daily / Weekly switch
                    Rectangle {
                        height: 34
                        width: 144
                        radius: 10
                        color: root.cMantle
                        Row {
                            anchors.fill: parent
                            anchors.margins: 3
                            spacing: 4
                            Rectangle {
                                width: 67; height: 28; radius: 8
                                color: root.activeTab === "daily" ? root.cBlue : "transparent"
                                Text {
                                    anchors.centerIn: parent
                                    text: "Daily"
                                    color: root.activeTab === "daily" ? root.cCrust : root.cSubtext
                                    font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12; font.weight: Font.Bold
                                }
                                MouseArea { anchors.fill: parent; onClicked: root.activeTab = "daily" }
                            }
                            Rectangle {
                                width: 67; height: 28; radius: 8
                                color: root.activeTab === "weekly" ? root.cBlue : "transparent"
                                Text {
                                    anchors.centerIn: parent
                                    text: "Weekly"
                                    color: root.activeTab === "weekly" ? root.cCrust : root.cSubtext
                                    font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12; font.weight: Font.Bold
                                }
                                MouseArea { anchors.fill: parent; onClicked: root.activeTab = "weekly" }
                            }
                        }
                    }

                    // Close button
                    Rectangle {
                        width: 32; height: 32; radius: 10
                        color: closeMouse.containsMouse ? root.cRed : root.cSurface0
                        Text {
                            anchors.centerIn: parent
                            text: "✕"
                            color: closeMouse.containsMouse ? root.cCrust : root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13; font.weight: Font.Bold
                        }
                        MouseArea {
                            id: closeMouse; anchors.fill: parent; hoverEnabled: true
                            onClicked: Qt.quit()
                        }
                    }
                }

                // Summary metrics row
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        Layout.fillWidth: true; height: 74; radius: 16; color: root.cMantle
                        Column {
                            anchors.centerIn: parent; spacing: 4
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: root.activeTab === "daily" ? "TOTAL" : "WEEK TOTAL"
                                color: root.cSubtext; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10; font.letterSpacing: 1.5; font.weight: Font.Bold
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: root.formatTime(root.activeTab === "daily" ? root.totalSeconds : root.weekTotalSeconds)
                                color: root.cBlue; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 22; font.weight: Font.Bold
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; height: 74; radius: 16; color: root.cMantle
                        Column {
                            anchors.centerIn: parent; spacing: 4
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "DAILY AVG"
                                color: root.cSubtext; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10; font.letterSpacing: 1.5; font.weight: Font.Bold
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: root.formatTime(root.averageSeconds)
                                color: root.cMauve; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 22; font.weight: Font.Bold
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; height: 74; radius: 16; color: root.cMantle
                        Column {
                            anchors.centerIn: parent; spacing: 4
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "PEAK HOUR"
                                color: root.cSubtext; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10; font.letterSpacing: 1.5; font.weight: Font.Bold
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: root.peakUsageStr
                                color: root.cGreen; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 16; font.weight: Font.Bold
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true; height: 74; radius: 16; color: root.cMantle
                        Column {
                            anchors.centerIn: parent; spacing: 4
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "YESTERDAY"
                                color: root.cSubtext; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10; font.letterSpacing: 1.5; font.weight: Font.Bold
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: root.formatTime(root.yesterdaySeconds)
                                color: root.cPeach; font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 22; font.weight: Font.Bold
                            }
                        }
                    }
                }

                // Chart card (Hourly in Daily, 7-Day in Weekly)
                Rectangle {
                    Layout.fillWidth: true
                    height: 150
                    radius: 16
                    color: root.cMantle

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        Text {
                            text: root.activeTab === "daily" ? "HOURLY ACTIVITY" : "WEEKLY BREAKDOWN"
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10
                            font.letterSpacing: 1.5
                            font.weight: Font.Bold
                        }

                        // Daily 24h bar chart
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 4
                            visible: root.activeTab === "daily"

                            Repeater {
                                model: 24
                                ColumnLayout {
                                    required property int index
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    spacing: 4

                                    Item {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        Rectangle {
                                            anchors.bottom: parent.bottom
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: Math.max(6, parent.width * 0.7)
                                            property real val: root.hourly24[index] || 0
                                            height: val > 0 ? Math.max(4, (val / root.maxHourly) * parent.height) : 2
                                            radius: 4
                                            color: val > 0 ? root.cBlue : root.cSurface0
                                        }
                                    }

                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: index % 3 === 0 ? String(index).padStart(2, "0") : ""
                                        color: root.cSubtext
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 9
                                    }
                                }
                            }
                        }

                        // Weekly 7-day bar chart
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 12
                            visible: root.activeTab === "weekly"

                            Repeater {
                                model: root.weekData
                                ColumnLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    spacing: 4

                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: root.formatTime(modelData.total || 0)
                                        color: root.cSubtext
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10
                                    }

                                    Item {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        Rectangle {
                                            anchors.bottom: parent.bottom
                                            anchors.horizontalCenter: parent.horizontalCenter
                                            width: Math.min(36, parent.width * 0.65)
                                            property real val: Number(modelData.total) || 0
                                            height: val > 0 ? Math.max(4, (val / root.maxWeek) * parent.height) : 2
                                            radius: 6
                                            color: modelData.is_target ? root.cMauve : (val > 0 ? root.cBlue : root.cSurface0)
                                        }
                                    }

                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: modelData.day || ""
                                        color: modelData.is_target ? root.cText : root.cSubtext
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 11
                                        font.weight: modelData.is_target ? Font.Bold : Font.Normal
                                    }
                                }
                            }
                        }
                    }
                }

                // App usage list
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 16
                    color: root.cMantle
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: root.activeTab === "daily" ? "APPS TODAY" : "APPS THIS WEEK"
                                color: root.cSubtext
                                font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10
                                font.letterSpacing: 1.5
                                font.weight: Font.Bold
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                visible: root.selectedAppClass !== ""
                                text: "Clear filter (Esc)"
                                color: root.cBlue
                                font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 11
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: {
                                        root.selectedAppClass = "";
                                        root.selectedAppName = "";
                                        root.refreshStats();
                                    }
                                }
                            }
                        }

                        ListView {
                            id: appList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 6
                            model: root.activeTab === "daily" ? root.apps : root.weekApps

                            Text {
                                anchors.centerIn: parent
                                visible: appList.count === 0
                                text: "No tracked app activity yet — keep using your apps and check back in a minute."
                                color: root.cSubtext
                                font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
                            }

                            delegate: Rectangle {
                                required property var modelData
                                width: appList.width
                                height: 42
                                radius: 10
                                color: appMouse.containsMouse ? root.cSurface0 : "transparent"

                                MouseArea {
                                    id: appMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        let cls = String(modelData.class || "");
                                        if (root.selectedAppClass === cls) {
                                            root.selectedAppClass = "";
                                            root.selectedAppName = "";
                                        } else {
                                            root.selectedAppClass = cls;
                                            root.selectedAppName = String(modelData.name || cls);
                                        }
                                        root.refreshStats();
                                    }
                                }

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    anchors.topMargin: 6
                                    anchors.bottomMargin: 6
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: modelData.name || modelData.class || "Unknown"
                                            color: root.cText
                                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                        Text {
                                            text: root.formatTime(modelData.seconds || 0) + "  (" + (modelData.percent || 0) + "%)"
                                            color: root.cSubtext
                                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 4
                                        radius: 2
                                        color: root.cSurface0
                                        Rectangle {
                                            height: parent.height
                                            radius: 2
                                            width: parent.width * Math.max(0.02, Math.min(1, (Number(modelData.percent) || 0) / 100))
                                            color: root.cBlue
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
}
