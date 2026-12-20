import Quickshell
import Quickshell.Bluetooth
import Quickshell.Hyprland
import Quickshell.Io
import Quickshell.Services.Mpris
import Quickshell.Services.Pipewire
import Quickshell.Services.UPower
import Quickshell.Wayland
import QtQuick
import QtQuick.Layouts

ShellRoot {
    id: root

    // Centralized theme (synced live from ~/.config/theme/generated/quickshell.json)
    property color cPillBg: "#7a10121a"
    property color cPillBorder: "#24e6eaf2"
    property color cText: "#e6eaf2"
    property color cMuted: "#9ca3b8"
    property color cAccent: "#ffffff"
    readonly property string wbDir: Quickshell.env("HOME") + "/.config/quickshell/quickbar/scripts"
    property string barFont: "JetBrainsMono Nerd Font Propo"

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
                if (th.barBg) root.cPillBg = th.barBg;
                if (th.border) root.cPillBorder = th.border;
                if (th.text) root.cText = th.text;
                if (th.subtext) root.cMuted = th.subtext;
                if (th.accent) root.cAccent = th.accent;
                if (th.fontUi) root.barFont = th.fontUi;
            } catch (e) {}
        }
    }

    // Module state
    property string activePanel: "" // "" | "mpris" | "weather" | "traffic" | "vpn" | "network" | "battery" | "phone" | "earbuds" | "mirror"
    property bool panelShown: false
    property real popupAnchorX: 140
    // Native MPRIS (0 subprocess spawns)
    readonly property var activeMprisPlayer: {
        const list = Mpris.players.values || [];
        const real = list.filter(p => p && !(p.dbusName || "").includes("playerctld"));
        return real.find(p => p.isPlaying) ?? real[0] ?? null;
    }
    readonly property string mprisStatus: activeMprisPlayer ? (activeMprisPlayer.isPlaying ? "Playing" : "Paused") : "Stopped"
    readonly property string mprisText: (activeMprisPlayer && activeMprisPlayer.isPlaying && activeMprisPlayer.trackTitle)
        ? String(activeMprisPlayer.trackTitle).trim().slice(0, 35)
        : ""
    readonly property string mprisArtist: (activeMprisPlayer && activeMprisPlayer.trackArtist) ? String(activeMprisPlayer.trackArtist).trim() : ""
    readonly property string mprisAlbum: (activeMprisPlayer && activeMprisPlayer.trackAlbum) ? String(activeMprisPlayer.trackAlbum).trim() : ""

    property string weatherText: ""
    property string weatherTooltip: ""
    property string cavaText: ""
    property string trafficText: ""
    property string trafficTooltip: ""
    property real prevNetRx: -1
    property real prevNetTx: -1
    property real prevNetTimeMs: 0
    property string vpnText: ""
    property string netIcon: "󰤨"
    property string netSsid: ""
    property string netIp: ""
    property string netSignal: ""
    property string netIface: ""

    // Native UPower battery (0 subprocess spawns)
    readonly property var upBat: UPower.displayDevice
    readonly property bool hasUpBat: !!upBat && upBat.isPresent
    readonly property int batCap: hasUpBat ? Math.round(upBat.percentage > 1 ? upBat.percentage : upBat.percentage * 100) : 100
    readonly property string batStatus: {
        if (!hasUpBat) return "Full";
        if (upBat.state === UPowerDeviceState.Charging) return "Charging";
        if (upBat.state === UPowerDeviceState.FullyCharged) return "Full";
        if (upBat.state === UPowerDeviceState.Discharging) return "Discharging";
        return "Unknown";
    }
    property string batWatts: "—"
    property string batHealth: "—"
    property string batCycles: "—"
    property string batVoltage: "—"
    property string batTimeEst: "—"
    property string phoneBatText: ""
    property string phoneBatTooltip: ""

    // Native BlueZ Bluetooth connected device / earbuds battery (0 subprocess spawns)
    readonly property var btConnectedDevice: {
        const ad = Bluetooth.defaultAdapter;
        if (!ad || !ad.enabled || !ad.devices) return null;
        const devs = ad.devices.values || [];
        return devs.find(d => d && d.connected && d.batteryAvailable) ?? devs.find(d => d && d.connected) ?? null;
    }
    readonly property string earbudsText: {
        if (!btConnectedDevice) return "";
        if (!btConnectedDevice.batteryAvailable) return "󰥰";
        const raw = btConnectedDevice.battery;
        const pct = Math.round(raw > 1 ? raw : raw * 100);
        return "󰥰 " + pct + "%";
    }
    readonly property string earbudsTooltip: {
        if (!btConnectedDevice) return "";
        const name = btConnectedDevice.name || "Bluetooth";
        if (!btConnectedDevice.batteryAvailable) return name + ": Connected";
        const raw = btConnectedDevice.battery;
        const pct = Math.round(raw > 1 ? raw : raw * 100);
        return name + ": " + pct + "%";
    }

    property string phoneMirrorText: ""
    property string phoneMirrorTooltip: ""

    // Native PipeWire privacy checks (mic / screencast) — 0 subprocess spawns!
    readonly property bool pwMicActive: {
        if (!Pipewire.ready || !Pipewire.nodes) return false;
        const nodes = Pipewire.nodes.values || [];
        for (let i = 0; i < nodes.length; i++) {
            const n = nodes[i];
            if (!n || !n.properties) continue;
            const p = n.properties;
            const mc = String(p["media.class"] || "");
            const capSink = String(p["stream.capture.sink"] || "false");
            if (mc === "Stream/Input/Audio" && capSink !== "true" && n.isStream)
                return true;
        }
        return false;
    }
    readonly property bool pwRecActive: {
        if (!Pipewire.ready || !Pipewire.nodes) return false;
        const nodes = Pipewire.nodes.values || [];
        for (let i = 0; i < nodes.length; i++) {
            const n = nodes[i];
            if (!n || !n.properties) continue;
            const p = n.properties;
            const mc = String(p["media.class"] || "");
            if (mc !== "Stream/Input/Video" && mc !== "Video/Source") continue;
            const role = String(p["media.role"] || "").toLowerCase();
            const nm = String(p["node.name"] || "").toLowerCase();
            const desc = String(p["node.description"] || "").toLowerCase();
            if (role.includes("screen") || /xdpw|portal|screencast|hyprland|wlr|mutter/.test(nm) || /screencast|screen|wayland/.test(desc))
                return true;
        }
        return false;
    }

    property bool shellRecActive: false
    property bool shellMicActive: false
    property bool recActive: false
    property bool micActive: false
    property bool camActive: false
    property bool remoteActive: false
    property bool inputActive: false
    property bool clipActive: false
    property bool privacyPreview: false
    property int masterTick: 0

    readonly property bool showRec: privacyPreview ? true : (shellRecActive || pwRecActive)
    readonly property bool showMic: privacyPreview ? true : (shellMicActive || pwMicActive)

    Timer {
        id: privacyPreviewTimer
        interval: 10000
        repeat: false
        onTriggered: {
            root.privacyPreview = false;
            if (!masterProc.running) masterProc.running = true;
        }
    }

    IpcHandler {
        target: "privacy"
        function preview() {
            root.privacyPreview = true;
            root.recActive = true;
            root.micActive = true;
            root.camActive = true;
            root.remoteActive = true;
            root.inputActive = true;
            root.clipActive = true;
            privacyPreviewTimer.restart();
        }
        function clear() {
            privacyPreviewTimer.stop();
            root.privacyPreview = false;
            if (!masterProc.running) masterProc.running = true;
        }
    }
    property real cpuUsage: 0
    property real ramUsage: 0
    property real ramTotalGB: 0
    property real ramUsedGB: 0
    property real diskUsage: 0
    property real diskTotalGB: 0
    property real diskUsedGB: 0
    property real tempC: 0
    property string cpuFreq: "0.00 GHz"
    property string cpuProcesses: "0/0"
    property real fanRpm: -1
    property real fanMaxRpm: 0
    property real gpuUsage: -1
    property real gpuTemp: -1
    property real gpuFreqMHz: 0
    property real prevGpuRc6Ms: -1
    property real prevGpuTimeMs: 0
    property real systemWatts: -1
    property real batteryWatts: -1
    property string batteryPowerStatus: ""
    property bool acPlugged: false
    readonly property real chargerWatts: {
        if (!acPlugged) return 0;
        const sysW = systemWatts >= 0 ? systemWatts : 0;
        const batW = batteryWatts >= 0 ? batteryWatts : 0;
        if (batteryPowerStatus === "Charging") return sysW + batW;
        if (batteryPowerStatus === "Discharging") return Math.max(0, sysW - batW);
        return sysW;
    }
    property string powerWatts: "0.0W"
    property real prevCpuTotal: 0
    property real prevCpuIdle: 0
    property real prevPsysEnergyUj: -1
    property real prevPsysTimeMs: 0
    property string powerSource: ""
    property bool railHovered: false
    property bool statsCardHovered: false
    property bool statsPanelOpen: false
    property bool railsReady: false

    // Notification center state (synced from notifcenter-status.json)
    property int notifCount: 0
    property bool notifDnd: false
    property bool notifBtnHovered: false

    FileView {
        id: notifStatusFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/notifcenter-status.json"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(text());
                if (parsed && typeof parsed === "object") {
                    root.notifCount = Number(parsed.total || 0);
                    root.notifDnd = Boolean(parsed.dnd);
                }
            } catch (e) {}
        }
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: root.railsReady = true
    }

    Timer {
        id: statsCloseTimer
        interval: 150
        repeat: false
        onTriggered: {
            if (!(root.railHovered && !root.notifBtnHovered) && !root.statsCardHovered)
                root.statsPanelOpen = false;
        }
    }

    function updateStatsHover() {
        if ((railHovered && !notifBtnHovered) || statsCardHovered) {
            statsCloseTimer.stop();
            if (!statsPanelOpen && !masterProc.running)
                masterProc.running = true;
            statsPanelOpen = true;
        } else {
            statsCloseTimer.restart();
        }
    }

    function fmtRate(bytesPerSec) {
        const b = Math.max(0, bytesPerSec);
        if (b >= 1048576) return (b / 1048576).toFixed(1) + "M";
        if (b >= 1024) return (b / 1024).toFixed(0) + "K";
        return Math.round(b) + "B";
    }

    // Single coalesced master process: stats (shared with dynamic_island) + net + vpn + mirror + non-PW privacy
    Process {
        id: masterProc
        command: ["sh", "-c",
            "mkdir -p \"$HOME/.local/state/quickshell\"; " +
            "sf=\"$HOME/.local/state/quickshell/system-stats.txt\"; " +
            "out=$(" +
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
            "  max_f=\"${f%_input}_max\"; max_rpm=0; [ -r \"$max_f\" ] && max_rpm=$(cat \"$max_f\" 2>/dev/null); " +
            "  echo \"fan $rpm ${max_rpm:-0}\"; break; " +
            "done; " +
            "if command -v nvidia-smi >/dev/null 2>&1; then " +
            "  nvidia-smi --query-gpu=utilization.gpu,temperature.gpu --format=csv,noheader,nounits 2>/dev/null | head -n1 | awk -F', *' '{if(NF>=2) printf \"gpu %s %s\\n\", $1, $2}'; " +
            "else " +
            "  gt=\"\"; " +
            "  for d in /sys/class/hwmon/hwmon*; do " +
            "    case $(cat \"$d/name\" 2>/dev/null) in amdgpu|xe|nouveau|i915) [ -r \"$d/temp1_input\" ] && gt=$(awk '{print $1/1000}' \"$d/temp1_input\") && break;; esac; " +
            "  done; " +
            "  [ -n \"$gt\" ] && echo \"gpu_temp $gt\"; " +
            "  gbusy=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -n1); " +
            "  if [ -n \"$gbusy\" ] && [ -r \"$gbusy\" ]; then echo \"gpu $(cat \"$gbusy\")\"; " +
            "  else " +
            "    rc6=$(ls /sys/class/drm/card*/gt/gt0/rc6_residency_ms 2>/dev/null | head -n1); " +
            "    if [ -n \"$rc6\" ] && [ -r \"$rc6\" ]; then " +
            "      cdir=${rc6%/gt/gt0/rc6_residency_ms}; gfreq=0; [ -r \"$cdir/gt_cur_freq_mhz\" ] && gfreq=$(cat \"$cdir/gt_cur_freq_mhz\" 2>/dev/null); " +
            "      echo \"gpu_rc6 $(cat \"$rc6\") $(date +%s%3N) ${gfreq:-0}\"; " +
            "    fi; " +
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
            "done; " +
            "awk '{print \"proc\", $4}' /proc/loadavg; " +
            "cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq 2>/dev/null | awk '{s+=$1; c++} END{if(c>0) printf \"freq %.2f\\n\", s/c/1000000; else exit 1}' || awk '/cpu MHz/{s+=$4; c++} END{if(c>0) printf \"freq %.2f\\n\", s/c/1000}' /proc/cpuinfo" +
            "); " +
            "printf '%s\\n' \"$out\"; " +
            "printf '%s\\n' \"$out\" > \"$sf.tmp\" && mv -f \"$sf.tmp\" \"$sf\"; " +
            "if ip -o link show up 2>/dev/null | grep -q 'wl'; then if iw dev 2>/dev/null | grep -q 'ssid' || nmcli -t -f TYPE,STATE dev 2>/dev/null | grep -q '^wifi:connected'; then echo 'neticon 󰤨'; else echo 'neticon 󰤭'; fi; else echo 'neticon 󰤭'; fi; " +
            "v=$(\"$HOME/.config/quickshell/quickbar/scripts/vpn.sh\" 2>/dev/null); echo \"vpn $v\"; " +
            "m=$(\"$HOME/.config/quickshell/quickbar/scripts/phone_mirror.sh\" 2>/dev/null); [ -n \"$m\" ] && echo \"mirror $m\"; " +
            "rec=0; mic=0; cam=0; rem=0; inp=0; clp=0; " +
            "if pgrep -x 'wl-screenrec|wf-recorder|wayvnc' >/dev/null 2>&1 || pgrep -f '^(gpu-screen-recorder|ffmpeg .*(kmsgrab|x11grab)) ' >/dev/null 2>&1; then rec=1; fi; " +
            "if grep -ql 'state: RUNNING' /proc/asound/card*/pcm*c/sub*/status 2>/dev/null; then mic=1; fi; " +
            "if ls /dev/video* >/dev/null 2>&1 && fuser /dev/video* >/dev/null 2>&1; then cam=1; fi; " +
            "if [ \"$(ss -tn state established '( sport = :22 )' 2>/dev/null | tail -n +2 | wc -l)\" -gt 0 ] || pgrep -x 'rustdesk|sunshine|wayvnc|x11vnc|teamviewer|anydesk' >/dev/null 2>&1; then rem=1; fi; " +
            "for pid in $(fuser /dev/input/event* 2>/dev/null | tr ' ' '\\n' | sort -u); do " +
            "  comm=$(cat \"/proc/$pid/comm\" 2>/dev/null); " +
            "  case \"$comm\" in ''|Hyprland|sway|niri|Xwayland|systemd-logind|seatd|libinput) ;; *) inp=1; break ;; esac; " +
            "done; " +
            "if pgrep -af '^wl-paste .*--watch' 2>/dev/null | grep -vq 'echo clipboard-changed'; then clp=1; fi; " +
            "echo \"priv $rec $mic $cam $rem $inp $clp\""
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
                        if (totalMem > 0) {
                            root.ramUsage = Math.max(0, Math.min(100, ((totalMem - availMem) / totalMem) * 100));
                            root.ramTotalGB = totalMem / 1024 / 1024;
                            root.ramUsedGB = (totalMem - availMem) / 1024 / 1024;
                        }
                    } else if (p[0] === "disk" && p.length >= 3) {
                        const totalDisk = Number(p[1]) || 0;
                        const availDisk = Number(p[2]) || 0;
                        if (totalDisk > 0) {
                            root.diskUsage = Math.max(0, Math.min(100, ((totalDisk - availDisk) / totalDisk) * 100));
                            root.diskTotalGB = totalDisk / 1024 / 1024;
                            root.diskUsedGB = (totalDisk - availDisk) / 1024 / 1024;
                        }
                    } else if (p[0] === "temp") {
                        const rawT = Number(p[1]);
                        if (!isNaN(rawT)) root.tempC = rawT;
                    } else if (p[0] === "proc") {
                        root.cpuProcesses = p[1];
                    } else if (p[0] === "freq") {
                        root.cpuFreq = p[1] + " GHz";
                    } else if (p[0] === "fan") {
                        const rpm = Number(p[1]);
                        root.fanRpm = isNaN(rpm) ? -1 : rpm;
                        if (p.length >= 3) {
                            const maxRpm = Number(p[2]);
                            root.fanMaxRpm = isNaN(maxRpm) ? 0 : maxRpm;
                        }
                    } else if (p[0] === "gpu") {
                        const gUsage = Number(p[1]);
                        if (!isNaN(gUsage)) root.gpuUsage = Math.max(0, Math.min(1, gUsage / 100));
                        if (p.length >= 3) {
                            const gTemp = Number(p[2]);
                            if (!isNaN(gTemp)) root.gpuTemp = gTemp;
                        }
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
                        if (p.length >= 4) {
                            const mhz = Number(p[3]);
                            if (!isNaN(mhz)) root.gpuFreqMHz = mhz;
                        }
                    } else if (p[0] === "gpu_temp") {
                        const gTemp = Number(p[1]);
                        if (!isNaN(gTemp)) root.gpuTemp = gTemp;
                    } else if (p[0] === "psys" && p.length >= 3) {
                        const energyUj = Number(p[1]);
                        const timeMs = Number(p[2]);
                        if (!isNaN(energyUj) && !isNaN(timeMs)) {
                            if (root.prevPsysEnergyUj >= 0 && energyUj >= root.prevPsysEnergyUj && timeMs > root.prevPsysTimeMs) {
                                const w = ((energyUj - root.prevPsysEnergyUj) / 1000000.0) / ((timeMs - root.prevPsysTimeMs) / 1000.0);
                                root.systemWatts = w;
                                root.powerWatts = w.toFixed(1) + "W";
                                root.powerSource = "psys";
                            }
                            root.prevPsysEnergyUj = energyUj;
                            root.prevPsysTimeMs = timeMs;
                        }
                    } else if (p[0] === "bat") {
                        const bw = Number(p[1]);
                        root.batteryWatts = isNaN(bw) ? -1 : bw;
                        if (p.length >= 3) root.batteryPowerStatus = p[2];
                        if (p.length >= 4) root.acPlugged = p[3] === "1";
                        if (root.powerSource !== "psys" && !isNaN(bw)) {
                            root.systemWatts = bw;
                            root.powerWatts = bw.toFixed(1) + "W";
                            root.powerSource = "battery";
                        }
                    } else if (p[0] === "neticon" && p.length >= 2) {
                        root.netIcon = p[1];
                    } else if (p[0] === "vpn") {
                        root.vpnText = lines[i].trim().slice(4).trim();
                    } else if (p[0] === "mirror") {
                        const rawM = lines[i].trim().slice(7).trim();
                        root.phoneMirrorText = root.parseJsonText(rawM);
                        root.phoneMirrorTooltip = root.parseJsonTooltip(rawM);
                    } else if (p[0] === "priv" && p.length >= 7 && !root.privacyPreview) {
                        root.shellRecActive = p[1] === "1";
                        root.shellMicActive = p[2] === "1";
                        root.camActive = p[3] === "1";
                        root.remoteActive = p[4] === "1";
                        root.inputActive = p[5] === "1";
                        root.clipActive = p[6] === "1";
                    }
                }
            }
        }
    }

    Process {
        id: mirrorToggleProc
        command: [root.wbDir + "/mirror.sh", "--toggle"]
    }

    function closePanel() {
        panelShown = false;
        closePanelTimer.restart();
    }

    function togglePanel(name, anchorItem) {
        if (activePanel === name && panelShown) {
            closePanel();
            return;
        }
        closePanelTimer.stop();
        if (name === "phone" || name === "earbuds") {
            popupAnchorX = 10000;
        } else if (anchorItem) {
            const pt = anchorItem.mapToItem(null, anchorItem.width / 2, 0);
            popupAnchorX = pt.x;
        }
        activePanel = name;
        panelShown = true;
        if (name === "battery") batDetailProc.running = true;
        if (name === "network" || name === "traffic") netDetailProc.running = true;
        if (name === "weather") weatherProc.running = true;
        if (name === "phone") phoneBatProc.running = true;
        if (name === "mirror" || name === "vpn") {
            if (!masterProc.running) masterProc.running = true;
        }
    }

    Timer {
        id: closePanelTimer
        interval: 1000
        repeat: false
        onTriggered: {
            if (!root.panelShown && !topMetaball.isVisible) root.activePanel = "";
        }
    }

    IpcHandler {
        target: "quickbar"
        function openPanel(name: string): void {
            if (name === "mpris") root.togglePanel("mpris", mprisPill);
            else if (name === "weather") root.togglePanel("weather", weatherPill);
            else if (name === "battery") root.togglePanel("battery", batItem);
            else if (name === "network") root.togglePanel("network", netItem);
            else if (name === "traffic") root.togglePanel("traffic", trafficItem);
            else if (name === "vpn") root.togglePanel("vpn", vpnItem);
        }
        function closePanel(): void {
            root.closePanel();
        }
        function stats(show: bool): void {
            root.statsPanelOpen = show;
        }
    }

    readonly property string batIcon: {
        if (batStatus === "Charging" || batStatus === "Full") return "󰚥";
        const icons = ["󰁺", "󰁻", "󰁼", "󰁽", "󰁾", "󰁿", "󰂀", "󰂁", "󰂂", "󰁹"];
        const idx = Math.max(0, Math.min(9, Math.floor(batCap / 10)));
        return icons[idx];
    }

    function stripMarkup(s) {
        return String(s || "").replace(/<[^>]*>/g, "").trim();
    }

    function parseJsonText(raw) {
        try {
            const obj = JSON.parse(String(raw || "").trim());
            if (!obj || obj.class === "hidden") return "";
            return stripMarkup(obj.text || "");
        } catch (e) {
            return "";
        }
    }

    function parseJsonTooltip(raw) {
        try {
            const obj = JSON.parse(String(raw || "").trim());
            if (!obj) return "";
            return stripMarkup(obj.tooltip || obj.text || "");
        } catch (e) {
            return "";
        }
    }

    function runCmd(cmd) {
        actionProc.running = false;
        actionProc.command = ["sh", "-c", "setsid -f sh -c \"$1\" </dev/null >/dev/null 2>&1", "_", cmd];
        actionProc.running = true;
    }

    Process { id: actionProc }

    // Streaming: original network traffic (traffic.py)
    Process {
        id: trafficProc
        command: [root.wbDir + "/traffic.py"]
        running: true
        stdout: SplitParser {
            onRead: (line) => {
                const t = root.parseJsonText(line);
                if (t !== "") root.trafficText = t;
                const tip = root.parseJsonTooltip(line);
                if (tip !== "") root.trafficTooltip = tip;
            }
        }
    }

    // Streaming: cava visualizer (only runs while music is playing)
    Process {
        id: cavaProc
        command: [root.wbDir + "/cava.sh"]
        running: root.mprisText !== ""
        stdout: SplitParser {
            onRead: (line) => {
                root.cavaText = root.parseJsonText(line);
            }
        }
    }

    Process {
        id: weatherProc
        command: [root.wbDir + "/weather.sh"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                root.weatherText = root.parseJsonText(text);
                root.weatherTooltip = root.parseJsonTooltip(text);
            }
        }
    }

    Process {
        id: phoneBatProc
        command: [root.wbDir + "/phone_battery.sh"]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                root.phoneBatText = root.parseJsonText(text);
                root.phoneBatTooltip = root.parseJsonTooltip(text);
            }
        }
    }

    Process {
        id: batDetailProc
        command: ["sh", "-c",
            "B=/sys/class/power_supply/BAT0; " +
            "cap=$(cat $B/capacity 2>/dev/null || echo 0); " +
            "st=$(cat $B/status 2>/dev/null || echo Unknown); " +
            "cur=$(cat $B/current_now 2>/dev/null || echo 0); " +
            "volt=$(cat $B/voltage_now 2>/dev/null || echo 0); " +
            "cf=$(cat $B/charge_full 2>/dev/null || cat $B/energy_full 2>/dev/null || echo 0); " +
            "cfd=$(cat $B/charge_full_design 2>/dev/null || cat $B/energy_full_design 2>/dev/null || echo 0); " +
            "cn=$(cat $B/charge_now 2>/dev/null || cat $B/energy_now 2>/dev/null || echo 0); " +
            "cyc=$(cat $B/cycle_count 2>/dev/null || echo '—'); " +
            "w=$(awk -v c=$cur -v v=$volt 'BEGIN{printf \"%.2f W\", (c*v)/1e12}'); " +
            "vw=$(awk -v v=$volt 'BEGIN{printf \"%.2f V\", v/1e6}'); " +
            "hp=$(awk -v f=$cf -v d=$cfd 'BEGIN{if(d>0) printf \"%.1f%%\", (f/d)*100; else print \"—\"}'); " +
            "est='—'; " +
            "if [ \"$cur\" -gt 10000 ]; then " +
            "  if [ \"$st\" = Discharging ]; then est=$(awk -v n=$cn -v c=$cur 'BEGIN{h=n/c; printf \"%dh %dm left\", int(h), int((h-int(h))*60)}'); " +
            "  elif [ \"$st\" = Charging ]; then est=$(awk -v f=$cf -v n=$cn -v c=$cur 'BEGIN{h=(f-n)/c; if(h<0)h=0; printf \"%dh %dm to full\", int(h), int((h-int(h))*60)}'); fi; " +
            "fi; " +
            "printf '%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n%s\\n' \"$cap\" \"$st\" \"$w\" \"$hp\" \"$cyc\" \"$vw\" \"$est\""
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const l = text.trim().split("\n");
                if (l.length >= 7) {
                    root.batWatts = l[2].trim();
                    root.batHealth = l[3].trim();
                    root.batCycles = l[4].trim();
                    root.batVoltage = l[5].trim();
                    root.batTimeEst = l[6].trim();
                }
            }
        }
    }

    Process {
        id: netDetailProc
        command: ["sh", "-c",
            "iface=$(ip route 2>/dev/null | awk '/default/{print $5; exit}'); " +
            "ip=$(ip -4 addr show dev \"$iface\" 2>/dev/null | awk '/inet /{print $2; exit}' | cut -d/ -f1); " +
            "ssid=$(nmcli -t -f active,ssid dev wifi 2>/dev/null | awk -F: '$1==\"yes\"{print $2; exit}'); " +
            "sig=$(nmcli -t -f active,signal dev wifi 2>/dev/null | awk -F: '$1==\"yes\"{print $2\"%\"; exit}'); " +
            "printf '%s\\n%s\\n%s\\n%s\\n' \"${iface:-—}\" \"${ip:-—}\" \"${ssid:-Disconnected}\" \"${sig:-—}\""
        ]
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const l = text.trim().split("\n");
                if (l.length >= 4) {
                    root.netIface = l[0].trim();
                    root.netIp = l[1].trim();
                    root.netSsid = l[2].trim();
                    root.netSignal = l[3].trim();
                }
            }
        }
    }

    // Single coalesced master timer (10s idle / 3s when stats card open)
    // Aligns stats, /proc/net/dev traffic, net, vpn, mirror, non-PW privacy, phoneBat (30s), weather (10m)
    Timer {
        interval: root.statsPanelOpen ? 3000 : 10000
        repeat: true
        running: true
        triggeredOnStart: true
        onTriggered: {
            const t = root.masterTick;
            root.masterTick = t + 1;
            if (!masterProc.running) masterProc.running = true;
            if (root.activePanel === "battery" && !batDetailProc.running) batDetailProc.running = true;
            if (t % 3 === 0 && !phoneBatProc.running) phoneBatProc.running = true;
            if ((t % 60 === 0 || (root.weatherText === "" && t % 3 === 0)) && !weatherProc.running)
                weatherProc.running = true;
        }
    }

    PanelWindow {
        id: bar
        anchors {
            top: true
            left: true
            right: true
        }
        implicitHeight: 32
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar"
        WlrLayershell.exclusiveZone: 32

        // Seamless frame corner rounding: concave inner fillets below top bar (fill only; border is unified in frameBorderWin)
        PanelWindow {
            id: leftCornerWin
            anchors { left: true; top: true }
            margins { left: 32; top: 32 }
            implicitWidth: 16
            implicitHeight: 16
            color: "transparent"
            WlrLayershell.layer: WlrLayer.Top
            WlrLayershell.namespace: "quickshell:quickbar"
            WlrLayershell.exclusiveZone: -1

            Canvas {
                id: topLeftCornerCanvas
                anchors.fill: parent
                property color fillCol: root.cPillBg
                onFillColChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d");
                    ctx.clearRect(0, 0, width, height);
                    ctx.beginPath();
                    ctx.moveTo(0, 0);
                    ctx.lineTo(16, 0);
                    ctx.arc(16, 16, 16, -Math.PI / 2, Math.PI, true);
                    ctx.closePath();
                    ctx.fillStyle = fillCol;
                    ctx.fill();
                }
                Component.onCompleted: requestPaint()
            }
        }

        PanelWindow {
            id: rightCornerWin
            anchors { right: true; top: true }
            margins { right: 32; top: 32 }
            implicitWidth: 16
            implicitHeight: 16
            color: "transparent"
            WlrLayershell.layer: WlrLayer.Top
            WlrLayershell.namespace: "quickshell:quickbar"
            WlrLayershell.exclusiveZone: -1

            Canvas {
                id: topRightCornerCanvas
                anchors.fill: parent
                property color fillCol: root.cPillBg
                onFillColChanged: requestPaint()
                onPaint: {
                    const ctx = getContext("2d");
                    ctx.clearRect(0, 0, width, height);
                    ctx.beginPath();
                    ctx.moveTo(16, 0);
                    ctx.lineTo(0, 0);
                    ctx.arc(0, 16, 16, -Math.PI / 2, 0, false);
                    ctx.closePath();
                    ctx.fillStyle = fillCol;
                    ctx.fill();
                }
                Component.onCompleted: requestPaint()
            }
        }

        // Continuous seamless top stripe (joins left & right rails at corners)
        Rectangle {
            anchors.fill: parent
            color: root.cPillBg
        }

        // Left items directly inside topBar (flush to left edge, never behind bar)
        Row {
            id: topLeftRow
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14

            // MPRIS
            Item {
                id: mprisPill
                visible: root.mprisText !== ""
                height: 24
                width: mprisLabel.implicitWidth

                Text {
                    id: mprisLabel
                    anchors.centerIn: parent
                    text: "󰎆 " + root.mprisText
                    color: root.activePanel === "mpris" ? root.cAccent : root.cText
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.family: root.barFont
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) root.runCmd("playerctl play-pause");
                        else root.togglePanel("mpris", mprisPill);
                    }
                }
            }

            // Weather (hidden when music is playing)
            Item {
                id: weatherPill
                visible: root.weatherText !== "" && root.mprisText === ""
                height: 24
                width: weatherLabel.implicitWidth

                Text {
                    id: weatherLabel
                    anchors.centerIn: parent
                    text: root.weatherText
                    color: root.activePanel === "weather" ? root.cAccent : root.cText
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    font.family: root.barFont
                }

                MouseArea {
                    anchors.fill: parent
                    anchors.margins: -4
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.togglePanel("weather", weatherPill)
                }
            }

            // Cava (hidden when music is not playing)
            Item {
                visible: root.mprisText !== "" && root.cavaText !== ""
                height: 24
                width: cavaLabel.implicitWidth

                Text {
                    id: cavaLabel
                    anchors.centerIn: parent
                    text: root.cavaText
                    color: root.cText
                    font.pixelSize: 10
                    font.family: root.barFont
                }
            }
        }

        // Right items directly on the stripe (no pills)
        Row {
            id: rightRow
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12

                // Traffic
                Text {
                    id: trafficItem
                    visible: root.trafficText !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.trafficText
                    color: root.activePanel === "traffic" ? root.cAccent : root.cText
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("traffic", trafficItem)
                    }
                }

                // VPN
                Text {
                    id: vpnItem
                    visible: root.vpnText !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.vpnText
                    color: root.cAccent
                    font.pixelSize: 11
                    font.weight: Font.Bold
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("vpn", vpnItem)
                    }
                }

                // Network
                Text {
                    id: netItem
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.netIcon
                    color: root.activePanel === "network" ? root.cAccent : root.cText
                    font.pixelSize: 13
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("network", netItem)
                    }
                }

                // Battery
                Text {
                    id: batItem
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.batIcon + " " + root.batCap + "%"
                    color: root.activePanel === "battery" ? root.cAccent : root.cText
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.togglePanel("battery", batItem)
                    }
                }
            }
        }

    // ── Click-to-open detail panel overlay (SDF liquid mercury metaball morph) ──
    PanelWindow {
        id: popupWin
        visible: root.activePanel !== "" || topMetaball.isVisible
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        margins {
            top: 32
        }
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:quickbar-popup"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: (root.activePanel === "weather" && weatherPopupCard.settingsOpen) ? WlrKeyboardFocus.Exclusive : WlrKeyboardFocus.None

        readonly property real activeCardWidth: {
            if (root.activePanel === "mpris") return musicPopupCard.width;
            if (root.activePanel === "weather") return weatherPopupCard.width;
            if (root.activePanel === "battery") return batteryPopupCard.width;
            return panelCard.cardWidth;
        }
        readonly property real activeCardHeight: {
            if (root.activePanel === "mpris") return musicPopupCard.height;
            if (root.activePanel === "weather") return weatherPopupCard.height;
            if (root.activePanel === "battery") return batteryPopupCard.height;
            return panelCard.implicitHeight;
        }
        readonly property real activeCardX: {
            const winW = popupWin.width > 100 ? popupWin.width : bar.width;
            const minX = (root.activePanel === "mpris" || root.activePanel === "weather" || root.activePanel === "battery") ? 40 : 36;
            const maxX = Math.max(minX, winW - activeCardWidth - 36);
            return Math.max(minX, Math.min(maxX, root.popupAnchorX - activeCardWidth / 2));
        }

        // Click anywhere outside the card to collapse it
        MouseArea {
            anchors.fill: parent
            onClicked: root.closePanel()
        }

        // Liquid Mercury / Metaball SDF backdrop oozing from the 32px top bar
        MetaballBridge {
            id: topMetaball
            anchors.fill: parent
            edge: 0
            gap: 8
            open: root.panelShown && root.activePanel !== ""
            targetWidth: popupWin.activeCardWidth
            targetHeight: popupWin.activeCardHeight
            targetCenter: popupWin.activeCardX + popupWin.activeCardWidth / 2
            anchorPos: Math.max(
                popupWin.activeCardX + 36,
                Math.min(popupWin.activeCardX + popupWin.activeCardWidth - 36, root.popupAnchorX)
            )
            anchorHalfWidth: 38
            cardRadius: 18
            fillColor: root.activePanel === "mpris" || root.activePanel === "weather" || root.activePanel === "battery"
                ? "#c410121a"
                : "#a810121a"
            borderColor: root.cPillBorder
            accentColor: root.cAccent
            onIsVisibleChanged: {
                if (!isVisible && !root.panelShown) {
                    closePanelTimer.stop();
                    root.activePanel = "";
                }
            }
        }

        // Serpantinum-style Music + Equalizer popup when clicking song name
        MusicPopup {
            id: musicPopupCard
            visible: root.activePanel === "mpris"
            active: root.activePanel === "mpris" && root.panelShown
            externalSurface: true
            barFont: root.barFont
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the popup so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: {}
            }
        }

        // Serpantinum-style Orbital Weather + Clock popup when clicking weather module
        WeatherPopup {
            id: weatherPopupCard
            visible: root.activePanel === "weather"
            active: root.activePanel === "weather" && root.panelShown
            externalSurface: true
            barFont: root.barFont
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the popup so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: {}
            }
        }

        // Energy Station battery popup when clicking battery module
        BatteryPopup {
            id: batteryPopupCard
            visible: root.activePanel === "battery"
            active: root.activePanel === "battery" && root.panelShown
            externalSurface: true
            barFont: root.barFont
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the popup so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                z: -1
                onClicked: {}
            }
        }

        Rectangle {
            id: panelCard
            visible: root.activePanel !== "" && root.activePanel !== "mpris" && root.activePanel !== "weather" && root.activePanel !== "battery"
            readonly property real cardWidth: 280
            width: cardWidth
            implicitHeight: panelCol.implicitHeight + 28
            x: topMetaball.contentX
            y: topMetaball.contentY + topMetaball.contentOffsetY
            radius: 18
            color: "transparent"
            border.width: 0
            transformOrigin: Item.Top
            scale: topMetaball.contentScale
            opacity: topMetaball.contentOpacity

            // Absorb clicks inside the card so they don't dismiss it
            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            ColumnLayout {
                id: panelCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 14
                spacing: 8

                // Header (no × button — click outside or re-click item to close)
                Text {
                    Layout.fillWidth: true
                    text: {
                        const map = {
                            "mpris": "Now Playing",
                            "weather": "Weather",
                            "traffic": "Network Traffic",
                            "vpn": "VPN",
                            "network": "Network",
                            "battery": "Battery",
                            "phone": "Phone",
                            "earbuds": "Earbuds",
                            "mirror": "Phone Mirror"
                        };
                        return map[root.activePanel] || "";
                    }
                    color: root.cAccent
                    font.pixelSize: 13
                    font.weight: Font.Bold
                    font.family: root.barFont
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: "#1effffff" }

                // Battery details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    visible: root.activePanel === "battery"

                    Text { text: root.batIcon + "  " + root.batCap + "%  •  " + root.batStatus; color: root.cAccent; font.pixelSize: 15; font.weight: Font.Bold; font.family: root.barFont }
                    Rectangle {
                        Layout.fillWidth: true; height: 5; radius: 3; color: "#22ffffff"
                        Rectangle { width: parent.width * Math.max(0, Math.min(1, root.batCap / 100)); height: parent.height; radius: 3; color: root.cAccent }
                    }
                    RowLayout { Layout.fillWidth: true; Text { text: "Power draw"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batWatts; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Estimate"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batTimeEst; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Health"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batHealth; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Cycles"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batCycles; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Voltage"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.batVoltage; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                }

                // Weather details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: root.activePanel === "weather"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.weatherText || "Unavailable"; color: root.cAccent; font.pixelSize: 13; font.weight: Font.DemiBold; font.family: root.barFont }
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: root.weatherTooltip !== ""; text: root.weatherTooltip; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont }
                }

                // MPRIS details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "mpris"
                    Text { Layout.fillWidth: true; elide: Text.ElideRight; text: root.mprisText || "Nothing playing"; color: root.cAccent; font.pixelSize: 13; font.weight: Font.Bold; font.family: root.barFont }
                    Text { Layout.fillWidth: true; elide: Text.ElideRight; visible: root.mprisArtist !== ""; text: root.mprisArtist; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont }
                    Text { Layout.fillWidth: true; elide: Text.ElideRight; visible: root.mprisAlbum !== ""; text: root.mprisAlbum; color: "#77e6eaf2"; font.pixelSize: 10; font.family: root.barFont }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Repeater {
                            model: [
                                { icon: "󰒮", cmd: "playerctl previous" },
                                { icon: root.mprisStatus === "Playing" ? "󰏤" : "󰐊", cmd: "playerctl play-pause" },
                                { icon: "󰒭", cmd: "playerctl next" }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true; height: 32; radius: 10
                                color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                                Text { anchors.centerIn: parent; text: modelData.icon; color: root.cAccent; font.pixelSize: 15; font.family: root.barFont }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.runCmd(modelData.cmd) }
                            }
                        }
                    }
                }

                // Traffic details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: root.activePanel === "traffic"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.trafficText || "—"; color: root.cAccent; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: root.barFont }
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; visible: root.trafficTooltip !== ""; text: root.trafficTooltip; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont }
                }

                // Network details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5
                    visible: root.activePanel === "network"
                    RowLayout { Layout.fillWidth: true; Text { text: "SSID"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netSsid; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Signal"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netSignal; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "IP"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netIp; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    RowLayout { Layout.fillWidth: true; Text { text: "Interface"; color: root.cMuted; font.pixelSize: 11; font.family: root.barFont } Item { Layout.fillWidth: true } Text { text: root.netIface; color: root.cText; font.pixelSize: 11; font.weight: Font.DemiBold; font.family: root.barFont } }
                    Rectangle {
                        Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                        Text { anchors.centerIn: parent; text: "Open Network Editor"; color: root.cAccent; font.pixelSize: 11; font.family: root.barFont }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("nm-connection-editor"); root.closePanel(); } }
                    }
                }

                // VPN details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "vpn"
                    Text { text: root.vpnText !== "" ? ("Connected: " + root.vpnText) : "Disconnected"; color: root.cAccent; font.pixelSize: 12; font.weight: Font.DemiBold; font.family: root.barFont }
                    Rectangle {
                        Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                        Text { anchors.centerIn: parent; text: "Toggle VPN"; color: root.cAccent; font.pixelSize: 11; font.family: root.barFont }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("$HOME/.config/hypr/scripts/vpn.sh"); root.closePanel(); } }
                    }
                }

                // Phone battery details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "phone"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.phoneBatTooltip || root.phoneBatText || "Not connected"; color: root.cText; font.pixelSize: 11; font.family: root.barFont }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        Rectangle {
                            Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Open KDE Connect"; color: root.cAccent; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("kdeconnect-app"); root.closePanel(); } }
                        }
                        Rectangle {
                            width: 68; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Refresh"; color: root.cText; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.runCmd("kdeconnect-cli --refresh") }
                        }
                    }
                }

                // Earbuds details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "earbuds"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.earbudsTooltip || root.earbudsText || "Not connected"; color: root.cText; font.pixelSize: 11; font.family: root.barFont }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        Rectangle {
                            Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Bluetooth"; color: root.cAccent; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("omarchy-launch-bluetooth"); root.closePanel(); } }
                        }
                        Rectangle {
                            width: 82; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Disconnect"; color: root.cText; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd(root.wbDir + "/earbuds_battery.sh --disconnect"); root.closePanel(); } }
                        }
                    }
                }

                // Phone Mirror details
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.activePanel === "mirror"
                    Text { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: root.phoneMirrorTooltip || root.phoneMirrorText || "Inactive"; color: root.cText; font.pixelSize: 11; font.family: root.barFont }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 6
                        Rectangle {
                            Layout.fillWidth: true; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Toggle Mirror"; color: root.cAccent; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd(root.wbDir + "/mirror.sh --toggle"); root.closePanel(); } }
                        }
                        Rectangle {
                            width: 82; height: 30; radius: 9; color: "#1affffff"; border.width: 1; border.color: root.cPillBorder
                            Text { anchors.centerIn: parent; text: "Disconnect"; color: root.cText; font.pixelSize: 10; font.family: root.barFont }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { root.runCmd("pkill -x scrcpy; adb disconnect"); root.closePanel(); } }
                        }
                    }
                }
            }
        }
    }

    // ── Left vertical rail (stats + hover panel, continuous stripe) ──
    PanelWindow {
        id: leftRail
        visible: root.railsReady
        anchors {
            left: true
            top: true
            bottom: true
        }
        margins {
            top: 0
            bottom: 0
            left: 0
        }
        implicitWidth: 32
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar"
        WlrLayershell.exclusiveZone: 32

        Rectangle {
            anchors.fill: parent
            color: root.cPillBg

            HoverHandler {
                onHoveredChanged: {
                    root.railHovered = hovered;
                    root.updateStatsHover();
                }
            }

            Column {
                id: statCol
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -15
                spacing: 14

                Repeater {
                    model: [
                        { icon: "󰻠", value: Math.round(root.cpuUsage) + "%" },
                        { icon: "", value: Math.round(root.ramUsage) + "%" },
                        { icon: "󰋊", value: Math.round(root.diskUsage) + "%" },
                        { icon: "󰔏", value: Math.round(root.tempC) + "°" },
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
                            font.pixelSize: 13
                            font.family: root.barFont
                        }

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: leftRail.width - 4
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.value
                            color: root.cText
                            font.pixelSize: 11
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 8
                            font.weight: Font.DemiBold
                            font.family: root.barFont
                        }
                    }
                }
            }

            // Bottom notification center trigger
            Item {
                id: notifBtn
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                anchors.horizontalCenter: parent.horizontalCenter
                width: 24
                height: 24

                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: notifMouse.containsMouse ? "#24ffffff" : "transparent"
                    Behavior on color { ColorAnimation { duration: 120 } }
                }

                Text {
                    anchors.centerIn: parent
                    text: root.notifDnd ? "󰂛" : "󰂚"
                    color: root.notifDnd ? root.cMuted : (notifMouse.containsMouse || root.notifCount > 0 ? root.cAccent : root.cText)
                    font.pixelSize: 14
                    font.family: root.barFont
                }

                Rectangle {
                    visible: root.notifCount > 0 && !root.notifDnd
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.topMargin: 2
                    anchors.rightMargin: 2
                    width: 6
                    height: 6
                    radius: 3
                    color: root.cAccent
                }

                MouseArea {
                    id: notifMouse
                    anchors.fill: parent
                    anchors.margins: -3
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onEntered: {
                        root.notifBtnHovered = true;
                        root.updateStatsHover();
                    }
                    onExited: {
                        root.notifBtnHovered = false;
                        root.updateStatsHover();
                    }
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.RightButton) {
                            root.runCmd('qs ipc -p "$HOME/.config/quickshell/notifcenter/shell.qml" call notifcenter toggleDnd');
                        } else {
                            root.runCmd('qs ipc -p "$HOME/.config/quickshell/notifcenter/shell.qml" call notifcenter toggle || (quickshell -p "$HOME/.config/quickshell/notifcenter/shell.qml" >/dev/null 2>&1 &)');
                        }
                    }
                }
            }
        }
    }

    // ── Right vertical rail (clock & date, continuous stripe) ──
    PanelWindow {
        id: rightRail
        visible: root.railsReady
        anchors {
            right: true
            top: true
            bottom: true
        }
        margins {
            top: 0
            bottom: 0
            right: 0
        }
        implicitWidth: 32
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar"
        WlrLayershell.exclusiveZone: 32

        SystemClock {
            id: rightClock
            precision: SystemClock.Minutes
        }

        readonly property var nowDate: rightClock.date
        readonly property string dayText: String(nowDate.getDate())
        readonly property string weekdayText: ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"][nowDate.getDay()]
        readonly property string hourText: String(nowDate.getHours() % 12 || 12)
        readonly property string minText: String(nowDate.getMinutes()).padStart(2, "0")

        Rectangle {
            anchors.fill: parent
            color: root.cPillBg

            // Top-right vertical privacy indicators: screen capture, mic, camera, remote, input, clipboard
            Column {
                id: privacyCol
                anchors.top: parent.top
                anchors.topMargin: 22
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                visible: root.showRec || root.showMic || root.camActive || root.remoteActive || root.inputActive || root.clipActive

                // Screen capture / recording (any app)
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.showRec
                    text: "󰑋"
                    color: "#f38ba8"
                    font.pixelSize: 13
                    font.family: root.barFont

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.runCmd("pkill -SIGINT -f '^gpu-screen-recorder '; pkill -INT -x wl-screenrec; pkill -INT -x wf-recorder")
                    }
                }

                // Microphone in use
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.showMic
                    text: "󰍬"
                    color: "#fab387"
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Camera in use
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.camActive
                    text: "󰄀"
                    color: "#a6e3a1"
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Active remote desktop / inbound SSH session
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.remoteActive
                    text: "󰒍"
                    color: "#89b4fa"
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Unexpected input device listener
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.inputActive
                    text: "󰌌"
                    color: "#f9e2af"
                    font.pixelSize: 13
                    font.family: root.barFont
                }

                // Unexpected clipboard watcher
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.clipActive
                    text: "󰅌"
                    color: "#cba6f7"
                    font.pixelSize: 13
                    font.family: root.barFont
                }
            }

            Column {
                anchors.centerIn: parent
                anchors.verticalCenterOffset: -15
                spacing: 4

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.hourText
                    color: root.cAccent
                    font.pixelSize: 13
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 9
                    font.weight: Font.Bold
                    font.family: root.barFont
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.minText
                    color: root.cText
                    font.pixelSize: 13
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 9
                    font.weight: Font.Bold
                    font.family: root.barFont
                }

                Item { width: 1; height: 4 }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.dayText
                    color: root.cAccent
                    font.pixelSize: 13
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 9
                    font.weight: Font.Bold
                    font.family: root.barFont
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    horizontalAlignment: Text.AlignHCenter
                    text: rightRail.weekdayText
                    color: root.cText
                    font.pixelSize: 11
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 8
                    font.weight: Font.Bold
                    font.family: root.barFont
                }
            }

            // Bottom-right vertical stack: phone battery, bluetooth/earbuds, mirror
            Column {
                id: rightBottomCol
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 12
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 12

                // Phone battery (icon above %)
                Item {
                    id: phoneItem
                    visible: root.phoneBatText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    height: phoneCol.implicitHeight

                    readonly property var parts: root.phoneBatText.trim().split(/\s+/)

                    Column {
                        id: phoneCol
                        anchors.centerIn: parent
                        spacing: 1

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: phoneItem.parts[0] || ""
                            color: root.activePanel === "phone" ? root.cAccent : root.cText
                            font.pixelSize: 15
                            font.family: root.barFont
                        }

                        Text {
                            visible: phoneItem.parts.length > 1
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: rightRail.width - 2
                            horizontalAlignment: Text.AlignHCenter
                            text: phoneItem.parts.slice(1).join(" ")
                            color: root.activePanel === "phone" ? root.cAccent : root.cText
                            font.pixelSize: 11
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 8
                            font.weight: Font.Bold
                            font.family: root.barFont
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) root.runCmd("kdeconnect-cli --refresh");
                            else root.togglePanel("phone", phoneItem);
                        }
                    }
                }

                // Earbuds / Bluetooth indicator
                Item {
                    id: earbudsItem
                    visible: root.earbudsText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: rightRail.width - 2
                    height: earbudsCol.implicitHeight

                    readonly property var parts: root.earbudsText.trim().split(/\s+/)

                    Column {
                        id: earbudsCol
                        anchors.centerIn: parent
                        spacing: 1

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: earbudsItem.parts[0] || ""
                            color: root.activePanel === "earbuds" ? root.cAccent : root.cText
                            font.pixelSize: 15
                            font.family: root.barFont
                        }

                        Text {
                            visible: earbudsItem.parts.length > 1
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: rightRail.width - 2
                            horizontalAlignment: Text.AlignHCenter
                            text: earbudsItem.parts.slice(1).join(" ")
                            color: root.activePanel === "earbuds" ? root.cAccent : root.cText
                            font.pixelSize: 11
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 8
                            font.weight: Font.Bold
                            font.family: root.barFont
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton) root.runCmd(root.wbDir + "/earbuds_battery.sh --disconnect");
                            else root.togglePanel("earbuds", earbudsItem);
                        }
                    }
                }

                // Phone mirror
                Text {
                    id: mirrorItem
                    visible: root.phoneMirrorText !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: root.phoneMirrorText
                    color: root.activePanel === "mirror" ? root.cAccent : root.cText
                    font.pixelSize: 15
                    font.family: root.barFont
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -4
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.RightButton)
                                root.runCmd("pkill -x scrcpy; adb disconnect");
                            else if (!mirrorToggleProc.running)
                                mirrorToggleProc.running = true;
                        }
                    }
                }
            }
        }
    }

    // ── Hover resource detail panel (SDF liquid mercury metaball from leftRail) ──
    PanelWindow {
        id: statsPopup
        visible: root.statsPanelOpen || statsMetaball.isVisible
        anchors {
            left: true
        }
        margins {
            left: 32
        }
        implicitWidth: 404
        implicitHeight: 316
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Overlay
        WlrLayershell.namespace: "quickshell:quickbar-stats"
        WlrLayershell.exclusiveZone: -1

        MetaballBridge {
            id: statsMetaball
            anchors.fill: parent
            edge: 1
            gap: 8
            open: root.statsPanelOpen
            targetWidth: 356
            targetHeight: 266
            targetCenter: height / 2
            anchorPos: height / 2
            anchorHalfWidth: 42
            cardRadius: 18
            fillColor: "#c410121a"
            borderColor: root.cPillBorder
            accentColor: root.cAccent
        }

        Rectangle {
            id: statsCard
            width: 356
            height: 266
            x: statsMetaball.contentX + statsMetaball.contentOffsetX
            y: statsMetaball.contentY
            radius: 18
            color: "transparent"
            border.width: 0
            transformOrigin: Item.Left
            scale: statsMetaball.contentScale
            opacity: statsMetaball.contentOpacity

            HoverHandler {
                onHoveredChanged: {
                    root.statsCardHovered = hovered;
                    root.updateStatsHover();
                }
            }

            Column {
                anchors.centerIn: parent
                spacing: 14

                Grid {
                    columns: 2
                    columnSpacing: 20
                    rowSpacing: 14

                    // CPU Usage Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰻠"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#3498db"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: "CPU: " + Math.round(root.cpuUsage) + "%"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: "Freq: " + root.cpuFreq
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.cpuUsage / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#3498db"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // RAM Usage Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: ""
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#9b59b6"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: "RAM: " + Math.round(root.ramUsage) + "%"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: root.ramUsedGB.toFixed(1) + " / " + root.ramTotalGB.toFixed(1) + " GB"
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.ramUsage / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#9b59b6"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // Disk Usage Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰋊"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#f1c40f"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: "Disk: " + Math.round(root.diskUsage) + "%"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: (root.diskTotalGB - root.diskUsedGB).toFixed(0) + " GB free of " + root.diskTotalGB.toFixed(0) + " GB"
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.diskUsage / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#f1c40f"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // Temp Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰔏"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#e74c3c"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: root.tempC > 0 ? "Temp: " + Math.round(root.tempC) + "°C" : "Temp: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: "Proc: " + root.cpuProcesses
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: parent.width * Math.min(1.0, Math.max(0, root.tempC / 100.0))
                                height: parent.height
                                radius: 2
                                color: "#e74c3c"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // Fan Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰈐"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#1abc9c"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: root.fanRpm >= 0 ? "Fan: " + Math.round(root.fanRpm) + " RPM" : "Fan: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: {
                                        if (root.fanRpm < 0) return "No sensor";
                                        if (root.fanMaxRpm > 0) return Math.round(Math.min(100, Math.max(0, (root.fanRpm / root.fanMaxRpm) * 100))) + "% of " + Math.round(root.fanMaxRpm) + " RPM";
                                        return "Active speed";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: {
                                    if (root.fanRpm < 0) return 0;
                                    const maxVal = root.fanMaxRpm > 0 ? root.fanMaxRpm : 5000.0;
                                    return parent.width * Math.min(1.0, Math.max(0, root.fanRpm / maxVal));
                                }
                                height: parent.height
                                radius: 2
                                color: "#1abc9c"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // GPU Usage & Temp Cell
                    Item {
                        width: 150
                        height: 48

                        Row {
                            spacing: 8
                            anchors.top: parent.top
                            anchors.left: parent.left

                            Text {
                                text: "󰢮"
                                font.family: root.barFont
                                font.pixelSize: 16
                                color: "#9b59b6"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                Text {
                                    text: root.gpuUsage >= 0 ? "GPU: " + Math.round(root.gpuUsage * 100) + "%" : "GPU: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: "white"
                                }
                                Text {
                                    text: {
                                        if (root.gpuUsage < 0 && root.gpuTemp < 0) return "No sensor";
                                        if (root.gpuFreqMHz > 0 && root.gpuTemp >= 0) return Math.round(root.gpuFreqMHz) + " MHz • " + Math.round(root.gpuTemp) + "°C";
                                        if (root.gpuTemp >= 0) return "Temp: " + Math.round(root.gpuTemp) + "°C";
                                        if (root.gpuFreqMHz > 0) return Math.round(root.gpuFreqMHz) + " MHz";
                                        return "Active";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: root.gpuUsage < 0 ? 0 : parent.width * Math.min(1.0, Math.max(0, root.gpuUsage))
                                height: parent.height
                                radius: 2
                                color: "#9b59b6"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }
                }

                // Equal-sized 3-column Power Stats Row (Laptop Draw, Battery, Charger In)
                Row {
                    spacing: 10

                    // 1. Laptop Draw (psys / battery fallback)
                    Item {
                        width: 100
                        height: 48

                        Row {
                            spacing: 6
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right

                            Text {
                                text: "󱐋"
                                font.family: root.barFont
                                font.pixelSize: 14
                                color: "#f1c40f"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                width: parent.width - 20
                                Text {
                                    width: parent.width
                                    text: root.systemWatts >= 0 ? "Draw: " + root.systemWatts.toFixed(1) + "W" : "Draw: N/A"
                                    font.family: root.barFont
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    color: "white"
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: parent.width
                                    text: root.systemWatts < 0 ? "No sensor" : (root.powerSource === "psys" ? "Laptop (psys)" : "Laptop draw")
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: root.systemWatts < 0 ? 0 : parent.width * Math.min(1.0, Math.max(0, root.systemWatts / 65.0))
                                height: parent.height
                                radius: 2
                                color: "#f1c40f"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // 2. Battery Draw
                    Item {
                        width: 100
                        height: 48

                        readonly property bool isCharging: root.acPlugged && root.batteryPowerStatus === "Charging"
                        readonly property bool isSupplying: !root.acPlugged || root.batteryPowerStatus === "Discharging"
                        readonly property color barColor: isCharging ? "#2ecc71" : (isSupplying ? "#e67e22" : "#95a5a6")

                        Row {
                            spacing: 6
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right

                            Text {
                                text: "󰂃"
                                font.family: root.barFont
                                font.pixelSize: 14
                                color: parent.parent.barColor
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                width: parent.width - 20
                                Text {
                                    width: parent.width
                                    text: {
                                        if (root.batteryWatts < 0) return "Batt: N/A";
                                        if (!root.acPlugged || root.batteryPowerStatus === "Discharging") return "Batt: -" + root.batteryWatts.toFixed(1) + "W";
                                        if (root.batteryPowerStatus === "Charging") return "Batt: +" + root.batteryWatts.toFixed(1) + "W";
                                        return "Batt: 0.0W";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    color: "white"
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: parent.width
                                    text: {
                                        if (root.batteryWatts < 0) return "No sensor";
                                        if (!root.acPlugged) return "Supplying";
                                        if (root.batteryPowerStatus === "Charging") return "Charging";
                                        if (root.batteryPowerStatus === "Discharging") return "Helping AC";
                                        return "Idle / full";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                readonly property real effectiveW: (!root.acPlugged || root.batteryPowerStatus === "Charging" || root.batteryPowerStatus === "Discharging") ? Math.max(0, root.batteryWatts) : 0
                                width: parent.width * Math.min(1.0, effectiveW / 65.0)
                                height: parent.height
                                radius: 2
                                color: parent.parent.barColor
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }

                    // 3. Charger In
                    Item {
                        width: 100
                        height: 48

                        Row {
                            spacing: 6
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right

                            Text {
                                text: "󰚥"
                                font.family: root.barFont
                                font.pixelSize: 14
                                color: "#3498db"
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Column {
                                spacing: 2
                                width: parent.width - 20
                                Text {
                                    width: parent.width
                                    text: root.acPlugged ? "AC: ~" + root.chargerWatts.toFixed(1) + "W" : "AC: 0.0W"
                                    font.family: root.barFont
                                    font.pixelSize: 11
                                    font.weight: Font.Bold
                                    color: "white"
                                    elide: Text.ElideRight
                                }
                                Text {
                                    width: parent.width
                                    text: {
                                        if (!root.acPlugged) return "Unplugged";
                                        if (root.batteryPowerStatus === "Charging") return "+~10% loss";
                                        if (root.batteryPowerStatus === "Discharging") return "Maxed out";
                                        return "+~10% loss";
                                    }
                                    font.family: root.barFont
                                    font.pixelSize: 9
                                    color: "#b6bac3"
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        Rectangle {
                            width: parent.width
                            height: 4
                            radius: 2
                            color: Qt.rgba(255, 255, 255, 0.16)
                            anchors.bottom: parent.bottom

                            Rectangle {
                                width: root.acPlugged ? parent.width * Math.min(1.0, Math.max(0, root.chargerWatts / 65.0)) : 0
                                height: parent.height
                                radius: 2
                                color: "#3498db"
                                Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutQuad } }
                            }
                        }
                    }
                }
            }
        }
    }

    // ── Bottom 10px strip + concave corner fillets to complete the rounded loop ──
    PanelWindow {
        id: bottomLeftCornerWin
        visible: root.railsReady
        anchors { left: true; bottom: true }
        margins { left: 32; bottom: 10 }
        implicitWidth: 16
        implicitHeight: 16
        color: "transparent"
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar"
        WlrLayershell.exclusiveZone: -1

        Canvas {
            id: bottomLeftCornerCanvas
            anchors.fill: parent
            property color fillCol: root.cPillBg
            onFillColChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d");
                ctx.clearRect(0, 0, width, height);
                ctx.beginPath();
                ctx.moveTo(0, 16);
                ctx.lineTo(16, 16);
                ctx.arc(16, 0, 16, Math.PI / 2, Math.PI, false);
                ctx.closePath();
                ctx.fillStyle = fillCol;
                ctx.fill();
            }
            Component.onCompleted: requestPaint()
        }
    }

    PanelWindow {
        id: bottomRightCornerWin
        visible: root.railsReady
        anchors { right: true; bottom: true }
        margins { right: 32; bottom: 10 }
        implicitWidth: 16
        implicitHeight: 16
        color: "transparent"
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar"
        WlrLayershell.exclusiveZone: -1

        Canvas {
            id: bottomRightCornerCanvas
            anchors.fill: parent
            property color fillCol: root.cPillBg
            onFillColChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d");
                ctx.clearRect(0, 0, width, height);
                ctx.beginPath();
                ctx.moveTo(16, 16);
                ctx.lineTo(0, 16);
                ctx.arc(0, 0, 16, Math.PI / 2, 0, true);
                ctx.closePath();
                ctx.fillStyle = fillCol;
                ctx.fill();
            }
            Component.onCompleted: requestPaint()
        }
    }

    PanelWindow {
        id: bottomRail
        visible: root.railsReady
        anchors {
            bottom: true
            left: true
            right: true
        }
        margins {
            left: 0
            right: 0
        }
        implicitHeight: 10
        color: "transparent"

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar"
        WlrLayershell.exclusiveZone: 10

        Rectangle {
            anchors.fill: parent
            color: root.cPillBg
        }
    }

    // ── Single unified click-through inner border (zero seams, zero steps) ──
    PanelWindow {
        id: frameBorderWin
        visible: root.railsReady
        anchors {
            top: true
            bottom: true
            left: true
            right: true
        }
        color: "transparent"
        mask: Region {}

        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "quickshell:quickbar-border"
        WlrLayershell.exclusiveZone: -1
        WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

        Rectangle {
            x: 31
            y: 31
            width: Math.max(0, parent.width - 62)
            height: Math.max(0, parent.height - 40)
            radius: 17
            color: "transparent"
            border.width: 1
            border.color: root.cPillBorder
        }
    }

    // ── Invisible event-driven hot corners (replaces hypr/scripts/hot-corners.sh) ──
    // 0 polling timers, 0 idle subprocess spawns, 100% transparent (no blur rule).
    property var hotCornerLastMs: ({})

    function triggerHotCorner(cornerId, scr) {
        const now = Date.now();
        const last = hotCornerLastMs[cornerId] || 0;
        if (now - last < 1000) return;
        const next = Object.assign({}, hotCornerLastMs);
        next[cornerId] = now;
        hotCornerLastMs = next;

        if (cornerId === "top-left") {
            Quickshell.execDetached(["hyprctl", "dispatch", "hl.dsp.focus({ workspace = 1 })"]);
        } else if (cornerId === "top-right") {
            Quickshell.execDetached(["sh", "-c", "geom=$(slurp) && grim -g \"$geom\" - | wl-copy"]);
        } else if (cornerId === "bottom-left") {
            Quickshell.execDetached(["ghostty"]);
        } else if (cornerId === "bottom-right") {
            Quickshell.execDetached([Quickshell.env("HOME") + "/.local/bin/claude-sandboxed"]);
        }

        if (scr) {
            const cx = Math.round((scr.x || 0) + (scr.width || 0) / 2);
            const cy = Math.round((scr.y || 0) + (scr.height || 0) / 2);
            Quickshell.execDetached(["hyprctl", "dispatch", "hl.dsp.cursor.move({ x = " + cx + ", y = " + cy + " })"]);
        }
    }

    Variants {
        model: {
            const screens = Quickshell.screens || [];
            const defs = [
                { id: "top-left",     top: true,  bottom: false, left: true,  right: false },
                { id: "top-right",    top: true,  bottom: false, left: false, right: true  },
                { id: "bottom-left",  top: false, bottom: true,  left: true,  right: false },
                { id: "bottom-right", top: false, bottom: true,  left: false, right: true  }
            ];
            const out = [];
            for (let i = 0; i < screens.length; i++) {
                for (let j = 0; j < defs.length; j++) {
                    out.push(Object.assign({ screen: screens[i] }, defs[j]));
                }
            }
            return out;
        }

        delegate: PanelWindow {
            required property var modelData
            screen: modelData.screen
            anchors {
                top: modelData.top
                bottom: modelData.bottom
                left: modelData.left
                right: modelData.right
            }
            implicitWidth: 10
            implicitHeight: 10
            color: "transparent"

            WlrLayershell.layer: WlrLayer.Overlay
            WlrLayershell.namespace: "quickshell:hotcorners"
            WlrLayershell.exclusiveZone: -1
            WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.NoButton
                onEntered: root.triggerHotCorner(modelData.id, modelData.screen)
            }
        }
    }
}
