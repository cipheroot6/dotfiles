import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Effects
import Quickshell
import Quickshell.Io
import Quickshell.Services.Mpris

Item {
    id: popupRoot

    property bool active: false
    property bool externalSurface: false
    property string barFont: "JetBrainsMono Nerd Font Propo"

    // Monochrome frosted-glass palette matching quickbar rice
    readonly property color cBg: "#c810121a"
    readonly property color cBorder: "#24e6eaf2"
    readonly property color cSurface: "#16ffffff"
    readonly property color cSurfaceHover: "#28ffffff"
    readonly property color cTrack: "#1effffff"
    readonly property color cText: "#e6eaf2"
    readonly property color cSubtext: "#9ca3b8"
    readonly property color cMuted: "#778099"
    readonly property color cAccent: "#ffffff"
    readonly property color cAccentSoft: "#e6eaf2"
    readonly property color cOnAccent: "#10121a"

    implicitWidth: 500
    implicitHeight: 420
    width: implicitWidth
    height: implicitHeight

    // Active MPRIS player selection — prefer local players over KDE Connect
    readonly property var targetPlayer: {
        const list = Mpris.players.values;
        if (!list || list.length === 0) return null;
        const real = [];
        for (let i = 0; i < list.length; i++) {
            const p = list[i];
            if (p && !(p.dbusName || "").includes("playerctld"))
                real.push(p);
        }
        const local = real.filter(p => !(p.dbusName || "").includes("kdeconnect."));
        const remote = real.filter(p => (p.dbusName || "").includes("kdeconnect."));
        return local.find(p => p.playbackState === MprisPlaybackState.Playing)
            ?? remote.find(p => p.playbackState === MprisPlaybackState.Playing)
            ?? local[0]
            ?? remote[0]
            ?? null;
    }

    readonly property bool hasPlayer: targetPlayer !== null
    readonly property bool isPlaying: hasPlayer && targetPlayer.playbackState === MprisPlaybackState.Playing
    readonly property string trackTitle: (hasPlayer && targetPlayer.trackTitle) ? targetPlayer.trackTitle : "Nothing playing"
    readonly property string trackArtist: (hasPlayer && targetPlayer.trackArtist) ? targetPlayer.trackArtist : "Unknown artist"
    readonly property string playerIdentity: {
        if (!hasPlayer) return "Offline";
        return targetPlayer.identity || targetPlayer.desktopEntry || "Media";
    }
    readonly property string artUrl: (hasPlayer && targetPlayer.trackArtUrl) ? String(targetPlayer.trackArtUrl) : ""
    readonly property real trackLength: (hasPlayer && targetPlayer.length > 0) ? targetPlayer.length : 0

    property real livePosition: 0
    property bool isSeeking: false

    // Audio output device info
    property string deviceIcon: "󰓃"
    property string deviceName: "Speaker"

    readonly property string eqScript: Quickshell.env("HOME") + "/.config/quickshell/quickbar/scripts/eq-apply.sh"

    Process {
        id: sinkInfoProc
        command: [popupRoot.eqScript, "device"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const lines = text.trim().split("\n");
                if (lines.length >= 2) {
                    popupRoot.deviceIcon = lines[0].trim() || "󰓃";
                    popupRoot.deviceName = lines[1].trim() || "Speaker";
                }
            }
        }
    }

    // Ring visualizer driven by cava when popup is open and playing
    readonly property int visBarCount: 44
    property var visLevels: new Array(44).fill(0)
    property real bassLevel: 0

    Process {
        id: cavaRingProc
        running: popupRoot.active && popupRoot.isPlaying
        command: ["sh", "-c",
            "cfg=$(mktemp /tmp/qb-cava-XXXXXX.conf); " +
            "trap 'rm -f \"$cfg\"' EXIT; " +
            "cat > \"$cfg\" <<EOF\n" +
            "[general]\n" +
            "bars = 44\n" +
            "framerate = 30\n" +
            "autosens = 1\n" +
            "[output]\n" +
            "method = raw\n" +
            "raw_target = /dev/stdout\n" +
            "data_format = ascii\n" +
            "ascii_max_range = 100\n" +
            "bar_delimiter = 59\n" +
            "EOF\n" +
            "exec cava -p \"$cfg\" 2>/dev/null"
        ]
        stdout: SplitParser {
            onRead: (line) => {
                const parts = line.trim().split(";");
                if (parts.length < 16) return;
                const arr = new Array(popupRoot.visBarCount);
                let bassSum = 0;
                for (let i = 0; i < popupRoot.visBarCount; i++) {
                    const v = i < parts.length ? (parseInt(parts[i], 10) || 0) : 0;
                    const norm = Math.max(0, Math.min(1, v / 100.0));
                    arr[i] = norm;
                    if (i < 5) bassSum += norm;
                }
                popupRoot.visLevels = arr;
                popupRoot.bassLevel = Math.min(1, bassSum / 5.0);
                visCanvas.requestPaint();
            }
        }
    }

    // Sync position timer
    Timer {
        interval: 250
        repeat: true
        running: popupRoot.active && popupRoot.hasPlayer && !popupRoot.isSeeking
        triggeredOnStart: true
        onTriggered: {
            if (popupRoot.targetPlayer) {
                if (typeof popupRoot.targetPlayer.positionChanged === "function")
                    popupRoot.targetPlayer.positionChanged();
                popupRoot.livePosition = popupRoot.targetPlayer.position;
            }
        }
    }

    function formatTime(sec) {
        const s = Math.max(0, Math.floor(sec || 0));
        const m = Math.floor(s / 60);
        const r = s % 60;
        return String(m).padStart(2, "0") + ":" + String(r).padStart(2, "0");
    }

    // Equalizer state & presets (matches Serpantinum exactly)
    readonly property var eqPresets: ({
        "Flat": [0, 0, 0, 0, 0, 0, 0, 0, 0, 0],
        "Bass": [5, 7, 5, 2, 1, 0, 0, 0, 1, 2],
        "Treble": [-2, -1, 0, 1, 2, 3, 4, 5, 6, 6],
        "Vocal": [-2, -1, 1, 3, 5, 5, 4, 2, 1, 0],
        "Pop": [2, 4, 2, 0, 1, 2, 4, 2, 1, 2],
        "Rock": [5, 4, 2, -1, -2, -1, 2, 4, 5, 6],
        "Jazz": [3, 3, 1, 1, 1, 1, 2, 1, 2, 3],
        "Classic": [0, 1, 2, 2, 2, 2, 1, 2, 3, 4]
    })

    readonly property var eqLabels: ["31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"]
    property var eqBands: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    property string eqPreset: "Flat"

    readonly property string eqStatePath: Quickshell.env("HOME") + "/.local/state/quickbar/eq_state.json"

    Process {
        id: eqLoadProc
        command: ["sh", "-c", "cat \"$1\" 2>/dev/null || echo ''", "_", popupRoot.eqStatePath]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const raw = text.trim();
                if (!raw) return;
                try {
                    const obj = JSON.parse(raw);
                    if (Array.isArray(obj.bands) && obj.bands.length === 10) {
                        popupRoot.eqBands = obj.bands.map(Number);
                    }
                    if (typeof obj.preset === "string" && obj.preset) {
                        popupRoot.eqPreset = obj.preset;
                    }
                } catch (e) {}
            }
        }
    }

    Process { id: eqSaveProc }

    Process {
        id: eqSyncProc
        command: [popupRoot.eqScript, "init"]
    }

    Timer {
        id: eqDebounceTimer
        interval: 120
        repeat: false
        onTriggered: popupRoot.saveEqState()
    }

    function saveEqState() {
        const cmd = [popupRoot.eqScript, "apply"];
        for (let i = 0; i < 10; i++) {
            cmd.push(String(popupRoot.eqBands[i] !== undefined ? popupRoot.eqBands[i] : 0));
        }
        cmd.push(popupRoot.eqPreset || "Custom");
        eqSaveProc.running = false;
        eqSaveProc.command = cmd;
        eqSaveProc.running = true;
    }

    function applyPreset(name) {
        const vals = eqPresets[name];
        if (!vals) return;
        eqDebounceTimer.stop();
        eqBands = vals.slice();
        eqPreset = name;
        saveEqState();
    }

    function setBandValue(idx, val) {
        const next = eqBands.slice();
        next[idx] = Math.max(-12, Math.min(12, Math.round(val)));
        eqBands = next;
        eqPreset = "Custom";
        eqDebounceTimer.restart();
    }

    onActiveChanged: {
        if (active) {
            sinkInfoProc.running = true;
            if (targetPlayer) livePosition = targetPlayer.position;
        } else {
            visLevels = new Array(visBarCount).fill(0);
            bassLevel = 0;
            visCanvas.requestPaint();
        }
    }

    Component.onCompleted: {
        eqLoadProc.running = true;
        sinkInfoProc.running = true;
        eqSyncProc.running = true;
    }

    // Main card background
    Rectangle {
        id: card
        anchors.fill: parent
        radius: 18
        color: popupRoot.externalSurface ? "transparent" : popupRoot.cBg
        border.width: popupRoot.externalSurface ? 0 : 1
        border.color: popupRoot.cBorder

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 0

            // ── TOP SECTION: Vinyl cover + Track metadata & controls ──
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 152
                spacing: 16

                // Vinyl cover art + ring visualizer
                Item {
                    id: coverHost
                    Layout.preferredWidth: 152
                    Layout.preferredHeight: 152
                    Layout.alignment: Qt.AlignVCenter

                    readonly property real artRadius: 62

                    // Soft monochrome outer glow while playing
                    Rectangle {
                        anchors.centerIn: parent
                        width: coverHost.artRadius * 2 + 12 + popupRoot.bassLevel * 10
                        height: width
                        radius: width / 2
                        color: popupRoot.cAccent
                        opacity: popupRoot.isPlaying ? (0.10 + popupRoot.bassLevel * 0.12) : 0.0
                        Behavior on opacity { NumberAnimation { duration: 180 } }
                        layer.enabled: popupRoot.active && opacity > 0.01
                        layer.effect: MultiEffect {
                            blurEnabled: true
                            blurMax: 28
                            blur: 1.0
                        }
                    }

                    // Circular cava bar visualizer
                    Canvas {
                        id: visCanvas
                        anchors.fill: parent
                        visible: popupRoot.active
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            if (!popupRoot.isPlaying) return;
                            const cx = width / 2;
                            const cy = height / 2;
                            const r0 = coverHost.artRadius + 1;
                            const maxLen = 13;
                            const n = popupRoot.visBarCount;
                            ctx.lineCap = "round";
                            ctx.lineWidth = 2.5;
                            for (let i = 0; i < n; i++) {
                                const lvl = popupRoot.visLevels[i] || 0;
                                if (lvl < 0.04) continue;
                                const angle = (i / n) * Math.PI * 2 - Math.PI / 2;
                                const len = 1.5 + Math.pow(lvl, 1.15) * maxLen;
                                ctx.strokeStyle = "rgba(230, 234, 242, " + (0.28 + lvl * 0.62).toFixed(2) + ")";
                                ctx.beginPath();
                                ctx.moveTo(cx + Math.cos(angle) * r0, cy + Math.sin(angle) * r0);
                                ctx.lineTo(cx + Math.cos(angle) * (r0 + len), cy + Math.sin(angle) * (r0 + len));
                                ctx.stroke();
                            }
                        }
                    }

                    // Spinning vinyl disc
                    Rectangle {
                        id: vinylDisc
                        anchors.centerIn: parent
                        width: coverHost.artRadius * 2
                        height: width
                        radius: width / 2
                        color: "#1a1c26"
                        border.width: 1
                        border.color: "#2effffff"

                        FrameAnimation {
                            running: popupRoot.active && popupRoot.isPlaying
                            onTriggered: {
                                vinylDisc.rotation = (vinylDisc.rotation + Math.min(frameTime, 0.1) * (360.0 / 26.0)) % 360.0;
                            }
                        }

                        // Circular mask for album art
                        Rectangle {
                            id: artMask
                            anchors.fill: parent
                            radius: width / 2
                            visible: false
                            layer.enabled: popupRoot.active && artImg.status === Image.Ready
                        }

                        Item {
                            anchors.fill: parent
                            visible: artImg.status === Image.Ready
                            layer.enabled: popupRoot.active && artImg.status === Image.Ready
                            layer.effect: MultiEffect {
                                maskEnabled: true
                                maskSource: artMask
                            }

                            Image {
                                id: artImg
                                anchors.fill: parent
                                source: popupRoot.artUrl
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                cache: false
                            }
                        }

                        // Fallback icon when no cover art
                        Text {
                            anchors.centerIn: parent
                            visible: artImg.status !== Image.Ready
                            text: "󰝚"
                            color: popupRoot.cMuted
                            font.pixelSize: 36
                            font.family: popupRoot.barFont
                        }

                        // Subtle vinyl groove rings
                        Repeater {
                            model: [0.90, 0.78, 0.66, 0.54]
                            delegate: Rectangle {
                                required property real modelData
                                anchors.centerIn: parent
                                width: parent.width * modelData
                                height: width
                                radius: width / 2
                                color: "transparent"
                                border.width: 1
                                border.color: "#12ffffff"
                            }
                        }

                        // Center vinyl hub
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width * 0.27
                            height: width
                            radius: width / 2
                            color: "#181a24"
                            border.width: 1.5
                            border.color: "#44e6eaf2"

                            Rectangle {
                                anchors.centerIn: parent
                                width: parent.width * 0.66
                                height: width
                                radius: width / 2
                                color: "#323544"
                                border.width: 1
                                border.color: "#22ffffff"

                                Rectangle {
                                    anchors.centerIn: parent
                                    width: parent.width * 0.42
                                    height: width
                                    radius: width / 2
                                    color: "#090a0f"
                                }
                            }
                        }
                    }
                }

                // Right column: title, artist, pills, progress, controls
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 5

                    // Scrolling song title
                    Item {
                        id: titleClip
                        Layout.fillWidth: true
                        Layout.preferredHeight: 22
                        clip: true

                        Text {
                            id: titleText
                            text: popupRoot.trackTitle
                            color: popupRoot.cText
                            font.family: popupRoot.barFont
                            font.pixelSize: 15
                            font.bold: true
                            anchors.verticalCenter: parent.verticalCenter

                            readonly property real overflow: implicitWidth - titleClip.width

                            SequentialAnimation on x {
                                running: popupRoot.active && titleText.overflow > 6
                                loops: Animation.Infinite
                                onRunningChanged: if (!running) titleText.x = 0
                                PauseAnimation { duration: 1600 }
                                NumberAnimation {
                                    to: -Math.max(0, titleText.overflow + 12)
                                    duration: Math.max(2000, Math.abs(titleText.overflow) * 32)
                                    easing.type: Easing.InOutSine
                                }
                                PauseAnimation { duration: 1400 }
                                NumberAnimation {
                                    to: 0
                                    duration: 900
                                    easing.type: Easing.InOutSine
                                }
                            }
                        }
                    }

                    // Artist
                    Text {
                        Layout.fillWidth: true
                        text: "By " + popupRoot.trackArtist
                        color: popupRoot.cSubtext
                        font.family: popupRoot.barFont
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    // Output device & player pills
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 2
                        spacing: 6

                        Rectangle {
                            height: 20
                            implicitWidth: Math.min(155, devLabel.implicitWidth + 16)
                            radius: 6
                            color: popupRoot.cSurface
                            border.width: 1
                            border.color: popupRoot.cBorder

                            Text {
                                id: devLabel
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, 139)
                                elide: Text.ElideRight
                                text: popupRoot.deviceIcon + " " + popupRoot.deviceName
                                color: popupRoot.cText
                                font.family: popupRoot.barFont
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }
                        }

                        Rectangle {
                            height: 20
                            implicitWidth: Math.min(140, viaLabel.implicitWidth + 16)
                            radius: 6
                            color: popupRoot.cSurface
                            border.width: 1
                            border.color: popupRoot.cBorder

                            Text {
                                id: viaLabel
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, 124)
                                elide: Text.ElideRight
                                text: "Via " + popupRoot.playerIdentity
                                color: popupRoot.cSubtext
                                font.family: popupRoot.barFont
                                font.pixelSize: 10
                                font.weight: Font.DemiBold
                            }
                        }
                    }

                    // Progress bar (seekable)
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 6
                        spacing: 2

                        Item {
                            id: seekTrack
                            Layout.fillWidth: true
                            Layout.preferredHeight: 14

                            readonly property real frac: popupRoot.trackLength > 0
                                ? Math.max(0, Math.min(1, (popupRoot.isSeeking ? seekArea.dragFrac : popupRoot.livePosition / popupRoot.trackLength)))
                                : 0

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                height: 8
                                radius: 4
                                color: popupRoot.cTrack

                                Rectangle {
                                    width: Math.max(height, parent.width * seekTrack.frac)
                                    height: parent.height
                                    radius: 4
                                    color: popupRoot.cAccent
                                }
                            }

                            MouseArea {
                                id: seekArea
                                anchors.fill: parent
                                cursorShape: popupRoot.hasPlayer && popupRoot.targetPlayer.canSeek ? Qt.PointingHandCursor : Qt.ArrowCursor
                                property real dragFrac: 0

                                function updateFrac(mx) {
                                    dragFrac = Math.max(0, Math.min(1, mx / Math.max(1, width)));
                                }

                                onPressed: (mouse) => {
                                    if (!popupRoot.hasPlayer || !popupRoot.targetPlayer.canSeek || popupRoot.trackLength <= 0) return;
                                    popupRoot.isSeeking = true;
                                    updateFrac(mouse.x);
                                }
                                onPositionChanged: (mouse) => {
                                    if (popupRoot.isSeeking) updateFrac(mouse.x);
                                }
                                onReleased: (mouse) => {
                                    if (!popupRoot.isSeeking) return;
                                    updateFrac(mouse.x);
                                    const pos = dragFrac * popupRoot.trackLength;
                                    popupRoot.livePosition = pos;
                                    if (popupRoot.targetPlayer && popupRoot.targetPlayer.canSeek) {
                                        popupRoot.targetPlayer.position = pos;
                                    }
                                    popupRoot.isSeeking = false;
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: popupRoot.formatTime(popupRoot.isSeeking ? seekArea.dragFrac * popupRoot.trackLength : popupRoot.livePosition)
                                color: popupRoot.cText
                                font.family: popupRoot.barFont
                                font.pixelSize: 10
                                font.bold: true
                            }
                            Item { Layout.fillWidth: true }
                            Text {
                                text: popupRoot.formatTime(popupRoot.trackLength)
                                color: popupRoot.cText
                                font.family: popupRoot.barFont
                                font.pixelSize: 10
                                font.bold: true
                            }
                        }
                    }

                    // Transport controls (Prev / Play-Pause / Next)
                    RowLayout {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 4
                        spacing: 12

                        Rectangle {
                            width: 30; height: 30; radius: 8
                            color: prevMa.containsMouse ? popupRoot.cSurfaceHover : popupRoot.cSurface
                            border.width: 1; border.color: popupRoot.cBorder
                            Behavior on color { ColorAnimation { duration: 120 } }
                            Text {
                                anchors.centerIn: parent
                                text: "󰒮"
                                color: prevMa.containsMouse ? popupRoot.cAccent : popupRoot.cSubtext
                                font.family: popupRoot.barFont
                                font.pixelSize: 14
                            }
                            MouseArea {
                                id: prevMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (popupRoot.targetPlayer && popupRoot.targetPlayer.canGoPrevious)
                                        popupRoot.targetPlayer.previous();
                                }
                            }
                        }

                        Rectangle {
                            width: 38; height: 38; radius: 10
                            color: ppMa.containsMouse ? popupRoot.cSurfaceHover : popupRoot.cSurface
                            border.width: 1; border.color: "#33e6eaf2"
                            Behavior on color { ColorAnimation { duration: 120 } }
                            Text {
                                anchors.centerIn: parent
                                text: popupRoot.isPlaying ? "󰏤" : "󰐊"
                                color: popupRoot.cAccent
                                font.family: popupRoot.barFont
                                font.pixelSize: 17
                            }
                            MouseArea {
                                id: ppMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (popupRoot.targetPlayer && popupRoot.targetPlayer.canTogglePlaying)
                                        popupRoot.targetPlayer.togglePlaying();
                                }
                            }
                        }

                        Rectangle {
                            width: 30; height: 30; radius: 8
                            color: nextMa.containsMouse ? popupRoot.cSurfaceHover : popupRoot.cSurface
                            border.width: 1; border.color: popupRoot.cBorder
                            Behavior on color { ColorAnimation { duration: 120 } }
                            Text {
                                anchors.centerIn: parent
                                text: "󰒭"
                                color: nextMa.containsMouse ? popupRoot.cAccent : popupRoot.cSubtext
                                font.family: popupRoot.barFont
                                font.pixelSize: 14
                            }
                            MouseArea {
                                id: nextMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (popupRoot.targetPlayer && popupRoot.targetPlayer.canGoNext)
                                        popupRoot.targetPlayer.next();
                                }
                            }
                        }
                    }
                }
            }

            // ── SEPARATOR ──
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                Layout.topMargin: 12
                Layout.bottomMargin: 10
                color: popupRoot.cBorder
            }

            // ── EQUALIZER HEADER (no Saved button) ──
            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 8

                Text {
                    text: "Equalizer"
                    color: popupRoot.cSubtext
                    font.family: popupRoot.barFont
                    font.pixelSize: 13
                    font.bold: true
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: popupRoot.eqPreset
                    color: popupRoot.cText
                    font.family: popupRoot.barFont
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            // ── 10-BAND EQUALIZER SLIDERS (evenly distributed with Row) ──
            Row {
                id: eqSliderRow
                Layout.fillWidth: true
                Layout.preferredHeight: 118

                Repeater {
                    model: 10
                    delegate: Item {
                        id: bandDelegate
                        required property int index
                        width: eqSliderRow.width / 10
                        height: eqSliderRow.height

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 4

                            Slider {
                                id: eqSlider
                                Layout.fillHeight: true
                                Layout.alignment: Qt.AlignHCenter
                                orientation: Qt.Vertical
                                from: -12
                                to: 12
                                stepSize: 1
                                hoverEnabled: true
                                value: popupRoot.eqBands[bandDelegate.index] !== undefined ? popupRoot.eqBands[bandDelegate.index] : 0

                                Behavior on value {
                                    enabled: !eqSlider.pressed
                                    NumberAnimation { duration: 260; easing.type: Easing.OutQuart }
                                }

                                onMoved: popupRoot.setBandValue(bandDelegate.index, value)
                                onPressedChanged: {
                                    if (!pressed) popupRoot.saveEqState();
                                }

                                background: Rectangle {
                                    x: eqSlider.leftPadding + (eqSlider.availableWidth - width) / 2
                                    y: eqSlider.topPadding
                                    width: 9
                                    height: eqSlider.availableHeight
                                    radius: 5
                                    color: popupRoot.cTrack

                                    Rectangle {
                                        width: parent.width
                                        height: (1 - eqSlider.visualPosition) * parent.height
                                        y: eqSlider.visualPosition * parent.height
                                        radius: 5
                                        color: popupRoot.cAccentSoft
                                    }
                                }

                                handle: Rectangle {
                                    x: eqSlider.leftPadding + (eqSlider.availableWidth - width) / 2
                                    y: eqSlider.topPadding + eqSlider.visualPosition * (eqSlider.availableHeight - height)
                                    width: 14
                                    height: 14
                                    radius: 7
                                    color: eqSlider.pressed || eqSlider.hovered ? popupRoot.cAccent : popupRoot.cText
                                    scale: eqSlider.pressed ? 1.2 : (eqSlider.hovered ? 1.08 : 1.0)
                                    Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutBack } }
                                    Behavior on color { ColorAnimation { duration: 120 } }
                                }
                            }

                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: popupRoot.eqLabels[bandDelegate.index]
                                color: popupRoot.cSubtext
                                font.family: popupRoot.barFont
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }
                    }
                }
            }

            // ── PRESET GRID (2 × 4) ──
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: 10
                spacing: 6

                Repeater {
                    model: [
                        ["Flat", "Bass", "Treble", "Vocal"],
                        ["Pop", "Rock", "Jazz", "Classic"]
                    ]
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: modelData
                            delegate: Rectangle {
                                required property string modelData
                                readonly property bool isSelected: popupRoot.eqPreset === modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 26
                                radius: 7
                                color: isSelected ? popupRoot.cAccent : (presetMa.containsMouse ? popupRoot.cSurfaceHover : popupRoot.cSurface)
                                border.width: 1
                                border.color: isSelected ? popupRoot.cAccent : popupRoot.cBorder
                                Behavior on color { ColorAnimation { duration: 130 } }

                                Text {
                                    anchors.centerIn: parent
                                    text: modelData
                                    color: parent.isSelected ? popupRoot.cOnAccent : popupRoot.cText
                                    font.family: popupRoot.barFont
                                    font.pixelSize: 10
                                    font.bold: true
                                }

                                MouseArea {
                                    id: presetMa
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: popupRoot.applyPreset(modelData)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
