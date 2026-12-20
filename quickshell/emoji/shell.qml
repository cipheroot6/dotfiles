import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "EmojiData.js" as EmojiData

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cBg:       "#c710121a"
    property color cSurface:  "#1affffff"
    property color cHover:    "#28ffffff"
    property color cBorder:   "#24e6eaf2"
    property color cText:     "#e6eaf2"
    property color cMuted:    "#9ca3b8"
    property color cAccent:   "#ffffff"
    property color cOnAccent: "#10121a"
    property string barFont:  "JetBrainsMono Nerd Font Propo"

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
                if (th.panelBg) root.cBg = th.panelBg;
                if (th.surface) root.cSurface = th.surface;
                if (th.surfaceHover) root.cHover = th.surfaceHover;
                if (th.border) root.cBorder = th.border;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cMuted = th.subtext;
                if (th.accent) root.cAccent = th.accent;
                if (th.onAccent) root.cOnAccent = th.onAccent;
                if (th.fontUi) root.barFont = th.fontUi;
            } catch (e) {}
        }
    }

    readonly property string recentPath: Quickshell.env("HOME") + "/.local/state/quickbar/recent_emojis.json"

    readonly property var categoryTabs: [
        { label: "All",      match: "" },
        { label: "Recent",   match: "__recent__" },
        { label: "Smileys",  match: "Smileys & Emotion" },
        { label: "People",   match: "People & Body" },
        { label: "Animals",  match: "Animals & Nature" },
        { label: "Food",     match: "Food & Drink" },
        { label: "Travel",   match: "Travel & Places" },
        { label: "Activity", match: "Activities" },
        { label: "Objects",  match: "Objects" },
        { label: "Symbols",  match: "Symbols" },
        { label: "Flags",    match: "Flags" }
    ]

    property string selectedCategory: ""
    property string searchQuery: ""
    property int selectedIndex: 0
    property var recentEmojis: []
    property var filteredItems: []
    property bool cardShown: false

    readonly property int gridCols: 9
    readonly property var currentItem: (filteredItems.length > 0 && selectedIndex >= 0 && selectedIndex < filteredItems.length)
        ? filteredItems[selectedIndex] : null

    function updateFilter() {
        const q = searchQuery.trim().toLowerCase();
        const cat = selectedCategory;
        const all = EmojiData.emojis || [];
        let out = [];

        if (cat === "__recent__" && q === "") {
            for (let i = 0; i < recentEmojis.length; i++) {
                const em = recentEmojis[i];
                for (let j = 0; j < all.length; j++) {
                    if (all[j].emoji === em) {
                        out.push(all[j]);
                        break;
                    }
                }
            }
        } else {
            for (let i = 0; i < all.length; i++) {
                const item = all[i];
                if (cat && cat !== "__recent__" && item.category !== cat) continue;
                if (q !== "") {
                    const nameMatch = (item.name || "").toLowerCase().indexOf(q) !== -1;
                    let kwMatch = false;
                    if (!nameMatch && item.keywords) {
                        for (let k = 0; k < item.keywords.length; k++) {
                            if (String(item.keywords[k]).toLowerCase().indexOf(q) !== -1) {
                                kwMatch = true;
                                break;
                            }
                        }
                    }
                    if (!nameMatch && !kwMatch) continue;
                }
                out.push(item);
                if (q !== "" && out.length >= 240) break;
            }
        }

        filteredItems = out;
        selectedIndex = out.length > 0 ? 0 : -1;
        emojiGrid.positionViewAtBeginning();
    }

    function copyAndClose(item) {
        if (!item) return;
        const em = item.emoji;

        // Update recent list (keep max 36)
        let rec = recentEmojis.filter((e) => e !== em);
        rec.unshift(em);
        if (rec.length > 36) rec = rec.slice(0, 36);
        recentEmojis = rec;

        // Save recent + copy via wl-copy, then quit and auto-paste into active window
        const payload = JSON.stringify(rec);
        copyProc.command = [
            "sh", "-c",
            "printf '%s' \"$1\" | wl-copy && mkdir -p \"$(dirname \"$2\")\" && printf '%s\\n' \"$3\" > \"$2\"",
            "_", em, root.recentPath, payload
        ];
        copyProc.running = true;
    }

    Process {
        id: copyProc
        onExited: {
            Quickshell.execDetached([
                "sh", "-c",
                "sleep 0.12 && hyprctl 'dispatch hl.dsp.send_shortcut({ mods = \"SHIFT\", key = \"Insert\", window = \"activewindow\" })'"
            ]);
            Qt.quit();
        }
    }

    Process {
        id: loadRecentProc
        command: ["sh", "-c", "cat \"$1\" 2>/dev/null || echo '[]'", "_", root.recentPath]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    const arr = JSON.parse(text.trim());
                    if (Array.isArray(arr)) root.recentEmojis = arr;
                } catch (e) {}
                root.updateFilter();
            }
        }
    }

    Component.onCompleted: {
        loadRecentProc.running = true;
        updateFilter();
        cardShown = true;
    }

    PanelWindow {
        id: win
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:emoji"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.Exclusive

        // Click outside to close
        MouseArea {
            anchors.fill: parent
            onClicked: Qt.quit()
        }

        Rectangle {
            id: card
            width: 520
            height: 440
            anchors.centerIn: parent
            radius: 18
            color: root.cBg
            border.width: 1
            border.color: root.cBorder
            scale: root.cardShown ? 1.0 : 0.92
            opacity: root.cardShown ? 1.0 : 0.0

            Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutQuint } }
            Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }

            // Absorb clicks inside the card
            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 10

                // ── SEARCH BAR ──
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 38
                    radius: 10
                    color: root.cSurface
                    border.width: 1
                    border.color: searchInput.activeFocus ? "#55ffffff" : root.cBorder

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8

                        Text {
                            text: "󰍉"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 15
                        }

                        TextInput {
                            id: searchInput
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            verticalAlignment: TextInput.AlignVCenter
                            color: root.cText
                            font.family: root.barFont
                            font.pixelSize: 13
                            focus: true
                            clip: true
                            selectByMouse: true

                            Text {
                                anchors.fill: parent
                                verticalAlignment: Text.AlignVCenter
                                text: "Search emojis..."
                                color: root.cMuted
                                font.family: root.barFont
                                font.pixelSize: 13
                                visible: !searchInput.text
                            }

                            onTextChanged: {
                                root.searchQuery = text;
                                root.updateFilter();
                            }

                            Keys.onEscapePressed: Qt.quit()
                            Keys.onReturnPressed: root.copyAndClose(root.currentItem)
                            Keys.onEnterPressed: root.copyAndClose(root.currentItem)

                            Keys.onRightPressed: {
                                if (root.filteredItems.length === 0) return;
                                root.selectedIndex = Math.min(root.filteredItems.length - 1, root.selectedIndex + 1);
                                emojiGrid.positionViewAtIndex(root.selectedIndex, GridView.Contain);
                            }
                            Keys.onLeftPressed: {
                                if (root.filteredItems.length === 0) return;
                                root.selectedIndex = Math.max(0, root.selectedIndex - 1);
                                emojiGrid.positionViewAtIndex(root.selectedIndex, GridView.Contain);
                            }
                            Keys.onDownPressed: {
                                if (root.filteredItems.length === 0) return;
                                root.selectedIndex = Math.min(root.filteredItems.length - 1, root.selectedIndex + root.gridCols);
                                emojiGrid.positionViewAtIndex(root.selectedIndex, GridView.Contain);
                            }
                            Keys.onUpPressed: {
                                if (root.filteredItems.length === 0) return;
                                root.selectedIndex = Math.max(0, root.selectedIndex - root.gridCols);
                                emojiGrid.positionViewAtIndex(root.selectedIndex, GridView.Contain);
                            }
                        }

                        Text {
                            visible: searchInput.text.length > 0
                            text: "󰅖"
                            color: root.cMuted
                            font.family: root.barFont
                            font.pixelSize: 13
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -4
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    searchInput.text = "";
                                    searchInput.forceActiveFocus();
                                }
                            }
                        }
                    }
                }

                // ── CATEGORY PILLS ──
                Flickable {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
                    contentWidth: catRow.implicitWidth
                    contentHeight: 28
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Row {
                        id: catRow
                        spacing: 6
                        anchors.verticalCenter: parent.verticalCenter

                        Repeater {
                            model: root.categoryTabs
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool isActive: root.selectedCategory === modelData.match

                                height: 24
                                width: catLbl.implicitWidth + 18
                                radius: 12
                                color: isActive ? root.cAccent : (catMa.containsMouse ? root.cHover : "transparent")
                                border.width: 1
                                border.color: isActive ? root.cAccent : root.cBorder
                                Behavior on color { ColorAnimation { duration: 110 } }

                                Text {
                                    id: catLbl
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: parent.isActive ? root.cOnAccent : root.cText
                                    font.family: root.barFont
                                    font.pixelSize: 10
                                    font.bold: parent.isActive
                                }

                                MouseArea {
                                    id: catMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.selectedCategory = modelData.match;
                                        root.updateFilter();
                                        searchInput.forceActiveFocus();
                                    }
                                }
                            }
                        }
                    }
                }

                // ── EMOJI GRID ──
                GridView {
                    id: emojiGrid
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    cellWidth: Math.floor(width / root.gridCols)
                    cellHeight: 46
                    model: root.filteredItems

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                        width: 4
                        contentItem: Rectangle { radius: 2; color: root.cMuted; opacity: 0.45 }
                    }

                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        readonly property bool isSelected: root.selectedIndex === index

                        width: emojiGrid.cellWidth - 4
                        height: emojiGrid.cellHeight - 4
                        radius: 10
                        color: isSelected ? "#30ffffff" : (emMa.containsMouse ? root.cHover : "transparent")
                        border.width: isSelected ? 1 : 0
                        border.color: "#55ffffff"

                        Text {
                            anchors.centerIn: parent
                            text: modelData.emoji
                            font.pixelSize: 24
                        }

                        MouseArea {
                            id: emMa
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onEntered: root.selectedIndex = index
                            onClicked: root.copyAndClose(modelData)
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        visible: root.filteredItems.length === 0
                        text: root.selectedCategory === "__recent__" ? "No recent emojis yet" : "No matching emojis"
                        color: root.cMuted
                        font.family: root.barFont
                        font.pixelSize: 12
                    }
                }

                // ── FOOTER PREVIEW BAR ──
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    radius: 10
                    color: root.cSurface
                    border.width: 1
                    border.color: root.cBorder

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 10

                        Text {
                            text: root.currentItem ? root.currentItem.emoji : "✨"
                            font.pixelSize: 20
                        }

                        Text {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: root.currentItem ? root.currentItem.name : "Type to search"
                            color: root.cText
                            font.family: root.barFont
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                        }

                        Text {
                            text: "Enter copy · Esc close"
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
