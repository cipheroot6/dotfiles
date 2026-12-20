pragma ComponentBehavior: Bound

import QtQuick
import IslandBackend
import "../core"


Item {
    id: calendarPanel


    Timer {
        id: todayUpdater
        interval: 60000 // update every minute
        running: calendarPanel.visible
        repeat: true
        triggeredOnStart: true
        onTriggered: {
            calendarPanel.today = new Date();
        }
    }

    // Emitted on any user interaction so the parent can reset the inactivity timer
    signal userInteracted()

    property string textFontFamily: UserConfig.textFontFamily
    property string heroFontFamily: UserConfig.heroFontFamily
    property string iconFontFamily: UserConfig.iconFontFamily
    property real presentationProgress: 1.0

    // ── Theme colours (Liquid Glass) ───────────────────────────────────────
    readonly property color panelBg:        "#960b0f18"
    readonly property color moduleColor:    "#18ffffff"
    readonly property color moduleHover:    "#26ffffff"
    readonly property color trackColor:     "#22ffffff"
    readonly property color textPrimary:    "#f5f5f7"
    readonly property color textSecondary:  "#c2c6cf"
    readonly property color cardAccent:     "#f5f5f7"
    readonly property color saturdayColor:  "#d4d4d8"
    readonly property color sundayColor:    "#d4d4d8"

    // ── Calendar state ────────────────────────────────────────────────────
    property var today: new Date()

    property int viewYear:      today ? today.getFullYear() : new Date().getFullYear()
    property int viewMonth:     today ? today.getMonth() : new Date().getMonth()        // 0-based
    property int selectedDay:   today ? today.getDate() : new Date().getDate()
    property int selectedMonth: today ? today.getMonth() : new Date().getMonth()
    property int selectedYear:  today ? today.getFullYear() : new Date().getFullYear()

    readonly property int prevMonthYear: viewMonth === 0 ? viewYear - 1 : viewYear
    readonly property int prevMonthMonth: viewMonth === 0 ? 11 : viewMonth - 1
    readonly property int nextMonthYear: viewMonth === 11 ? viewYear + 1 : viewYear
    readonly property int nextMonthMonth: viewMonth === 11 ? 0 : viewMonth + 1

    readonly property var monthNames: [
        "January","February","March","April","May","June",
        "July","August","September","October","November","December"
    ]
    readonly property var dayHeaders: ["Su","Mo","Tu","We","Th","Fr","Sa"]

    // ── Helpers ───────────────────────────────────────────────────────────
    function daysInMonth(yr, mo) {
        return new Date(yr, mo + 1, 0, 12, 0, 0).getDate();
    }

    // Returns 0 = Sunday, 1 = Monday, etc. at 12:00 PM (noon) to avoid DST offsets
    function firstWeekday(yr, mo) {
        return new Date(yr, mo, 1, 12, 0, 0).getDay();
    }

    function isTodayCell(d) {
        let t = today;
        return t && d === t.getDate() && viewMonth === t.getMonth() && viewYear === t.getFullYear();
    }

    function isSelectedCell(d) {
        return d === selectedDay && viewMonth === selectedMonth && viewYear === selectedYear;
    }

    function prevMonth() {
        if (viewMonth === 0) {
            viewMonth = 11;
            viewYear -= 1;
        } else {
            viewMonth -= 1;
        }
    }

    function nextMonth() {
        if (viewMonth === 11) {
            viewMonth = 0;
            viewYear += 1;
        } else {
            viewMonth += 1;
        }
    }

    function goToday() {
        today = new Date();
        viewYear  = today.getFullYear();
        viewMonth = today.getMonth();
        selectedDay   = today.getDate();
        selectedMonth = today.getMonth();
        selectedYear  = today.getFullYear();
    }

    // ── Root background card ──────────────────────────────────────────────
    anchors.fill: parent

    Rectangle {
        anchors.fill: parent
        radius: StyleTokens.radiusPanel
        color: calendarPanel.panelBg
        border.width: 1.2
        border.color: "#52ffffff"
        clip: true

        // Liquid glass vertical refraction sheen
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#38ffffff" }
                GradientStop { position: 0.22; color: "#16ffffff" }
                GradientStop { position: 0.55; color: "#03ffffff" }
                GradientStop { position: 0.82; color: "#05ffffff" }
                GradientStop { position: 1.0; color: "#1affffff" }
            }
        }

        // Top specular catchlight rim
        Rectangle {
            anchors.top: parent.top
            anchors.topMargin: 1
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.max(0, parent.width - parent.radius * 1.1)
            height: 1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0.0; color: "#00ffffff" }
                GradientStop { position: 0.5; color: "#88ffffff" }
                GradientStop { position: 1.0; color: "#00ffffff" }
            }
        }

        // Prevent clicks on the panel background from propagating to dismissArea
        MouseArea {
            anchors.fill: parent
            onPressed: (mouse) => { mouse.accepted = true; }
        }

        // Inner highlight ring
        Rectangle {
            anchors.fill: parent
            anchors.margins: 1
            radius: parent.radius - 1
            color: StyleTokens.transparent
            border.width: 1
            border.color: "#2cffffff"
        }

        Column {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            // ── Header row ──────────────────────────────────────────────
            Item {
                width: parent.width
                height: 34

                // Today chip (tap to jump to current month)
                Rectangle {
                    id: todayChip
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: todayChipText.implicitWidth + 16
                    height: 24
                    radius: 12
                    color: todayChipMouse.containsMouse ? calendarPanel.moduleHover : calendarPanel.moduleColor
                    border.width: 1
                    border.color: "#2affffff"

                    Behavior on color { ColorAnimation { duration: 100 } }

                    Text {
                        id: todayChipText
                        anchors.centerIn: parent
                        text: "Today"
                        color: calendarPanel.cardAccent
                        font.pixelSize: 11
                        font.family: calendarPanel.textFontFamily
                        font.weight: Font.DemiBold
                    }

                    MouseArea {
                        id: todayChipMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            calendarPanel.goToday();
                            calendarPanel.userInteracted();
                        }
                    }
                }

                // Month + Year label (centred)
                Text {
                    anchors.centerIn: parent
                    text: calendarPanel.monthNames[calendarPanel.viewMonth] + " " + calendarPanel.viewYear
                    color: calendarPanel.textPrimary
                    font.pixelSize: 15
                    font.family: calendarPanel.heroFontFamily
                    font.weight: Font.Bold
                    font.letterSpacing: -0.3
                }

                // Prev / Next arrows
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Rectangle {
                        width: 28; height: 28; radius: 14
                        color: prevHover.containsMouse ? calendarPanel.moduleHover : StyleTokens.transparent
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: "‹"
                            color: calendarPanel.textPrimary
                            font.pixelSize: 20
                            font.family: calendarPanel.textFontFamily
                            font.weight: Font.Light
                        }

                        MouseArea {
                            id: prevHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                calendarPanel.prevMonth();
                                calendarPanel.userInteracted();
                            }
                        }
                    }

                    Rectangle {
                        width: 28; height: 28; radius: 14
                        color: nextHover.containsMouse ? calendarPanel.moduleHover : StyleTokens.transparent
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: "›"
                            color: calendarPanel.textPrimary
                            font.pixelSize: 20
                            font.family: calendarPanel.textFontFamily
                            font.weight: Font.Light
                        }

                        MouseArea {
                            id: nextHover
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                calendarPanel.nextMonth();
                                calendarPanel.userInteracted();
                            }
                        }
                    }
                }
            }

            // Thin separator
            Rectangle {
                width: parent.width
                height: 1
                color: "#18ffffff"
            }

            // ── Day-of-week column headers ───────────────────────────────
            Row {
                id: dayHeaderRow
                width: parent.width
                spacing: 0

                Repeater {
                    model: calendarPanel.dayHeaders

                    Item {
                        required property int index
                        required property string modelData
                        width: dayHeaderRow.width / 7
                        height: 24

                        Text {
                            anchors.centerIn: parent
                            text: parent.modelData
                            color: {
                                if (parent.index === 0) return calendarPanel.sundayColor;
                                if (parent.index === 6) return calendarPanel.saturdayColor;
                                return calendarPanel.textSecondary;
                            }
                            font.pixelSize: 10
                            font.family: calendarPanel.textFontFamily
                            font.weight: Font.DemiBold
                            font.letterSpacing: 0.4
                        }
                    }
                }
            }

            // ── Day grid ─────────────────────────────────────────────────
            Grid {
                id: dayGrid
                width: parent.width
                columns: 7
                rowSpacing: 2
                columnSpacing: 0

                property int firstDay: calendarPanel.firstWeekday(calendarPanel.viewYear, calendarPanel.viewMonth)
                property int numDays:  calendarPanel.daysInMonth(calendarPanel.viewYear, calendarPanel.viewMonth)

                Repeater {
                    model: 42

                    Item {
                        id: dayCell
                        required property int index
                        width: dayGrid.width / 7
                        height: width

                        readonly property string cellType: {
                            if (index < dayGrid.firstDay) return "prev";
                            if (index < dayGrid.firstDay + dayGrid.numDays) return "curr";
                            return "next";
                        }

                        readonly property int dayNum: {
                            if (cellType === "prev") {
                                let prevMoDays = calendarPanel.daysInMonth(calendarPanel.prevMonthYear, calendarPanel.prevMonthMonth);
                                return prevMoDays - (dayGrid.firstDay - 1 - index);
                            }
                            if (cellType === "curr") {
                                return index - dayGrid.firstDay + 1;
                            }
                            return index - (dayGrid.firstDay + dayGrid.numDays) + 1;
                        }

                        readonly property int weekCol: index % 7
                        readonly property bool isToday: cellType === "curr" && calendarPanel.isTodayCell(dayNum)
                        readonly property bool isSelected: cellType === "curr" && calendarPanel.isSelectedCell(dayNum)
                        readonly property bool hovered: cellType === "curr" && cellMouse.containsMouse

                        Rectangle {
                            id: dayBg
                            anchors.centerIn: parent
                            width: Math.min(parent.width, parent.height) - 6
                            height: width
                            radius: width / 2

                            color: {
                                if (dayCell.cellType !== "curr") return StyleTokens.transparent;
                                if (dayCell.isToday) return "#40ffffff";
                                if (dayCell.isSelected) return calendarPanel.moduleHover;
                                if (dayCell.hovered) return "#18ffffff";
                                return StyleTokens.transparent;
                            }

                            Behavior on color { ColorAnimation { duration: 110 } }

                            Rectangle {
                                anchors.fill: parent
                                radius: parent.radius
                                color: StyleTokens.transparent
                                border.width: 1.5
                                border.color: dayCell.isSelected && !dayCell.isToday ? "#40ffffff" : StyleTokens.transparent
                                Behavior on border.color { ColorAnimation { duration: 110 } }
                            }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: dayCell.dayNum
                            color: {
                                if (dayCell.cellType !== "curr") return "#5cffffff";
                                if (dayCell.isToday) return StyleTokens.white;
                                if (dayCell.weekCol === 0) return calendarPanel.sundayColor;
                                if (dayCell.weekCol === 6) return calendarPanel.saturdayColor;
                                return calendarPanel.textPrimary;
                            }
                            opacity: 1.0
                            font.pixelSize: 13
                            font.family: calendarPanel.textFontFamily
                            font.weight: dayCell.isToday ? Font.Bold : Font.Normal
                        }

                        MouseArea {
                            id: cellMouse
                            anchors.fill: parent
                            enabled: dayCell.cellType === "curr"
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                calendarPanel.selectedDay   = dayCell.dayNum;
                                calendarPanel.selectedMonth = calendarPanel.viewMonth;
                                calendarPanel.selectedYear  = calendarPanel.viewYear;
                                calendarPanel.userInteracted();
                            }
                        }
                    }
                }
            }

            // ── Selected date label ──────────────────────────────────────
            Item {
                width: parent.width
                height: 28

                Rectangle {
                    anchors.fill: parent
                    radius: 14
                    color: calendarPanel.moduleColor

                    Row {
                        anchors.centerIn: parent
                        spacing: 6

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "󰃭"    // calendar icon via Nerd Font
                            color: calendarPanel.cardAccent
                            font.pixelSize: 12
                            font.family: UserConfig.iconFontFamily
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: {
                                let d = new Date(calendarPanel.selectedYear, calendarPanel.selectedMonth, calendarPanel.selectedDay);
                                let days = ["Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"];
                                let mos  = ["Jan","Feb","Mar","Apr","May","Jun",
                                            "Jul","Aug","Sep","Oct","Nov","Dec"];
                                return days[d.getDay()] + ", " + mos[d.getMonth()] + " " + d.getDate() + " " + d.getFullYear();
                            }
                            color: calendarPanel.textSecondary
                            font.pixelSize: 11
                            font.family: calendarPanel.textFontFamily
                            font.weight: Font.Medium
                        }
                    }
                }
            }
        }
    }
}
