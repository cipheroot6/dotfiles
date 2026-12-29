pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import "../core"

PanelWindow {
    id: root

    property bool popupVisible: false

    function toggle() {
        popupVisible = !popupVisible;
        if (popupVisible) {
            addingCategory = false;
            addingTask = false;
            editingIndex = -1;
            todoStore.reload();
        }
    }

    visible: root.popupVisible || todoMetaball.isVisible
    anchors { top: true; left: true; right: true; bottom: true }
    exclusiveZone: -1
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: popupVisible
        ? WlrKeyboardFocus.OnDemand
        : WlrKeyboardFocus.None

    color: "transparent"

    // Monochrome frosted-glass palette matching current rice
    readonly property color clrBg:       "#c810121a"
    readonly property color clrRowBg:    "#12ffffff"
    readonly property color clrRowHover: "#1cffffff"
    readonly property color clrSurface:  "#18ffffff"
    readonly property color clrBorder:   "#24e6eaf2"
    readonly property color clrText:     "#e6eaf2"
    readonly property color clrMuted:    "#9ca3b8"
    readonly property color clrAccent:   "#ffffff"
    readonly property color clrOnAccent: "#10121a"
    readonly property color clrDanger:   "#f38ba8"
    readonly property string fontFamily: "JetBrainsMono Nerd Font Propo"
    readonly property string todoPath:   Quickshell.env("HOME") + "/.local/share/todo.md"

    // ── State ─────────────────────────────────────────────────────────────────
    property var categories: [{ name: "General", items: [] }]
    property int currentCatIdx: 0
    property bool addingCategory: false
    property bool addingTask: false
    property int editingIndex: -1

    readonly property string currentCatName: (categories.length > 0 && currentCatIdx >= 0 && currentCatIdx < categories.length)
        ? categories[currentCatIdx].name : "General"

    ListModel { id: itemModel }

    // ── File I/O (preserves existing ~/.local/share/todo.md format) ───────────
    Process { id: fileEnsure }
    Process { id: rewriteWriter }

    Process {
        id: fileReader
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: todoStore.parseMarkdown(text)
        }
    }

    Component.onCompleted: {
        fileEnsure.exec(["sh", "-c", 'mkdir -p "$(dirname "$0")" && touch "$0"', root.todoPath]);
    }

    QtObject {
        id: todoStore

        function reload() {
            fileReader.exec(["cat", root.todoPath]);
        }

        function parseMarkdown(raw) {
            const lines = String(raw || "").split(/\r?\n/);
            const cats = [];
            let cur = null;

            for (let i = 0; i < lines.length; i++) {
                const line = lines[i];
                const hm = line.match(/^#\s+(.+)$/);
                if (hm) {
                    cur = { name: hm[1].trim(), items: [] };
                    cats.push(cur);
                    continue;
                }
                const tm = line.match(/^-\s\[(.)\]\s(.+)$/);
                if (tm) {
                    if (!cur) {
                        cur = { name: "General", items: [] };
                        cats.push(cur);
                    }
                    cur.items.push({
                        itemText: tm[2].trim(),
                        done: tm[1].toLowerCase() === "x"
                    });
                }
            }

            if (cats.length === 0) {
                cats.push({ name: "General", items: [] });
            }

            root.categories = cats;
            if (root.currentCatIdx >= cats.length) root.currentCatIdx = 0;
            syncModel();
        }

        function syncModel() {
            itemModel.clear();
            const cat = root.categories[root.currentCatIdx];
            if (!cat) return;
            for (let i = 0; i < cat.items.length; i++) {
                itemModel.append({
                    itemText: cat.items[i].itemText,
                    done: !!cat.items[i].done
                });
            }
        }

        function commitCurrentModel() {
            const next = root.categories.slice();
            const items = [];
            for (let i = 0; i < itemModel.count; i++) {
                const row = itemModel.get(i);
                items.push({ itemText: row.itemText, done: !!row.done });
            }
            next[root.currentCatIdx] = { name: next[root.currentCatIdx].name, items: items };
            root.categories = next;
            saveAll();
        }

        function saveAll() {
            let lines = [];
            for (let c = 0; c < root.categories.length; c++) {
                const cat = root.categories[c];
                lines.push("# " + cat.name);
                for (let i = 0; i < cat.items.length; i++) {
                    const mark = cat.items[i].done ? "x" : " ";
                    lines.push("- [" + mark + "] " + cat.items[i].itemText);
                }
                if (c < root.categories.length - 1) lines.push("");
            }
            const content = lines.join("\n") + (lines.length > 0 ? "\n" : "");
            rewriteWriter.exec(["sh", "-c", 'printf "%s" "$1" > "$0"', root.todoPath, content]);
        }

        function selectCategory(idx) {
            if (idx < 0 || idx >= root.categories.length) return;
            root.editingIndex = -1;
            root.addingTask = false;
            root.currentCatIdx = idx;
            syncModel();
        }

        function addCategory(name) {
            const n = String(name || "").trim();
            if (!n) return;
            const next = root.categories.slice();
            next.push({ name: n, items: [] });
            root.categories = next;
            root.currentCatIdx = next.length - 1;
            root.addingCategory = false;
            syncModel();
            saveAll();
        }

        function deleteCurrentCategory() {
            if (root.categories.length <= 1) {
                // Keep at least one tab, just clear its items
                itemModel.clear();
                commitCurrentModel();
                return;
            }
            const next = root.categories.slice();
            next.splice(root.currentCatIdx, 1);
            root.categories = next;
            root.currentCatIdx = Math.max(0, Math.min(root.currentCatIdx, next.length - 1));
            root.editingIndex = -1;
            syncModel();
            saveAll();
        }

        function addTask(text) {
            const t = String(text || "").trim();
            if (!t) return;
            itemModel.append({ itemText: t, done: false });
            commitCurrentModel();
            scrollTimer.start();
        }

        function toggleDone(index) {
            if (index < 0 || index >= itemModel.count) return;
            itemModel.setProperty(index, "done", !itemModel.get(index).done);
            commitCurrentModel();
        }

        function editTask(index, newText) {
            const t = String(newText || "").trim();
            if (index >= 0 && index < itemModel.count && t) {
                itemModel.setProperty(index, "itemText", t);
                commitCurrentModel();
            }
            root.editingIndex = -1;
        }

        function removeTask(index) {
            if (index < 0 || index >= itemModel.count) return;
            itemModel.remove(index);
            root.editingIndex = -1;
            commitCurrentModel();
        }

        function moveTask(from, to) {
            if (from === to || from < 0 || to < 0) return;
            itemModel.move(from, to, 1);
            commitCurrentModel();
        }
    }

    // Dismiss on outside click
    MouseArea {
        anchors.fill: parent
        enabled: root.popupVisible
        onPressed: root.popupVisible = false
        z: -1
    }

    Timer {
        id: scrollTimer
        interval: 60; repeat: false
        onTriggered: listView.positionViewAtEnd()
    }

    // Unified frame sync — quickbar's frameBgWin renders the glass surface
    MetaballBridge {
        id: todoMetaball
        anchors.fill: parent
        edge: 0
        renderShader: false
        gap: 40
        open: root.popupVisible
        targetWidth: cardWrapper.width
        targetHeight: cardWrapper.height
        targetCenter: root.width * 0.5
        anchorPos: root.width * 0.5
        anchorHalfWidth: 52
        cardRadius: 20
        fillColor: root.clrBg
        borderColor: root.clrBorder
        accentColor: root.clrAccent
        z: 0
        onOpenChanged: todoFrameSyncTimer.restart()
        onTargetWidthChanged: if (open) todoFrameSyncTimer.restart()
        onTargetHeightChanged: if (open) todoFrameSyncTimer.restart()
        onTargetCenterChanged: if (open) todoFrameSyncTimer.restart()
        Component.onCompleted: todoFrameSyncTimer.restart()
    }

    Timer {
        id: todoFrameSyncTimer
        interval: 16
        repeat: false
        onTriggered: {
            const payload = JSON.stringify({
                open: todoMetaball.open,
                w: Math.round(todoMetaball.targetWidth),
                h: Math.round(todoMetaball.targetHeight),
                cx: Math.round(todoMetaball.targetCenter),
                topOffset: 40
            });
            todoFrameSaveProc.command = [
                "sh", "-c",
                "mkdir -p \"$HOME/.local/state/quickshell\" && printf '%s' \"$1\" > \"$HOME/.local/state/quickshell/todo-frame.json.tmp\" && mv -f \"$HOME/.local/state/quickshell/todo-frame.json.tmp\" \"$HOME/.local/state/quickshell/todo-frame.json\"",
                "sh", payload
            ];
            todoFrameSaveProc.running = false;
            todoFrameSaveProc.running = true;
        }
    }

    Process {
        id: todoFrameSaveProc
    }

    // ── Main Card ─────────────────────────────────────────────────────────────
    Item {
        id: cardWrapper
        z: 1
        anchors.top: parent.top
        anchors.topMargin: 40 + todoMetaball.contentOffsetY
        anchors.horizontalCenter: parent.horizontalCenter
        width: 620
        height: Math.min(cardContent.implicitHeight + 32, root.screen.height * 0.65)

        opacity: todoMetaball.contentOpacity
        scale:   todoMetaball.contentScale
        transformOrigin: Item.Top
        visible: todoMetaball.isVisible || root.popupVisible

        // Absorb inside clicks
        MouseArea {
            anchors.fill: parent
            enabled: root.popupVisible
            onPressed: (mouse) => { mouse.accepted = true; }
        }

        ColumnLayout {
            id: cardContent
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                margins: 16
            }
            spacing: 12

            // ── TOP BAR: Category pill tabs + add/delete category buttons ────
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Flickable {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    contentWidth: tabsRow.implicitWidth
                    contentHeight: 30
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Row {
                        id: tabsRow
                        spacing: 8
                        anchors.verticalCenter: parent.verticalCenter

                        Repeater {
                            model: root.categories
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                readonly property bool isActive: root.currentCatIdx === index

                                height: 28
                                width: tabLbl.implicitWidth + 24
                                radius: 14
                                color: isActive ? root.clrAccent : (tabMa.containsMouse ? root.clrRowHover : "transparent")
                                border.width: 1
                                border.color: isActive ? root.clrAccent : root.clrBorder
                                Behavior on color { ColorAnimation { duration: 130 } }

                                Text {
                                    id: tabLbl
                                    anchors.centerIn: parent
                                    text: modelData.name
                                    color: parent.isActive ? root.clrOnAccent : root.clrText
                                    font.family: root.fontFamily
                                    font.pixelSize: 11
                                    font.bold: parent.isActive
                                }

                                MouseArea {
                                    id: tabMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: todoStore.selectCategory(index)
                                }
                            }
                        }
                    }
                }

                // Add category button (+)
                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: 14
                    color: root.addingCategory ? root.clrAccent : (addCatMa.containsMouse ? root.clrRowHover : "transparent")
                    border.width: 1
                    border.color: root.addingCategory ? root.clrAccent : root.clrBorder
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        anchors.centerIn: parent
                        text: "+"
                        color: root.addingCategory ? root.clrOnAccent : root.clrText
                        font.family: root.fontFamily
                        font.pixelSize: 15
                        font.bold: true
                    }

                    MouseArea {
                        id: addCatMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.addingCategory = !root.addingCategory;
                            if (root.addingCategory) {
                                newCatInput.text = "";
                                newCatInput.forceActiveFocus();
                            }
                        }
                    }
                }

                // Delete category button (trash)
                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: 14
                    color: delCatMa.containsMouse ? "#28f38ba8" : "transparent"
                    border.width: 1
                    border.color: delCatMa.containsMouse ? root.clrDanger : root.clrBorder
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        anchors.centerIn: parent
                        text: "󰆴"
                        color: delCatMa.containsMouse ? root.clrDanger : root.clrText
                        font.family: root.fontFamily
                        font.pixelSize: 13
                    }

                    MouseArea {
                        id: delCatMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: todoStore.deleteCurrentCategory()
                    }
                }
            }

            // Inline new-category input (shown when clicking top +)
            Rectangle {
                visible: root.addingCategory
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                radius: 10
                color: root.clrSurface
                border.width: 1
                border.color: newCatInput.activeFocus ? "#66ffffff" : root.clrBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 8
                    spacing: 8

                    TextInput {
                        id: newCatInput
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: root.clrText
                        font.family: root.fontFamily
                        font.pixelSize: 12
                        clip: true

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "New category name..."
                            color: root.clrMuted
                            font.family: root.fontFamily
                            font.pixelSize: 12
                            visible: !newCatInput.activeFocus && newCatInput.text.length === 0
                        }

                        Keys.onReturnPressed: todoStore.addCategory(text)
                        Keys.onEscapePressed: root.addingCategory = false
                    }

                    Rectangle {
                        width: 48; height: 22; radius: 6
                        color: root.clrAccent
                        Text { anchors.centerIn: parent; text: "Add"; color: root.clrOnAccent; font.family: root.fontFamily; font.pixelSize: 10; font.bold: true }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: todoStore.addCategory(newCatInput.text) }
                    }
                }
            }

            // ── CATEGORY TITLE HEADER + inline + task button ─────────────────
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: root.currentCatName
                    color: root.clrAccent
                    font.family: root.fontFamily
                    font.pixelSize: 14
                    font.bold: true
                }

                Rectangle {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    radius: 6
                    color: root.addingTask ? root.clrAccent : (addTaskBtnMa.containsMouse ? root.clrRowHover : root.clrSurface)
                    border.width: 1
                    border.color: root.addingTask ? root.clrAccent : root.clrBorder
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        anchors.centerIn: parent
                        text: "+"
                        color: root.addingTask ? root.clrOnAccent : root.clrText
                        font.family: root.fontFamily
                        font.pixelSize: 14
                        font.bold: true
                    }

                    MouseArea {
                        id: addTaskBtnMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.addingTask = !root.addingTask;
                            if (root.addingTask) {
                                addInput.text = "";
                                addInput.forceActiveFocus();
                            }
                        }
                    }
                }
            }

            // Inline add-task input
            Rectangle {
                visible: root.addingTask
                Layout.fillWidth: true
                Layout.preferredHeight: 36
                radius: 8
                color: root.clrSurface
                border.width: 1
                border.color: addInput.activeFocus ? "#66ffffff" : root.clrBorder

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 8
                    spacing: 8

                    TextInput {
                        id: addInput
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        verticalAlignment: TextInput.AlignVCenter
                        color: root.clrText
                        font.family: root.fontFamily
                        font.pixelSize: 12
                        clip: true

                        Text {
                            anchors.fill: parent
                            verticalAlignment: Text.AlignVCenter
                            text: "Add a todo..."
                            color: root.clrMuted
                            font.family: root.fontFamily
                            font.pixelSize: 12
                            visible: !addInput.activeFocus && addInput.text.length === 0
                        }

                        Keys.onReturnPressed: {
                            todoStore.addTask(text);
                            text = "";
                        }
                        Keys.onEscapePressed: {
                            text = "";
                            root.addingTask = false;
                        }
                    }

                    Rectangle {
                        width: 48; height: 22; radius: 6
                        color: root.clrAccent
                        Text { anchors.centerIn: parent; text: "Add"; color: root.clrOnAccent; font.family: root.fontFamily; font.pixelSize: 10; font.bold: true }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                todoStore.addTask(addInput.text);
                                addInput.text = "";
                            }
                        }
                    }
                }
            }

            // ── TASK LIST (drag-to-reorder, checkbox, inline edit, delete) ───
            Item {
                id: listContainer
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Math.max(itemModel.count * 44, 44), root.screen.height * 0.44)
                clip: true

                property int  dragFrom: -1
                property int  dragTo:   -1
                property real ghostY:   0
                property bool dragging: dragFrom !== -1

                ListView {
                    id: listView
                    anchors.fill: parent
                    model: itemModel
                    spacing: 6
                    clip: true
                    interactive: !listContainer.dragging

                    ScrollBar.vertical: ScrollBar {
                        policy: listView.contentHeight > listView.height
                            ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                        width: 4
                        contentItem: Rectangle { radius: 2; color: root.clrMuted; opacity: 0.5 }
                    }

                    delegate: Rectangle {
                        id: delegate
                        required property string itemText
                        required property bool   done
                        required property int    index

                        width: listView.width - (listView.contentHeight > listView.height ? 8 : 0)
                        height: 38
                        radius: 6
                        color: (listContainer.dragTo === index && listContainer.dragFrom !== index)
                            ? "#28ffffff"
                            : (rowHover.hovered ? root.clrRowHover : root.clrRowBg)
                        border.width: 1
                        border.color: (listContainer.dragTo === index && listContainer.dragFrom !== index)
                            ? "#66ffffff" : root.clrBorder
                        opacity: (listContainer.dragFrom === index) ? 0.0 : 1.0

                        Behavior on color { ColorAnimation { duration: 100 } }
                        Behavior on opacity { NumberAnimation { duration: 100 } }

                        HoverHandler { id: rowHover }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 10

                            // Drag handle (::)
                            Item {
                                Layout.preferredWidth: 16
                                Layout.fillHeight: true

                                Text {
                                    anchors.centerIn: parent
                                    text: "::"
                                    color: dragMA.pressed ? root.clrAccent : root.clrMuted
                                    font.family: root.fontFamily
                                    font.pixelSize: 13
                                    font.bold: true
                                    opacity: rowHover.hovered || dragMA.pressed ? 0.95 : 0.45
                                }

                                MouseArea {
                                    id: dragMA
                                    anchors.fill: parent
                                    preventStealing: true
                                    cursorShape: Qt.SizeVerCursor

                                    onPressed: (mouse) => {
                                        listContainer.dragFrom = delegate.index;
                                        listContainer.dragTo   = delegate.index;
                                        listContainer.ghostY   = delegate.y - listView.contentY;
                                    }

                                    onPositionChanged: (mouse) => {
                                        if (!pressed) return;
                                        const curY = mapToItem(listView, 0, mouse.y).y + listView.contentY;
                                        const rowH = delegate.height + listView.spacing;
                                        listContainer.dragTo = Math.max(0, Math.min(itemModel.count - 1, Math.round(curY / rowH)));
                                        listContainer.ghostY = mapToItem(listView, 0, mouse.y).y - delegate.height / 2;
                                    }

                                    onReleased: {
                                        if (listContainer.dragFrom !== -1 && listContainer.dragTo !== -1 && listContainer.dragFrom !== listContainer.dragTo) {
                                            todoStore.moveTask(listContainer.dragFrom, listContainer.dragTo);
                                        }
                                        listContainer.dragFrom = -1;
                                        listContainer.dragTo   = -1;
                                    }
                                    onCanceled: {
                                        listContainer.dragFrom = -1;
                                        listContainer.dragTo   = -1;
                                    }
                                }
                            }

                            // Checkbox
                            Rectangle {
                                Layout.preferredWidth: 18
                                Layout.preferredHeight: 18
                                radius: 4
                                color: delegate.done ? root.clrAccent : "#24ffffff"
                                border.width: 1
                                border.color: delegate.done ? root.clrAccent : "#36ffffff"
                                Behavior on color { ColorAnimation { duration: 140 } }

                                Text {
                                    anchors.centerIn: parent
                                    visible: delegate.done
                                    text: "✓"
                                    color: root.clrOnAccent
                                    font.family: root.fontFamily
                                    font.pixelSize: 11
                                    font.bold: true
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: todoStore.toggleDone(delegate.index)
                                }
                            }

                            // Task text (normal view)
                            Text {
                                visible: root.editingIndex !== delegate.index
                                Layout.fillWidth: true
                                text: delegate.itemText
                                color: delegate.done ? root.clrMuted : root.clrText
                                font.family: root.fontFamily
                                font.pixelSize: 12
                                font.strikeout: delegate.done
                                elide: Text.ElideRight
                            }

                            // Inline edit field (when pencil clicked)
                            TextInput {
                                id: editInput
                                visible: root.editingIndex === delegate.index
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                verticalAlignment: TextInput.AlignVCenter
                                color: root.clrAccent
                                font.family: root.fontFamily
                                font.pixelSize: 12
                                clip: true
                                text: delegate.itemText
                                onVisibleChanged: {
                                    if (visible) {
                                        text = delegate.itemText;
                                        forceActiveFocus();
                                        selectAll();
                                    }
                                }
                                Keys.onReturnPressed: todoStore.editTask(delegate.index, text)
                                Keys.onEscapePressed: root.editingIndex = -1
                            }

                            // Edit icon (pencil)
                            Text {
                                text: "󰏫"
                                color: editMa.containsMouse ? root.clrAccent : root.clrMuted
                                font.family: root.fontFamily
                                font.pixelSize: 13
                                MouseArea {
                                    id: editMa
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.editingIndex = (root.editingIndex === delegate.index) ? -1 : delegate.index;
                                    }
                                }
                            }

                            // Delete icon (trash)
                            Text {
                                text: "󰆴"
                                color: delMa.containsMouse ? root.clrDanger : root.clrMuted
                                font.family: root.fontFamily
                                font.pixelSize: 13
                                MouseArea {
                                    id: delMa
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: todoStore.removeTask(delegate.index)
                                }
                            }
                        }
                    }

                    Text {
                        visible: itemModel.count === 0
                        width: listView.width
                        topPadding: 12
                        text: "No tasks yet — click + to add one"
                        color: root.clrMuted
                        font.family: root.fontFamily
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                    }
                }

                // Floating ghost row while dragging
                Rectangle {
                    visible: listContainer.dragging
                    x: 0; y: listContainer.ghostY
                    width: listView.width; height: 38; radius: 6
                    color: "#2a161822"
                    border.color: "#88ffffff"; border.width: 1
                    opacity: 0.94
                    z: 20

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8; anchors.rightMargin: 8
                        spacing: 10
                        Text { text: "::"; color: root.clrAccent; font.family: root.fontFamily; font.pixelSize: 13; font.bold: true }
                        Text {
                            Layout.fillWidth: true
                            text: (listContainer.dragFrom >= 0 && listContainer.dragFrom < itemModel.count)
                                ? itemModel.get(listContainer.dragFrom).itemText : ""
                            color: root.clrText
                            font.family: root.fontFamily
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
}
