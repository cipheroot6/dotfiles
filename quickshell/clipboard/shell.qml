import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Controls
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
    property color cYellow: "#ffffff"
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
                if (th.subtext) root.cSubtext = th.subtext;
                if (th.accent) { root.cBlue = th.accent; root.cYellow = th.accent; }
                if (th.dim) { root.cMauve = th.dim; root.cRed = th.dim; }
            } catch (e) {}
        }
    }

    property var allItems: []
    property var filteredItems: []
    property string searchQuery: ""
    property string filterMode: "all" // "all" | "text" | "image" | "pinned"
    property int selectedIndex: 0
    property string previewFullText: ""
    property string previewLoadedId: ""
    property bool wipeConfirm: false
    property real lastMouseX: -1
    property real lastMouseY: -1
    property bool suppressHoverSelect: false

    readonly property var selectedItem: (selectedIndex >= 0 && selectedIndex < filteredItems.length) ? filteredItems[selectedIndex] : null
    readonly property string binPath: Quickshell.env("HOME") + "/.local/bin/serpantinum-core"
    readonly property bool selectedIsUrl: {
        if (!selectedItem || selectedItem.type === "image") return false;
        let t = previewFullText.trim();
        return /^https?:\/\/\S+$/i.test(t);
    }
    readonly property string selectedColorHex: {
        if (!selectedItem || selectedItem.type === "image") return "";
        let t = previewFullText.trim();
        if (/^#([0-9a-f]{3}|[0-9a-f]{6}|[0-9a-f]{8})$/i.test(t)) return t;
        return "";
    }

    function fileUrl(path) {
        let p = String(path || "");
        if (p === "") return "";
        if (p.startsWith("file://")) return p;
        return "file://" + p.split("/").map(seg => encodeURIComponent(seg)).join("/");
    }

    function currentItemAtSelection() {
        return (selectedIndex >= 0 && selectedIndex < filteredItems.length) ? filteredItems[selectedIndex] : null;
    }

    function refreshList() {
        listProc.running = false;
        listProc.command = [binPath, "clipboard", "list", "0", "120"];
        listProc.running = true;
    }

    function applyFilter() {
        let q = searchQuery.trim().toLowerCase();
        let terms = q === "" ? [] : q.split(/\s+/).filter(t => t.length > 0);
        let pinned = [];
        let recent = [];
        for (let i = 0; i < allItems.length; i++) {
            let it = allItems[i];
            if (filterMode === "text" && it.type === "image") continue;
            if (filterMode === "image" && it.type !== "image") continue;
            if (filterMode === "pinned" && !it.pinned) continue;
            let content = String(it.content || "").toLowerCase();
            let matched = true;
            for (let t = 0; t < terms.length; t++) {
                if (content.indexOf(terms[t]) < 0) { matched = false; break; }
            }
            if (!matched) continue;
            if (it.pinned) pinned.push(it);
            else recent.push(it);
        }
        let prevId = selectedItem ? String(selectedItem.id) : "";
        let nextList = pinned.concat(recent);
        filteredItems = nextList;

        let newIdx = selectedIndex;
        if (nextList.length === 0) {
            newIdx = 0;
        } else if (newIdx >= nextList.length) {
            newIdx = nextList.length - 1;
        } else if (newIdx < 0) {
            newIdx = 0;
        }
        selectedIndex = newIdx;

        // Explicitly reload preview if selection index stayed the same (e.g. after refresh/filter)
        let curId = (newIdx >= 0 && newIdx < nextList.length) ? String(nextList[newIdx].id) : "";
        if (curId !== prevId || previewLoadedId !== curId)
            loadPreviewForSelected();
    }

    function loadPreviewForSelected() {
        let item = currentItemAtSelection();
        textProcDebounce.stop();
        textProc.running = false;
        textProc.requestedId = "";

        if (previewFlick)
            previewFlick.contentY = 0;

        if (!item) {
            previewFullText = "";
            previewLoadedId = "";
            return;
        }

        let idStr = String(item.id);
        previewLoadedId = idStr;

        if (item.type === "image") {
            previewFullText = "";
            return;
        }

        // Immediately show list snippet so preview is never blank
        previewFullText = String(item.content || "");
        textProc.requestedId = idStr;
        textProcDebounce.restart();
    }

    onSelectedItemChanged: loadPreviewForSelected()

    function moveSelection(newIndex) {
        if (filteredItems.length === 0) return;
        let clamped = Math.max(0, Math.min(filteredItems.length - 1, newIndex));
        suppressHoverSelect = true;
        selectedIndex = clamped;
        clipList.positionViewAtIndex(clamped, ListView.Contain);
    }

    Timer {
        id: textProcDebounce
        interval: 35
        repeat: false
        onTriggered: {
            let item = root.currentItemAtSelection();
            if (!item || item.type === "image") return;
            let idStr = String(item.id);
            textProc.running = false;
            textProc.requestedId = idStr;
            textProc.command = [root.binPath, "clipboard", "text", idStr];
            textProc.running = true;
        }
    }

    Timer {
        id: wipeConfirmTimer
        interval: 3000
        repeat: false
        onTriggered: root.wipeConfirm = false
    }

    function copyAndClose(item) {
        if (!item || actionProc.running) return;
        actionProc.command = [binPath, "clipboard", "copy", String(item.id)];
        actionProc.closeAfter = true;
        actionProc.running = true;
    }

    function togglePin(item) {
        if (!item || actionProc.running) return;
        actionProc.command = [binPath, "clipboard", "pin", String(item.id)];
        actionProc.closeAfter = false;
        actionProc.running = true;
    }

    function deleteItem(item) {
        if (!item || actionProc.running) return;
        actionProc.command = [binPath, "clipboard", "delete", String(item.id)];
        actionProc.closeAfter = false;
        actionProc.running = true;
    }

    function wipeAll() {
        if (actionProc.running) return;
        if (!wipeConfirm) {
            wipeConfirm = true;
            wipeConfirmTimer.restart();
            return;
        }
        wipeConfirm = false;
        wipeConfirmTimer.stop();
        let ids = [];
        for (let i = 0; i < allItems.length; i++) {
            if (!allItems[i].pinned)
                ids.push(String(allItems[i].id));
        }
        if (ids.length === 0) return;
        actionProc.command = [
            "sh", "-c",
            "bin=\"$1\"; shift; for id in \"$@\"; do \"$bin\" clipboard delete \"$id\" >/dev/null 2>&1; done",
            "sh", binPath
        ].concat(ids);
        actionProc.closeAfter = false;
        actionProc.running = true;
    }

    Process {
        id: listProc
        stdout: StdioCollector {
            onStreamFinished: {
                try {
                    let parsed = JSON.parse(text.trim() || "[]");
                    root.allItems = Array.isArray(parsed) ? parsed : [];
                    root.previewLoadedId = "";
                    root.applyFilter();
                } catch (e) {
                    console.log("clipboard parse error:", e);
                }
            }
        }
    }

    Process {
        id: textProc
        property string requestedId: ""
        stdout: StdioCollector {
            onStreamFinished: {
                let item = root.currentItemAtSelection();
                let currentId = item ? String(item.id) : "";
                if (textProc.requestedId !== "" && textProc.requestedId === currentId && item.type !== "image" && text.length > 0)
                    root.previewFullText = text;
            }
        }
    }

    Process {
        id: actionProc
        property bool closeAfter: false
        onExited: {
            if (closeAfter) {
                Quickshell.execDetached([
                    "sh", "-c",
                    "sleep 0.12 && hyprctl 'dispatch hl.dsp.send_shortcut({ mods = \"SHIFT\", key = \"Insert\", window = \"activewindow\" })'"
                ]);
                Qt.quit();
            } else {
                root.refreshList();
            }
        }
    }

    Component.onCompleted: refreshList()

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

        // Main floating card
        Rectangle {
            id: card
            anchors.centerIn: parent
            width: Math.min(920, parent.width - 64)
            height: Math.min(600, parent.height - 64)
            radius: 28
            color: root.cBase
            border.width: 1
            border.color: "#24e6eaf2"

            Keys.onEscapePressed: {
                if (searchInput.text.length > 0) {
                    searchInput.text = "";
                    searchInput.forceActiveFocus();
                } else {
                    Qt.quit();
                }
            }

            MouseArea {
                anchors.fill: parent
                onClicked: searchInput.forceActiveFocus()
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 20
                spacing: 12

                // Header + Search
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    Rectangle {
                        Layout.fillWidth: true
                        height: 40
                        radius: 12
                        color: root.cMantle
                        border.width: 1
                        border.color: searchInput.activeFocus ? root.cBlue : root.cSurface0

                        TextInput {
                            id: searchInput
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            verticalAlignment: TextInput.AlignVCenter
                            color: root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 14
                            clip: true
                            selectByMouse: true
                            focus: true

                            onTextChanged: {
                                root.searchQuery = text;
                                root.selectedIndex = 0;
                                root.applyFilter();
                            }

                            Keys.priority: Keys.BeforeItem
                            Keys.onPressed: function (event) {
                                if (event.key === Qt.Key_Down) {
                                    root.moveSelection(root.selectedIndex + 1);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Up) {
                                    root.moveSelection(root.selectedIndex - 1);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_PageDown) {
                                    root.moveSelection(root.selectedIndex + 7);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_PageUp) {
                                    root.moveSelection(root.selectedIndex - 7);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Home && (event.modifiers & Qt.ControlModifier)) {
                                    root.moveSelection(0);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_End && (event.modifiers & Qt.ControlModifier)) {
                                    root.moveSelection(root.filteredItems.length - 1);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                    if (root.selectedItem)
                                        root.copyAndClose(root.selectedItem);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_P && (event.modifiers & Qt.ControlModifier)) {
                                    if (root.selectedItem)
                                        root.togglePin(root.selectedItem);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Delete && ((event.modifiers & Qt.ShiftModifier) || searchInput.text.length === 0)) {
                                    if (root.selectedItem)
                                        root.deleteItem(root.selectedItem);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Tab) {
                                    let modes = ["all", "text", "image", "pinned"];
                                    let idx = modes.indexOf(root.filterMode);
                                    root.filterMode = modes[(idx + 1) % modes.length];
                                    root.selectedIndex = 0;
                                    root.applyFilter();
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Escape) {
                                    if (searchInput.text.length > 0)
                                        searchInput.text = "";
                                    else
                                        Qt.quit();
                                    event.accepted = true;
                                }
                            }

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Search clipboard history..."
                                color: root.cSubtext
                                font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 14
                                visible: searchInput.text.length === 0
                            }
                        }
                    }

                    // Wipe button (2-click confirm to prevent accidental wipe)
                    Rectangle {
                        height: 40
                        width: root.wipeConfirm ? 80 : 66
                        radius: 12
                        color: (root.wipeConfirm || wipeMouse.containsMouse) ? root.cRed : root.cSurface0
                        Text {
                            anchors.centerIn: parent
                            text: root.wipeConfirm ? "Sure?" : "Wipe"
                            color: (root.wipeConfirm || wipeMouse.containsMouse) ? root.cCrust : root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12
                            font.weight: Font.Bold
                        }
                        MouseArea {
                            id: wipeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.wipeAll()
                        }
                    }

                    // Close button
                    Rectangle {
                        width: 40
                        height: 40
                        radius: 12
                        color: closeMouse.containsMouse ? root.cSurface1 : root.cSurface0
                        Text {
                            anchors.centerIn: parent
                            text: "✕"
                            color: root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
                            font.weight: Font.Bold
                        }
                        MouseArea {
                            id: closeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Qt.quit()
                        }
                    }
                }

                // Filter chips + match/position counter
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Repeater {
                        model: [
                            { id: "all", label: "All" },
                            { id: "text", label: "Text" },
                            { id: "image", label: "Images" },
                            { id: "pinned", label: "Pinned" }
                        ]
                        Rectangle {
                            required property var modelData
                            height: 26
                            implicitWidth: chipTxt.implicitWidth + 18
                            radius: 8
                            color: root.filterMode === modelData.id ? root.cBlue : root.cSurface0
                            Text {
                                id: chipTxt; anchors.centerIn: parent
                                text: modelData.label
                                color: root.filterMode === modelData.id ? root.cCrust : root.cSubtext
                                font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 11
                                font.weight: root.filterMode === modelData.id ? Font.Bold : Font.Medium
                            }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.filterMode = modelData.id;
                                    root.selectedIndex = 0;
                                    root.applyFilter();
                                    searchInput.forceActiveFocus();
                                }
                            }
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        text: root.filteredItems.length > 0
                            ? ((root.selectedIndex + 1) + " / " + root.filteredItems.length)
                            : ("0 / " + root.allItems.length)
                        color: root.cSubtext
                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 11; font.weight: Font.DemiBold
                    }
                }

                // Split Body: Left List + Right Rich Preview
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 12

                    // Left: Clip list (fixed width proportion from card.width — avoids RowLayout recursive rearrange)
                    Rectangle {
                        Layout.fillWidth: false
                        Layout.preferredWidth: Math.round((card.width - 52) * 0.45)
                        Layout.fillHeight: true
                        radius: 16
                        color: root.cMantle
                        clip: true

                        ListView {
                            id: clipList
                            anchors.fill: parent
                            anchors.margins: 8
                            spacing: 5
                            model: root.filteredItems
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 4 }

                            Text {
                                anchors.centerIn: parent
                                visible: clipList.count === 0
                                text: root.searchQuery !== "" ? "No matches" : "Clipboard is empty"
                                color: root.cSubtext
                                font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
                            }

                            delegate: Rectangle {
                                required property var modelData
                                required property int index

                                readonly property bool isSelected: index === root.selectedIndex
                                readonly property bool isImage: modelData.type === "image"

                                width: clipList.width
                                height: 52
                                radius: 10
                                color: isSelected ? root.cSurface1 : (rowMouse.containsMouse ? root.cSurface0 : "transparent")
                                border.width: isSelected ? 1 : 0
                                border.color: root.cBlue

                                MouseArea {
                                    id: rowMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onPositionChanged: function (mouse) {
                                        let g = mapToItem(win.contentItem, mouse.x, mouse.y);
                                        if (Math.abs(g.x - root.lastMouseX) < 1 && Math.abs(g.y - root.lastMouseY) < 1)
                                            return;
                                        root.lastMouseX = g.x;
                                        root.lastMouseY = g.y;
                                        if (root.suppressHoverSelect) {
                                            root.suppressHoverSelect = false;
                                            return;
                                        }
                                        root.selectedIndex = index;
                                    }
                                    onClicked: root.copyAndClose(modelData)
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    Rectangle {
                                        width: 4
                                        height: 22
                                        radius: 2
                                        visible: !!modelData.pinned
                                        color: root.cYellow
                                    }

                                    Rectangle {
                                        visible: isImage
                                        width: 44
                                        height: 34
                                        radius: 6
                                        color: root.cCrust
                                        clip: true
                                        Image {
                                            anchors.fill: parent
                                            fillMode: Image.PreserveAspectCrop
                                            asynchronous: true
                                            source: isImage ? root.fileUrl(modelData.content) : ""
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: isImage
                                            ? ("Image · " + String(modelData.content).split("/").pop())
                                            : String(modelData.content || "").replace(/\s+/g, " ")
                                        color: root.cText
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
                                        textFormat: Text.PlainText
                                        elide: Text.ElideRight
                                        maximumLineCount: 2
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                        }
                    }

                    // Right: Rich Preview Pane
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 16
                        color: root.cMantle
                        clip: true

                        Text {
                            anchors.centerIn: parent
                            visible: !root.selectedItem
                            text: "Select an item to preview"
                            color: root.cSubtext
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
                        }

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 12
                            visible: !!root.selectedItem

                            // Preview Header
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Rectangle {
                                    height: 22
                                    width: typeBadgeText.implicitWidth + 16
                                    radius: 6
                                    color: root.cSurface0
                                    Text {
                                        id: typeBadgeText
                                        anchors.centerIn: parent
                                        text: root.selectedItem && root.selectedItem.type === "image"
                                            ? (fullPreviewImg.sourceSize.width > 0
                                                ? ("IMAGE · " + fullPreviewImg.sourceSize.width + "×" + fullPreviewImg.sourceSize.height)
                                                : (fullPreviewImg.implicitWidth > 0
                                                    ? ("IMAGE · " + fullPreviewImg.implicitWidth + "×" + fullPreviewImg.implicitHeight)
                                                    : "IMAGE"))
                                            : ("TEXT · " + root.previewFullText.length + " chars")
                                        color: root.cBlue
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }
                                }

                                // Live color swatch badge for hex colors
                                Rectangle {
                                    height: 22
                                    implicitWidth: colorBadgeRow.implicitWidth + 14
                                    radius: 6
                                    visible: root.selectedColorHex !== ""
                                    color: root.cSurface0
                                    Row {
                                        id: colorBadgeRow
                                        anchors.centerIn: parent
                                        spacing: 6
                                        Rectangle {
                                            width: 12; height: 12; radius: 3
                                            anchors.verticalCenter: parent.verticalCenter
                                            color: root.selectedColorHex !== "" ? root.selectedColorHex : "transparent"
                                            border.width: 1; border.color: "#55ffffff"
                                        }
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: root.selectedColorHex.toUpperCase()
                                            color: root.cText
                                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10; font.weight: Font.Bold
                                        }
                                    }
                                }

                                Rectangle {
                                    height: 22
                                    width: pinBadgeText.implicitWidth + 16
                                    radius: 6
                                    visible: !!(root.selectedItem && root.selectedItem.pinned)
                                    color: root.cSurface0
                                    Text {
                                        id: pinBadgeText
                                        anchors.centerIn: parent
                                        text: "PINNED"
                                        color: root.cYellow
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10
                                        font.weight: Font.Bold
                                    }
                                }

                                Item { Layout.fillWidth: true }

                                // Open URL / Open Image quick action
                                Rectangle {
                                    height: 22
                                    implicitWidth: openBtnTxt.implicitWidth + 16
                                    radius: 6
                                    visible: root.selectedIsUrl || !!(root.selectedItem && root.selectedItem.type === "image")
                                    color: openBtnMa.containsMouse ? root.cBlue : root.cSurface0
                                    Text {
                                        id: openBtnTxt; anchors.centerIn: parent
                                        text: root.selectedIsUrl ? "Open URL ↗" : "Open Image ↗"
                                        color: openBtnMa.containsMouse ? root.cCrust : root.cText
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10; font.weight: Font.Bold
                                    }
                                    MouseArea {
                                        id: openBtnMa; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (root.selectedIsUrl)
                                                Quickshell.execDetached(["xdg-open", root.previewFullText.trim()]);
                                            else if (root.selectedItem && root.selectedItem.type === "image")
                                                Quickshell.execDetached(["xdg-open", String(root.selectedItem.content)]);
                                        }
                                    }
                                }
                            }

                            // Image Preview (full aspect fit)
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 10
                                color: root.cCrust
                                clip: true
                                visible: !!(root.selectedItem && root.selectedItem.type === "image")

                                Image {
                                    id: fullPreviewImg
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    source: (root.selectedItem && root.selectedItem.type === "image")
                                        ? root.fileUrl(root.selectedItem.content)
                                        : ""
                                }
                            }

                            // Full Text Preview (PlainText so HTML/tags never vanish or misrender!)
                            Flickable {
                                id: previewFlick
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                contentWidth: width
                                contentHeight: fullPreviewText.implicitHeight
                                clip: true
                                boundsBehavior: Flickable.StopAtBounds
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded; width: 4 }
                                visible: !!(root.selectedItem && root.selectedItem.type !== "image")

                                TextEdit {
                                    id: fullPreviewText
                                    width: previewFlick.width
                                    text: root.previewFullText
                                    textFormat: TextEdit.PlainText
                                    color: root.cText
                                    font.family: "JetBrainsMono Nerd Font Propo"
                                    font.pixelSize: 13
                                    wrapMode: TextEdit.Wrap
                                    readOnly: true
                                    selectByMouse: true
                                }
                            }

                            // Action bar for selected item
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                Rectangle {
                                    Layout.fillWidth: true
                                    height: 36
                                    radius: 10
                                    color: copyBtnMouse.containsMouse ? root.cMauve : root.cBlue
                                    Text {
                                        anchors.centerIn: parent
                                        text: "Copy to Clipboard (Enter)"
                                        color: root.cCrust
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12
                                        font.weight: Font.Bold
                                    }
                                    MouseArea {
                                        id: copyBtnMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.copyAndClose(root.selectedItem)
                                    }
                                }

                                Rectangle {
                                    width: 76
                                    height: 36
                                    radius: 10
                                    color: pinBtnMouse.containsMouse ? root.cYellow : root.cSurface0
                                    Text {
                                        anchors.centerIn: parent
                                        text: (root.selectedItem && root.selectedItem.pinned) ? "Unpin" : "Pin"
                                        color: pinBtnMouse.containsMouse ? root.cCrust : root.cText
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    MouseArea {
                                        id: pinBtnMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.togglePin(root.selectedItem)
                                    }
                                }

                                Rectangle {
                                    width: 76
                                    height: 36
                                    radius: 10
                                    color: delBtnMouse.containsMouse ? root.cRed : root.cSurface0
                                    Text {
                                        anchors.centerIn: parent
                                        text: "Delete"
                                        color: delBtnMouse.containsMouse ? root.cCrust : root.cText
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                    MouseArea {
                                        id: delBtnMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.deleteItem(root.selectedItem)
                                    }
                                }
                            }
                        }
                    }
                }

                // Footer hint
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "↑/↓ navigate · Tab filter · PgUp/PgDn jump · Enter copy · Ctrl+P pin · Del/Shift+Del delete · Esc clear/close"
                    color: root.cSubtext
                    font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 11
                }
            }
        }
    }
}
