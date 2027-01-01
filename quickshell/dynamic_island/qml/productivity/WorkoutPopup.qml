pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Io
import Quickshell.Wayland

PanelWindow {
    id: root

    property bool popupVisible: false

    function toggle() {
        popupVisible = !popupVisible;
        if (popupVisible) {
            workoutStore.reload();
        }
    }

    visible: root.popupVisible
    anchors { top: true; left: true; right: true; bottom: true }
    exclusiveZone: -1
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: popupVisible
        ? WlrKeyboardFocus.OnDemand
        : WlrKeyboardFocus.None
    color: "transparent"

    // Monochrome frosted-glass palette matching TodoPopup / JournalPopup
    readonly property color clrBg:       "#d810121a"
    readonly property color clrRowBg:    "#10ffffff"
    readonly property color clrRowHover: "#1cffffff"
    readonly property color clrBorder:   "#24e6eaf2"
    readonly property color clrBorderHi: "#44ffffff"
    readonly property color clrText:     "#e6eaf2"
    readonly property color clrMuted:    "#9ca3b8"
    readonly property color clrDim:      "#6b7285"
    readonly property color clrAccent:   "#ffffff"
    readonly property color clrOnAccent: "#10121a"
    readonly property string fontFamily: "JetBrainsMono Nerd Font Propo"
    readonly property string workoutPath: Quickshell.env("HOME") + "/.local/state/quickshell/workout-streak.json"

    // State
    property var dates: []
    property int currentStreak: 0
    property int bestStreak: 0
    property int totalDays: 0
    property bool doneToday: false
    property var last28Days: []

    Process { id: workoutWriter }
    Process {
        id: workoutReader
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: workoutStore.loadFromJson(text)
        }
    }

    QtObject {
        id: workoutStore

        function pad2(n) {
            return String(n).padStart(2, "0");
        }

        function keyFromDate(d) {
            return d.getFullYear() + "-" + pad2(d.getMonth() + 1) + "-" + pad2(d.getDate());
        }

        function todayKey() {
            return keyFromDate(new Date());
        }

        function reload() {
            workoutReader.exec(["sh", "-c", '[ -f "$0" ] && cat "$0" || printf "{}"', root.workoutPath]);
        }

        function loadFromJson(raw) {
            let parsedDates = [];
            let prevBest = 0;
            try {
                const parsed = JSON.parse(String(raw || "{}"));
                if (parsed && Array.isArray(parsed.dates)) {
                    const seen = {};
                    for (let i = 0; i < parsed.dates.length; i++) {
                        const k = String(parsed.dates[i] || "").trim();
                        if (/^\d{4}-\d{2}-\d{2}$/.test(k) && !seen[k]) {
                            seen[k] = true;
                            parsedDates.push(k);
                        }
                    }
                }
                if (parsed && typeof parsed.best === "number") prevBest = parsed.best;
            } catch (e) {}
            parsedDates.sort();
            root.dates = parsedDates;
            recompute(prevBest);
        }

        function recompute(prevBest) {
            const set = {};
            for (let i = 0; i < root.dates.length; i++) set[root.dates[i]] = true;

            const today = new Date();
            const tKey = keyFromDate(today);
            root.doneToday = !!set[tKey];
            root.totalDays = root.dates.length;

            // Current streak: consecutive days ending today (or yesterday if today not logged yet)
            let cur = 0;
            const cursor = new Date(today.getFullYear(), today.getMonth(), today.getDate());
            if (!set[tKey]) {
                cursor.setDate(cursor.getDate() - 1);
            }
            while (set[keyFromDate(cursor)]) {
                cur += 1;
                cursor.setDate(cursor.getDate() - 1);
            }
            root.currentStreak = cur;

            // Best streak across all logged dates
            let best = typeof prevBest === "number" ? prevBest : root.bestStreak;
            let run = 0;
            let lastTime = NaN;
            for (let i = 0; i < root.dates.length; i++) {
                const p = root.dates[i].split("-");
                const dt = new Date(parseInt(p[0], 10), parseInt(p[1], 10) - 1, parseInt(p[2], 10)).getTime();
                if (!isNaN(lastTime) && Math.round((dt - lastTime) / 86400000) === 1) {
                    run += 1;
                } else {
                    run = 1;
                }
                if (run > best) best = run;
                lastTime = dt;
            }
            root.bestStreak = best;

            // Build last 28 days grid (oldest -> newest)
            const grid = [];
            for (let offset = 27; offset >= 0; offset--) {
                const d = new Date(today.getFullYear(), today.getMonth(), today.getDate());
                d.setDate(d.getDate() - offset);
                const k = keyFromDate(d);
                grid.push({
                    key: k,
                    dayNum: d.getDate(),
                    done: !!set[k],
                    isToday: offset === 0
                });
            }
            root.last28Days = grid;
        }

        function toggleDate(dateKey) {
            if (!dateKey) return;
            const next = root.dates.slice();
            const idx = next.indexOf(dateKey);
            if (idx >= 0) next.splice(idx, 1);
            else next.push(dateKey);
            next.sort();
            root.dates = next;
            recompute(root.bestStreak);
            save();
        }

        function toggleToday() {
            toggleDate(todayKey());
        }

        function save() {
            const payload = JSON.stringify({ dates: root.dates, best: root.bestStreak });
            workoutWriter.exec([
                "sh", "-c",
                'mkdir -p "$(dirname "$0")" && printf "%s" "$1" > "$0.tmp" && mv -f "$0.tmp" "$0"',
                root.workoutPath, payload
            ]);
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.popupVisible
        onActivated: root.popupVisible = false
    }

    Shortcut {
        sequence: "Space"
        enabled: root.popupVisible
        onActivated: workoutStore.toggleToday()
    }

    // Dismiss on outside click
    MouseArea {
        anchors.fill: parent
        enabled: root.popupVisible
        onPressed: root.popupVisible = false
        z: -1
    }

    // Card
    Rectangle {
        id: card
        anchors.top: parent.top
        anchors.topMargin: 44
        anchors.horizontalCenter: parent.horizontalCenter
        width: 340
        implicitHeight: contentCol.implicitHeight + 32
        radius: 20
        color: root.clrBg
        border.width: 1
        border.color: root.clrBorder

        MouseArea {
            anchors.fill: parent
            onPressed: (mouse) => { mouse.accepted = true; }
        }

        ColumnLayout {
            id: contentCol
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                margins: 16
            }
            spacing: 14

            // Header
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    text: "Workout Streak"
                    color: root.clrText
                    font.family: root.fontFamily
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }

                Rectangle {
                    width: 24
                    height: 24
                    radius: 8
                    color: closeMa.containsMouse ? root.clrRowHover : "transparent"
                    border.width: 1
                    border.color: closeMa.containsMouse ? root.clrBorderHi : root.clrBorder

                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        color: root.clrMuted
                        font.family: root.fontFamily
                        font.pixelSize: 14
                    }
                    MouseArea {
                        id: closeMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.popupVisible = false
                    }
                }
            }

            // Big streak counter + stats
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 78
                radius: 14
                color: root.clrRowBg
                border.width: 1
                border.color: root.clrBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    spacing: 12

                    ColumnLayout {
                        spacing: 0
                        Text {
                            text: root.currentStreak + "d"
                            color: root.clrAccent
                            font.family: root.fontFamily
                            font.pixelSize: 30
                            font.bold: true
                        }
                        Text {
                            text: "current streak"
                            color: root.clrMuted
                            font.family: root.fontFamily
                            font.pixelSize: 10
                        }
                    }

                    Item { Layout.fillWidth: true }

                    ColumnLayout {
                        spacing: 4
                        Layout.alignment: Qt.AlignVCenter
                        Text {
                            text: "best: " + root.bestStreak + "d"
                            color: root.clrText
                            font.family: root.fontFamily
                            font.pixelSize: 11
                            Layout.alignment: Qt.AlignRight
                        }
                        Text {
                            text: "total: " + root.totalDays + "d"
                            color: root.clrMuted
                            font.family: root.fontFamily
                            font.pixelSize: 11
                            Layout.alignment: Qt.AlignRight
                        }
                    }
                }
            }

            // Toggle today button
            Rectangle {
                Layout.fillWidth: true
                height: 38
                radius: 11
                color: root.doneToday
                    ? (todayMa.containsMouse ? "#ebffffff" : root.clrAccent)
                    : (todayMa.containsMouse ? root.clrRowHover : root.clrRowBg)
                border.width: 1
                border.color: root.doneToday ? root.clrAccent : (todayMa.containsMouse ? root.clrBorderHi : root.clrBorder)
                Behavior on color { ColorAnimation { duration: 120 } }

                Text {
                    anchors.centerIn: parent
                    text: root.doneToday ? "✓ Logged today" : "Log today's workout"
                    color: root.doneToday ? root.clrOnAccent : root.clrText
                    font.family: root.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }

                MouseArea {
                    id: todayMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: workoutStore.toggleToday()
                }
            }

            // Last 28 days grid (click any day to toggle)
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: "Last 28 days"
                    color: root.clrDim
                    font.family: root.fontFamily
                    font.pixelSize: 10
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: 7
                    rowSpacing: 6
                    columnSpacing: 6

                    Repeater {
                        model: root.last28Days
                        delegate: Rectangle {
                            id: dayCell
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 30
                            radius: 7
                            color: modelData.done
                                ? root.clrAccent
                                : (cellMa.containsMouse ? root.clrRowHover : root.clrRowBg)
                            border.width: modelData.isToday ? 1.5 : 1
                            border.color: modelData.isToday
                                ? root.clrAccent
                                : (modelData.done ? root.clrAccent : root.clrBorder)

                            Text {
                                anchors.centerIn: parent
                                text: String(dayCell.modelData.dayNum)
                                color: dayCell.modelData.done ? root.clrOnAccent : root.clrMuted
                                font.family: root.fontFamily
                                font.pixelSize: 10
                                font.bold: dayCell.modelData.isToday || dayCell.modelData.done
                            }

                            MouseArea {
                                id: cellMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: workoutStore.toggleDate(dayCell.modelData.key)
                            }
                        }
                    }
                }
            }
        }
    }
}
