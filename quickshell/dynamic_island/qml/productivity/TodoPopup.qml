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
            errorMessage = "";
            todoStore.callVault({ cmd: "todo_status" }, "status");
            passFocusTimer.restart();
        } else {
            lock();
        }
    }

    function lock() {
        if (catOrderSaveTimer.running) {
            catOrderSaveTimer.stop();
            todoStore.persistCategoryOrder();
        }
        unlocked = false;
        passphrase = "";
        vaultQueue = [];
        errorMessage = "";
        categories = [{ name: "General", items: [] }];
        currentCatIdx = 0;
        editingIndex = -1;
        addingCategory = false;
        addingTask = false;
        itemModel.clear();
        todoPassInput.text = "";
        todoConfirmInput.text = "";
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
    readonly property string helperPath: Quickshell.env("HOME") + "/.config/quickshell/dynamic_island/bin/journal_vault.py"

    // ── Encrypted Todo Vault State (RAM-only) ─────────────────────────────────
    property bool todoInitialized: true
    property bool unlocked: false
    property bool busy: false
    property string passphrase: ""
    property string errorMessage: ""
    property string pendingOp: ""
    property var vaultQueue: []

    // ── State ─────────────────────────────────────────────────────────────────
    property var categories: [{ name: "General", items: [] }]
    property int currentCatIdx: 0
    property bool addingCategory: false
    property bool addingTask: false
    property int editingIndex: -1
    property int tabDragFrom: -1
    property int tabDragTo: -1

    readonly property string currentCatName: (categories.length > 0 && currentCatIdx >= 0 && currentCatIdx < categories.length)
        ? categories[currentCatIdx].name : "General"

    ListModel { id: itemModel }

    // ── File I/O (preserves existing ~/.local/share/todo.md format) ───────────
    Process { id: fileEnsure }
    Process { id: rewriteWriter }
    Process { id: clipWriter }

    Process {
        id: clipReader
        property var targetInput: null
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const inp = clipReader.targetInput;
                clipReader.targetInput = null;
                if (!inp) return;
                const cleaned = String(text || "").replace(/\r?\n/g, " ");
                if (!cleaned) return;
                const start = inp.selectionStart;
                const end = inp.selectionEnd;
                const cur = String(inp.text || "");
                if (start !== end) {
                    const lo = Math.min(start, end);
                    const hi = Math.max(start, end);
                    inp.text = cur.slice(0, lo) + cleaned + cur.slice(hi);
                    inp.cursorPosition = lo + cleaned.length;
                } else {
                    const pos = inp.cursorPosition;
                    inp.text = cur.slice(0, pos) + cleaned + cur.slice(pos);
                    inp.cursorPosition = pos + cleaned.length;
                }
            }
        }
    }

    function copyTextToClipboard(str) {
        const s = String(str || "");
        if (!s) return;
        clipWriter.exec(["sh", "-c", 'printf "%s" "$1" | wl-copy', "sh", s]);
    }

    function pasteIntoInput(inp) {
        if (!inp) return;
        clipReader.targetInput = inp;
        clipReader.exec(["wl-paste", "-n"]);
    }

    function handleInputClipboardKeys(inp, event) {
        if (!(event.modifiers & Qt.ControlModifier)) return false;
        if (event.key === Qt.Key_C) {
            const sel = inp.selectedText || inp.text;
            if (sel) root.copyTextToClipboard(sel);
            event.accepted = true;
            return true;
        }
        if (event.key === Qt.Key_X) {
            const sel = inp.selectedText;
            if (sel) {
                root.copyTextToClipboard(sel);
                const lo = Math.min(inp.selectionStart, inp.selectionEnd);
                const hi = Math.max(inp.selectionStart, inp.selectionEnd);
                const cur = String(inp.text || "");
                inp.text = cur.slice(0, lo) + cur.slice(hi);
                inp.cursorPosition = lo;
            }
            event.accepted = true;
            return true;
        }
        if (event.key === Qt.Key_V) {
            root.pasteIntoInput(inp);
            event.accepted = true;
            return true;
        }
        if (event.key === Qt.Key_A) {
            inp.selectAll();
            event.accepted = true;
            return true;
        }
        return false;
    }

    Timer {
        id: passFocusTimer
        interval: 80
        repeat: false
        onTriggered: {
            if (root.popupVisible && !root.unlocked) {
                todoPassInput.forceActiveFocus();
            }
        }
    }

    Process {
        id: vaultProc
        property string requestJson: ""
        command: ["python3", root.helperPath]
        stdinEnabled: true

        onStarted: {
            write(requestJson);
            requestJson = "";
            stdinEnabled = false;
        }

        stdout: StdioCollector {
            onStreamFinished: {
                const op = root.pendingOp;
                root.busy = false;
                root.pendingOp = "";
                vaultProc.stdinEnabled = true;
                let resp = null;
                try {
                    resp = JSON.parse(String(text || "").trim());
                } catch (e) {
                    root.errorMessage = "Invalid helper response";
                    if (op === "unlock" || op === "init") root.passphrase = "";
                    todoStore.pumpQueue();
                    return;
                }
                if (!resp || !resp.ok) {
                    root.errorMessage = (resp && resp.error) ? resp.error : "Operation failed";
                    if (op === "unlock" || op === "init") root.passphrase = "";
                    todoStore.pumpQueue();
                    return;
                }
                if (op === "status") {
                    root.todoInitialized = !!resp.initialized;
                } else if (op === "init") {
                    root.todoInitialized = true;
                    root.unlocked = true;
                    root.errorMessage = "";
                    todoPassInput.text = "";
                    todoConfirmInput.text = "";
                    todoStore.applyTodos(resp.todos || [], resp.categories || ["General"]);
                    Qt.callLater(() => cardContent.forceActiveFocus());
                } else if (op === "unlock") {
                    root.unlocked = true;
                    root.errorMessage = "";
                    todoPassInput.text = "";
                    todoStore.applyTodos(resp.todos || [], resp.categories || ["General"]);
                    Qt.callLater(() => cardContent.forceActiveFocus());
                }
                todoStore.pumpQueue();
            }
        }
    }

    function genUuid() {
        return "xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx".replace(/[xy]/g, function(c) {
            const r = Math.random() * 16 | 0;
            const v = c === "x" ? r : (r & 0x3 | 0x8);
            return v.toString(16);
        });
    }

    function submitTodoUnlockOrInit() {
        const pw = todoPassInput.text || "";
        if (!pw) {
            errorMessage = "Enter password";
            return;
        }
        if (!todoInitialized) {
            if (pw.length < 4) {
                errorMessage = "Minimum 4 characters";
                return;
            }
            if (pw !== (todoConfirmInput.text || "")) {
                errorMessage = "Passwords do not match";
                return;
            }
            passphrase = pw;
            todoStore.callVault({ cmd: "todo_init", passphrase: pw }, "init");
            return;
        }
        passphrase = pw;
        todoStore.callVault({ cmd: "todo_unlock", passphrase: pw }, "unlock");
    }

    QtObject {
        id: todoStore

        function callVault(payload, opName) {
            const next = root.vaultQueue.slice();
            next.push({ payload: payload, op: opName });
            root.vaultQueue = next;
            pumpQueue();
        }

        function pumpQueue() {
            if (root.busy || root.vaultQueue.length === 0) return;
            const next = root.vaultQueue.slice();
            const job = next.shift();
            root.vaultQueue = next;
            root.busy = true;
            root.pendingOp = job.op;
            root.errorMessage = "";
            vaultProc.requestJson = JSON.stringify(job.payload) + "\n";
            vaultProc.running = false;
            vaultProc.running = true;
        }

        function reload() {
            if (!root.unlocked || !root.passphrase) return;
            callVault({ cmd: "todo_unlock", passphrase: root.passphrase }, "unlock");
        }

        function applyTodos(todos, catNames) {
            const prevName = root.currentCatName;
            const byCat = {};
            const order = [];
            for (let i = 0; i < catNames.length; i++) {
                const nm = String(catNames[i] || "General").trim() || "General";
                if (!byCat[nm]) {
                    byCat[nm] = [];
                    order.push(nm);
                }
            }
            if (order.length === 0) {
                byCat["General"] = [];
                order.push("General");
            }
            for (let i = 0; i < todos.length; i++) {
                const t = todos[i];
                const nm = String(t.category || "General").trim() || "General";
                if (!byCat[nm]) {
                    byCat[nm] = [];
                    order.push(nm);
                }
                byCat[nm].push({
                    todoId: String(t.todoId),
                    itemText: String(t.text || ""),
                    done: !!t.done,
                    order: Number(t.order || 0)
                });
            }
            const nextCats = order.map(nm => ({ name: nm, items: byCat[nm] }));
            root.categories = nextCats;
            const keepIdx = order.indexOf(prevName);
            root.currentCatIdx = keepIdx >= 0 ? keepIdx : 0;
            syncModel();
            root.requestScrollTab(root.currentCatIdx);
        }

        function syncModel() {
            itemModel.clear();
            const cat = root.categories[root.currentCatIdx];
            if (!cat) return;
            for (let i = 0; i < cat.items.length; i++) {
                itemModel.append({
                    todoId: String(cat.items[i].todoId || ""),
                    itemText: String(cat.items[i].itemText || ""),
                    done: !!cat.items[i].done,
                    order: Number(cat.items[i].order !== undefined ? cat.items[i].order : i)
                });
            }
        }

        function commitCurrentModel() {
            const next = root.categories.slice();
            const items = [];
            for (let i = 0; i < itemModel.count; i++) {
                const row = itemModel.get(i);
                items.push({
                    todoId: String(row.todoId || ""),
                    itemText: String(row.itemText || ""),
                    done: !!row.done,
                    order: i
                });
            }
            next[root.currentCatIdx] = { name: next[root.currentCatIdx].name, items: items };
            root.categories = next;
        }

        function saveAll() {
            // Individual mutations write encrypted .age revisions directly via todo_save / todo_delete.
        }

        function persistRow(row, op) {
            if (!root.unlocked || !root.passphrase) return;
            callVault({
                cmd: op === "delete" ? "todo_delete" : "todo_save",
                passphrase: root.passphrase,
                op: op,
                todoId: row.todoId,
                category: root.currentCatName,
                text: row.itemText,
                done: !!row.done,
                order: Number(row.order || 0)
            }, "save");
        }

        function selectCategory(idx) {
            if (idx < 0 || idx >= root.categories.length) return;
            root.editingIndex = -1;
            root.addingTask = false;
            root.currentCatIdx = idx;
            syncModel();
            root.requestScrollTab(idx);
            if (root.unlocked) Qt.callLater(() => cardContent.forceActiveFocus());
        }

        function cycleCategory(delta) {
            const n = root.categories.length;
            if (n <= 1) return;
            const nextIdx = (root.currentCatIdx + delta + n) % n;
            selectCategory(nextIdx);
        }

        function persistCategoryOrder() {
            if (!root.unlocked || !root.passphrase) return;
            const list = root.categories;
            for (let i = 0; i < list.length; i++) {
                const nm = String(list[i].name || "").trim();
                if (!nm) continue;
                callVault({
                    cmd: "todo_save",
                    passphrase: root.passphrase,
                    op: "category",
                    todoId: "cat:" + nm,
                    category: nm,
                    text: "",
                    done: false,
                    order: i
                }, "save");
            }
        }

        function moveCategory(from, to) {
            const n = root.categories.length;
            if (from === to || from < 0 || to < 0 || from >= n || to >= n) return;
            const activeIdx = root.currentCatIdx;
            const next = root.categories.slice();
            const moved = next.splice(from, 1)[0];
            next.splice(to, 0, moved);
            let newIdx = activeIdx;
            if (activeIdx === from) {
                newIdx = to;
            } else if (from < activeIdx && to >= activeIdx) {
                newIdx = activeIdx - 1;
            } else if (from > activeIdx && to <= activeIdx) {
                newIdx = activeIdx + 1;
            }
            root.categories = next;
            root.currentCatIdx = newIdx;
            root.requestScrollTab(newIdx);
            catOrderSaveTimer.restart();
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
            if (root.unlocked && root.passphrase) {
                callVault({
                    cmd: "todo_save",
                    passphrase: root.passphrase,
                    op: "category",
                    todoId: "cat:" + n,
                    category: n,
                    text: "",
                    done: false,
                    order: next.length - 1
                }, "save");
            }
        }

        function deleteCurrentCategory() {
            const cur = root.categories[root.currentCatIdx];
            if (cur && cur.items) {
                for (let i = 0; i < cur.items.length; i++) {
                    if (cur.items[i].todoId) {
                        persistRow(cur.items[i], "delete");
                    }
                }
            }
            if (cur && cur.name && cur.name !== "General" && root.unlocked && root.passphrase) {
                callVault({
                    cmd: "todo_delete",
                    passphrase: root.passphrase,
                    todoId: "cat:" + cur.name,
                    category: cur.name,
                    text: "",
                    done: false,
                    order: root.currentCatIdx
                }, "save");
            }
            if (root.categories.length <= 1) {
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
        }

        function addTask(text) {
            const t = String(text || "").trim();
            if (!t || !root.unlocked) return;
            const row = {
                todoId: root.genUuid(),
                itemText: t,
                done: false,
                order: itemModel.count
            };
            itemModel.append(row);
            commitCurrentModel();
            persistRow(row, "create");
            scrollTimer.start();
        }

        function toggleDone(index) {
            if (index < 0 || index >= itemModel.count) return;
            const nextDone = !itemModel.get(index).done;
            itemModel.setProperty(index, "done", nextDone);
            commitCurrentModel();
            const r = itemModel.get(index);
            persistRow({ todoId: r.todoId, itemText: r.itemText, done: nextDone, order: index }, "update");
        }

        function editTask(index, newText) {
            const t = String(newText || "").trim();
            if (index >= 0 && index < itemModel.count && t) {
                itemModel.setProperty(index, "itemText", t);
                commitCurrentModel();
                const r = itemModel.get(index);
                persistRow({ todoId: r.todoId, itemText: t, done: !!r.done, order: index }, "update");
            }
            root.editingIndex = -1;
        }

        function removeTask(index) {
            if (index < 0 || index >= itemModel.count) return;
            const r = itemModel.get(index);
            const snapshot = { todoId: r.todoId, itemText: r.itemText, done: !!r.done, order: index };
            itemModel.remove(index);
            root.editingIndex = -1;
            commitCurrentModel();
            if (snapshot.todoId) persistRow(snapshot, "delete");
        }

        function moveTask(from, to) {
            if (from === to || from < 0 || to < 0) return;
            itemModel.move(from, to, 1);
            commitCurrentModel();
            for (let i = 0; i < itemModel.count; i++) {
                const r = itemModel.get(i);
                persistRow({ todoId: r.todoId, itemText: r.itemText, done: !!r.done, order: i }, "update");
            }
        }
    }

    Timer {
        id: catOrderSaveTimer
        interval: 350
        repeat: false
        onTriggered: todoStore.persistCategoryOrder()
    }

    Timer {
        id: tabScrollTimer
        interval: 40
        repeat: false
        property int targetIdx: -1
        onTriggered: root.scrollTabIntoView(targetIdx)
    }

    function requestScrollTab(idx) {
        tabScrollTimer.targetIdx = idx;
        tabScrollTimer.restart();
    }

    function scrollTabIntoView(idx) {
        if (idx < 0 || idx >= tabsRepeater.count || tabsFlick.width <= 0) return;
        const spacing = tabsRow.spacing;
        let left = 0;
        let itemWidth = 0;
        let totalW = 0;
        for (let i = 0; i < tabsRepeater.count; i++) {
            const it = tabsRepeater.itemAt(i);
            const w = it ? it.width : 0;
            if (i < idx) left += w + spacing;
            if (i === idx) itemWidth = w;
            totalW += w + (i < tabsRepeater.count - 1 ? spacing : 0);
        }
        const right = left + itemWidth;
        const viewLeft = tabsFlick.contentX;
        const viewRight = viewLeft + tabsFlick.width;
        const maxScroll = Math.max(0, totalW - tabsFlick.width);
        const pad = 10;
        if (left < viewLeft + pad) {
            tabsFlick.contentX = Math.max(0, left - pad);
        } else if (right > viewRight - pad) {
            tabsFlick.contentX = Math.min(maxScroll, right - tabsFlick.width + pad);
        } else if (tabsFlick.contentX > maxScroll) {
            tabsFlick.contentX = maxScroll;
        }
    }

    function handleTabNavigationKey(event) {
        if (!root.popupVisible || !root.unlocked) return false;
        const ctrl = !!(event.modifiers & Qt.ControlModifier);
        const shift = !!(event.modifiers & Qt.ShiftModifier);
        const alt = !!(event.modifiers & Qt.AltModifier);
        const editing = root.addingCategory || root.addingTask || root.editingIndex !== -1;

        if (ctrl && shift && (event.key === Qt.Key_Right || event.key === Qt.Key_Left)) {
            if (root.categories.length > 1) {
                const from = root.currentCatIdx;
                const to = event.key === Qt.Key_Right
                    ? Math.min(root.categories.length - 1, from + 1)
                    : Math.max(0, from - 1);
                if (from !== to) todoStore.moveCategory(from, to);
            }
            event.accepted = true;
            return true;
        }
        if (ctrl && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)) {
            todoStore.cycleCategory((shift || event.key === Qt.Key_Backtab) ? -1 : 1);
            event.accepted = true;
            return true;
        }
        if (alt && !ctrl && !shift && (event.key === Qt.Key_Right || event.key === Qt.Key_Left)) {
            todoStore.cycleCategory(event.key === Qt.Key_Right ? 1 : -1);
            event.accepted = true;
            return true;
        }
        if (!editing && !ctrl && !alt && (event.key === Qt.Key_Tab || event.key === Qt.Key_Backtab)) {
            todoStore.cycleCategory((shift || event.key === Qt.Key_Backtab) ? -1 : 1);
            event.accepted = true;
            return true;
        }
        return false;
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
        height: root.unlocked
            ? Math.min(cardContent.implicitHeight + 32, root.screen.height * 0.65)
            : (lockContent.implicitHeight + 32)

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

        // Minimal lock view when Todo vault is locked
        ColumnLayout {
            id: lockContent
            visible: !root.unlocked
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
                margins: 16
            }
            spacing: 10

            TextField {
                id: todoPassInput
                Layout.fillWidth: true
                height: 40
                echoMode: TextInput.Password
                placeholderText: root.busy ? "..." : (root.todoInitialized ? "Todo password" : "New todo password")
                placeholderTextColor: root.clrMuted
                color: root.clrText
                font.family: root.fontFamily
                font.pixelSize: 12
                leftPadding: 14
                rightPadding: 14
                background: Rectangle {
                    radius: 10
                    color: root.clrRowBg
                    border.width: 1
                    border.color: root.errorMessage ? root.clrDanger : root.clrBorder
                }
                onAccepted: root.submitTodoUnlockOrInit()
            }

            TextField {
                id: todoConfirmInput
                visible: !root.todoInitialized
                Layout.fillWidth: true
                height: 40
                echoMode: TextInput.Password
                placeholderText: "Confirm password"
                placeholderTextColor: root.clrMuted
                color: root.clrText
                font.family: root.fontFamily
                font.pixelSize: 12
                leftPadding: 14
                rightPadding: 14
                background: Rectangle {
                    radius: 10
                    color: root.clrRowBg
                    border.width: 1
                    border.color: root.clrBorder
                }
                onAccepted: root.submitTodoUnlockOrInit()
            }

            Text {
                visible: root.errorMessage.length > 0
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.errorMessage
                color: root.clrDanger
                font.family: root.fontFamily
                font.pixelSize: 11
            }
        }

        ColumnLayout {
            id: cardContent
            visible: root.unlocked
            focus: root.unlocked
            Keys.onPressed: (event) => { root.handleTabNavigationKey(event); }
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
                    id: tabsFlick
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    contentWidth: tabsRow.implicitWidth
                    contentHeight: 30
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: root.tabDragFrom === -1
                    Behavior on contentX {
                        NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
                    }

                    Row {
                        id: tabsRow
                        spacing: 8
                        anchors.verticalCenter: parent.verticalCenter

                        Repeater {
                            id: tabsRepeater
                            model: root.categories
                            delegate: Rectangle {
                                id: tabDelegate
                                required property var modelData
                                required property int index
                                readonly property bool isActive: root.currentCatIdx === index
                                readonly property bool isDropTarget: root.tabDragFrom !== -1 && root.tabDragTo === index && root.tabDragFrom !== index

                                height: 28
                                width: tabLbl.implicitWidth + 24
                                radius: 14
                                color: isDropTarget
                                    ? "#36ffffff"
                                    : (isActive ? root.clrAccent : (tabMa.containsMouse ? root.clrRowHover : "transparent"))
                                border.width: 1
                                border.color: isDropTarget
                                    ? "#99ffffff"
                                    : (isActive ? root.clrAccent : root.clrBorder)
                                opacity: (root.tabDragFrom === index) ? 0.55 : 1.0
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
                                    preventStealing: true
                                    cursorShape: root.tabDragFrom === tabDelegate.index ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                                    property real pressX: 0
                                    property bool moved: false

                                    onPressed: (mouse) => {
                                        pressX = mapToItem(tabsRow, mouse.x, 0).x;
                                        moved = false;
                                    }
                                    onPositionChanged: (mouse) => {
                                        if (!pressed) return;
                                        const curX = mapToItem(tabsRow, mouse.x, 0).x;
                                        if (!moved && Math.abs(curX - pressX) > 10) {
                                            moved = true;
                                            root.tabDragFrom = tabDelegate.index;
                                            root.tabDragTo = tabDelegate.index;
                                        }
                                        if (moved) {
                                            let best = tabDelegate.index;
                                            for (let i = 0; i < tabsRepeater.count; i++) {
                                                const it = tabsRepeater.itemAt(i);
                                                if (!it) continue;
                                                if (curX >= it.x && curX <= it.x + it.width) {
                                                    best = i;
                                                    break;
                                                }
                                            }
                                            root.tabDragTo = best;
                                        }
                                    }
                                    onReleased: {
                                        if (moved && root.tabDragFrom !== -1 && root.tabDragTo !== -1 && root.tabDragFrom !== root.tabDragTo) {
                                            todoStore.moveCategory(root.tabDragFrom, root.tabDragTo);
                                        } else if (!moved) {
                                            todoStore.selectCategory(tabDelegate.index);
                                        }
                                        root.tabDragFrom = -1;
                                        root.tabDragTo = -1;
                                        moved = false;
                                    }
                                    onCanceled: {
                                        root.tabDragFrom = -1;
                                        root.tabDragTo = -1;
                                        moved = false;
                                    }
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
                        selectionColor: "#40ffffff"
                        selectedTextColor: root.clrText
                        selectByMouse: true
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

                        Keys.onPressed: (event) => {
                            if (!root.handleInputClipboardKeys(newCatInput, event)) {
                                if (newCatInput.text.length === 0) root.handleTabNavigationKey(event);
                            }
                        }
                        Keys.onReturnPressed: {
                            todoStore.addCategory(text);
                            Qt.callLater(() => cardContent.forceActiveFocus());
                        }
                        Keys.onEscapePressed: {
                            root.addingCategory = false;
                            Qt.callLater(() => cardContent.forceActiveFocus());
                        }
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
                        selectionColor: "#40ffffff"
                        selectedTextColor: root.clrText
                        selectByMouse: true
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

                        Keys.onPressed: (event) => {
                            if (!root.handleInputClipboardKeys(addInput, event)) {
                                if (addInput.text.length === 0) root.handleTabNavigationKey(event);
                            }
                        }
                        Keys.onReturnPressed: {
                            todoStore.addTask(text);
                            text = "";
                        }
                        Keys.onEscapePressed: {
                            text = "";
                            root.addingTask = false;
                            Qt.callLater(() => cardContent.forceActiveFocus());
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
                                selectionColor: "#40ffffff"
                                selectedTextColor: root.clrText
                                selectByMouse: true
                                font.family: root.fontFamily
                                font.pixelSize: 12
                                clip: true
                                text: delegate.itemText
                                onVisibleChanged: {
                                    if (visible) {
                                        text = delegate.itemText;
                                        Qt.callLater(() => {
                                            editInput.forceActiveFocus();
                                            editInput.selectAll();
                                        });
                                    }
                                }
                                Keys.onPressed: (event) => {
                                    if (!root.handleInputClipboardKeys(editInput, event)) {
                                        if (editInput.text.length === 0) root.handleTabNavigationKey(event);
                                    }
                                }
                                Keys.onReturnPressed: {
                                    todoStore.editTask(delegate.index, text);
                                    Qt.callLater(() => cardContent.forceActiveFocus());
                                }
                                Keys.onEscapePressed: {
                                    root.editingIndex = -1;
                                    Qt.callLater(() => cardContent.forceActiveFocus());
                                }
                            }

                            // Copy icon
                            Text {
                                text: "󰆏"
                                color: copyMa.containsMouse ? root.clrAccent : root.clrMuted
                                font.family: root.fontFamily
                                font.pixelSize: 12
                                opacity: rowHover.hovered || copyMa.containsMouse ? 1.0 : 0.45
                                MouseArea {
                                    id: copyMa
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.copyTextToClipboard(delegate.itemText)
                                }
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
