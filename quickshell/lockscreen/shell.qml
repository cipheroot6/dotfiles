import QtQuick
import QtQuick.Layouts
import QtQuick.Effects
import Quickshell
import Quickshell.Io
import Quickshell.Wayland
import Quickshell.Widgets
import Quickshell.Services.Pam
import Quickshell.Services.Mpris
import Quickshell.Services.Pipewire
import Quickshell.Services.UPower
import "core"
import "island"

ShellRoot {
    id: root

    // Centralized theme (live-synced from ~/.config/theme/generated/quickshell.json)
    property color cBase: "#10121a"
    property color cBaseDeep: "#090b10"
    property color cPanelBg: "#4710121a"
    property color cOverlayBg: "#3d10121a"
    property color cBorder: "#33e6eaf2"
    property color cBorderStrong: "#7affffff"
    property color cSurface: "#24ffffff"
    property color cSurfaceHover: "#33ffffff"
    property color cText: "#e6eaf2"
    property color cSubtext: "#9ca3b8"
    property color cMuted: "#6c7388"
    property color cAccent: "#ffffff"
    property color cOnAccent: "#10121a"
    property color cDanger: "#f38ba8"
    property color cSuccess: "#a6e3a1"
    property color cWarn: "#f9e2af"
    property string uiFont: "JetBrainsMono Nerd Font Propo"
    property int uiRounding: 16

    readonly property string homeDir: Quickshell.env("HOME") || "/home/cipheroot"
    readonly property string userName: Quickshell.env("USER") || "user"
    property string wallpaperPath: "file://" + homeDir + "/.config/backgrounds/shaded.png"

    // Shared auth state across all monitor surfaces
    property string password: ""
    property string pendingPassword: ""
    property bool respondedThisTurn: false
    property bool authenticating: false
    property int failCount: 0
    property string errorMessage: ""
    property bool capsLockOn: false
    property int audioVolume: (Pipewire.defaultAudioSink && Pipewire.defaultAudioSink.audio)
        ? Math.round(Pipewire.defaultAudioSink.audio.volume * 100)
        : 0
    property bool audioMuted: (Pipewire.defaultAudioSink && Pipewire.defaultAudioSink.audio)
        ? Pipewire.defaultAudioSink.audio.muted
        : false
    property date now: new Date()
    property var snItems: []

    readonly property var fixedLiveTypeOrder: ["timer", "pomodoro", "stopwatch", "snooze", "alarm"]
    readonly property var orderedLiveItems: {
        const list = [];
        for (let i = 0; i < snItems.length; i++) {
            if (snItems[i])
                list.push(snItems[i]);
        }
        list.sort((a, b) => {
            const ra = fixedLiveTypeOrder.indexOf(String(a.type || ""));
            const rb = fixedLiveTypeOrder.indexOf(String(b.type || ""));
            return (ra >= 0 ? ra : fixedLiveTypeOrder.length) - (rb >= 0 ? rb : fixedLiveTypeOrder.length);
        });
        return list;
    }

    FileView {
        id: sidenotchLiveFile
        path: root.homeDir + "/.local/state/quickshell/sidenotch-live.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const obj = JSON.parse(String(text() || "").trim());
                root.snItems = (obj && Array.isArray(obj.items)) ? obj.items : [];
            } catch (e) {
                root.snItems = [];
            }
        }
    }

    MediaLyricsBridge {
        id: mediaBridge
    }

    readonly property bool isLyricsPlaying: mediaBridge.activePlayer !== null && mediaBridge.activePlayer.playbackState === MprisPlaybackState.Playing
    readonly property bool hasAvailableLyrics: isLyricsPlaying && (mediaBridge.hasPrimaryLyrics || mediaBridge.ytCaption !== "" || mediaBridge.displayText !== "")
    readonly property bool showLyricsCapsule: hasAvailableLyrics
    readonly property bool showTimersCapsule: orderedLiveItems.length > 0

    PwObjectTracker {
        objects: Pipewire.defaultAudioSink ? [Pipewire.defaultAudioSink] : []
    }

    FontLoader {
        id: displayFont
        source: "file://" + root.homeDir + "/.config/quickshell/hyprquickpaper/assets/fonts/anurati-regular.otf"
    }

    FileView {
        id: themeFile
        path: root.homeDir + "/.config/theme/generated/quickshell.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const th = JSON.parse(String(text() || "").trim());
                if (!th) return;
                if (th.base) root.cBase = th.base;
                if (th.baseDeep) root.cBaseDeep = th.baseDeep;
                if (th.panelBg) root.cPanelBg = th.panelBg;
                if (th.overlayBg) root.cOverlayBg = th.overlayBg;
                if (th.border) root.cBorder = th.border;
                if (th.borderStrong) root.cBorderStrong = th.borderStrong;
                if (th.surface) root.cSurface = th.surface;
                if (th.surfaceHover) root.cSurfaceHover = th.surfaceHover;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cSubtext = th.subtext;
                if (th.muted) root.cMuted = th.muted;
                if (th.accent) root.cAccent = th.accent;
                if (th.onAccent) root.cOnAccent = th.onAccent;
                if (th.danger) root.cDanger = th.danger;
                if (th.success) root.cSuccess = th.success;
                if (th.warn) root.cWarn = th.warn;
                if (th.fontUi) root.uiFont = th.fontUi;
                if (th.rounding) root.uiRounding = th.rounding;
            } catch (e) {}
        }
    }

    FileView {
        id: wallpaperFile
        path: root.homeDir + "/.cache/hyprquickpaper/current_wallpaper"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            const p = String(text() || "").trim();
            if (p.length > 0)
                root.wallpaperPath = p.startsWith("file://") ? p : ("file://" + p);
        }
    }

    // Update clock once every 10s (0 FPS between ticks, no second hand)
    Timer {
        interval: 10000
        running: true
        repeat: true
        onTriggered: root.now = new Date()
    }

    Process {
        id: capsProc
        command: ["sh", "-c", "cat /sys/class/leds/*capslock*/brightness 2>/dev/null | head -n1"]
        stdout: SplitParser {
            onRead: data => {
                const v = data.trim();
                if (v === "1") root.capsLockOn = true;
                else if (v === "0") root.capsLockOn = false;
            }
        }
    }

    function checkCapsLock() {
        capsProc.running = true;
    }

    Component.onCompleted: {
        capsProc.running = true;
    }

    // Prefer local players over KDE Connect, ignore playerctld
    readonly property var activePlayer: {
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
            ?? local.find(p => p.playbackState === MprisPlaybackState.Paused)
            ?? remote.find(p => p.playbackState === MprisPlaybackState.Paused)
            ?? null;
    }

    PamContext {
        id: pam
        config: "login"
        user: root.userName

        onPamMessage: {
            if (responseRequired && !root.respondedThisTurn && root.pendingPassword.length > 0) {
                root.respondedThisTurn = true;
                const pw = root.pendingPassword;
                root.pendingPassword = "";
                pam.respond(pw);
            }
        }

        onResponseRequiredChanged: {
            if (responseRequired && !root.respondedThisTurn && root.pendingPassword.length > 0) {
                root.respondedThisTurn = true;
                const pw = root.pendingPassword;
                root.pendingPassword = "";
                pam.respond(pw);
            }
        }

        onCompleted: result => {
            root.authenticating = false;
            root.pendingPassword = "";
            root.respondedThisTurn = false;

            if (result === PamResult.Success) {
                sessionLock.locked = false;
                Qt.quit();
            } else {
                root.failCount += 1;
                root.password = "";
                root.errorMessage = (result === PamResult.MaxTries)
                    ? "Too many failed attempts"
                    : "Incorrect password (" + root.failCount + ")";
            }
        }

        onError: err => {
            root.authenticating = false;
            root.pendingPassword = "";
            root.respondedThisTurn = false;
            root.password = "";
            root.errorMessage = "Auth error: " + PamError.toString(err);
        }
    }

    function submitPassword() {
        if (root.authenticating || root.password.length === 0)
            return;
        root.errorMessage = "";
        root.authenticating = true;
        root.respondedThisTurn = false;
        root.pendingPassword = root.password;

        if (!pam.start()) {
            root.authenticating = false;
            root.pendingPassword = "";
            root.errorMessage = "Failed to start PAM";
        }
    }

    WlSessionLock {
        id: sessionLock
        locked: true

        WlSessionLockSurface {
            color: root.cBaseDeep

            Item {
                id: surfaceRoot
                anchors.fill: parent
                focus: true

                Component.onCompleted: hiddenInput.forceActiveFocus()

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.BlankCursor
                    onClicked: hiddenInput.forceActiveFocus()
                }

                // Hidden password capture (no visible password field)
                TextInput {
                    id: hiddenInput
                    width: 1
                    height: 1
                    opacity: 0
                    echoMode: TextInput.Password
                    enabled: !root.authenticating
                    text: root.password

                    onTextChanged: {
                        if (root.password !== text) {
                            root.password = text;
                            if (root.errorMessage.length > 0 && text.length > 0)
                                root.errorMessage = "";
                        }
                    }

                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_CapsLock)
                            root.checkCapsLock();
                    }
                    Keys.onReturnPressed: root.submitPassword()
                    Keys.onEnterPressed: root.submitPassword()
                    Keys.onEscapePressed: {
                        root.password = "";
                        root.errorMessage = "";
                    }
                }

                // Live wallpaper with frosted glass blur
                Image {
                    id: bgImage
                    anchors.fill: parent
                    source: root.wallpaperPath
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    visible: false
                }

                MultiEffect {
                    anchors.fill: parent
                    source: bgImage
                    blurEnabled: true
                    blur: 0.45
                    blurMax: 32
                    saturation: -0.05
                    brightness: -0.15
                }

                // Subtle dark vignette matching Clear Frosted Glass
                Rectangle {
                    anchors.fill: parent
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: Qt.rgba(root.cBaseDeep.r, root.cBaseDeep.g, root.cBaseDeep.b, 0.35) }
                        GradientStop { position: 0.5; color: Qt.rgba(root.cBase.r, root.cBase.g, root.cBase.b, 0.22) }
                        GradientStop { position: 1.0; color: Qt.rgba(root.cBaseDeep.r, root.cBaseDeep.g, root.cBaseDeep.b, 0.55) }
                    }
                }

                // =============================================================
                // TOP-CENTER: DYNAMIC ISLAND LYRICS LAYER
                // =============================================================
                Rectangle {
                    id: lyricsCapsule
                    visible: root.showLyricsCapsule
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.topMargin: 12
                    width: Math.max(220, lyricsLayer.preferredWidth)
                    height: 38
                    radius: 19
                    color: "#000000"
                    border.width: 1
                    border.color: root.cBorder
                    clip: true

                    SwipeLyricsLayer {
                        id: lyricsLayer
                        lyricText: mediaBridge.displayText
                        timeText: ""
                        textPixelSize: UserConfig.bodyFontSize
                        minimumWidth: 220
                        maximumWidth: 640
                        transitionProgress: 2
                        showCondition: root.showLyricsCapsule
                        showSecondaryText: false
                    }
                }

                // =============================================================
                // TOP-RIGHT: LIVE TIMERS LAYER
                // =============================================================
                Rectangle {
                    id: timersCapsule
                    visible: root.showTimersCapsule
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: 20
                    width: Math.max(156, timersLayer.preferredWidth)
                    height: 38
                    radius: 19
                    color: "#000000"
                    border.width: 1
                    border.color: root.cBorder
                    clip: true

                    SwipeLiveTimersLayer {
                        id: timersLayer
                        items: root.orderedLiveItems
                        textPixelSize: UserConfig.bodyFontSize
                        minimumWidth: 156
                        maximumWidth: 640
                        transitionProgress: 0
                        showCondition: root.showTimersCapsule
                    }
                }

                // =============================================================
                // TOP-LEFT: AUDIO % + BATTERY PILLS
                // =============================================================
                RowLayout {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.margins: 20
                    spacing: 8

                    Rectangle {
                        implicitWidth: audioRow.implicitWidth + 20
                        implicitHeight: 32
                        radius: 16
                        color: root.cOverlayBg
                        border.width: 1
                        border.color: root.cBorder

                        RowLayout {
                            id: audioRow
                            anchors.centerIn: parent
                            spacing: 6
                            Text {
                                text: root.audioMuted ? "󰝟" : (root.audioVolume >= 50 ? "󰕾" : (root.audioVolume > 0 ? "󰖀" : "󰕿"))
                                color: root.audioMuted ? root.cDanger : root.cAccent
                                font.family: root.uiFont
                                font.pixelSize: 13
                            }
                            Text {
                                text: root.audioMuted ? "Muted" : (root.audioVolume + "%")
                                color: root.cText
                                font.family: root.uiFont
                                font.pixelSize: 11
                                font.bold: true
                            }
                        }
                    }

                    Rectangle {
                        visible: UPower.displayDevice && UPower.displayDevice.isLaptopBattery
                        implicitWidth: batRow.implicitWidth + 20
                        implicitHeight: 32
                        radius: 16
                        color: root.cOverlayBg
                        border.width: 1
                        border.color: root.cBorder

                        RowLayout {
                            id: batRow
                            anchors.centerIn: parent
                            spacing: 6

                            readonly property int pct: UPower.displayDevice ? Math.round(UPower.displayDevice.percentage * 100) : 0
                            readonly property bool charging: UPower.displayDevice && (UPower.displayDevice.state === UPowerDeviceState.Charging || UPower.displayDevice.state === UPowerDeviceState.FullyCharged)

                            Text {
                                text: batRow.charging ? "󰂄" : (batRow.pct > 80 ? "󰁹" : batRow.pct > 50 ? "󰁿" : batRow.pct > 20 ? "󰁼" : "󰁺")
                                color: batRow.charging ? root.cSuccess : (batRow.pct <= 20 ? root.cDanger : root.cAccent)
                                font.family: root.uiFont
                                font.pixelSize: 13
                            }
                            Text {
                                text: batRow.pct + "%"
                                color: root.cText
                                font.family: root.uiFont
                                font.pixelSize: 11
                                font.bold: true
                            }
                        }
                    }
                }

                // =============================================================
                // CENTER: FROSTED ANALOG CLOCK CIRCLE + ANURATI DAY & DATE (0 FPS)
                // =============================================================
                Column {
                    id: clockCol
                    anchors.centerIn: parent
                    spacing: 22

                    // Bigger frosted-glass analog clock circle
                    Item {
                        id: analogClock
                        width: 224
                        height: 224
                        anchors.horizontalCenter: parent.horizontalCenter

                        readonly property int hours: root.now.getHours()
                        readonly property int minutes: root.now.getMinutes()

                        ClippingRectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: "transparent"

                            ShaderEffectSource {
                                id: clockBgGrab
                                anchors.fill: parent
                                sourceItem: bgImage
                                sourceRect: Qt.rect(
                                    (surfaceRoot.width - analogClock.width) / 2,
                                    clockCol.y + analogClock.y,
                                    analogClock.width,
                                    analogClock.height
                                )
                                visible: false
                            }

                            MultiEffect {
                                anchors.fill: parent
                                source: clockBgGrab
                                blurEnabled: true
                                blur: 1.0
                                blurMax: 64
                                brightness: -0.08
                            }
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: root.cPanelBg
                            border.width: 1
                            border.color: root.errorMessage.length > 0 ? root.cDanger : root.cBorderStrong
                        }

                        // 12 hour markers
                        Repeater {
                            model: 12
                            delegate: Item {
                                required property int index
                                width: analogClock.width
                                height: analogClock.height
                                rotation: index * 30

                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: 12
                                    width: (index % 3 === 0) ? 2.5 : 1
                                    height: (index % 3 === 0) ? 12 : 7
                                    radius: 1
                                    color: (index % 3 === 0) ? root.cText : root.cMuted
                                }
                            }
                        }

                        // Hour hand
                        Item {
                            anchors.fill: parent
                            rotation: ((analogClock.hours % 12) + analogClock.minutes / 60.0) * 30.0

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.verticalCenter
                                anchors.bottomMargin: -5
                                width: 4.5
                                height: 60
                                radius: 2.25
                                color: root.cAccent
                            }
                        }

                        // Minute hand
                        Item {
                            anchors.fill: parent
                            rotation: analogClock.minutes * 6.0

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.verticalCenter
                                anchors.bottomMargin: -7
                                width: 2.5
                                height: 84
                                radius: 1.25
                                color: root.cText
                            }
                        }

                        // Center pin
                        Rectangle {
                            anchors.centerIn: parent
                            width: 9
                            height: 9
                            radius: 4.5
                            color: root.cAccent
                            border.width: 1.5
                            border.color: root.cBase
                        }
                    }

                    // Anurati Day + Date (no card behind text)
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 6

                        Text {
                            id: dayText
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: Qt.formatDate(root.now, "dddd").toUpperCase()
                            color: root.cText
                            font.family: displayFont.name
                            font.pixelSize: 40
                            font.letterSpacing: 10
                            style: Text.Raised
                            styleColor: "#88000000"
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: Qt.formatDate(root.now, "dd MMMM yyyy").toUpperCase()
                            color: root.cSubtext
                            font.family: displayFont.name
                            font.pixelSize: 18
                            font.letterSpacing: 5
                            style: Text.Raised
                            styleColor: "#88000000"
                        }
                    }

                    // Minimal status line (only shown when verifying, error, or Caps Lock)
                    Text {
                        visible: root.authenticating || root.errorMessage.length > 0 || root.capsLockOn
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: {
                            if (root.authenticating) return "Verifying...";
                            if (root.errorMessage.length > 0) return root.errorMessage;
                            if (root.capsLockOn) return "󰘲 Caps Lock is ON";
                            return "";
                        }
                        color: {
                            if (root.errorMessage.length > 0) return root.cDanger;
                            if (root.capsLockOn) return root.cWarn;
                            return root.cSubtext;
                        }
                        font.family: root.uiFont
                        font.pixelSize: 11
                    }
                }

                // =============================================================
                // BOTTOM-LEFT: SQUARE FROSTED MUSIC CARD (0 FPS, NO CONTROLS)
                // =============================================================
                Rectangle {
                    visible: root.activePlayer !== null
                    anchors.left: parent.left
                    anchors.bottom: parent.bottom
                    anchors.margins: 24
                    width: 164
                    height: 164
                    radius: root.uiRounding
                    color: root.cPanelBg
                    border.width: 1
                    border.color: root.cBorder
                    clip: true

                    // Subtle static ambient album-art tint (0 FPS)
                    Image {
                        id: cardAmbientSource
                        anchors.fill: parent
                        source: root.activePlayer && root.activePlayer.trackArtUrl ? root.activePlayer.trackArtUrl : ""
                        fillMode: Image.PreserveAspectCrop
                        visible: false
                    }

                    MultiEffect {
                        anchors.fill: parent
                        source: cardAmbientSource
                        visible: cardAmbientSource.status === Image.Ready
                        opacity: 0.20
                        blurEnabled: true
                        blur: 0.8
                        blurMax: 32
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 8

                        // Sharp square thumbnail (no MultiEffect shader)
                        ClippingRectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 10
                            color: root.cSurface
                            border.width: 1
                            border.color: root.cBorder

                            Image {
                                anchors.fill: parent
                                source: root.activePlayer && root.activePlayer.trackArtUrl ? root.activePlayer.trackArtUrl : ""
                                fillMode: Image.PreserveAspectCrop
                                smooth: true
                                mipmap: true
                                asynchronous: true
                            }
                        }

                        // Song title below thumbnail
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: root.activePlayer ? (root.activePlayer.trackTitle || "Unknown Track") : ""
                            color: root.cText
                            font.family: root.uiFont
                            font.pixelSize: 11
                            font.bold: true
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
}
