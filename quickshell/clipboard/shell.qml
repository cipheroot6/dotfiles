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
    property int selectedIndex: 0
    property string previewFullText: ""
    property string previewLoadedId: ""

    readonly property var selectedItem: (selectedIndex >= 0 && selectedIndex < filteredItems.length) ? filteredItems[selectedIndex] : null
    readonly property string binPath: Quickshell.env("HOME") + "/.local/bin/serpantinum-core"

    function refreshList() {
        listProc.command = [binPath, "clipboard", "list", "0", "120"];
        listProc.running = true;
    }

    function applyFilter() {
        let q = searchQuery.trim().toLowerCase();
        let pinned = [];
        let recent = [];
        for (let i = 0; i < allItems.length; i++) {
            let it = allItems[i];
            let content = String(it.content || "");
            if (q !== "" && content.toLowerCase().indexOf(q) < 0)
                continue;
            if (it.pinned) pinned.push(it);
            else recent.push(it);
        }
        filteredItems = pinned.concat(recent);
        if (selectedIndex >= filteredItems.length)
            selectedIndex = Math.max(0, filteredItems.length - 1);
        loadPreviewForSelected();
    }

    function loadPreviewForSelected() {
        let item = selectedItem;
        if (!item) {
            previewFullText = "";
            previewLoadedId = "";
            return;
        }
        if (item.type === "image") {
            previewFullText = "";
            previewLoadedId = String(item.id);
            return;
        }
        let idStr = String(item.id);
        if (idStr === previewLoadedId)
            return;
        previewLoadedId = idStr;
        previewFullText = String(item.content || "");
        textProc.command = [binPath, "clipboard", "text", idStr];
        textProc.running = true;
    }

    onSelectedIndexChanged: loadPreviewForSelected()

    function copyAndClose(item) {
        if (!item) return;
        actionProc.command = [binPath, "clipboard", "copy", String(item.id)];
        actionProc.closeAfter = true;
        actionProc.running = true;
    }

    function togglePin(item) {
        if (!item) return;
        actionProc.command = [binPath, "clipboard", "pin", String(item.id)];
        actionProc.closeAfter = false;
        actionProc.running = true;
    }

    function deleteItem(item) {
        if (!item) return;
        actionProc.command = [binPath, "clipboard", "delete", String(item.id)];
        actionProc.closeAfter = false;
        actionProc.running = true;
    }

    function wipeAll() {
        actionProc.command = [binPath, "clipboard", "wipe"];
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
        stdout: StdioCollector {
            onStreamFinished: {
                if (text.length > 0)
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

            MouseArea {
                anchors.fill: parent
                onClicked: {}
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
                                    if (root.filteredItems.length > 0) {
                                        root.selectedIndex = (root.selectedIndex + 1) % root.filteredItems.length;
                                        clipList.positionViewAtIndex(root.selectedIndex, ListView.Contain);
                                    }
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Up) {
                                    if (root.filteredItems.length > 0) {
                                        root.selectedIndex = (root.selectedIndex - 1 + root.filteredItems.length) % root.filteredItems.length;
                                        clipList.positionViewAtIndex(root.selectedIndex, ListView.Contain);
                                    }
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                    if (root.selectedItem)
                                        root.copyAndClose(root.selectedItem);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_P && (event.modifiers & Qt.ControlModifier)) {
                                    if (root.selectedItem)
                                        root.togglePin(root.selectedItem);
                                    event.accepted = true;
                                } else if (event.key === Qt.Key_Delete) {
                                    if (root.selectedItem)
                                        root.deleteItem(root.selectedItem);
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

                    // Wipe button
                    Rectangle {
                        height: 40
                        width: 66
                        radius: 12
                        color: wipeMouse.containsMouse ? root.cRed : root.cSurface0
                        Text {
                            anchors.centerIn: parent
                            text: "Wipe"
                            color: wipeMouse.containsMouse ? root.cCrust : root.cText
                            font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 12
                            font.weight: Font.Bold
                        }
                        MouseArea {
                            id: wipeMouse
                            anchors.fill: parent
                            hoverEnabled: true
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
                            onClicked: Qt.quit()
                        }
                    }
                }

                // Split Body: Left List + Right Rich Preview
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 12

                    // Left: Clip list
                    Rectangle {
                        Layout.preferredWidth: Math.round(parent.width * 0.45)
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
                                    onEntered: root.selectedIndex = index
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
                                            source: isImage ? ("file://" + modelData.content) : ""
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: isImage
                                            ? ("Image · " + String(modelData.content).split("/").pop())
                                            : String(modelData.content || "").replace(/\s+/g, " ")
                                        color: root.cText
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 13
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
                                            ? "IMAGE"
                                            : ("TEXT · " + root.previewFullText.length + " chars")
                                        color: root.cBlue
                                        font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 10
                                        font.weight: Font.Bold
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
                                        ? ("file://" + root.selectedItem.content)
                                        : ""
                                }
                            }

                            // Full Text Preview (scrollable, preserves newlines)
                            Flickable {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                contentWidth: width
                                contentHeight: fullPreviewText.implicitHeight
                                clip: true
                                visible: !!(root.selectedItem && root.selectedItem.type !== "image")

                                TextEdit {
                                    id: fullPreviewText
                                    width: parent.width
                                    text: root.previewFullText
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
                    text: "Type to search · ↑/↓ navigate · Enter copy · Ctrl+P pin · Del delete · Esc clear/close"
                    color: root.cSubtext
                    font.family: "JetBrainsMono Nerd Font Propo"; font.pixelSize: 11
                }
            }
        }
    }
}
