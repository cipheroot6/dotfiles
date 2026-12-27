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
    property int cooldownSeconds: 0
    property string errorMessage: ""
    property string lastIntruderPhoto: ""
    property string pendingIntruderPhoto: ""
    property bool capsLockOn: false
    signal intruderTriggered()
    property int audioVolume: (Pipewire.defaultAudioSink && Pipewire.defaultAudioSink.audio)
        ? Math.round(Pipewire.defaultAudioSink.audio.volume * 100)
        : 0
    property bool audioMuted: (Pipewire.defaultAudioSink && Pipewire.defaultAudioSink.audio)
        ? Pipewire.defaultAudioSink.audio.muted
        : false
    property date now: new Date()
    property var snItems: []

    // System stats state (mirrors quickbar rail)
    property real cpuUsage: 0
    property real ramUsage: 0
    property real diskUsage: 0
    property real tempC: 0
    property real fanRpm: -1
    property real gpuUsage: -1
    property real psysWatts: -1
    property real batteryWatts: -1
    property string batteryPowerStatus: ""
    property bool acPlugged: false
    property string powerWatts: "0.0W"
    property real prevCpuTotal: 0
    property real prevCpuIdle: 0
    property real prevGpuRc6Ms: -1
    property real prevGpuTimeMs: 0
    property real prevPsysEnergyUj: -1
    property real prevPsysTimeMs: 0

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

    // System stats polling (mirrors quickbar rail, 10s interval)
    Timer {
        interval: 10000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: {
            if (!statsProc.running)
                statsProc.running = true;
        }
    }

    Process {
        id: statsProc
        command: ["sh", "-c",
            "awk 'NR==1{print \"cpu\",$2,$3,$4,$5,$6,$7,$8,$9,$10} $1==\"MemTotal:\"{t=$2} $1==\"MemAvailable:\"{a=$2} END{print \"mem\",t,a}' /proc/stat /proc/meminfo; " +
            "df -kP / | awk 'NR==2{print \"disk\",$2,$4}'; " +
            "t=\"\"; " +
            "for d in /sys/class/hwmon/hwmon*; do " +
            "  case $(cat \"$d/name\" 2>/dev/null) in coretemp|k10temp|zenpower|acpitz) [ -r \"$d/temp1_input\" ] && t=\"$d/temp1_input\" && break;; esac; " +
            "done; " +
            "if [ -z \"$t\" ]; then " +
            "  for z in /sys/class/thermal/thermal_zone*; do " +
            "    case $(cat \"$z/type\" 2>/dev/null) in x86_pkg_temp|TCPU|acpitz) [ -r \"$z/temp\" ] && t=\"$z/temp\" && break;; esac; " +
            "  done; " +
            "fi; " +
            "[ -n \"$t\" ] && awk '{print \"temp\", $1/1000}' \"$t\"; " +
            "for f in /sys/class/hwmon/hwmon*/fan*_input; do " +
            "  [ -r \"$f\" ] || continue; rpm=$(cat \"$f\" 2>/dev/null); [ -n \"$rpm\" ] || continue; " +
            "  echo \"fan $rpm\"; break; " +
            "done; " +
            "if command -v nvidia-smi >/dev/null 2>&1; then " +
            "  nvidia-smi --query-gpu=utilization.gpu --format=csv,noheader,nounits 2>/dev/null | head -n1 | awk '{if(NF>=1) printf \"gpu %s\\n\", $1}'; " +
            "else " +
            "  gbusy=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -n1); " +
            "  if [ -n \"$gbusy\" ] && [ -r \"$gbusy\" ]; then echo \"gpu $(cat \"$gbusy\")\"; " +
            "  else " +
            "    rc6=$(ls /sys/class/drm/card*/gt/gt0/rc6_residency_ms 2>/dev/null | head -n1); " +
            "    if [ -n \"$rc6\" ] && [ -r \"$rc6\" ]; then echo \"gpu_rc6 $(cat \"$rc6\") $(date +%s%3N)\"; fi; " +
            "  fi; " +
            "fi; " +
            "psys=$(grep -l '^psys$' /sys/class/powercap/intel-rapl:*/name 2>/dev/null | head -n1); " +
            "if [ -n \"$psys\" ] && [ -r \"${psys%/*}/energy_uj\" ]; then " +
            "  echo \"psys $(cat \"${psys%/*}/energy_uj\") $(date +%s%3N)\"; " +
            "fi; " +
            "for b in /sys/class/power_supply/BAT*; do " +
            "  [ -d \"$b\" ] || continue; " +
            "  st=$(cat \"$b/status\" 2>/dev/null); " +
            "  ac=$(grep -h '^1$' /sys/class/power_supply/AC*/online /sys/class/power_supply/ucsi-source-psy-*/online 2>/dev/null | head -n1); " +
            "  bw=\"0.00\"; " +
            "  if [ -r \"$b/power_now\" ]; then " +
            "    bw=$(awk '{w=$1/1000000; if(w<0)w=-w; printf \"%.2f\", w}' \"$b/power_now\"); " +
            "  elif [ -r \"$b/current_now\" ] && [ -r \"$b/voltage_now\" ]; then " +
            "    bw=$(awk 'NR==FNR{c=$1; next} {w=(c*$1)/1000000000000; if(w<0)w=-w; printf \"%.2f\", w}' \"$b/current_now\" \"$b/voltage_now\"); " +
            "  fi; " +
            "  echo \"bat $bw ${st:-Unknown} ${ac:-0}\"; break; " +
            "done"
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const lines = text.trim().split(/\r?\n/);
                for (let i = 0; i < lines.length; i++) {
                    const p = lines[i].trim().split(/\s+/);
                    if (p.length < 2) continue;
                    if (p[0] === "cpu" && p.length >= 6) {
                        let total = 0;
                        for (let j = 1; j < p.length; j++) total += Number(p[j]) || 0;
                        const idle = (Number(p[4]) || 0) + (Number(p[5]) || 0);
                        if (root.prevCpuTotal > 0 && total > root.prevCpuTotal) {
                            const dt = total - root.prevCpuTotal;
                            const di = idle - root.prevCpuIdle;
                            root.cpuUsage = Math.max(0, Math.min(100, ((dt - di) / dt) * 100));
                        }
                        root.prevCpuTotal = total;
                        root.prevCpuIdle = idle;
                    } else if (p[0] === "mem" && p.length >= 3) {
                        const totalMem = Number(p[1]) || 0;
                        const availMem = Number(p[2]) || 0;
                        if (totalMem > 0)
                            root.ramUsage = Math.max(0, Math.min(100, ((totalMem - availMem) / totalMem) * 100));
                    } else if (p[0] === "disk" && p.length >= 3) {
                        const totalDisk = Number(p[1]) || 0;
                        const availDisk = Number(p[2]) || 0;
                        if (totalDisk > 0)
                            root.diskUsage = Math.max(0, Math.min(100, ((totalDisk - availDisk) / totalDisk) * 100));
                    } else if (p[0] === "temp") {
                        const rawT = Number(p[1]);
                        if (!isNaN(rawT)) root.tempC = rawT;
                    } else if (p[0] === "fan") {
                        const rpm = Number(p[1]);
                        root.fanRpm = isNaN(rpm) ? -1 : rpm;
                    } else if (p[0] === "gpu") {
                        const gUsage = Number(p[1]);
                        if (!isNaN(gUsage)) root.gpuUsage = Math.max(0, Math.min(1, gUsage / 100));
                    } else if (p[0] === "gpu_rc6" && p.length >= 3) {
                        const rc6Ms = Number(p[1]);
                        const timeMs = Number(p[2]);
                        if (!isNaN(rc6Ms) && !isNaN(timeMs)) {
                            if (root.prevGpuRc6Ms >= 0 && rc6Ms >= root.prevGpuRc6Ms && timeMs > root.prevGpuTimeMs) {
                                const dt = timeMs - root.prevGpuTimeMs;
                                const dRc6 = rc6Ms - root.prevGpuRc6Ms;
                                root.gpuUsage = Math.max(0, Math.min(1, 1.0 - (dRc6 / dt)));
                            }
                            root.prevGpuRc6Ms = rc6Ms;
                            root.prevGpuTimeMs = timeMs;
                        }
                    } else if (p[0] === "psys" && p.length >= 3) {
                        const energyUj = Number(p[1]);
                        const timeMs = Number(p[2]);
                        if (!isNaN(energyUj) && !isNaN(timeMs)) {
                            if (root.prevPsysEnergyUj >= 0 && energyUj >= root.prevPsysEnergyUj && timeMs > root.prevPsysTimeMs) {
                                root.psysWatts = ((energyUj - root.prevPsysEnergyUj) / 1000000.0) / ((timeMs - root.prevPsysTimeMs) / 1000.0);
                            }
                            root.prevPsysEnergyUj = energyUj;
                            root.prevPsysTimeMs = timeMs;
                        }
                    } else if (p[0] === "bat" && p.length >= 4) {
                        const bw = Number(p[1]);
                        root.batteryWatts = isNaN(bw) ? -1 : bw;
                        root.acPlugged = p[p.length - 1] === "1";
                        root.batteryPowerStatus = p.slice(2, p.length - 1).join(" ");
                    }
                }
                const onBatteryDraw = (!root.acPlugged || root.batteryPowerStatus === "Discharging") && root.batteryWatts >= 0;
                if (onBatteryDraw) {
                    root.powerWatts = root.batteryWatts.toFixed(1) + "W";
                } else if (root.psysWatts >= 0) {
                    root.powerWatts = root.psysWatts.toFixed(1) + "W";
                } else if (root.batteryWatts >= 0) {
                    root.powerWatts = root.batteryWatts.toFixed(1) + "W";
                }
            }
        }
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
                if (root.failCount > 0) {
                    Quickshell.execDetached([
                        "notify-send", "-u", "critical",
                        "Lockscreen Intrusion Alert",
                        root.failCount + " failed unlock attempt(s) recorded. Snapshots & log saved in ~/.local/state/quickshell/intruders/"
                    ]);
                }
                sessionLock.locked = false;
                Qt.quit();
            } else {
                root.failCount += 1;
                root.password = "";
                root.cooldownSeconds = 10;
                root.errorMessage = (result === PamResult.MaxTries)
                    ? "Too many failed attempts"
                    : (root.failCount === 1
                        ? "󰦝 ACCESS DENIED · ATTEMPT #1"
                        : "󰦝 INTRUSION LOGGED · ATTEMPT #" + root.failCount);

                // Silent intruder log + webcam snapshot + share photo to phone
                const ts = Qt.formatDateTime(new Date(), "yyyy-MM-dd_HH-mm-ss");
                const dir = root.homeDir + "/.local/state/quickshell/intruders";
                const img = dir + "/intruder_" + ts + "_attempt" + root.failCount + ".jpg";
                const logLine = ts + " | failed_attempt=" + root.failCount + " | user=" + root.userName;
                root.pendingIntruderPhoto = img;
                if (!intruderCaptureProc.running) {
                    intruderCaptureProc.command = [
                        "sh", "-c",
                        "mkdir -p \"$1\" && printf '%s\\n' \"$2\" >> \"$1/attempts.log\" && " +
                        "if [ -e /dev/video0 ] && command -v ffmpeg >/dev/null 2>&1; then " +
                        "  timeout 4 ffmpeg -loglevel error -y -f v4l2 -i /dev/video0 -vf 'select=gte(n\\,2)' -vframes 1 -q:v 2 \"$3\" >/dev/null 2>&1 || true; " +
                        "fi; " +
                        "if [ -s \"$3\" ] && command -v kdeconnect-cli >/dev/null 2>&1; then " +
                        "  for id in $(kdeconnect-cli -a --id-only 2>/dev/null); do " +
                        "    kdeconnect-cli -d \"$id\" --share \"$3\" >/dev/null 2>&1 || true; " +
                        "  done; " +
                        "fi",
                        "sh", dir, logLine, img
                    ];
                    intruderCaptureProc.running = true;
                }

                // Phone ping via KDE Connect
                Quickshell.execDetached([
                    "sh", "-c",
                    "if command -v kdeconnect-cli >/dev/null 2>&1; then " +
                    "  msg=\"Lockscreen alert: failed unlock attempt #$1 on $(hostname)\"; " +
                    "  for id in $(kdeconnect-cli -a --id-only 2>/dev/null); do " +
                    "    kdeconnect-cli -d \"$id\" --ping-msg \"$msg\" >/dev/null 2>&1 || true; " +
                    "  done; " +
                    "fi",
                    "sh", String(root.failCount)
                ]);

                // Audio deterrent (warning chime on 1-2, alarm on 3+)
                const soundFile = (root.failCount >= 3)
                    ? "/usr/share/sounds/freedesktop/stereo/alarm-clock-elapsed.oga"
                    : "/usr/share/sounds/freedesktop/stereo/dialog-warning.oga";
                Quickshell.execDetached([
                    "sh", "-c",
                    "if [ -r \"$1\" ]; then " +
                    "  pw-play \"$1\" >/dev/null 2>&1 || paplay \"$1\" >/dev/null 2>&1 || true; " +
                    "fi",
                    "sh", soundFile
                ]);

                root.intruderTriggered();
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

    Process {
        id: intruderCaptureProc
        onExited: {
            if (root.pendingIntruderPhoto.length > 0)
                root.lastIntruderPhoto = "file://" + root.pendingIntruderPhoto;
        }
    }

    Timer {
        id: cooldownTimer
        interval: 1000
        running: root.cooldownSeconds > 0
        repeat: true
        onTriggered: {
            if (root.cooldownSeconds > 0)
                root.cooldownSeconds -= 1;
        }
    }

    function submitPassword() {
        if (root.authenticating || root.cooldownSeconds > 0 || root.password.length === 0)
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
                    enabled: !root.authenticating && root.cooldownSeconds === 0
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

                Connections {
                    target: root
                    function onIntruderTriggered() {
                        shakeAnim.restart();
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
                                style: Text.Raised
                                styleColor: "#77000000"
                            }
                            Text {
                                text: root.audioMuted ? "Muted" : (root.audioVolume + "%")
                                color: root.cText
                                font.family: root.uiFont
                                font.pixelSize: 11
                                font.bold: true
                                style: Text.Raised
                                styleColor: "#77000000"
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
                                style: Text.Raised
                                styleColor: "#77000000"
                            }
                            Text {
                                text: batRow.pct + "%"
                                color: root.cText
                                font.family: root.uiFont
                                font.pixelSize: 11
                                font.bold: true
                                style: Text.Raised
                                styleColor: "#77000000"
                            }
                        }
                    }
                }

                // =============================================================
                // CENTER: STYLISH FROSTED HYBRID CLOCK + ANURATI DAY & DATE
                // =============================================================
                Column {
                    id: clockCol
                    anchors.centerIn: parent
                    spacing: 18

                    transform: Translate {
                        id: clockShake
                        x: 0
                    }

                    SequentialAnimation {
                        id: shakeAnim
                        NumberAnimation { target: clockShake; property: "x"; to: -18; duration: 45; easing.type: Easing.OutQuad }
                        NumberAnimation { target: clockShake; property: "x"; to: 16; duration: 55; easing.type: Easing.InOutQuad }
                        NumberAnimation { target: clockShake; property: "x"; to: -12; duration: 55; easing.type: Easing.InOutQuad }
                        NumberAnimation { target: clockShake; property: "x"; to: 8; duration: 50; easing.type: Easing.InOutQuad }
                        NumberAnimation { target: clockShake; property: "x"; to: -4; duration: 45; easing.type: Easing.InOutQuad }
                        NumberAnimation { target: clockShake; property: "x"; to: 0; duration: 45; easing.type: Easing.OutQuad }
                    }

                    // Layered frosted-glass precision analog watch face
                    Item {
                        id: analogClock
                        width: 248
                        height: 248
                        anchors.horizontalCenter: parent.horizontalCenter

                        readonly property int hours: root.now.getHours()
                        readonly property int minutes: root.now.getMinutes()

                        // Subtle outer ambient halo ring
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width + 12
                            height: parent.height + 12
                            radius: width / 2
                            color: "transparent"
                            border.width: 1
                            border.color: root.errorMessage.length > 0
                                ? Qt.rgba(root.cDanger.r, root.cDanger.g, root.cDanger.b, 0.45)
                                : Qt.rgba(root.cBorder.r, root.cBorder.g, root.cBorder.b, 0.45)
                        }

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
                                blur: 0.72
                                blurMax: 48
                                brightness: -0.14
                            }
                        }

                        // Clear liquid glass dial surface + subtle specular inner rim
                        Rectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: root.cPanelBg
                            border.width: 1.5
                            border.color: root.errorMessage.length > 0 ? root.cDanger : root.cBorderStrong
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: parent.width - 4
                            height: parent.height - 4
                            radius: width / 2
                            color: "transparent"
                            border.width: 1
                            border.color: Qt.rgba(1, 1, 1, 0.22)
                        }

                        // Inner concentric precision ring
                        Rectangle {
                            anchors.centerIn: parent
                            width: 172
                            height: 172
                            radius: width / 2
                            color: "transparent"
                            border.width: 1
                            border.color: Qt.rgba(root.cBorder.r, root.cBorder.g, root.cBorder.b, 0.35)
                        }

                        // 60 minute ticks (12 major hour markers + 48 subtle minute ticks)
                        Repeater {
                            model: 60
                            delegate: Item {
                                required property int index
                                width: analogClock.width
                                height: analogClock.height
                                rotation: index * 6

                                readonly property bool isCardinal: (index % 15 === 0)
                                readonly property bool isHour: (index % 5 === 0)

                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: isCardinal ? 9 : (isHour ? 10 : 12)
                                    width: isCardinal ? 2.5 : (isHour ? 1.5 : 1)
                                    height: isCardinal ? 13 : (isHour ? 9 : 4)
                                    radius: width / 2
                                    color: isCardinal ? root.cAccent : (isHour ? root.cText : Qt.rgba(root.cMuted.r, root.cMuted.g, root.cMuted.b, 0.55))
                                }
                            }
                        }

                        // Cardinal numerals (12, 3, 6, 9)
                        Text {
                            anchors.top: parent.top
                            anchors.topMargin: 27
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "12"
                            color: root.cText
                            font.family: displayFont.name
                            font.pixelSize: 14
                            font.letterSpacing: 1
                        }
                        Text {
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 27
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "6"
                            color: root.cText
                            font.family: displayFont.name
                            font.pixelSize: 14
                        }
                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 29
                            anchors.verticalCenter: parent.verticalCenter
                            text: "9"
                            color: root.cText
                            font.family: displayFont.name
                            font.pixelSize: 14
                        }
                        Text {
                            anchors.right: parent.right
                            anchors.rightMargin: 29
                            anchors.verticalCenter: parent.verticalCenter
                            text: "3"
                            color: root.cText
                            font.family: displayFont.name
                            font.pixelSize: 14
                        }

                        // Hour hand with counterweight tail
                        Item {
                            anchors.fill: parent
                            rotation: ((analogClock.hours % 12) + analogClock.minutes / 60.0) * 30.0

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.verticalCenter
                                anchors.bottomMargin: -14
                                width: 5
                                height: 74
                                radius: 2.5
                                color: root.cAccent
                            }
                        }

                        // Minute hand with counterweight tail
                        Item {
                            anchors.fill: parent
                            rotation: analogClock.minutes * 6.0

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.verticalCenter
                                anchors.bottomMargin: -18
                                width: 2.5
                                height: 108
                                radius: 1.25
                                color: root.cText
                            }
                        }

                        // Layered center jewel pin
                        Rectangle {
                            anchors.centerIn: parent
                            width: 11
                            height: 11
                            radius: 5.5
                            color: root.cAccent
                            border.width: 2
                            border.color: root.cBaseDeep
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 3
                            height: 3
                            radius: 1.5
                            color: root.cBaseDeep
                        }
                    }

                    // Anurati Day + Date
                    Column {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8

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

                        // Thin accent divider
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 72
                            height: 1
                            color: Qt.rgba(root.cAccent.r, root.cAccent.g, root.cAccent.b, 0.35)
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: Qt.formatDate(root.now, "dd MMMM yyyy").toUpperCase()
                            color: root.cSubtext
                            font.family: displayFont.name
                            font.pixelSize: 17
                            font.letterSpacing: 5
                            style: Text.Raised
                            styleColor: "#88000000"
                        }
                    }

                    // Minimal status line (only shown when verifying, cooldown, error, or Caps Lock)
                    Text {
                        visible: root.authenticating || root.cooldownSeconds > 0 || root.errorMessage.length > 0 || root.capsLockOn
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: {
                            if (root.authenticating) return "Verifying...";
                            if (root.cooldownSeconds > 0) return (root.errorMessage.length > 0 ? root.errorMessage + " · " : "") + "WAIT " + root.cooldownSeconds + "s";
                            if (root.errorMessage.length > 0) return root.errorMessage;
                            if (root.capsLockOn) return "󰘲 Caps Lock is ON";
                            return "";
                        }
                        color: {
                            if (root.cooldownSeconds > 0 || root.errorMessage.length > 0) return root.cDanger;
                            if (root.capsLockOn) return root.cWarn;
                            return root.cSubtext;
                        }
                        font.family: root.uiFont
                        font.pixelSize: 11
                        font.bold: root.cooldownSeconds > 0 || root.errorMessage.length > 0
                        font.letterSpacing: (root.cooldownSeconds > 0 || root.errorMessage.length > 0) ? 1.5 : 0
                        style: Text.Raised
                        styleColor: "#88000000"
                    }
                }

                // =============================================================
                // RIGHT EDGE: FROSTED SYSTEM STATS RAIL (CPU, RAM, DISK, GPU, TEMP, FAN, POWER)
                // =============================================================
                Rectangle {
                    id: sysStatsRail
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.rightMargin: 20
                    width: 56
                    height: sysStatsCol.implicitHeight + 28
                    radius: 22
                    color: root.cOverlayBg
                    border.width: 1
                    border.color: root.cBorder

                    Column {
                        id: sysStatsCol
                        anchors.centerIn: parent
                        spacing: 14

                        Repeater {
                            model: [
                                { icon: "󰻠", value: Math.round(root.cpuUsage) + "%" },
                                { icon: "", value: Math.round(root.ramUsage) + "%" },
                                { icon: "󰋊", value: Math.round(root.diskUsage) + "%" },
                                { icon: "󰢮", value: root.gpuUsage >= 0 ? Math.round(root.gpuUsage * 100) + "%" : "—" },
                                { icon: "󰔏", value: root.tempC > 0 ? Math.round(root.tempC) + "°" : "—" },
                                { icon: "󰈐", value: root.fanRpm >= 0 ? (Math.floor(root.fanRpm / 100) / 10).toFixed(1) : "—" },
                                { icon: "󱐋", value: root.powerWatts.replace("W", "") }
                            ]
                            delegate: Column {
                                required property var modelData
                                anchors.horizontalCenter: parent.horizontalCenter
                                spacing: 2

                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.icon
                                    color: root.cAccent
                                    font.family: root.uiFont
                                    font.pixelSize: 14
                                    style: Text.Raised
                                    styleColor: "#77000000"
                                }

                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: sysStatsRail.width - 6
                                    horizontalAlignment: Text.AlignHCenter
                                    text: modelData.value
                                    color: root.cText
                                    font.family: root.uiFont
                                    font.pixelSize: 11
                                    fontSizeMode: Text.HorizontalFit
                                    minimumPixelSize: 8
                                    font.weight: Font.DemiBold
                                    style: Text.Raised
                                    styleColor: "#77000000"
                                }
                            }
                        }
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

                // =============================================================
                // BOTTOM-RIGHT: CAPTURED INTRUDER SNAPSHOT CARD
                // =============================================================
                Rectangle {
                    visible: root.lastIntruderPhoto.length > 0
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.margins: 24
                    width: 176
                    height: 192
                    radius: root.uiRounding
                    color: root.cPanelBg
                    border.width: 1.5
                    border.color: Qt.rgba(root.cDanger.r, root.cDanger.g, root.cDanger.b, 0.70)
                    clip: true

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 8

                        ClippingRectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 10
                            color: root.cBaseDeep
                            border.width: 1
                            border.color: Qt.rgba(root.cDanger.r, root.cDanger.g, root.cDanger.b, 0.45)

                            Image {
                                anchors.fill: parent
                                source: root.lastIntruderPhoto
                                fillMode: Image.PreserveAspectCrop
                                mirror: true
                                smooth: true
                                asynchronous: true
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: "󰄀 CAPTURED · #" + root.failCount
                            color: root.cDanger
                            font.family: root.uiFont
                            font.pixelSize: 11
                            font.bold: true
                            font.letterSpacing: 1
                        }
                    }
                }
            }
        }
    }
}
