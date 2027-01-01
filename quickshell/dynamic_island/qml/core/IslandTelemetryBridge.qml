import QtQml
import QtQuick
import IslandBackend
import Quickshell
import Quickshell.Io

Item {
    id: root

    visible: false

    property bool statsActive: false
    property bool statsHovered: false
    property int currentWs: 1
    property string timeText: "00:00"
    property string dateText: "Mon, Jan 01"
    property var leftSwipeConfigItems: UserConfig.dynamicIslandLeftSwipeItems

    property int batteryCapacity: SysBackend.batteryCapacity
    property bool isCharging: SysBackend.batteryStatus === "Charging" || SysBackend.batteryStatus === "Full"
    property real currentVolume: -1
    property bool isMuted: false
    property real currentBrightness: -1
    property real currentCpuUsage: -1
    property real currentRamUsage: -1
    property real currentDiskUsage: -1
    property real currentCpuTemp: -1
    property real currentFanRpm: -1
    property real currentFanMaxRpm: 0
    property real currentGpuUsage: -1
    property real currentGpuTemp: -1
    property real currentGpuFreqMHz: 0
    property real _lastGpuRc6Ms: -1
    property real _lastGpuTimeMs: 0
    property real currentSystemWatts: -1
    property real _psysWatts: -1
    property string currentSystemWattsSource: ""
    property real currentBatteryWatts: -1
    property string currentBatteryPowerStatus: ""
    property bool currentAcPlugged: false
    readonly property real currentChargerWatts: {
        if (!currentAcPlugged)
            return 0;
        const sysW = currentSystemWatts >= 0 ? currentSystemWatts : 0;
        const batW = currentBatteryWatts >= 0 ? currentBatteryWatts : 0;
        if (currentBatteryPowerStatus === "Charging")
            return sysW + batW;
        if (currentBatteryPowerStatus === "Discharging")
            return Math.max(0, sysW - batW);
        return sysW;
    }
    property real _lastPsysEnergyUj: -1
    property real _lastPsysTimeMs: 0
    property real currentRamTotalGB: 0
    property real currentRamUsedGB: 0
    property real currentDiskTotalGB: 0
    property real currentDiskUsedGB: 0
    property string currentCpuFreq: "0.00 GHz"
    property string currentCpuProcesses: "0/0"
    property var cavaLevels: [0, 0, 0, 0, 0, 0, 0, 0]

    property string _lastChargeStatus: SysBackend.batteryStatus
    property string _pendingVolType: ""
    property real _pendingVolVal: 0
    property string _lastVolType: ""
    property real _lastVolVal: -1
    property real _lastCpuTotal: -1
    property real _lastCpuIdle: -1
    property bool btJustConnected: false
    property real _pendingBlVal: 0

    readonly property var configuredLeftSwipeIds: buildNormalizedSwipeItemIds(root.leftSwipeConfigItems)
    readonly property bool usesSystemStatsModule: configuredLeftSwipeIds.indexOf("cpu") !== -1
        || configuredLeftSwipeIds.indexOf("ram") !== -1
        || configuredLeftSwipeIds.indexOf("disk") !== -1
        || configuredLeftSwipeIds.indexOf("temp") !== -1
        || configuredLeftSwipeIds.indexOf("fan") !== -1
        || configuredLeftSwipeIds.indexOf("power") !== -1
    readonly property bool usesCavaModule: configuredLeftSwipeIds.indexOf("cava") !== -1
    readonly property var customLeftItems: buildCustomSwipeItems(root.leftSwipeConfigItems)
    readonly property bool hasCustomLeftItems: customLeftItems.length > 0

    signal transientOsdRequested(string icon, real progress, string customText)

    function normalizeSwipeItemId(rawId) {
        return String(rawId === undefined || rawId === null ? "" : rawId).trim().toLowerCase();
    }

    function formatPercentText(value) {
        return Math.round(Math.max(0, value) * 100) + "%";
    }

    function clamp01(value) {
        return Math.max(0, Math.min(1, value));
    }

    function brightnessStatusIcon(value) {
        if (value < 0.3)
            return UserConfig.statusIcons["brightnessLow"];
        if (value < 0.7)
            return UserConfig.statusIcons["brightnessMedium"];
        return UserConfig.statusIcons["brightnessHigh"];
    }

    function applyBrightnessOutput(text) {
        const match = String(text === undefined || text === null ? "" : text).match(/,(\d+)%/);
        if (!match)
            return;
        currentBrightness = clamp01(parseInt(match[1], 10) / 100);
    }

    function applyVolumeOutput(text) {
        const source = String(text === undefined || text === null ? "" : text);
        const match = source.match(/([0-9]*\.?[0-9]+)/);
        if (match)
            currentVolume = clamp01(parseFloat(match[1]));
        isMuted = /\bMUTED\b/i.test(source);
    }

    function refreshMissingLeftSwipeValues() {
        if (currentBrightness < 0 && !brightnessSnapshot.running)
            brightnessSnapshot.exec(["brightnessctl", "-m"]);

        if (currentVolume < 0 && !volumeSnapshot.running)
            volumeSnapshot.exec([Quickshell.env("HOME") + "/.config/hypr/scripts/volume.sh", "get"]);

        if (usesSystemStatsModule && !systemStatsSnapshot.running)
            systemStatsSnapshot.exec(systemStatsSnapshot.command);
    }

    function toArrayList(rawItems) {
        if (!rawItems || typeof rawItems === "string")
            return [];
        if (Array.isArray(rawItems))
            return rawItems;
        const length = Number(rawItems.length);
        if (!isFinite(length) || length <= 0)
            return [];
        const resolved = [];
        for (let index = 0; index < Math.floor(length); index++)
            resolved.push(rawItems[index]);
        return resolved;
    }

    function buildNormalizedSwipeItemIds(rawItems) {
        const source = toArrayList(rawItems);
        const resolved = [];
        const seen = {};
        for (let index = 0; index < source.length; index++) {
            const itemId = normalizeSwipeItemId(source[index]);
            if (itemId === "" || seen[itemId])
                continue;
            seen[itemId] = true;
            resolved.push(itemId);
        }
        return resolved;
    }

    function applySystemStatsOutput(text) {
        const lines = String(text === undefined || text === null ? "" : text).trim().split(/\r?\n/);
        for (let index = 0; index < lines.length; index++) {
            const line = lines[index].trim();
            if (line === "")
                continue;

            const parts = line.split(/\s+/);
            if (parts[0] === "cpu" && parts.length >= 6) {
                let total = 0;
                for (let valueIndex = 1; valueIndex < parts.length; valueIndex++)
                    total += Number(parts[valueIndex]) || 0;
                const idle = (Number(parts[4]) || 0) + (Number(parts[5]) || 0);
                if (_lastCpuTotal >= 0 && _lastCpuIdle >= 0 && total > _lastCpuTotal) {
                    const totalDiff = total - _lastCpuTotal;
                    const idleDiff = idle - _lastCpuIdle;
                    currentCpuUsage = totalDiff > 0 ? clamp01((totalDiff - idleDiff) / totalDiff) : 0;
                } else {
                    currentCpuUsage = currentCpuUsage >= 0 ? currentCpuUsage : 0;
                }
                _lastCpuTotal = total;
                _lastCpuIdle = idle;
                continue;
            }
            if (parts[0] === "mem" && parts.length >= 3) {
                const totalMem = Number(parts[1]) || 0;
                const availableMem = Number(parts[2]) || 0;
                if (totalMem > 0) {
                    currentRamUsage = clamp01((totalMem - availableMem) / totalMem);
                    currentRamTotalGB = totalMem / 1024 / 1024;
                    currentRamUsedGB = (totalMem - availableMem) / 1024 / 1024;
                }
            }
            if (parts[0] === "disk" && parts.length >= 3) {
                const totalDisk = Number(parts[1]) || 0;
                const availableDisk = Number(parts[2]) || 0;
                if (totalDisk > 0) {
                    currentDiskUsage = clamp01((totalDisk - availableDisk) / totalDisk);
                    currentDiskTotalGB = totalDisk / 1024 / 1024;
                    currentDiskUsedGB = (totalDisk - availableDisk) / 1024 / 1024;
                }
            }
            if (parts[0] === "temp" && parts.length >= 2)
                currentCpuTemp = Number(parts[1]) || 0;
            if (parts[0] === "proc" && parts.length >= 2)
                currentCpuProcesses = parts[1];
            if (parts[0] === "freq" && parts.length >= 2)
                currentCpuFreq = parts[1] + " GHz";
            if (parts[0] === "fan" && parts.length >= 2) {
                const rpm = Number(parts[1]);
                currentFanRpm = isNaN(rpm) ? -1 : rpm;
                if (parts.length >= 3) {
                    const maxRpm = Number(parts[2]);
                    currentFanMaxRpm = isNaN(maxRpm) ? 0 : maxRpm;
                }
            }
            if (parts[0] === "gpu" && parts.length >= 2) {
                const gUsage = Number(parts[1]);
                if (!isNaN(gUsage))
                    currentGpuUsage = clamp01(gUsage / 100);
                if (parts.length >= 3) {
                    const gTemp = Number(parts[2]);
                    if (!isNaN(gTemp))
                        currentGpuTemp = gTemp;
                }
            }
            if (parts[0] === "gpu_rc6" && parts.length >= 3) {
                const rc6Ms = Number(parts[1]);
                const timeMs = Number(parts[2]);
                if (!isNaN(rc6Ms) && !isNaN(timeMs)) {
                    if (_lastGpuRc6Ms >= 0 && rc6Ms >= _lastGpuRc6Ms && timeMs > _lastGpuTimeMs) {
                        const dt = timeMs - _lastGpuTimeMs;
                        const dRc6 = rc6Ms - _lastGpuRc6Ms;
                        currentGpuUsage = clamp01(1.0 - (dRc6 / dt));
                    }
                    _lastGpuRc6Ms = rc6Ms;
                    _lastGpuTimeMs = timeMs;
                }
                if (parts.length >= 4) {
                    const mhz = Number(parts[3]);
                    if (!isNaN(mhz))
                        currentGpuFreqMHz = mhz;
                }
            }
            if (parts[0] === "gpu_temp" && parts.length >= 2) {
                const gTemp = Number(parts[1]);
                if (!isNaN(gTemp))
                    currentGpuTemp = gTemp;
            }
            if (parts[0] === "psys" && parts.length >= 3) {
                const energyUj = Number(parts[1]);
                const timeMs = Number(parts[2]);
                const maxRangeUj = parts.length >= 4 ? Number(parts[3]) : 0;
                if (!isNaN(energyUj) && !isNaN(timeMs)) {
                    if (_lastPsysEnergyUj >= 0 && timeMs > _lastPsysTimeMs) {
                        let deltaUj = energyUj - _lastPsysEnergyUj;
                        if (deltaUj < 0 && !isNaN(maxRangeUj) && maxRangeUj > 0)
                            deltaUj += maxRangeUj;
                        if (deltaUj >= 0)
                            _psysWatts = (deltaUj / 1000000.0) / ((timeMs - _lastPsysTimeMs) / 1000.0);
                    }
                    _lastPsysEnergyUj = energyUj;
                    _lastPsysTimeMs = timeMs;
                }
            }
            if (parts[0] === "bat" && parts.length >= 4) {
                const bw = Number(parts[1]);
                currentBatteryWatts = isNaN(bw) ? -1 : bw;
                currentBatteryPowerStatus = parts[2];
                currentAcPlugged = parts[3] === "1";
            }
        }
        // Prefer true whole-laptop battery draw when discharging; fall back to RAPL psys when plugged in
        const onBatteryDraw = (!currentAcPlugged || currentBatteryPowerStatus === "Discharging") && currentBatteryWatts >= 0;
        if (onBatteryDraw) {
            currentSystemWatts = currentBatteryWatts;
            currentSystemWattsSource = "battery";
        } else if (_psysWatts >= 0) {
            currentSystemWatts = _psysWatts;
            currentSystemWattsSource = "psys";
        } else if (currentBatteryWatts >= 0) {
            currentSystemWatts = currentBatteryWatts;
            currentSystemWattsSource = "battery";
        }
    }

    function applyCavaOutput(line) {
        const values = String(line === undefined || line === null ? "" : line).split(";").filter((value) => value !== "");
        if (values.length === 0)
            return;

        const nextLevels = [];
        for (let index = 0; index < values.length; index++) {
            const parsed = Number(values[index]);
            nextLevels.push(clamp01((isNaN(parsed) ? 0 : parsed) / 7));
        }
        cavaLevels = nextLevels;
    }

    function buildCustomSwipeItem(itemId) {
        switch (itemId) {
        case "time":
            return { "id": itemId, "icon": "", "text": root.timeText };
        case "date":
            return { "id": itemId, "icon": "", "text": root.dateText };
        case "battery":
            if (batteryCapacity < 0)
                return null;
            return {
                "id": itemId,
                "kind": "battery",
                "level": Math.max(0, Math.min(100, batteryCapacity)),
                "icon": "",
                "text": Math.max(0, batteryCapacity) + "%"
            };
        case "volume":
            if (currentVolume < 0)
                return null;
            return {
                "id": itemId,
                "icon": isMuted ? UserConfig.statusIcons["mute"] : UserConfig.statusIcons["volume"],
                "text": formatPercentText(currentVolume)
            };
        case "brightness":
            if (currentBrightness < 0)
                return null;
            return {
                "id": itemId,
                "icon": brightnessStatusIcon(currentBrightness),
                "text": formatPercentText(currentBrightness)
            };
        case "workspace":
            return { "id": itemId, "icon": "", "text": "Workspace " + root.currentWs };
        case "cpu":
            if (currentCpuUsage < 0)
                return null;
            return { "id": itemId, "icon": UserConfig.statusIcons["cpu"], "text": formatPercentText(currentCpuUsage) };
        case "ram":
            if (currentRamUsage < 0)
                return null;
            return { "id": itemId, "icon": UserConfig.statusIcons["ram"], "text": formatPercentText(currentRamUsage) };
        case "disk":
            if (currentDiskUsage < 0)
                return null;
            return { "id": itemId, "icon": UserConfig.statusIcons["disk"], "text": formatPercentText(currentDiskUsage) };
        case "temp":
            if (currentCpuTemp < 0)
                return null;
            return { "id": itemId, "icon": UserConfig.statusIcons["temp"], "text": Math.round(currentCpuTemp) + "°C" };
        case "fan":
            if (currentFanRpm < 0)
                return null;
            return { "id": itemId, "icon": UserConfig.statusIcons["fan"], "text": Math.round(currentFanRpm) + " RPM" };
        case "power":
            if (currentSystemWatts < 0)
                return null;
            return { "id": itemId, "icon": UserConfig.statusIcons["power"], "text": currentSystemWatts.toFixed(1) + "W" };
        case "cava":
            return { "id": itemId, "kind": "cava" };
        default:
            return null;
        }
    }

    function buildCustomSwipeItems(rawItems) {
        const source = toArrayList(rawItems);
        const resolved = [];
        const seen = {};
        for (let index = 0; index < source.length; index++) {
            const itemId = normalizeSwipeItemId(source[index]);
            if (itemId === "" || seen[itemId])
                continue;
            seen[itemId] = true;
            const nextItem = buildCustomSwipeItem(itemId);
            if (nextItem)
                resolved.push(nextItem);
        }
        return resolved;
    }

    Process {
        id: brightnessSnapshot
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: root.applyBrightnessOutput(text)
        }
    }

    Process {
        id: volumeSnapshot
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: root.applyVolumeOutput(text)
        }
    }

    Process {
        id: systemStatsSnapshot
        command: ["sh", "-c", "awk 'NR == 1 { print \"cpu\", $2, $3, $4, $5, $6, $7, $8, $9, $10 } $1 == \"MemTotal:\" { total = $2 } $1 == \"MemAvailable:\" { available = $2 } END { print \"mem\", total, available }' /proc/stat /proc/meminfo; df -kP / | awk 'NR==2 {print \"disk\", $2, $4}'; t=\"\"; for d in /sys/class/hwmon/hwmon*; do case $(cat \"$d/name\" 2>/dev/null) in coretemp|k10temp|zenpower|acpitz) [ -r \"$d/temp1_input\" ] && t=\"$d/temp1_input\" && break;; esac; done; if [ -z \"$t\" ]; then for z in /sys/class/thermal/thermal_zone*; do case $(cat \"$z/type\" 2>/dev/null) in x86_pkg_temp|TCPU|acpitz) [ -r \"$z/temp\" ] && t=\"$z/temp\" && break;; esac; done; fi; [ -n \"$t\" ] && awk '{print \"temp\", $1/1000}' \"$t\"; for f in /sys/class/hwmon/hwmon*/fan*_input; do [ -r \"$f\" ] || continue; rpm=$(cat \"$f\" 2>/dev/null); [ -n \"$rpm\" ] || continue; max_f=\"${f%_input}_max\"; max_rpm=0; [ -r \"$max_f\" ] && max_rpm=$(cat \"$max_f\" 2>/dev/null); echo \"fan $rpm ${max_rpm:-0}\"; break; done; if command -v nvidia-smi >/dev/null 2>&1; then nvidia-smi --query-gpu=utilization.gpu,temperature.gpu --format=csv,noheader,nounits 2>/dev/null | head -n1 | awk -F', *' '{if(NF>=2) printf \"gpu %s %s\\n\", $1, $2}'; else gt=\"\"; for d in /sys/class/hwmon/hwmon*; do case $(cat \"$d/name\" 2>/dev/null) in amdgpu|xe|nouveau|i915) [ -r \"$d/temp1_input\" ] && gt=$(awk '{print $1/1000}' \"$d/temp1_input\") && break;; esac; done; [ -n \"$gt\" ] && echo \"gpu_temp $gt\"; gbusy=$(ls /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -n1); if [ -n \"$gbusy\" ] && [ -r \"$gbusy\" ]; then echo \"gpu $(cat \"$gbusy\")\"; else rc6=$(ls /sys/class/drm/card*/gt/gt0/rc6_residency_ms 2>/dev/null | head -n1); if [ -n \"$rc6\" ] && [ -r \"$rc6\" ]; then cdir=${rc6%/gt/gt0/rc6_residency_ms}; gfreq=0; [ -r \"$cdir/gt_cur_freq_mhz\" ] && gfreq=$(cat \"$cdir/gt_cur_freq_mhz\" 2>/dev/null); echo \"gpu_rc6 $(cat \"$rc6\") $(date +%s%3N) ${gfreq:-0}\"; fi; fi; fi; psys=$(grep -l '^psys$' /sys/class/powercap/intel-rapl:*/name 2>/dev/null | head -n1); if [ -n \"$psys\" ] && [ -r \"${psys%/*}/energy_uj\" ]; then echo \"psys $(cat \"${psys%/*}/energy_uj\") $(date +%s%3N) $(cat \"${psys%/*}/max_energy_range_uj\" 2>/dev/null || echo 0)\"; fi; for b in /sys/class/power_supply/BAT*; do [ -d \"$b\" ] || continue; st=$(cat \"$b/status\" 2>/dev/null); ac=$(grep -h '^1$' /sys/class/power_supply/AC*/online /sys/class/power_supply/ucsi-source-psy-*/online 2>/dev/null | head -n1); bw=\"0.00\"; if [ -r \"$b/power_now\" ]; then bw=$(awk '{w=$1/1000000; if(w<0)w=-w; printf \"%.2f\", w}' \"$b/power_now\"); elif [ -r \"$b/current_now\" ] && [ -r \"$b/voltage_now\" ]; then bw=$(awk 'NR==FNR{c=$1; next} {w=(c*$1)/1000000000000; if(w<0)w=-w; printf \"%.2f\", w}' \"$b/current_now\" \"$b/voltage_now\"); fi; echo \"bat $bw ${st:-Unknown} ${ac:-0}\"; break; done; cat /proc/loadavg | awk '{print \"proc\", $4}'; cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq 2>/dev/null | awk '{sum+=$1; count++} END {if (count > 0) { printf \"freq %.2f\\n\", sum/count/1000000 } else { exit 1 }}' || awk '/cpu MHz/ {sum+=$4; count++} END {if (count > 0) printf \"freq %.2f\\n\", sum/count/1000}' /proc/cpuinfo"]

        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: root.applySystemStatsOutput(text)
        }
    }

    property real _lastSharedStatsMs: 0

    // Shared stats feed written by quickbar's single 10s master timer (0 extra spawns)
    FileView {
        id: sharedStatsFile
        path: (typeof Quickshell !== "undefined" ? Quickshell.env("HOME") : "") + "/.local/state/quickshell/system-stats.txt"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            if (!root.usesSystemStatsModule || !root.statsActive)
                return;
            root._lastSharedStatsMs = Date.now();
            root.applySystemStatsOutput(text());
        }
    }

    Timer {
        id: systemStatsPollTimer
        interval: root.statsHovered ? 3000 : 10000
        repeat: true
        running: root.usesSystemStatsModule && root.statsActive && (root.statsHovered || (Date.now() - root._lastSharedStatsMs) > 15000)
        triggeredOnStart: true
        onTriggered: {
            if (!systemStatsSnapshot.running)
                systemStatsSnapshot.exec(systemStatsSnapshot.command);
        }
    }

    Timer {
        id: cavaRestartTimer
        interval: 1200
        repeat: false
        onTriggered: {
            if (root.usesCavaModule && root.statsActive)
                cavaMonitor.running = true;
        }
    }

    Process {
        id: cavaMonitor
        running: root.usesCavaModule && root.statsActive
        command: ["sh", "-c", "exec cava -p /dev/stdin <<'EOF'\n[general]\nframerate = 30\nbars = 8\nautosens = 1\n[output]\nmethod = raw\nraw_target = /dev/stdout\ndata_format = ascii\nascii_max_range = 7\nchannels = mono\nEOF"]
        onExited: {
            if (root.usesCavaModule && root.statsActive)
                cavaRestartTimer.restart();
        }

        stdout: SplitParser {
            splitMarker: "\n"
            onRead: function(data) {
                root.applyCavaOutput(data);
            }
        }
    }

    property string _lastEeOutputDevice: ""
    property string _lastDefaultSink: ""

    FileView {
        id: eeOutputWatcher
        path: Quickshell.env("HOME") + "/.config/easyeffects/db/easyeffectsrc"
        watchChanges: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            const raw = String(text() || "");
            const um = raw.match(/^\s*useDefaultOutputDevice\s*=\s*(.+?)\s*$/m);
            const useDef = um ? (um[1].trim().toLowerCase() !== "false") : true;
            if (useDef) {
                root._lastEeOutputDevice = "";
                return;
            }
            const m = raw.match(/^\s*outputDevice\s*=\s*(.+?)\s*$/m);
            const dev = m ? m[1].trim() : "";
            if (root._lastEeOutputDevice !== "" && dev !== "" && dev !== root._lastEeOutputDevice) {
                root.btJustConnected = true;
                btBlockVolTimer.restart();
            }
            root._lastEeOutputDevice = dev;
        }
    }

    Timer {
        id: btBlockVolTimer
        interval: 3500
        onTriggered: root.btJustConnected = false
    }

    Timer {
        id: volDebounce
        interval: 16
        onTriggered: {
            if (root.btJustConnected) {
                root._lastVolType = root._pendingVolType;
                root._lastVolVal = root._pendingVolVal;
                return;
            }

            if (root._pendingVolType !== root._lastVolType || Math.abs(root._pendingVolVal - root._lastVolVal) > 0.001) {
                root._lastVolType = root._pendingVolType;
                root._lastVolVal = root._pendingVolVal;
                root.transientOsdRequested(
                    root._pendingVolType === "MUTE" ? UserConfig.statusIcons["mute"] : UserConfig.statusIcons["volume"],
                    root._pendingVolVal,
                    ""
                );
            }
        }
    }

    Timer {
        id: blDebounce
        interval: 16
        onTriggered: {
            root.transientOsdRequested(root.brightnessStatusIcon(root._pendingBlVal), root._pendingBlVal, "");
        }
    }

    Connections {
        target: SysBackend

        function onVolumeChanged(volPercentage, muted) {
            const curSink = String(SysBackend.defaultSinkName || "");
            if (root._lastDefaultSink !== "" && curSink !== "" && curSink !== root._lastDefaultSink) {
                root.btJustConnected = true;
                btBlockVolTimer.restart();
            }
            root._lastDefaultSink = curSink;
            root._pendingVolType = muted ? "MUTE" : "VOL";
            root._pendingVolVal = volPercentage / 100;
            root.currentVolume = volPercentage / 100;
            root.isMuted = muted;
            volDebounce.restart();
        }

        function onBatteryChanged(capacity, statusString) {
            root.batteryCapacity = capacity;
            root.isCharging = (statusString === "Charging" || statusString === "Full");
            if (root._lastChargeStatus !== "" && root._lastChargeStatus !== statusString) {
                if (statusString === "Charging")
                    root.transientOsdRequested(UserConfig.statusIcons["charging"], -1, "");
                else if (statusString === "Discharging")
                    root.transientOsdRequested(UserConfig.statusIcons["discharging"], -1, "");
            }
            root._lastChargeStatus = statusString;
        }

        function onBrightnessChanged(val) {
            root._pendingBlVal = val;
            root.currentBrightness = val;
            blDebounce.restart();
        }

        function onBluetoothChanged(isConnected) {
            root.btJustConnected = true;
            btBlockVolTimer.restart();
            root.transientOsdRequested(
                UserConfig.statusIcons["bluetooth"],
                -1,
                isConnected ? "Connected" : "Disconnected"
            );
        }
    }

    Component.onCompleted: refreshMissingLeftSwipeValues()
}
