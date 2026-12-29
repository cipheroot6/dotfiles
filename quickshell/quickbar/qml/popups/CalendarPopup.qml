pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Quickshell
import Quickshell.Io

Item {
    id: calendarPanel

    property bool active: false
    property bool externalSurface: false
    property string barFont: "JetBrainsMono Nerd Font Propo"

    // Exposed to quickbar rightPopupWin so keyboard focus is requested only while typing
    readonly property bool needsKeyboard: composerOpen || searchOpen

    // ── Theme colours (Clear Frosted Glass) ───────────────────────────────
    property color panelBg:        "#d810121a"
    property color panelBorder:    "#30e6eaf2"

    readonly property color cSurface:      "#12ffffff"
    readonly property color cSurfaceHover: "#22ffffff"
    readonly property color cSurfaceAlt:   "#1a1d28"
    readonly property color cDivider:      "#18ffffff"
    readonly property color cText:         "#e6eaf2"
    readonly property color cSubtext:      "#9ca3b8"
    readonly property color cMuted:        "#6e768d"
    readonly property color cAccent:       "#ffffff"
    readonly property color cOnAccent:     "#10121a"

    readonly property var categoryColors: [
        "#ffffff",  // General
        "#89b4fa",  // Work
        "#a6e3a1",  // Personal
        "#f9e2af",  // Reminder
        "#f38ba8"   // Urgent
    ]
    readonly property var categoryLabels: ["General", "Work", "Personal", "Reminder", "Urgent"]
    readonly property var recurrenceOptions: ["none", "daily", "weekly", "monthly", "yearly"]
    readonly property var recurrenceLabels: ["Once", "Daily", "Weekly", "Monthly", "Yearly"]

    readonly property bool showRightPane: selectedDayEvents.length > 0 || composerOpen || searchOpen
    readonly property int weekRowCount: Math.ceil((firstWeekday(viewYear, viewMonth) + daysInMonth(viewYear, viewMonth)) / 7)
    readonly property real calendarPaneWidth: 462
    readonly property real agendaPaneWidth: 276
    readonly property real dayRowHeight: 50

    implicitWidth: showRightPane ? (calendarPaneWidth + agendaPaneWidth + 42) : (calendarPaneWidth + 28)
    implicitHeight: 146 + (weekRowCount * dayRowHeight)
    width: implicitWidth
    height: implicitHeight

    // ── Central theme sync ────────────────────────────────────────────────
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
                if (th.panelBg) {
                    const c = Qt.color(th.panelBg);
                    calendarPanel.panelBg = Qt.rgba(c.r, c.g, c.b, Math.max(c.a, 0.84));
                }
                if (th.border) calendarPanel.panelBorder = th.border;
            } catch (e) {}
        }
    }

    // ── Persistent Event Storage ──────────────────────────────────────────
    readonly property string eventsPath: Quickshell.env("HOME") + "/.local/state/quickbar/calendar_events.json"
    property var events: []
    property bool _eventsLoaded: false

    FileView {
        id: eventsFile
        path: calendarPanel.eventsPath
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const raw = String(text() || "").trim();
                const parsed = raw ? JSON.parse(raw) : [];
                if (Array.isArray(parsed)) {
                    calendarPanel.events = parsed;
                }
            } catch (e) {}
            calendarPanel._eventsLoaded = true;
        }
        onLoadFailed: {
            calendarPanel._eventsLoaded = true;
        }
    }

    Process {
        id: saveEventsProc
    }

    function persistEvents(nextList) {
        events = nextList;
        const payload = JSON.stringify(nextList, null, 2);
        saveEventsProc.exec([
            "python3", "-c",
            "import os, sys, tempfile\n" +
            "path = sys.argv[1]\n" +
            "data = sys.argv[2]\n" +
            "os.makedirs(os.path.dirname(path), exist_ok=True)\n" +
            "fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path), suffix='.tmp')\n" +
            "with os.fdopen(fd, 'w', encoding='utf-8') as f:\n" +
            "    f.write(data)\n" +
            "os.replace(tmp, path)\n",
            eventsPath,
            payload
        ]);
    }

    // ── Live clock & date state (0% idle overhead) ────────────────────────
    property var today: new Date()
    property string liveTimeText: formatLiveTime(today)

    function formatLiveTime(d) {
        const hh = d.getHours() % 12 || 12;
        const mm = String(d.getMinutes()).padStart(2, "0");
        const ss = String(d.getSeconds()).padStart(2, "0");
        const ap = d.getHours() >= 12 ? "PM" : "AM";
        return hh + ":" + mm + ":" + ss + " " + ap;
    }

    Timer {
        id: liveClockTimer
        interval: 1000
        running: calendarPanel.active && calendarPanel.visible
        repeat: true
        triggeredOnStart: true
        onTriggered: {
            const now = new Date();
            calendarPanel.liveTimeText = calendarPanel.formatLiveTime(now);
            if (now.getDate() !== calendarPanel.today.getDate()
                    || now.getMonth() !== calendarPanel.today.getMonth()
                    || now.getFullYear() !== calendarPanel.today.getFullYear()) {
                calendarPanel.today = now;
            }
        }
    }

    // ── Calendar navigation state ─────────────────────────────────────────
    property int viewYear:      today.getFullYear()
    property int viewMonth:     today.getMonth()
    property int selectedDay:   today.getDate()
    property int selectedMonth: today.getMonth()
    property int selectedYear:  today.getFullYear()

    property bool showWeekNumbers: true
    property bool monthPickerOpen: false
    property bool searchOpen: false
    property string searchQuery: ""

    // Event composer state
    property bool composerOpen: false
    property string editingEventId: ""
    property int selectedCatIdx: 1
    property int selectedRecIdx: 0
    property bool isAllDay: true

    readonly property int prevMonthYear: viewMonth === 0 ? viewYear - 1 : viewYear
    readonly property int prevMonthMonth: viewMonth === 0 ? 11 : viewMonth - 1

    readonly property var monthNames: [
        "January","February","March","April","May","June",
        "July","August","September","October","November","December"
    ]
    readonly property var shortMonthNames: [
        "Jan","Feb","Mar","Apr","May","Jun",
        "Jul","Aug","Sep","Oct","Nov","Dec"
    ]
    readonly property var dayNames: [
        "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"
    ]
    readonly property var dayHeaders: ["Su","Mo","Tu","We","Th","Fr","Sa"]

    // ── Date helpers ──────────────────────────────────────────────────────
    function pad2(n) {
        return String(n).padStart(2, "0");
    }

    function dateKey(yr, mo, d) {
        return yr + "-" + pad2(mo + 1) + "-" + pad2(d);
    }

    function parseDateKey(key) {
        const parts = String(key || "").split("-");
        if (parts.length !== 3) return null;
        const yr = parseInt(parts[0], 10);
        const mo = parseInt(parts[1], 10) - 1;
        const d = parseInt(parts[2], 10);
        if (isNaN(yr) || isNaN(mo) || isNaN(d)) return null;
        return new Date(yr, mo, d, 12, 0, 0);
    }

    function daysInMonth(yr, mo) {
        return new Date(yr, mo + 1, 0, 12, 0, 0).getDate();
    }

    function firstWeekday(yr, mo) {
        return new Date(yr, mo, 1, 12, 0, 0).getDay();
    }

    function isoWeekNumber(yr, mo, d) {
        const date = new Date(Date.UTC(yr, mo, d));
        const dayNum = date.getUTCDay() || 7;
        date.setUTCDate(date.getUTCDate() + 4 - dayNum);
        const yearStart = new Date(Date.UTC(date.getUTCFullYear(), 0, 1));
        return Math.ceil((((date - yearStart) / 86400000) + 1) / 7);
    }

    function dayOfYear(yr, mo, d) {
        const start = new Date(yr, 0, 0, 12, 0, 0);
        const cur = new Date(yr, mo, d, 12, 0, 0);
        return Math.floor((cur - start) / 86400000);
    }

    function daysInYear(yr) {
        return ((yr % 4 === 0 && yr % 100 !== 0) || (yr % 400 === 0)) ? 366 : 365;
    }

    function relativeDateLabel(yr, mo, d) {
        const t = new Date(today.getFullYear(), today.getMonth(), today.getDate(), 12, 0, 0);
        const s = new Date(yr, mo, d, 12, 0, 0);
        const diff = Math.round((s - t) / 86400000);
        if (diff === 0) return "Today";
        if (diff === 1) return "Tomorrow";
        if (diff === -1) return "Yesterday";
        if (diff > 1) return "In " + diff + " days";
        return Math.abs(diff) + " days ago";
    }

    function isTodayCell(yr, mo, d) {
        return today && d === today.getDate() && mo === today.getMonth() && yr === today.getFullYear();
    }

    function isSelectedCell(yr, mo, d) {
        return d === selectedDay && mo === selectedMonth && yr === selectedYear;
    }

    function eventOccursOn(ev, yr, mo, d) {
        if (!ev || !ev.date) return false;
        const targetKey = dateKey(yr, mo, d);
        if (ev.date === targetKey) return true;
        const rec = ev.recurrence || "none";
        if (rec === "none") return false;
        const start = parseDateKey(ev.date);
        if (!start) return false;
        const target = new Date(yr, mo, d, 12, 0, 0);
        if (target < start) return false;
        if (rec === "daily") return true;
        if (rec === "weekly") return target.getDay() === start.getDay();
        if (rec === "monthly") return target.getDate() === start.getDate();
        if (rec === "yearly") return target.getMonth() === start.getMonth() && target.getDate() === start.getDate();
        return false;
    }

    function nthWeekdayOfMonth(yr, mo, weekday, nth) {
        const first = new Date(yr, mo, 1, 12, 0, 0).getDay();
        const day = 1 + ((weekday - first + 7) % 7) + (nth - 1) * 7;
        return dateKey(yr, mo, day);
    }

    function lastWeekdayOfMonth(yr, mo, weekday) {
        const lastDay = daysInMonth(yr, mo);
        const lastDow = new Date(yr, mo, lastDay, 12, 0, 0).getDay();
        const day = lastDay - ((lastDow - weekday + 7) % 7);
        return dateKey(yr, mo, day);
    }

    function builtInHolidaysForYear(yr) {
        const list = [
            { m: 0,  d: 1,  title: "New Year's Day",   notes: "Federal Holiday" },
            { m: 1,  d: 14, title: "Valentine's Day",  notes: "Observance" },
            { m: 2,  d: 17, title: "St. Patrick's Day", notes: "Observance" },
            { m: 5,  d: 19, title: "Juneteenth",       notes: "Federal Holiday" },
            { m: 6,  d: 4,  title: "Independence Day", notes: "Federal Holiday" },
            { m: 9,  d: 31, title: "Halloween",        notes: "Observance" },
            { m: 10, d: 11, title: "Veterans Day",     notes: "Federal Holiday" },
            { m: 11, d: 24, title: "Christmas Eve",    notes: "Observance" },
            { m: 11, d: 25, title: "Christmas Day",    notes: "Federal Holiday" },
            { m: 11, d: 31, title: "New Year's Eve",   notes: "Observance" }
        ];
        const out = list.map(h => ({
            id: "hol_" + yr + "_" + h.m + "_" + h.d,
            date: dateKey(yr, h.m, h.d),
            title: h.title,
            allDay: true,
            time: "",
            color: "#f9e2af",
            category: "Holiday",
            recurrence: "none",
            notes: h.notes,
            done: false,
            isHoliday: true
        }));

        // Computed floating US holidays (works for any year)
        const floating = [
            { date: nthWeekdayOfMonth(yr, 0, 1, 3),  title: "MLK Jr. Day",                notes: "Federal Holiday" },
            { date: nthWeekdayOfMonth(yr, 1, 1, 3),  title: "Presidents' Day",            notes: "Federal Holiday" },
            { date: nthWeekdayOfMonth(yr, 4, 0, 2),  title: "Mother's Day",               notes: "Observance" },
            { date: lastWeekdayOfMonth(yr, 4, 1),    title: "Memorial Day",               notes: "Federal Holiday" },
            { date: nthWeekdayOfMonth(yr, 5, 0, 3),  title: "Father's Day",               notes: "Observance" },
            { date: nthWeekdayOfMonth(yr, 8, 1, 1),  title: "Labor Day",                  notes: "Federal Holiday" },
            { date: nthWeekdayOfMonth(yr, 9, 1, 2),  title: "Columbus / Indigenous Day",  notes: "Federal Holiday" },
            { date: nthWeekdayOfMonth(yr, 10, 4, 4), title: "Thanksgiving",               notes: "Federal Holiday" }
        ];
        for (let i = 0; i < floating.length; i++) {
            const f = floating[i];
            out.push({
                id: "hol_flt_" + f.date + "_" + i,
                date: f.date,
                title: f.title,
                allDay: true,
                time: "",
                color: "#f9e2af",
                category: "Holiday",
                recurrence: "none",
                notes: f.notes,
                done: false,
                isHoliday: true
            });
        }

        return out;
    }

    function eventsForDate(yr, mo, d) {
        const out = [];
        const key = dateKey(yr, mo, d);
        const hols = builtInHolidaysForYear(yr);
        for (let h = 0; h < hols.length; h++) {
            if (hols[h].date === key) out.push(hols[h]);
        }
        for (let i = 0; i < events.length; i++) {
            const ev = events[i];
            if (eventOccursOn(ev, yr, mo, d)) out.push(ev);
        }
        out.sort((a, b) => {
            if (!!a.isHoliday !== !!b.isHoliday) return a.isHoliday ? -1 : 1;
            const ta = a.allDay ? "00:00" : (a.time || "23:59");
            const tb = b.allDay ? "00:00" : (b.time || "23:59");
            if (a.allDay !== b.allDay) return a.allDay ? -1 : 1;
            return ta.localeCompare(tb);
        });
        return out;
    }

    readonly property var selectedDayEvents: eventsForDate(selectedYear, selectedMonth, selectedDay)

    readonly property var searchResults: {
        const q = searchQuery.trim().toLowerCase();
        if (!q) return [];
        const combined = builtInHolidaysForYear(viewYear).concat(events);
        return combined.filter(ev =>
            String(ev.title || "").toLowerCase().includes(q)
            || String(ev.notes || "").toLowerCase().includes(q)
            || String(ev.date || "").includes(q)
        ).sort((a, b) => String(a.date || "").localeCompare(String(b.date || "")));
    }

    function selectDate(yr, mo, d) {
        selectedYear = yr;
        selectedMonth = mo;
        selectedDay = d;
        viewYear = yr;
        viewMonth = mo;
        monthPickerOpen = false;
    }

    function prevMonth() {
        if (monthPickerOpen) {
            viewYear -= 1;
            return;
        }
        if (viewMonth === 0) {
            viewMonth = 11;
            viewYear -= 1;
        } else {
            viewMonth -= 1;
        }
    }

    function nextMonth() {
        if (monthPickerOpen) {
            viewYear += 1;
            return;
        }
        if (viewMonth === 11) {
            viewMonth = 0;
            viewYear += 1;
        } else {
            viewMonth += 1;
        }
    }

    function goToday() {
        today = new Date();
        selectDate(today.getFullYear(), today.getMonth(), today.getDate());
    }

    // ── Event CRUD helpers ────────────────────────────────────────────────
    function openNewComposer() {
        editingEventId = "";
        titleInput.text = "";
        timeInput.text = "";
        notesInput.text = "";
        selectedCatIdx = 1;
        selectedRecIdx = 0;
        isAllDay = true;
        composerOpen = true;
        titleInput.forceActiveFocus();
    }

    function openEditComposer(ev) {
        editingEventId = String(ev.id || "");
        titleInput.text = String(ev.title || "");
        timeInput.text = ev.allDay ? "" : String(ev.time || "");
        notesInput.text = String(ev.notes || "");
        const cIdx = categoryColors.indexOf(ev.color || "#89b4fa");
        selectedCatIdx = cIdx >= 0 ? cIdx : 0;
        const rIdx = recurrenceOptions.indexOf(ev.recurrence || "none");
        selectedRecIdx = rIdx >= 0 ? rIdx : 0;
        isAllDay = !!ev.allDay;
        composerOpen = true;
        titleInput.forceActiveFocus();
    }

    function closeComposer() {
        composerOpen = false;
        editingEventId = "";
    }

    function saveComposer() {
        const title = titleInput.text.trim();
        if (!title) return;
        const rawTime = timeInput.text.trim();
        const validTime = /^([01]?\d|2[0-3]):[0-5]\d$/.test(rawTime) ? rawTime : "";
        const useAllDay = isAllDay || validTime === "";
        const evObj = {
            id: editingEventId !== "" ? editingEventId : ("ev_" + Date.now() + "_" + Math.floor(Math.random() * 1000)),
            date: dateKey(selectedYear, selectedMonth, selectedDay),
            title: title,
            allDay: useAllDay,
            time: useAllDay ? "" : validTime,
            color: categoryColors[selectedCatIdx],
            category: categoryLabels[selectedCatIdx],
            recurrence: recurrenceOptions[selectedRecIdx],
            notes: notesInput.text.trim(),
            done: false
        };

        let next = events.slice();
        if (editingEventId !== "") {
            const idx = next.findIndex(e => String(e.id) === editingEventId);
            if (idx >= 0) {
                evObj.done = !!next[idx].done;
                next[idx] = evObj;
            } else {
                next.push(evObj);
            }
        } else {
            next.push(evObj);
        }
        persistEvents(next);
        closeComposer();
    }

    function toggleEventDone(evId) {
        const next = events.map(e => {
            if (String(e.id) === String(evId)) {
                return Object.assign({}, e, { done: !e.done });
            }
            return e;
        });
        persistEvents(next);
    }

    function deleteEvent(evId) {
        const next = events.filter(e => String(e.id) !== String(evId));
        persistEvents(next);
    }

    // ── Root frosted card ─────────────────────────────────────────────────
    Rectangle {
        anchors.fill: parent
        radius: 18
        color: calendarPanel.externalSurface ? "transparent" : calendarPanel.panelBg
        border.width: calendarPanel.externalSurface ? 0 : 1
        border.color: calendarPanel.panelBorder
        clip: true

        RowLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 14
            // Keep the calendar grid pinned to the right edge (next to the clock)
            // so the collapsible agenda pane expands leftward without shifting the calendar.
            layoutDirection: Qt.RightToLeft

            // ══════════════════════════════════════════════════════════════
            // LEFT PANE: Interactive Month Grid / Year-Month Picker
            // ══════════════════════════════════════════════════════════════
            ColumnLayout {
                Layout.preferredWidth: calendarPanel.calendarPaneWidth
                Layout.fillHeight: true
                spacing: 8

                // Header controls
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    // Today chip
                    Rectangle {
                        Layout.preferredWidth: todayTxt.implicitWidth + 16
                        Layout.preferredHeight: 26
                        radius: 13
                        color: todayMa.containsMouse ? calendarPanel.cSurfaceHover : calendarPanel.cSurface
                        border.width: 1
                        border.color: "#24ffffff"
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            id: todayTxt
                            anchors.centerIn: parent
                            text: "Today"
                            color: calendarPanel.cAccent
                            font.pixelSize: 11
                            font.family: calendarPanel.barFont
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: todayMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: calendarPanel.goToday()
                        }
                    }

                    // Clickable Month + Year title (toggles month/year picker)
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        radius: 10
                        color: monthBtnMa.containsMouse || calendarPanel.monthPickerOpen
                            ? calendarPanel.cSurfaceHover : "transparent"
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: (calendarPanel.monthPickerOpen
                                ? String(calendarPanel.viewYear)
                                : (calendarPanel.monthNames[calendarPanel.viewMonth] + " " + calendarPanel.viewYear))
                                + (calendarPanel.monthPickerOpen ? " ▴" : " ▾")
                            color: calendarPanel.cText
                            font.pixelSize: 13
                            font.family: calendarPanel.barFont
                            font.weight: Font.Bold
                        }

                        MouseArea {
                            id: monthBtnMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: calendarPanel.monthPickerOpen = !calendarPanel.monthPickerOpen
                        }
                    }

                    // Week number toggle
                    Rectangle {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        radius: 13
                        color: calendarPanel.showWeekNumbers
                            ? "#2affffff"
                            : (wkMa.containsMouse ? calendarPanel.cSurfaceHover : "transparent")
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: "W"
                            color: calendarPanel.showWeekNumbers ? calendarPanel.cAccent : calendarPanel.cMuted
                            font.pixelSize: 10
                            font.family: calendarPanel.barFont
                            font.weight: Font.Bold
                        }

                        MouseArea {
                            id: wkMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: calendarPanel.showWeekNumbers = !calendarPanel.showWeekNumbers
                        }
                    }

                    // Prev / Next arrows
                    Rectangle {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        radius: 13
                        color: prevMa.containsMouse ? calendarPanel.cSurfaceHover : "transparent"
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: "‹"
                            color: calendarPanel.cText
                            font.pixelSize: 19
                            font.family: calendarPanel.barFont
                        }

                        MouseArea {
                            id: prevMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: calendarPanel.prevMonth()
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        radius: 13
                        color: nextMa.containsMouse ? calendarPanel.cSurfaceHover : "transparent"
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: "›"
                            color: calendarPanel.cText
                            font.pixelSize: 19
                            font.family: calendarPanel.barFont
                        }

                        MouseArea {
                            id: nextMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: calendarPanel.nextMonth()
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    height: 1
                    color: calendarPanel.cDivider
                }

                // ── Month / Year quick picker view ────────────────────────
                GridLayout {
                    visible: calendarPanel.monthPickerOpen
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    columns: 3
                    rowSpacing: 10
                    columnSpacing: 10

                    Repeater {
                        model: 12
                        delegate: Rectangle {
                            id: moPickDelegate
                            required property int index
                            readonly property bool isCurr: moPickDelegate.index === calendarPanel.viewMonth
                            readonly property bool isThisMonth: moPickDelegate.index === calendarPanel.today.getMonth()
                                && calendarPanel.viewYear === calendarPanel.today.getFullYear()

                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 12
                            color: isCurr
                                ? calendarPanel.cAccent
                                : (moPickMa.containsMouse ? calendarPanel.cSurfaceHover : calendarPanel.cSurface)
                            border.width: isThisMonth && !isCurr ? 1.5 : 1
                            border.color: isThisMonth && !isCurr ? "#70ffffff" : "#18ffffff"

                            Text {
                                anchors.centerIn: parent
                                text: calendarPanel.shortMonthNames[moPickDelegate.index]
                                color: moPickDelegate.isCurr ? calendarPanel.cOnAccent : calendarPanel.cText
                                font.pixelSize: 13
                                font.family: calendarPanel.barFont
                                font.weight: moPickDelegate.isCurr || moPickDelegate.isThisMonth ? Font.Bold : Font.Medium
                            }

                            MouseArea {
                                id: moPickMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    calendarPanel.viewMonth = moPickDelegate.index;
                                    calendarPanel.monthPickerOpen = false;
                                }
                            }
                        }
                    }
                }

                // ── Standard Month Grid view (with wheel nav) ─────────────
                Item {
                    visible: !calendarPanel.monthPickerOpen
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    MouseArea {
                        id: wheelNavArea
                        anchors.fill: parent
                        acceptedButtons: Qt.NoButton
                        property real wheelAccum: 0
                        property bool wheelLocked: false

                        Timer {
                            id: wheelCooldown
                            interval: 220
                            repeat: false
                            onTriggered: {
                                wheelNavArea.wheelLocked = false;
                                wheelNavArea.wheelAccum = 0;
                            }
                        }

                        onWheel: (wheel) => {
                            wheel.accepted = true;
                            if (wheelLocked) return;
                            wheelAccum += wheel.angleDelta.y;
                            if (wheelAccum >= 120) {
                                calendarPanel.prevMonth();
                                wheelAccum = 0;
                                wheelLocked = true;
                                wheelCooldown.restart();
                            } else if (wheelAccum <= -120) {
                                calendarPanel.nextMonth();
                                wheelAccum = 0;
                                wheelLocked = true;
                                wheelCooldown.restart();
                            }
                        }
                    }

                    Column {
                        anchors.fill: parent
                        spacing: 4

                        // Day headers row
                        Row {
                            id: dayHeaderRow
                            width: parent.width
                            height: 22

                            Item {
                                visible: calendarPanel.showWeekNumbers
                                width: 28
                                height: 22

                                Text {
                                    anchors.centerIn: parent
                                    text: "#"
                                    color: calendarPanel.cMuted
                                    font.pixelSize: 10
                                    font.family: calendarPanel.barFont
                                    font.weight: Font.Bold
                                }
                            }

                            Repeater {
                                model: calendarPanel.dayHeaders
                                delegate: Item {
                                    required property int index
                                    required property string modelData
                                    width: (dayHeaderRow.width - (calendarPanel.showWeekNumbers ? 28 : 0)) / 7
                                    height: 22

                                    Text {
                                        anchors.centerIn: parent
                                        text: parent.modelData
                                        color: (parent.index === 0 || parent.index === 6)
                                            ? calendarPanel.cMuted : calendarPanel.cSubtext
                                        font.pixelSize: 10
                                        font.family: calendarPanel.barFont
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }

                        // Dynamic week rows (4, 5, or 6 — no wasted extra week!)
                        Repeater {
                            id: weekRowRepeater
                            model: calendarPanel.weekRowCount

                            delegate: Row {
                                id: weekRow
                                required property int index
                                readonly property int rowIdx: index
                                readonly property int firstDay: calendarPanel.firstWeekday(calendarPanel.viewYear, calendarPanel.viewMonth)
                                readonly property int numDays: calendarPanel.daysInMonth(calendarPanel.viewYear, calendarPanel.viewMonth)
                                readonly property var cellWidth: (dayHeaderRow.width - (calendarPanel.showWeekNumbers ? 28 : 0)) / 7

                                width: dayHeaderRow.width
                                height: calendarPanel.dayRowHeight

                                function cellDate(colIdx) {
                                    const flat = rowIdx * 7 + colIdx;
                                    if (flat < firstDay) {
                                        const prevYr = calendarPanel.prevMonthYear;
                                        const prevMo = calendarPanel.prevMonthMonth;
                                        const prevDays = calendarPanel.daysInMonth(prevYr, prevMo);
                                        return { yr: prevYr, mo: prevMo, d: prevDays - (firstDay - 1 - flat), type: "prev" };
                                    }
                                    if (flat < firstDay + numDays) {
                                        return { yr: calendarPanel.viewYear, mo: calendarPanel.viewMonth, d: flat - firstDay + 1, type: "curr" };
                                    }
                                    const nxtYr = calendarPanel.viewMonth === 11 ? calendarPanel.viewYear + 1 : calendarPanel.viewYear;
                                    const nxtMo = calendarPanel.viewMonth === 11 ? 0 : calendarPanel.viewMonth + 1;
                                    return { yr: nxtYr, mo: nxtMo, d: flat - (firstDay + numDays) + 1, type: "next" };
                                }

                                // ISO week number column
                                Item {
                                    visible: calendarPanel.showWeekNumbers
                                    width: 28
                                    height: weekRow.height

                                    Text {
                                        anchors.centerIn: parent
                                        text: {
                                            const info = weekRow.cellDate(3); // Thursday defines ISO week
                                            return String(calendarPanel.isoWeekNumber(info.yr, info.mo, info.d)).padStart(2, "0");
                                        }
                                        color: calendarPanel.cMuted
                                        font.pixelSize: 9
                                        font.family: calendarPanel.barFont
                                        opacity: 0.75
                                    }
                                }

                                Repeater {
                                    model: 7
                                    delegate: Item {
                                        id: dayCell
                                        required property int index
                                        readonly property var info: weekRow.cellDate(index)
                                        readonly property bool isCurr: info.type === "curr"
                                        readonly property bool isToday: calendarPanel.isTodayCell(info.yr, info.mo, info.d)
                                        readonly property bool isSelected: calendarPanel.isSelectedCell(info.yr, info.mo, info.d)
                                        readonly property var cellEvents: calendarPanel.eventsForDate(info.yr, info.mo, info.d)

                                        width: weekRow.cellWidth
                                        height: weekRow.height

                                        Rectangle {
                                            id: cellBg
                                            anchors.fill: parent
                                            anchors.margins: 2
                                            radius: 10
                                            color: {
                                                if (dayCell.isToday) return calendarPanel.cAccent;
                                                if (dayCell.isSelected) return "#2effffff";
                                                if (dayMa.containsMouse) return "#18ffffff";
                                                return "transparent";
                                            }
                                            border.width: dayCell.isSelected && !dayCell.isToday ? 1.5 : 0
                                            border.color: "#78ffffff"
                                            Behavior on color { ColorAnimation { duration: 100 } }

                                            Text {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                anchors.top: parent.top
                                                anchors.topMargin: dayCell.cellEvents.length > 0 ? 5 : 13
                                                text: dayCell.info.d
                                                color: {
                                                    if (dayCell.isToday) return calendarPanel.cOnAccent;
                                                    if (!dayCell.isCurr) return "#4dffffff";
                                                    if (dayCell.index === 0 || dayCell.index === 6) return calendarPanel.cSubtext;
                                                    return calendarPanel.cText;
                                                }
                                                font.pixelSize: 12
                                                font.family: calendarPanel.barFont
                                                font.weight: dayCell.isToday || dayCell.isSelected ? Font.Bold : Font.Normal
                                            }

                                            // Inline event/holiday name pill (like mobile/desktop calendar apps)
                                            Rectangle {
                                                visible: dayCell.cellEvents.length > 0
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.bottom: parent.bottom
                                                anchors.leftMargin: 3
                                                anchors.rightMargin: 3
                                                anchors.bottomMargin: 4
                                                height: 15
                                                radius: 4
                                                color: {
                                                    if (dayCell.cellEvents.length === 0) return "transparent";
                                                    if (dayCell.isToday) return "#2210121a";
                                                    const c = Qt.color(dayCell.cellEvents[0].color || "#89b4fa");
                                                    return Qt.rgba(c.r, c.g, c.b, 0.22);
                                                }

                                                Text {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 3
                                                    anchors.rightMargin: 3
                                                    verticalAlignment: Text.AlignVCenter
                                                    horizontalAlignment: Text.AlignHCenter
                                                    elide: Text.ElideRight
                                                    text: {
                                                        if (dayCell.cellEvents.length === 0) return "";
                                                        const first = String(dayCell.cellEvents[0].title || "");
                                                        const extra = dayCell.cellEvents.length > 1
                                                            ? (" +" + (dayCell.cellEvents.length - 1))
                                                            : "";
                                                        return first + extra;
                                                    }
                                                    color: dayCell.cellEvents.length === 0
                                                        ? "transparent"
                                                        : (dayCell.isToday
                                                            ? calendarPanel.cOnAccent
                                                            : (dayCell.cellEvents[0].color || "#89b4fa"))
                                                    font.pixelSize: 8
                                                    font.family: calendarPanel.barFont
                                                    font.weight: Font.DemiBold
                                                }
                                            }
                                        }

                                        MouseArea {
                                            id: dayMa
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                calendarPanel.selectDate(dayCell.info.yr, dayCell.info.mo, dayCell.info.d);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // Bottom mini status bar (live clock + Day-of-Year)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    radius: 10
                    color: calendarPanel.cSurface

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10

                        Text {
                            text: "󰥔 " + calendarPanel.liveTimeText
                            color: calendarPanel.cText
                            font.pixelSize: 11
                            font.family: calendarPanel.barFont
                            font.weight: Font.DemiBold
                        }

                        Item { Layout.fillWidth: true }

                        Text {
                            text: "Day " + calendarPanel.dayOfYear(calendarPanel.selectedYear, calendarPanel.selectedMonth, calendarPanel.selectedDay)
                                + "/" + calendarPanel.daysInYear(calendarPanel.selectedYear)
                            color: calendarPanel.cMuted
                            font.pixelSize: 10
                            font.family: calendarPanel.barFont
                        }

                        // Compact Search & Add buttons shown when the right agenda pane is collapsed
                        Rectangle {
                            visible: !calendarPanel.showRightPane
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            radius: 6
                            color: miniSearchMa.containsMouse ? calendarPanel.cSurfaceHover : "transparent"

                            Text {
                                anchors.centerIn: parent
                                text: "󰍉"
                                color: calendarPanel.cSubtext
                                font.pixelSize: 11
                                font.family: calendarPanel.barFont
                            }

                            MouseArea {
                                id: miniSearchMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    calendarPanel.searchOpen = true;
                                    calendarPanel.composerOpen = false;
                                    searchInput.forceActiveFocus();
                                }
                            }
                        }

                        Rectangle {
                            visible: !calendarPanel.showRightPane
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            radius: 6
                            color: miniAddMa.containsMouse ? calendarPanel.cSurfaceHover : calendarPanel.cAccent

                            Text {
                                anchors.centerIn: parent
                                text: "+"
                                color: miniAddMa.containsMouse ? calendarPanel.cAccent : calendarPanel.cOnAccent
                                font.pixelSize: 13
                                font.family: calendarPanel.barFont
                                font.weight: Font.Bold
                            }

                            MouseArea {
                                id: miniAddMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    calendarPanel.searchOpen = false;
                                    calendarPanel.openNewComposer();
                                }
                            }
                        }
                    }
                }
            }

            // Vertical divider
            Rectangle {
                visible: calendarPanel.showRightPane
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                color: calendarPanel.cDivider
            }

            // ══════════════════════════════════════════════════════════════
            // RIGHT PANE: Agenda, Search, & Inline Event Composer
            // ══════════════════════════════════════════════════════════════
            ColumnLayout {
                visible: calendarPanel.showRightPane
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 8

                // Selected Date Header + Search / Add buttons
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Column {
                        Layout.fillWidth: true
                        spacing: 1

                        Text {
                            text: {
                                const d = new Date(calendarPanel.selectedYear, calendarPanel.selectedMonth, calendarPanel.selectedDay, 12, 0, 0);
                                return calendarPanel.dayNames[d.getDay()] + ", "
                                    + calendarPanel.shortMonthNames[calendarPanel.selectedMonth] + " "
                                    + calendarPanel.selectedDay;
                            }
                            color: calendarPanel.cAccent
                            font.pixelSize: 14
                            font.family: calendarPanel.barFont
                            font.weight: Font.Bold
                        }

                        Text {
                            text: calendarPanel.relativeDateLabel(calendarPanel.selectedYear, calendarPanel.selectedMonth, calendarPanel.selectedDay)
                                + "  ·  " + calendarPanel.selectedDayEvents.length
                                + (calendarPanel.selectedDayEvents.length === 1 ? " event" : " events")
                            color: calendarPanel.cMuted
                            font.pixelSize: 10
                            font.family: calendarPanel.barFont
                        }
                    }

                    // Search button
                    Rectangle {
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        radius: 10
                        color: calendarPanel.searchOpen
                            ? calendarPanel.cAccent
                            : (searchBtnMa.containsMouse ? calendarPanel.cSurfaceHover : calendarPanel.cSurface)
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: "󰍉"
                            color: calendarPanel.searchOpen ? calendarPanel.cOnAccent : calendarPanel.cText
                            font.pixelSize: 13
                            font.family: calendarPanel.barFont
                        }

                        MouseArea {
                            id: searchBtnMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                calendarPanel.searchOpen = !calendarPanel.searchOpen;
                                if (calendarPanel.searchOpen) {
                                    calendarPanel.composerOpen = false;
                                    searchInput.forceActiveFocus();
                                } else {
                                    calendarPanel.searchQuery = "";
                                }
                            }
                        }
                    }

                    // Add event button
                    Rectangle {
                        Layout.preferredWidth: 28
                        Layout.preferredHeight: 28
                        radius: 10
                        color: calendarPanel.composerOpen
                            ? calendarPanel.cSurfaceHover
                            : calendarPanel.cAccent
                        Behavior on color { ColorAnimation { duration: 100 } }

                        Text {
                            anchors.centerIn: parent
                            text: calendarPanel.composerOpen ? "×" : "+"
                            color: calendarPanel.composerOpen ? calendarPanel.cText : calendarPanel.cOnAccent
                            font.pixelSize: 16
                            font.family: calendarPanel.barFont
                            font.weight: Font.Bold
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (calendarPanel.composerOpen) {
                                    calendarPanel.closeComposer();
                                } else {
                                    calendarPanel.searchOpen = false;
                                    calendarPanel.openNewComposer();
                                }
                            }
                        }
                    }
                }

                // ── Search input bar ──────────────────────────────────────
                Rectangle {
                    visible: calendarPanel.searchOpen
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    radius: 10
                    color: calendarPanel.cSurface
                    border.width: 1
                    border.color: searchInput.activeFocus ? "#60ffffff" : "#22ffffff"

                    TextInput {
                        id: searchInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        color: calendarPanel.cText
                        font.pixelSize: 12
                        font.family: calendarPanel.barFont
                        clip: true
                        onTextChanged: calendarPanel.searchQuery = text
                        Keys.onEscapePressed: {
                            calendarPanel.searchOpen = false;
                            calendarPanel.searchQuery = "";
                            text = "";
                        }

                        Text {
                            visible: !searchInput.text
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Search events..."
                            color: calendarPanel.cMuted
                            font.pixelSize: 11
                            font.family: calendarPanel.barFont
                        }
                    }
                }

                // ── Inline Event Composer ─────────────────────────────────
                Rectangle {
                    visible: calendarPanel.composerOpen
                    Layout.fillWidth: true
                    Layout.preferredHeight: composerCol.implicitHeight + 18
                    radius: 12
                    color: calendarPanel.cSurface
                    border.width: 1
                    border.color: "#2affffff"

                    Column {
                        id: composerCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 9
                        spacing: 7

                        // Title
                        Rectangle {
                            width: parent.width
                            height: 28
                            radius: 8
                            color: "#18000000"
                            border.width: 1
                            border.color: titleInput.activeFocus ? "#60ffffff" : "#1effffff"

                            TextInput {
                                id: titleInput
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                verticalAlignment: TextInput.AlignVCenter
                                color: calendarPanel.cText
                                font.pixelSize: 12
                                font.family: calendarPanel.barFont
                                clip: true
                                Keys.onReturnPressed: calendarPanel.saveComposer()
                                Keys.onEnterPressed: calendarPanel.saveComposer()
                                Keys.onEscapePressed: calendarPanel.closeComposer()

                                Text {
                                    visible: !titleInput.text
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "Event or reminder title..."
                                    color: calendarPanel.cMuted
                                    font.pixelSize: 11
                                    font.family: calendarPanel.barFont
                                }
                            }
                        }

                        // Time + All-day toggle
                        Row {
                            width: parent.width
                            spacing: 6

                            Rectangle {
                                width: allDayTxt.implicitWidth + 14
                                height: 24
                                radius: 8
                                color: calendarPanel.isAllDay ? calendarPanel.cAccent : "#18000000"
                                border.width: 1
                                border.color: "#22ffffff"

                                Text {
                                    id: allDayTxt
                                    anchors.centerIn: parent
                                    text: "All day"
                                    color: calendarPanel.isAllDay ? calendarPanel.cOnAccent : calendarPanel.cSubtext
                                    font.pixelSize: 10
                                    font.family: calendarPanel.barFont
                                    font.weight: Font.DemiBold
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        calendarPanel.isAllDay = !calendarPanel.isAllDay;
                                        if (!calendarPanel.isAllDay) timeInput.forceActiveFocus();
                                    }
                                }
                            }

                            Rectangle {
                                visible: !calendarPanel.isAllDay
                                width: parent.width - allDayTxt.implicitWidth - 20
                                height: 24
                                radius: 8
                                color: "#18000000"
                                border.width: 1
                                border.color: timeInput.activeFocus ? "#60ffffff" : "#1effffff"

                                TextInput {
                                    id: timeInput
                                    anchors.fill: parent
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    verticalAlignment: TextInput.AlignVCenter
                                    color: calendarPanel.cText
                                    font.pixelSize: 11
                                    font.family: calendarPanel.barFont
                                    Keys.onReturnPressed: calendarPanel.saveComposer()
                                    Keys.onEnterPressed: calendarPanel.saveComposer()
                                    Keys.onEscapePressed: calendarPanel.closeComposer()

                                    Text {
                                        visible: !timeInput.text
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "HH:MM (24h)"
                                        color: calendarPanel.cMuted
                                        font.pixelSize: 10
                                        font.family: calendarPanel.barFont
                                    }
                                }
                            }
                        }

                        // Category dots + Recurrence cycle chip
                        Row {
                            width: parent.width
                            spacing: 6

                            Repeater {
                                model: calendarPanel.categoryColors.length
                                delegate: Rectangle {
                                    required property int index
                                    width: 18
                                    height: 18
                                    radius: 9
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: calendarPanel.categoryColors[index]
                                    border.width: calendarPanel.selectedCatIdx === index ? 2 : 0
                                    border.color: "#ffffff"
                                    scale: calendarPanel.selectedCatIdx === index ? 1.15 : 0.92
                                    opacity: calendarPanel.selectedCatIdx === index ? 1.0 : 0.65

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: calendarPanel.selectedCatIdx = parent.index
                                    }
                                }
                            }

                            Item { width: 6; height: 1 }

                            Rectangle {
                                width: recTxt.implicitWidth + 14
                                height: 22
                                radius: 8
                                color: "#18000000"
                                border.width: 1
                                border.color: "#22ffffff"

                                Text {
                                    id: recTxt
                                    anchors.centerIn: parent
                                    text: "↻ " + calendarPanel.recurrenceLabels[calendarPanel.selectedRecIdx]
                                    color: calendarPanel.cSubtext
                                    font.pixelSize: 10
                                    font.family: calendarPanel.barFont
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        calendarPanel.selectedRecIdx = (calendarPanel.selectedRecIdx + 1) % calendarPanel.recurrenceOptions.length;
                                    }
                                }
                            }
                        }

                        // Optional notes
                        Rectangle {
                            width: parent.width
                            height: 26
                            radius: 8
                            color: "#18000000"
                            border.width: 1
                            border.color: notesInput.activeFocus ? "#60ffffff" : "#1effffff"

                            TextInput {
                                id: notesInput
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                verticalAlignment: TextInput.AlignVCenter
                                color: calendarPanel.cSubtext
                                font.pixelSize: 11
                                font.family: calendarPanel.barFont
                                clip: true
                                Keys.onReturnPressed: calendarPanel.saveComposer()
                                Keys.onEnterPressed: calendarPanel.saveComposer()
                                Keys.onEscapePressed: calendarPanel.closeComposer()

                                Text {
                                    visible: !notesInput.text
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "Notes (optional)..."
                                    color: calendarPanel.cMuted
                                    font.pixelSize: 10
                                    font.family: calendarPanel.barFont
                                }
                            }
                        }

                        // Save / Cancel actions
                        Row {
                            anchors.right: parent.right
                            spacing: 6

                            Rectangle {
                                width: 56
                                height: 24
                                radius: 8
                                color: cancelMa.containsMouse ? calendarPanel.cSurfaceHover : "transparent"
                                border.width: 1
                                border.color: "#24ffffff"

                                Text {
                                    anchors.centerIn: parent
                                    text: "Cancel"
                                    color: calendarPanel.cSubtext
                                    font.pixelSize: 10
                                    font.family: calendarPanel.barFont
                                }

                                MouseArea {
                                    id: cancelMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: calendarPanel.closeComposer()
                                }
                            }

                            Rectangle {
                                width: 56
                                height: 24
                                radius: 8
                                color: calendarPanel.cAccent

                                Text {
                                    anchors.centerIn: parent
                                    text: calendarPanel.editingEventId !== "" ? "Update" : "Save"
                                    color: calendarPanel.cOnAccent
                                    font.pixelSize: 10
                                    font.family: calendarPanel.barFont
                                    font.weight: Font.Bold
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: calendarPanel.saveComposer()
                                }
                            }
                        }
                    }
                }

                // ── Agenda / Search Results List ──────────────────────────
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: 12
                    color: "transparent"
                    clip: true

                    readonly property var shownList: calendarPanel.searchOpen
                        ? calendarPanel.searchResults
                        : calendarPanel.selectedDayEvents

                    ListView {
                        id: agendaList
                        anchors.fill: parent
                        clip: true
                        spacing: 6
                        model: parent.shownList

                        delegate: Rectangle {
                            id: evDelegate
                            required property var modelData
                            readonly property bool isDone: !!modelData.done
                            readonly property bool isHoliday: !!modelData.isHoliday
                            readonly property string rec: String(modelData.recurrence || "none")

                            width: agendaList.width
                            height: evInner.implicitHeight + 14
                            radius: 10
                            color: evMa.containsMouse && !evDelegate.isHoliday ? calendarPanel.cSurfaceHover : calendarPanel.cSurface
                            border.width: 1
                            border.color: evDelegate.isHoliday ? "#33f9e2af" : "#16ffffff"
                            Behavior on color { ColorAnimation { duration: 100 } }

                            MouseArea {
                                id: evMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: (calendarPanel.searchOpen || !evDelegate.isHoliday) ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    if (calendarPanel.searchOpen) {
                                        const parsed = calendarPanel.parseDateKey(evDelegate.modelData.date);
                                        if (parsed) {
                                            calendarPanel.selectDate(parsed.getFullYear(), parsed.getMonth(), parsed.getDate());
                                            calendarPanel.searchOpen = false;
                                            calendarPanel.searchQuery = "";
                                            searchInput.text = "";
                                        }
                                    } else if (!evDelegate.isHoliday) {
                                        calendarPanel.openEditComposer(evDelegate.modelData);
                                    }
                                }
                            }

                            // Category color bar
                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.margins: 5
                                width: 3
                                radius: 2
                                color: evDelegate.modelData.color || "#89b4fa"
                                opacity: evDelegate.isDone ? 0.35 : 0.95
                            }

                            RowLayout {
                                id: evInner
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 14
                                anchors.rightMargin: 8
                                spacing: 8

                                // Done checkbox (hidden for built-in holidays)
                                Rectangle {
                                    visible: !evDelegate.isHoliday
                                    Layout.preferredWidth: 16
                                    Layout.preferredHeight: 16
                                    radius: 5
                                    color: evDelegate.isDone ? (evDelegate.modelData.color || calendarPanel.cAccent) : "transparent"
                                    border.width: 1.5
                                    border.color: evDelegate.isDone ? "transparent" : "#55ffffff"

                                    Text {
                                        visible: evDelegate.isDone
                                        anchors.centerIn: parent
                                        text: "✓"
                                        color: calendarPanel.cOnAccent
                                        font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        anchors.margins: -3
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: calendarPanel.toggleEventDone(evDelegate.modelData.id)
                                    }
                                }

                                Column {
                                    Layout.fillWidth: true
                                    spacing: 1

                                    Text {
                                        width: parent.width
                                        elide: Text.ElideRight
                                        text: String(evDelegate.modelData.title || "")
                                        color: evDelegate.isDone ? calendarPanel.cMuted : calendarPanel.cText
                                        font.strikeout: evDelegate.isDone
                                        font.pixelSize: 12
                                        font.family: calendarPanel.barFont
                                        font.weight: Font.DemiBold
                                    }

                                    Text {
                                        width: parent.width
                                        elide: Text.ElideRight
                                        text: {
                                            const parts = [];
                                            if (calendarPanel.searchOpen && evDelegate.modelData.date) {
                                                parts.push(evDelegate.modelData.date);
                                            }
                                            parts.push(evDelegate.modelData.allDay ? "All day" : (evDelegate.modelData.time || "All day"));
                                            if (evDelegate.rec !== "none") {
                                                parts.push("↻ " + evDelegate.rec);
                                            }
                                            if (evDelegate.modelData.notes) {
                                                parts.push(evDelegate.modelData.notes);
                                            }
                                            return parts.join(" · ");
                                        }
                                        color: calendarPanel.cMuted
                                        font.pixelSize: 10
                                        font.family: calendarPanel.barFont
                                    }
                                }

                                // Delete button (hidden for built-in holidays)
                                Rectangle {
                                    visible: !evDelegate.isHoliday
                                    Layout.preferredWidth: 20
                                    Layout.preferredHeight: 20
                                    radius: 6
                                    color: delMa.containsMouse ? "#40f38ba8" : "transparent"

                                    Text {
                                        anchors.centerIn: parent
                                        text: "×"
                                        color: delMa.containsMouse ? "#f38ba8" : calendarPanel.cMuted
                                        font.pixelSize: 14
                                        font.family: calendarPanel.barFont
                                    }

                                    MouseArea {
                                        id: delMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: calendarPanel.deleteEvent(evDelegate.modelData.id)
                                    }
                                }
                            }
                        }
                    }

                    // Empty state (only shown while actively searching)
                    Column {
                        visible: calendarPanel.searchOpen && agendaList.count === 0 && !calendarPanel.composerOpen
                        anchors.centerIn: parent
                        spacing: 6

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "󰍉"
                            color: calendarPanel.cMuted
                            font.pixelSize: 22
                            font.family: calendarPanel.barFont
                            opacity: 0.65
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: calendarPanel.searchQuery.trim() ? "No matching events" : "Type to search events"
                            color: calendarPanel.cMuted
                            font.pixelSize: 11
                            font.family: calendarPanel.barFont
                        }
                    }
                }
            }
        }
    }
}
