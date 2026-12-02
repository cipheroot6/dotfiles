import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Wayland

Scope {
    id: root

    // Catppuccin Mocha palette (matching hypr/mocha.config)
    readonly property color colCrust:    "#11111b"
    readonly property color colMantle:   "#181825"
    readonly property color colBase:     "#1e1e2e"
    readonly property color colSurface0: "#313244"
    readonly property color colSurface1: "#45475a"
    readonly property color colSurface2: "#585b70"
    readonly property color colOverlay0: "#6c7086"
    readonly property color colSubtext0: "#a6adc8"
    readonly property color colText:     "#cdd6f4"
    readonly property color colMauve:    "#cba6f7"
    readonly property color colBlue:     "#89b4fa"
    readonly property color colLavender: "#b4befe"
    readonly property color colPink:     "#f5c2e7"
    readonly property color colTeal:     "#94e2d5"

    readonly property string homeDir: Quickshell.env("HOME") || "/home/cipheroot"
    readonly property string cacheDir: homeDir + "/.cache/quickshell/wallpaper_changer"
    readonly property string stateFile: cacheDir + "/current"
    readonly property string openOnStart: Quickshell.env("WALLPAPER_OPEN_ON_START") || "0"

    property var allWallpapers: []
    property var filteredWallpapers: []
    property string currentWallpaper: ""
    property string searchQuery: ""
    property int selectedIndex: 0

    // Window & animation state
    property bool windowMounted: false
    property bool pickerOpen: false
    property bool loadedInitialState: false

    function fileUrl(path) {
        if (!path || path.length === 0) return "";
        if (path.startsWith("file://")) return path;
        return "file://" + path;
    }

    function fileName(path) {
        if (!path) return "";
        const idx = path.lastIndexOf("/");
        return idx >= 0 ? path.slice(idx + 1) : path;
    }

    function displayName(path) {
        const name = fileName(path);
        const dot = name.lastIndexOf(".");
        return dot > 0 ? name.slice(0, dot) : name;
    }

    function applyFilter() {
        const q = searchQuery.trim().toLowerCase();
        if (q.length === 0) {
            filteredWallpapers = allWallpapers.slice();
        } else {
            filteredWallpapers = allWallpapers.filter((p) => fileName(p).toLowerCase().includes(q));
        }

        if (filteredWallpapers.length === 0) {
            selectedIndex = -1;
            return;
        }

        const activeIdx = filteredWallpapers.indexOf(currentWallpaper);
        selectedIndex = activeIdx >= 0 ? activeIdx : 0;
    }

    function openPicker() {
        if (allWallpapers.length === 0) {
            scanProc.running = true;
        }
        const idx = filteredWallpapers.indexOf(currentWallpaper);
        if (idx >= 0) selectedIndex = idx;
        else if (filteredWallpapers.length > 0 && selectedIndex < 0) selectedIndex = 0;

        closeTimer.stop();
        windowMounted = true;
        pickerOpen = true;
    }

    function closePicker() {
        if (!pickerOpen && !windowMounted) return;
        pickerOpen = false;
        closeTimer.restart();
    }

    function togglePicker() {
        if (pickerOpen) closePicker();
        else openPicker();
    }

    function setWallpaper(path) {
        if (!path || path.length === 0) return;
        currentWallpaper = path;
        saveProc.command = [
            "sh", "-c",
            "mkdir -p \"$1\" && printf '%s' \"$2\" > \"$3\"",
            "sh", cacheDir, path, stateFile
        ];
        saveProc.running = true;
    }

    function applySelected() {
        if (selectedIndex >= 0 && selectedIndex < filteredWallpapers.length) {
            setWallpaper(filteredWallpapers[selectedIndex]);
            closePicker();
        }
    }

    function stepSelection(delta) {
        const len = filteredWallpapers.length;
        if (len === 0) return;
        selectedIndex = (selectedIndex + delta + len) % len;
    }

    function pickRandom() {
        const len = filteredWallpapers.length;
        if (len === 0) return;
        let next = Math.floor(Math.random() * len);
        if (len > 1 && next === selectedIndex) {
            next = (next + 1) % len;
        }
        selectedIndex = next;
    }

    Timer {
        id: closeTimer
        interval: 250
        repeat: false
        onTriggered: {
            if (!root.pickerOpen) {
                root.windowMounted = false;
                root.searchQuery = "";
                root.applyFilter();
            }
        }
    }

    // Load saved wallpaper on startup
    Process {
        id: readStateProc
        command: ["sh", "-c", "cat \"$1\" 2>/dev/null || true", "sh", root.stateFile]
        running: true
        stdout: StdioCollector {
            onStreamFinished: {
                const saved = text.trim();
                if (saved.length > 0) {
                    root.currentWallpaper = saved;
                }
                root.loadedInitialState = true;
                scanProc.running = true;
            }
        }
    }

    // Scan wallpaper directories
    Process {
        id: scanProc
        command: [
            "sh", "-c",
            "for d in \"$HOME/Pictures/bg\" \"$HOME/.local/share/wallpapers\"; do " +
            "  [ -d \"$d\" ] && find -L \"$d\" -maxdepth 2 -type f \\( -iname '*.jpg' -o -iname '*.jpeg' -o -iname '*.png' -o -iname '*.webp' \\); " +
            "done | awk '!seen[$0]++' | sort"
        ]
        stdout: StdioCollector {
            onStreamFinished: {
                const lines = text.split("\n").map((s) => s.trim()).filter((s) => s.length > 0);
                root.allWallpapers = lines;
                if (root.currentWallpaper.length === 0 && lines.length > 0) {
                    root.setWallpaper(lines[0]);
                }
                root.applyFilter();
                if (root.openOnStart === "1" && !root.pickerOpen && !root.windowMounted) {
                    root.openPicker();
                }
            }
        }
    }

    Process {
        id: saveProc
    }

    IpcHandler {
        target: "wallpaper"

        function toggle() { root.togglePicker(); }
        function open()   { root.openPicker(); }
        function close()  { root.closePicker(); }
        function next()   {
            if (root.allWallpapers.length === 0) return;
            const idx = root.allWallpapers.indexOf(root.currentWallpaper);
            root.setWallpaper(root.allWallpapers[(idx + 1) % root.allWallpapers.length]);
        }
        function prev()   {
            if (root.allWallpapers.length === 0) return;
            const idx = root.allWallpapers.indexOf(root.currentWallpaper);
            const len = root.allWallpapers.length;
            root.setWallpaper(root.allWallpapers[(idx - 1 + len) % len]);
        }
        function random() {
            if (root.allWallpapers.length === 0) return;
            const next = Math.floor(Math.random() * root.allWallpapers.length);
            root.setWallpaper(root.allWallpapers[next]);
        }
        function reload() { scanProc.running = true; }
    }

    // =========================================================================
    // 1. Animated Wallpaper Background Layer (all monitors)
    // =========================================================================
    Variants {
        model: Quickshell.screens

        PanelWindow {
            required property var modelData
            screen: modelData

            WlrLayershell.layer: WlrLayer.Background
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
            exclusionMode: ExclusionMode.Ignore
            color: root.colBase

            anchors {
                top: true
                bottom: true
                left: true
                right: true
            }

            Item {
                id: bgStage
                anchors.fill: parent
                clip: true

                property bool frontIsA: true
                property string targetSource: root.fileUrl(root.currentWallpaper)

                onTargetSourceChanged: {
                    if (!targetSource || targetSource.length === 0) return;
                    if (frontIsA) {
                        if (imgA.source.toString() === targetSource) return;
                        imgB.source = targetSource;
                        if (imgB.status === Image.Ready) transitionToB();
                    } else {
                        if (imgB.source.toString() === targetSource) return;
                        imgA.source = targetSource;
                        if (imgA.status === Image.Ready) transitionToA();
                    }
                }

                function transitionToB() {
                    frontIsA = false;
                    animToA.stop();
                    imgB.z = 2;
                    imgA.z = 1;
                    animToB.restart();
                }

                function transitionToA() {
                    frontIsA = true;
                    animToB.stop();
                    imgA.z = 2;
                    imgB.z = 1;
                    animToA.restart();
                }

                Image {
                    id: imgA
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    smooth: true
                    opacity: 1
                    scale: 1.0
                    transformOrigin: Item.Center
                    onStatusChanged: {
                        if (status === Image.Ready && !bgStage.frontIsA && source.toString() === bgStage.targetSource) {
                            bgStage.transitionToA();
                        }
                    }
                }

                Image {
                    id: imgB
                    anchors.fill: parent
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    smooth: true
                    opacity: 0
                    scale: 1.06
                    transformOrigin: Item.Center
                    onStatusChanged: {
                        if (status === Image.Ready && bgStage.frontIsA && source.toString() === bgStage.targetSource) {
                            bgStage.transitionToB();
                        }
                    }
                }

                ParallelAnimation {
                    id: animToB
                    NumberAnimation { target: imgB; property: "opacity"; from: 0.0; to: 1.0; duration: 680; easing.type: Easing.OutCubic }
                    NumberAnimation { target: imgB; property: "scale";   from: 1.06; to: 1.0; duration: 750; easing.type: Easing.OutCubic }
                    NumberAnimation { target: imgA; property: "opacity"; to: 0.0; duration: 680; easing.type: Easing.OutCubic }
                    NumberAnimation { target: imgA; property: "scale";   to: 1.02; duration: 750; easing.type: Easing.OutCubic }
                }

                ParallelAnimation {
                    id: animToA
                    NumberAnimation { target: imgA; property: "opacity"; from: 0.0; to: 1.0; duration: 680; easing.type: Easing.OutCubic }
                    NumberAnimation { target: imgA; property: "scale";   from: 1.06; to: 1.0; duration: 750; easing.type: Easing.OutCubic }
                    NumberAnimation { target: imgB; property: "opacity"; to: 0.0; duration: 680; easing.type: Easing.OutCubic }
                    NumberAnimation { target: imgB; property: "scale";   to: 1.02; duration: 750; easing.type: Easing.OutCubic }
                }
            }
        }
    }

    // =========================================================================
    // 2. Animated Wallpaper Picker Overlay (focused monitor)
    // =========================================================================
    PanelWindow {
        id: pickerWindow
        visible: root.windowMounted
        screen: {
            const fm = Hyprland.focusedMonitor;
            if (fm) {
                for (let i = 0; i < Quickshell.screens.length; i++) {
                    if (Quickshell.screens[i].name === fm.name)
                        return Quickshell.screens[i];
                }
            }
            return Quickshell.screens.length > 0 ? Quickshell.screens[0] : null;
        }

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.keyboardFocus: root.pickerOpen ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None
        exclusionMode: ExclusionMode.Ignore
        color: "transparent"

        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }

        // Backdrop dim
        Rectangle {
            anchors.fill: parent
            color: root.colCrust
            opacity: root.pickerOpen ? 0.62 : 0.0
            Behavior on opacity {
                NumberAnimation { duration: root.pickerOpen ? 260 : 210; easing.type: Easing.OutCubic }
            }

            MouseArea {
                anchors.fill: parent
                onClicked: root.closePicker()
            }
        }

        // Keyboard controller
        Item {
            id: keyHandler
            anchors.fill: parent
            focus: root.pickerOpen

            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_Escape) {
                    root.closePicker();
                    event.accepted = true;
                } else if (event.key === Qt.Key_Left || (event.key === Qt.Key_H && !searchInput.activeFocus)) {
                    root.stepSelection(-1);
                    event.accepted = true;
                } else if (event.key === Qt.Key_Right || (event.key === Qt.Key_L && !searchInput.activeFocus)) {
                    root.stepSelection(1);
                    event.accepted = true;
                } else if (event.key === Qt.Key_Home) {
                    if (root.filteredWallpapers.length > 0) root.selectedIndex = 0;
                    event.accepted = true;
                } else if (event.key === Qt.Key_End) {
                    if (root.filteredWallpapers.length > 0) root.selectedIndex = root.filteredWallpapers.length - 1;
                    event.accepted = true;
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    root.applySelected();
                    event.accepted = true;
                } else if (event.key === Qt.Key_R && !searchInput.activeFocus) {
                    randomSpin.restart();
                    root.pickRandom();
                    event.accepted = true;
                } else if (event.key === Qt.Key_Slash && !searchInput.activeFocus) {
                    searchInput.forceActiveFocus();
                    event.accepted = true;
                }
            }

            // Main floating panel
            Rectangle {
                id: cardContainer
                width: Math.min(parent.width * 0.84, 1140)
                height: Math.min(parent.height * 0.78, 700)
                anchors.centerIn: parent
                radius: 26
                color: Qt.rgba(0.118, 0.118, 0.180, 0.92) // Catppuccin Mocha base
                border.width: 1.5
                border.color: Qt.rgba(0.796, 0.651, 0.969, 0.35) // Mauve glow

                opacity: root.pickerOpen ? 1.0 : 0.0
                scale: root.pickerOpen ? 1.0 : 0.92
                transform: Translate {
                    y: root.pickerOpen ? 0 : 42
                    Behavior on y {
                        NumberAnimation {
                            duration: root.pickerOpen ? 360 : 210
                            easing.type: root.pickerOpen ? Easing.OutBack : Easing.InCubic
                            easing.overshoot: 1.15
                        }
                    }
                }

                Behavior on opacity {
                    NumberAnimation { duration: root.pickerOpen ? 260 : 190; easing.type: Easing.OutCubic }
                }
                Behavior on scale {
                    NumberAnimation {
                        duration: root.pickerOpen ? 360 : 210
                        easing.type: root.pickerOpen ? Easing.OutBack : Easing.InCubic
                        easing.overshoot: 1.15
                    }
                }

                // Eat clicks inside the card so backdrop doesn't close it
                MouseArea { anchors.fill: parent }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 22
                    spacing: 16

                    // Top bar: Title, search, random, count
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Rectangle {
                            width: 10
                            height: 10
                            radius: 5
                            color: root.colMauve
                        }

                        Text {
                            text: "Wallpapers"
                            color: root.colText
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                        }

                        Rectangle {
                            Layout.leftMargin: 4
                            height: 26
                            width: countText.implicitWidth + 18
                            radius: 13
                            color: root.colSurface0

                            Text {
                                id: countText
                                anchors.centerIn: parent
                                text: root.filteredWallpapers.length > 0
                                      ? ((root.selectedIndex + 1) + " / " + root.filteredWallpapers.length)
                                      : "0 / 0"
                                color: root.colSubtext0
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }
                        }

                        Item { Layout.fillWidth: true }

                        // Search box
                        Rectangle {
                            Layout.preferredWidth: 240
                            height: 36
                            radius: 18
                            color: root.colMantle
                            border.width: 1
                            border.color: searchInput.activeFocus ? root.colMauve : root.colSurface1
                            Behavior on border.color { ColorAnimation { duration: 150 } }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 12
                                spacing: 8

                                Text {
                                    text: "⌕"
                                    color: root.colOverlay0
                                    font.pixelSize: 15
                                }

                                TextInput {
                                    id: searchInput
                                    Layout.fillWidth: true
                                    color: root.colText
                                    font.pixelSize: 13
                                    clip: true
                                    verticalAlignment: TextInput.AlignVCenter
                                    text: root.searchQuery
                                    onTextChanged: {
                                        if (root.searchQuery !== text) {
                                            root.searchQuery = text;
                                            root.applyFilter();
                                        }
                                    }
                                    Keys.onEscapePressed: {
                                        if (text.length > 0) {
                                            text = "";
                                            keyHandler.forceActiveFocus();
                                        } else {
                                            root.closePicker();
                                        }
                                    }
                                    Keys.onReturnPressed: root.applySelected()

                                    Text {
                                        anchors.fill: parent
                                        verticalAlignment: Text.AlignVCenter
                                        text: "Filter wallpapers... (/)"
                                        color: root.colOverlay0
                                        font.pixelSize: 13
                                        visible: !searchInput.text && !searchInput.activeFocus
                                    }
                                }
                            }
                        }

                        // Random button
                        Rectangle {
                            id: randomBtn
                            height: 36
                            width: 102
                            radius: 18
                            color: randomHover.containsMouse ? root.colSurface1 : root.colSurface0
                            border.width: 1
                            border.color: randomHover.containsMouse ? root.colMauve : "transparent"
                            scale: randomHover.pressed ? 0.94 : 1.0
                            Behavior on color { ColorAnimation { duration: 150 } }
                            Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                            RowLayout {
                                anchors.centerIn: parent
                                spacing: 6

                                Text {
                                    id: randomIcon
                                    text: "↻"
                                    color: root.colMauve
                                    font.pixelSize: 15
                                    font.weight: Font.Bold
                                    RotationAnimation on rotation {
                                        id: randomSpin
                                        from: 0
                                        to: 360
                                        duration: 420
                                        easing.type: Easing.OutCubic
                                        running: false
                                    }
                                }

                                Text {
                                    text: "Random"
                                    color: root.colText
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                }
                            }

                            MouseArea {
                                id: randomHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    randomSpin.restart();
                                    root.pickRandom();
                                }
                            }
                        }
                    }

                    // Hero Live Preview
                    Rectangle {
                        id: previewFrame
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        radius: 20
                        color: root.colMantle
                        border.width: 1.5
                        border.color: root.colSurface1
                        clip: true

                        property string previewPath: (root.selectedIndex >= 0 && root.selectedIndex < root.filteredWallpapers.length)
                                                     ? root.filteredWallpapers[root.selectedIndex]
                                                     : ""
                        property bool prevIsA: true

                        onPreviewPathChanged: {
                            const url = root.fileUrl(previewPath);
                            if (prevIsA) {
                                prevB.source = url;
                                if (prevB.status === Image.Ready || url === "") swapToB();
                            } else {
                                prevA.source = url;
                                if (prevA.status === Image.Ready || url === "") swapToA();
                            }
                        }

                        function swapToB() {
                            prevIsA = false;
                            prevFadeA.stop();
                            prevB.z = 2; prevA.z = 1;
                            prevFadeB.restart();
                        }

                        function swapToA() {
                            prevIsA = true;
                            prevFadeB.stop();
                            prevA.z = 2; prevB.z = 1;
                            prevFadeA.restart();
                        }

                        Image {
                            id: prevA
                            anchors.fill: parent
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            smooth: true
                            opacity: 1
                            scale: 1.0
                            onStatusChanged: {
                                if (status === Image.Ready && !previewFrame.prevIsA && source.toString() === root.fileUrl(previewFrame.previewPath)) {
                                    previewFrame.swapToA();
                                }
                            }
                        }

                        Image {
                            id: prevB
                            anchors.fill: parent
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                            smooth: true
                            opacity: 0
                            scale: 1.03
                            onStatusChanged: {
                                if (status === Image.Ready && previewFrame.prevIsA && source.toString() === root.fileUrl(previewFrame.previewPath)) {
                                    previewFrame.swapToB();
                                }
                            }
                        }

                        ParallelAnimation {
                            id: prevFadeB
                            NumberAnimation { target: prevB; property: "opacity"; from: 0; to: 1; duration: 260; easing.type: Easing.OutCubic }
                            NumberAnimation { target: prevB; property: "scale";   from: 1.03; to: 1.0; duration: 320; easing.type: Easing.OutCubic }
                            NumberAnimation { target: prevA; property: "opacity"; to: 0; duration: 260; easing.type: Easing.OutCubic }
                        }

                        ParallelAnimation {
                            id: prevFadeA
                            NumberAnimation { target: prevA; property: "opacity"; from: 0; to: 1; duration: 260; easing.type: Easing.OutCubic }
                            NumberAnimation { target: prevA; property: "scale";   from: 1.03; to: 1.0; duration: 320; easing.type: Easing.OutCubic }
                            NumberAnimation { target: prevB; property: "opacity"; to: 0; duration: 260; easing.type: Easing.OutCubic }
                        }

                        // Subtle bottom gradient overlay with filename + Apply button
                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 76
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: "transparent" }
                                GradientStop { position: 1.0; color: Qt.rgba(0.067, 0.067, 0.106, 0.88) }
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 20
                                anchors.rightMargin: 20
                                anchors.bottomMargin: 8

                                ColumnLayout {
                                    spacing: 2
                                    Text {
                                        text: root.displayName(previewFrame.previewPath) || "No matching wallpapers"
                                        color: root.colText
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        text: previewFrame.previewPath === root.currentWallpaper ? "● Currently active" : "Press Enter or click Apply"
                                        color: previewFrame.previewPath === root.currentWallpaper ? root.colTeal : root.colSubtext0
                                        font.pixelSize: 12
                                    }
                                }

                                Item { Layout.fillWidth: true }

                                Rectangle {
                                    height: 36
                                    width: 112
                                    radius: 18
                                    color: applyHover.containsMouse ? root.colLavender : root.colMauve
                                    scale: applyHover.pressed ? 0.94 : 1.0
                                    visible: previewFrame.previewPath.length > 0
                                    Behavior on color { ColorAnimation { duration: 140 } }
                                    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

                                    Text {
                                        anchors.centerIn: parent
                                        text: "Apply"
                                        color: root.colCrust
                                        font.pixelSize: 13
                                        font.weight: Font.Bold
                                    }

                                    MouseArea {
                                        id: applyHover
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.applySelected()
                                    }
                                }
                            }
                        }

                        // Click preview to apply
                        MouseArea {
                            anchors.fill: parent
                            anchors.bottomMargin: 76
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.applySelected()
                        }
                    }

                    // Horizontal Thumbnail Carousel
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 150

                        ListView {
                            id: carousel
                            anchors.fill: parent
                            orientation: ListView.Horizontal
                            spacing: 12
                            clip: true
                            model: root.filteredWallpapers
                            currentIndex: root.selectedIndex
                            highlightRangeMode: ListView.StrictlyEnforceRange
                            preferredHighlightBegin: (width - 210) / 2
                            preferredHighlightEnd: (width + 210) / 2
                            highlightMoveDuration: 280
                            cacheBuffer: 1200

                            WheelHandler {
                                onWheel: (event) => {
                                    if (event.angleDelta.y > 0 || event.angleDelta.x > 0)
                                        root.stepSelection(-1);
                                    else if (event.angleDelta.y < 0 || event.angleDelta.x < 0)
                                        root.stepSelection(1);
                                }
                            }

                            delegate: Item {
                                id: thumbDelegate
                                required property int index
                                required property string modelData
                                readonly property bool isSelected: index === root.selectedIndex
                                readonly property bool isActive: modelData === root.currentWallpaper

                                width: 210
                                height: 136
                                anchors.verticalCenter: parent ? parent.verticalCenter : undefined
                                z: isSelected ? 10 : 1

                                Rectangle {
                                    id: thumbCard
                                    anchors.fill: parent
                                    anchors.topMargin: 10
                                    anchors.bottomMargin: 6
                                    radius: 14
                                    color: root.colSurface0
                                    clip: true

                                    scale: thumbDelegate.isSelected ? 1.0 : (thumbMouse.containsMouse ? 0.93 : 0.87)
                                    opacity: thumbDelegate.isSelected ? 1.0 : (thumbMouse.containsMouse ? 0.85 : 0.58)
                                    y: thumbDelegate.isSelected ? -6 : 0

                                    border.width: thumbDelegate.isSelected ? 2.5 : (thumbDelegate.isActive ? 2 : 1)
                                    border.color: thumbDelegate.isSelected
                                                  ? root.colMauve
                                                  : (thumbDelegate.isActive ? root.colTeal : root.colSurface1)

                                    Behavior on scale { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                                    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                                    Behavior on y { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                                    Behavior on border.color { ColorAnimation { duration: 180 } }

                                    Image {
                                        anchors.fill: parent
                                        source: root.fileUrl(thumbDelegate.modelData)
                                        sourceSize.width: 420
                                        sourceSize.height: 240
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true
                                        smooth: true
                                    }

                                    // Active dot badge
                                    Rectangle {
                                        visible: thumbDelegate.isActive
                                        anchors.top: parent.top
                                        anchors.right: parent.right
                                        anchors.margins: 8
                                        width: 10
                                        height: 10
                                        radius: 5
                                        color: root.colTeal
                                        border.width: 1.5
                                        border.color: root.colCrust
                                    }

                                    MouseArea {
                                        id: thumbMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (root.selectedIndex === thumbDelegate.index) {
                                                root.applySelected();
                                            } else {
                                                root.selectedIndex = thumbDelegate.index;
                                            }
                                        }
                                        onDoubleClicked: {
                                            root.selectedIndex = thumbDelegate.index;
                                            root.applySelected();
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Footer hints
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16

                        Text {
                            text: "← / →  Navigate    •    Enter  Apply    •    R  Random    •    /  Filter    •    Esc  Close"
                            color: root.colOverlay0
                            font.pixelSize: 12
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }
        }
    }
}
