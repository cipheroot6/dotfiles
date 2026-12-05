import QtQuick
import IslandBackend
import Quickshell
import Quickshell.Bluetooth
import Quickshell.Io
import Quickshell.Networking
import "../core"
import "../island"
import "../productivity"
import "../workspace"
import "../extras"


Item {
    id: controlCenter

    signal connectivityPanelRequested(string kind, bool open)


    property bool showCondition: false
    property string iconFontFamily: UserConfig.iconFontFamily
    property string textFontFamily: UserConfig.textFontFamily
    property string heroFontFamily: UserConfig.heroFontFamily
    // ... rest of properties ...

    opacity: showCondition ? 1.0 : 0.0
    scale: showCondition ? 1.0 : 0.12
    transformOrigin: Item.Top

    Behavior on opacity {
        NumberAnimation {
            duration: 250
            easing.type: Easing.OutCubic
        }
    }

    Behavior on scale {
        NumberAnimation {
            duration: 400
            easing.type: Easing.OutQuint
        }
    }
    property string currentTime: "00:00"
    property string currentDateLabel: ""
    property int batteryCapacity: 0
    property bool isCharging: false
    property real volumeLevel: -1
    property real brightnessLevel: -1
    property int sliderIntroDelay: 400
    property int currentWorkspace: 1
    property string currentTrack: ""
    property string currentArtist: ""

    property real localVolume: 0.5
    property real localBrightness: 0.5
    property real displayedVolume: 0.5
    property real displayedBrightness: 0.5
    property real pendingVolume: 0.5
    property real pendingBrightness: 0.5
    property real lastAppliedVolume: -1
    property real lastAppliedBrightness: -1
    property bool sliderIntroPending: false
    property bool wifiPanelOpen: false
    property bool bluetoothPanelOpen: false

    property string wifiLocalInfoMessage: ""
    property string wifiLocalError: ""
    property string wifiPendingPasswordSsid: ""
    property string wifiPendingPasswordValue: ""

    property string bluetoothInfoMessage: ""
    property string bluetoothError: ""
    property string bluetoothPairAndConnectPath: ""
    property string bluetoothPendingSecretValue: ""
    readonly property var bluetoothPairingAgent: BluetoothPairingAgent
    property bool nmcliWifiEnabled: false
    property var nmcliWifiNetworks: []
    property bool nmcliWifiBusy: false
    property bool nmcliWifiScanning: false
    property string nmcliCurrentSsid: ""

    property string powerProfileName: "balanced"
    property var powerProfileChoices: ["performance", "balanced", "quiet"]
    property bool nightLightActive: false
    property bool localScreenRecActive: false
    readonly property bool isScreenRecording: SystemServices.screenRecordingActive || localScreenRecActive
    readonly property string nightLightShaderPath: (Quickshell.env("HOME") || "") + "/.config/quickshell/dynamic_island/shaders/nightlight.glsl"

    readonly property var wifiNetworks: nmcliWifiNetworks

    readonly property real sliderKnobSize: 24
    readonly property color panelColor: "transparent"
    readonly property color moduleColor: "#18ffffff"
    readonly property color moduleHover: "#26ffffff"
    readonly property color trackColor: "#22ffffff"
    readonly property color textPrimary: "#f5f5f7"
    readonly property color textSecondary: "#a8acb5"
    readonly property color cardAccent: "#f5f5f7"
    readonly property color cardAccentPressed: "#d4d4d8"
    readonly property color cardFillActive: "#28ffffff"
    readonly property color cardFillHover: "#22ffffff"
    readonly property color buttonFill: "#f5f5f7"
    readonly property color buttonFillHover: "#ffffff"
    readonly property color buttonFillPressed: "#e9e9ec"
    readonly property string wifiGlyph: ""
    readonly property string bluetoothGlyph: ""
    readonly property bool bluetoothAvailable: !!bluetoothAdapter
    readonly property var bluetoothAdapter: Bluetooth.defaultAdapter
    readonly property var bluetoothDeviceValues: deduplicateBluetoothDevices(bluetoothAdapter ? bluetoothAdapter.devices.values : [])
    readonly property var bluetoothPairAndConnectDevice: findBluetoothDeviceByPath(bluetoothPairAndConnectPath)
    readonly property bool wifiSupported: true
    readonly property bool wifiReadOnly: false
    readonly property bool wifiAvailable: true
    readonly property bool wifiEnabled: nmcliWifiEnabled
    readonly property bool wifiBusy: nmcliWifiBusy
    readonly property bool wifiListRunning: nmcliWifiScanning
    readonly property string wifiCurrentSsid: nmcliCurrentSsid
    readonly property string wifiInfoMessage: wifiLocalInfoMessage
    readonly property string wifiError: wifiLocalError
    readonly property string wifiUnsupportedReason: ""
    readonly property string wifiAvailabilityMessage: ""
    readonly property bool bluetoothEnabled: bluetoothAdapter ? bluetoothAdapter.enabled : false
    readonly property bool bluetoothBusy: bluetoothAdapter
        ? bluetoothAdapter.state === BluetoothAdapterState.Enabling
            || bluetoothAdapter.state === BluetoothAdapterState.Disabling
        : false
    readonly property bool bluetoothPairingActive: bluetoothPairingAgent ? bluetoothPairingAgent.requestActive : false
    readonly property bool bluetoothPairingRequiresInput: bluetoothPairingAgent ? bluetoothPairingAgent.requestRequiresInput : false
    readonly property bool bluetoothPairingNumericInput: bluetoothPairingAgent ? bluetoothPairingAgent.requestNumericInput : false
    readonly property bool bluetoothPairingRequiresConfirmation: bluetoothPairingAgent ? bluetoothPairingAgent.requestRequiresConfirmation : false
    readonly property string bluetoothPairingTitle: bluetoothPairingAgent ? bluetoothPairingAgent.promptTitle : ""
    readonly property string bluetoothPairingMessage: bluetoothPairingAgent ? bluetoothPairingAgent.promptMessage : ""
    readonly property string bluetoothPairingDisplayedCode: bluetoothPairingAgent ? bluetoothPairingAgent.displayedCode : ""
    readonly property bool hasConnectivityPrompt: wifiPendingPasswordSsid.length > 0 || bluetoothPairingActive
    readonly property bool anyConnectivityPanelOpen: wifiPanelOpen || bluetoothPanelOpen
    readonly property string wifiStatusText: {
        if (!wifiEnabled) return "Off";
        let ssid = wifiCurrentSsid;
        if (ssid.length > 0) return ssid;
        return "Not Connected";
    }
    readonly property string bluetoothStatusText: buildBluetoothStatusText()
    readonly property string bluetoothAvailabilityMessage: bluetoothAvailable ? "" : "No Bluetooth adapter is available."

    function clamp01(value) {
        return Math.max(0, Math.min(1, value));
    }

    function trimString(value) {
        if (value === undefined || value === null) return "";
        return String(value).trim();
    }

    function clearWifiPrompt() {
        wifiPendingPasswordSsid = "";
        wifiPendingPasswordValue = "";
        wifiLocalInfoMessage = "";
        wifiLocalError = "";
    }

    function clearWifiMessages() {
        wifiLocalInfoMessage = "";
        wifiLocalError = "";

    }

    function clearBluetoothMessages() {
        bluetoothInfoMessage = "";
        bluetoothError = "";
    }

    function submitBluetoothPairingSecret() {
        if (!bluetoothPairingAgent || !bluetoothPairingRequiresInput)
            return;

        const secret = trimString(bluetoothPendingSecretValue);
        if (!secret) {
            bluetoothError = bluetoothPairingNumericInput
                ? "Enter the 6-digit passkey first."
                : "Enter the PIN first.";
            return;
        }

        if (bluetoothPairingNumericInput && !/^\d{1,6}$/.test(secret)) {
            bluetoothError = "Passkeys must be 1 to 6 digits.";
            return;
        }

        bluetoothError = "";
        bluetoothPairingAgent.submitSecret(secret);
        bluetoothPendingSecretValue = "";
    }

    function confirmBluetoothPairing() {
        if (!bluetoothPairingAgent)
            return;

        bluetoothError = "";
        bluetoothPairingAgent.confirmRequest();
    }

    function cancelBluetoothPairing() {
        if (!bluetoothPairingAgent)
            return;

        bluetoothPairingAgent.cancelRequest();
        bluetoothPendingSecretValue = "";
    }

    function isConnectivityPanelOpen(kind) {
        if (kind === "wifi") return wifiPanelOpen;
        if (kind === "bluetooth") return bluetoothPanelOpen;
        return false;
    }

    function setConnectivityPanelOpen(kind, open, emitSignal) {
        if (emitSignal === undefined)
            emitSignal = true;

        const nextOpen = !!open;
        let changed = false;

        if (kind === "wifi") {
            changed = wifiPanelOpen !== nextOpen;
            wifiPanelOpen = nextOpen;

            if (nextOpen) {
                if (showCondition) {
                    requestWifiStateRefresh();
                    if (wifiSupported && wifiEnabled)
                        requestWifiListRefresh(true);
                }
            } else {
                clearWifiPrompt();
                clearWifiMessages();
            }
        } else if (kind === "bluetooth") {
            changed = bluetoothPanelOpen !== nextOpen;
            bluetoothPanelOpen = nextOpen;

            if (nextOpen) {
                if (showCondition && bluetoothAdapter && bluetoothEnabled && !bluetoothAdapter.discovering) {
                    bluetoothError = "";
                    bluetoothInfoMessage = "";
                    bluetoothAdapter.discovering = true;
                    bluetoothScanStopTimer.restart();
                }
            } else {
                if (bluetoothPairingActive)
                    cancelBluetoothPairing();
                if (bluetoothAdapter && bluetoothAdapter.discovering)
                    bluetoothAdapter.discovering = false;
                bluetoothScanStopTimer.stop();
                bluetoothPairAndConnectPath = "";
                bluetoothPendingSecretValue = "";
                clearBluetoothMessages();
            }
        } else {
            return;
        }

        if (changed && emitSignal)
            connectivityPanelRequested(kind, nextOpen);
    }

    function toggleConnectivityOverlay(kind) {
        setConnectivityPanelOpen(kind, !isConnectivityPanelOpen(kind));
    }

    function closeConnectivityPanels(emitSignals) {
        if (emitSignals === undefined)
            emitSignals = true;

        setConnectivityPanelOpen("wifi", false, emitSignals);
        setConnectivityPanelOpen("bluetooth", false, emitSignals);
        clearWifiPrompt();
        clearWifiMessages();
        clearBluetoothMessages();
    }

    function requestWifiStateRefresh() {
        if (!showCondition) return;
        nmcliWifiStatusProcess.exec(["/usr/bin/env", "python3", "/home/cipheroot/.config/quickshell/dynamic_island/bin/nmcli_backend.py", "status"]);
    }

    function requestWifiListRefresh(rescan) {
        if (!showCondition) return;
        if (!wifiAvailable || !wifiEnabled) return;
        if (rescan) nmcliWifiScanning = true;
        nmcliWifiNetworksProcess.exec(["/usr/bin/env", "python3", "/home/cipheroot/.config/quickshell/dynamic_island/bin/nmcli_backend.py", "networks"]);
    }

    function toggleWifiEnabled() {
        clearWifiPrompt();
        clearWifiMessages();
        nmcliWifiBusy = true;
        nmcliWifiToggleProcess.exec(["/usr/bin/env", "python3", "/home/cipheroot/.config/quickshell/dynamic_island/bin/nmcli_backend.py", "toggle", nmcliWifiEnabled ? "off" : "on"]);
    }

    function disconnectWifi() {
        clearWifiPrompt();
        clearWifiMessages();
        nmcliWifiDisconnectProcess.exec(["/usr/bin/env", "python3", "/home/cipheroot/.config/quickshell/dynamic_island/bin/nmcli_backend.py", "disconnect"]);
    }

    function connectWifiNetwork(network) {
        if (!network) return;
        if (!wifiEnabled) {
            wifiLocalError = "Turn on Wi-Fi first.";
            return;
        }
        if (network.connected) return;

        const ssid = trimString(network.name);
        const secure = network.security !== 0;

        if (!ssid) {
            wifiLocalError = "Hidden networks are not supported in this panel yet.";
            return;
        }

        clearWifiPrompt();
        clearWifiMessages();

        if (secure) {
            wifiPendingPasswordSsid = ssid;
            wifiPendingPasswordValue = "";
            wifiLocalInfoMessage = "Enter the password for " + ssid + " (Leave blank if already saved).";
            return;
        }

        nmcliWifiConnectProcess.exec(["/usr/bin/env", "python3", "/home/cipheroot/.config/quickshell/dynamic_island/bin/nmcli_backend.py", "connect", ssid]);
    }

    function submitWifiPassword() {
        const ssid = trimString(wifiPendingPasswordSsid);
        if (!ssid) return;

        const password = trimString(wifiPendingPasswordValue);
        clearWifiPrompt();
        clearWifiMessages();
        
        if (password.length > 0) {
            nmcliWifiConnectProcess.exec(["/usr/bin/env", "python3", "/home/cipheroot/.config/quickshell/dynamic_island/bin/nmcli_backend.py", "connect", ssid, password]);
        } else {
            nmcliWifiConnectProcess.exec(["/usr/bin/env", "python3", "/home/cipheroot/.config/quickshell/dynamic_island/bin/nmcli_backend.py", "connect", ssid]);
        }
    }

    function applyBrightnessOutput(text) {
        const match = text.match(/,(\d+)%/);
        if (match) localBrightness = clamp01(parseInt(match[1], 10) / 100);
    }

    function applyVolumeOutput(text) {
        const match = text.match(/([0-9]*\.?[0-9]+)/);
        if (match) localVolume = clamp01(parseFloat(match[1]));
    }

    function flushBrightness(force) {
        const nextValue = clamp01(pendingBrightness);
        if (!force && Math.abs(nextValue - lastAppliedBrightness) < 0.01) return;
        if (brightnessSetter.running) {
            brightnessApplyTimer.restart();
            return;
        }

        lastAppliedBrightness = nextValue;
        brightnessSetter.exec(["brightnessctl", "set", Math.round(nextValue * 100) + "%"]);
    }

    function queueBrightness(value) {
        localBrightness = clamp01(value);
        if (showCondition && !sliderIntroPending) displayedBrightness = localBrightness;
        pendingBrightness = localBrightness;
        brightnessApplyTimer.restart();
    }

    function flushVolume(force) {
        const nextValue = clamp01(pendingVolume);
        if (!force && Math.abs(nextValue - lastAppliedVolume) < 0.01) return;
        if (volumeSetter.running) {
            volumeApplyTimer.restart();
            return;
        }

        lastAppliedVolume = nextValue;
        volumeSetter.exec(["wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", nextValue.toFixed(2)]);
    }

    function queueVolume(value) {
        localVolume = clamp01(value);
        if (showCondition && !sliderIntroPending) displayedVolume = localVolume;
        pendingVolume = localVolume;
        volumeApplyTimer.restart();
    }

    function syncBrightnessFromLevel(level) {
        if (level < 0) return;
        localBrightness = clamp01(level);
        if (showCondition && !sliderIntroPending) displayedBrightness = localBrightness;
        pendingBrightness = localBrightness;
        lastAppliedBrightness = localBrightness;
    }

    function syncVolumeFromLevel(level) {
        if (level < 0) return;
        localVolume = clamp01(level);
        if (showCondition && !sliderIntroPending) displayedVolume = localVolume;
        pendingVolume = localVolume;
        lastAppliedVolume = localVolume;
    }

    function syncLevelsFromProps() {
        syncBrightnessFromLevel(brightnessLevel);
        syncVolumeFromLevel(volumeLevel);
    }

    function bluetoothDeviceName(device) {
        if (!device) return "Unknown device";
        const preferred = trimString(device.deviceName);
        if (preferred.length > 0) return preferred;

        const alias = trimString(device.name);
        if (alias.length > 0) return alias;

        const address = trimString(device.address);
        return address.length > 0 ? address : "Unknown device";
    }

    function bluetoothDeviceStateText(device) {
        if (!device) return "";
        if (device.pairing) return "Pairing";

        switch (device.state) {
        case BluetoothDeviceState.Connecting:
            return "Connecting";
        case BluetoothDeviceState.Connected:
            return "Connected";
        case BluetoothDeviceState.Disconnecting:
            return "Disconnecting";
        default:
            break;
        }

        if (device.paired || device.bonded) return "Paired";
        return "Available";
    }

    function bluetoothDeviceSubtitle(device) {
        const parts = [];
        const stateLabel = bluetoothDeviceStateText(device);
        if (stateLabel.length > 0) parts.push(stateLabel);
        if (device && device.batteryAvailable) parts.push(Math.round(device.battery) + "%");
        return parts.join(" • ");
    }

    function findBluetoothDeviceByPath(dbusPath) {
        const targetPath = trimString(dbusPath);
        if (targetPath.length === 0 || !bluetoothAdapter || !bluetoothAdapter.devices)
            return null;

        const devices = bluetoothAdapter.devices.values || [];
        for (let index = 0; index < devices.length; index++) {
            const device = devices[index];
            if (device && device.dbusPath === targetPath)
                return device;
        }
        return null;
    }

    function bluetoothDevicePriority(device) {
        if (!device) return -1;
        if (device.connected) return 4;
        if (device.paired || device.bonded) return 3;
        if (device.pairing || device.state === BluetoothDeviceState.Connecting) return 2;
        if (trimString(device.deviceName).length > 0 || trimString(device.name).length > 0) return 1;
        return 0;
    }

    function deduplicateBluetoothDevices(rawDevices) {
        if (!rawDevices || rawDevices.length === 0)
            return [];

        const result = [];
        const seenPaths = {};
        const seenAddresses = {};
        const seenNames = {};

        // Pass 1: sort a shallow copy by priority so connected/paired/named entries win over duplicates.
        const sorted = [];
        for (let i = 0; i < rawDevices.length; i++) {
            if (rawDevices[i])
                sorted.push(rawDevices[i]);
        }
        sorted.sort(function(a, b) {
            return bluetoothDevicePriority(b) - bluetoothDevicePriority(a);
        });

        for (let index = 0; index < sorted.length; index++) {
            const device = sorted[index];
            const path = trimString(device.dbusPath);
            if (path.length > 0) {
                if (seenPaths[path])
                    continue;
                seenPaths[path] = true;
            }

            const addr = trimString(device.address).toLowerCase();
            if (addr.length > 0) {
                if (seenAddresses[addr])
                    continue;
                seenAddresses[addr] = true;
            }

            const pairedOrConnected = device.connected || device.paired || device.bonded;
            const rawName = trimString(device.deviceName).length > 0
                ? trimString(device.deviceName)
                : trimString(device.name);
            const nameKey = rawName.toLowerCase();

            // Skip unpaired/disconnected duplicate BLE advertisements that share the same name
            // as an already-known (paired/connected) or previously listed device.
            if (!pairedOrConnected && nameKey.length > 0) {
                if (seenNames[nameKey])
                    continue;
            }
            if (nameKey.length > 0)
                seenNames[nameKey] = true;

            result.push(device);
        }

        return result;
    }

    function ensurePairedDevicesTrusted() {
        if (!bluetoothAdapter || !bluetoothAdapter.devices)
            return;

        const devices = bluetoothAdapter.devices.values || [];
        for (let index = 0; index < devices.length; index++) {
            const device = devices[index];
            if (device && (device.paired || device.bonded) && !device.trusted)
                device.trusted = true;
        }
    }

    function bluetoothDeviceMatchesSection(device, section) {
        if (!device) return false;

        const paired = device.paired || device.bonded;
        if (section === "connected") return device.connected;
        if (section === "paired") return !device.connected && paired;
        if (section === "available") return !device.connected && !paired;
        return false;
    }

    function countBluetoothDevices(section) {
        let count = 0;
        const devices = bluetoothDeviceValues || [];

        for (let index = 0; index < devices.length; index++) {
            if (bluetoothDeviceMatchesSection(devices[index], section))
                count += 1;
        }

        return count;
    }

    function buildBluetoothStatusText() {
        if (!bluetoothAvailable) return "Unavailable";
        if (!bluetoothEnabled) return "Off";

        const devices = bluetoothDeviceValues || [];
        const connectedNames = [];

        for (let index = 0; index < devices.length; index++) {
            const device = devices[index];
            if (device && device.connected)
                connectedNames.push(bluetoothDeviceName(device));
        }

        if (connectedNames.length === 1) return connectedNames[0];
        if (connectedNames.length > 1) return connectedNames[0] + " +" + (connectedNames.length - 1);
        if (bluetoothAdapter.discovering) return "Scanning";
        return bluetoothBusy ? "Working..." : "On";
    }

    function toggleBluetoothEnabled() {
        if (!bluetoothAdapter) {
            bluetoothError = "No Bluetooth adapter is available.";
            return;
        }

        bluetoothError = "";
        bluetoothInfoMessage = "";
        bluetoothPairAndConnectPath = "";

        if (bluetoothAdapter.discovering)
            bluetoothAdapter.discovering = false;

        bluetoothAdapter.enabled = !bluetoothAdapter.enabled;
    }

    function toggleBluetoothScan() {
        if (!bluetoothAdapter) {
            bluetoothError = "No Bluetooth adapter is available.";
            return;
        }
        if (!bluetoothEnabled) {
            bluetoothError = "Turn on Bluetooth first.";
            return;
        }

        bluetoothError = "";
        if (bluetoothAdapter.discovering) {
            bluetoothAdapter.discovering = false;
            bluetoothInfoMessage = "";
            bluetoothScanStopTimer.stop();
        } else {
            bluetoothInfoMessage = "";
            bluetoothAdapter.discovering = true;
            bluetoothScanStopTimer.restart();
        }
    }

    function handleBluetoothDevicePressed(device) {
        if (!device) return;
        if (!bluetoothAdapter || !bluetoothEnabled) {
            bluetoothError = "Turn on Bluetooth first.";
            return;
        }

        if (device.pairing
                || device.state === BluetoothDeviceState.Connecting
                || device.state === BluetoothDeviceState.Disconnecting) {
            return;
        }

        bluetoothError = "";

        if (device.connected) {
            bluetoothPairAndConnectPath = "";
            bluetoothInfoMessage = "Disconnecting " + bluetoothDeviceName(device) + "...";
            device.disconnect();
            return;
        }

        // Stop active discovery before connecting or pairing so the radio is not contended.
        if (bluetoothAdapter.discovering) {
            bluetoothAdapter.discovering = false;
            bluetoothScanStopTimer.stop();
        }

        if (device.paired || device.bonded) {
            if (!device.trusted)
                device.trusted = true;
            bluetoothPairAndConnectPath = device.dbusPath;
            bluetoothInfoMessage = "Connecting to " + bluetoothDeviceName(device) + "...";
            device.connect();
            return;
        }

        bluetoothPairAndConnectPath = device.dbusPath;
        bluetoothInfoMessage = "Pairing " + bluetoothDeviceName(device) + "...";
        device.pair();
    }

    function forgetBluetoothDevice(device) {
        if (!device) return;
        if (bluetoothPairAndConnectPath === device.dbusPath)
            bluetoothPairAndConnectPath = "";
        device.forget();
    }

    anchors.fill: parent
    anchors.margins: 12
    opacity: showCondition ? 1 : 0
    visible: opacity > 0

    onShowConditionChanged: {
        if (showCondition) {
            requestWifiStateRefresh();
            if (wifiPanelOpen && wifiSupported && wifiEnabled)
                requestWifiListRefresh(true);
            refreshSystemToggles();
        } else {
            closeConnectivityPanels();
        }
    }

    Behavior on opacity {
        NumberAnimation {
            duration: showCondition ? 240 : 100
            easing.type: Easing.InOutQuad
        }
    }

    function refreshSystemToggles() {
        powerProfileGetter.exec(["sh", "-c", "if command -v powerprofilesctl >/dev/null 2>&1; then powerprofilesctl get; elif [ -r /sys/firmware/acpi/platform_profile ]; then cat /sys/firmware/acpi/platform_profile; fi"]);
        nightLightGetter.exec(["sh", "-c", "hyprctl getoption decoration:screen_shader 2>/dev/null | grep -q nightlight.glsl && echo on || echo off"]);
        screenRecGetter.exec(["sh", "-c", "(pgrep -x wl-screenrec >/dev/null 2>&1 || pgrep -x wf-recorder >/dev/null 2>&1) && echo on || echo off"]);
    }

    function cyclePowerProfile() {
        const choices = powerProfileChoices && powerProfileChoices.length > 0 ? powerProfileChoices : ["performance", "balanced", "quiet"];
        const idx = choices.indexOf(powerProfileName);
        const next = choices[(idx + 1) % choices.length];
        powerProfileName = next;
        powerProfileSetter.exec(["sh", "-c",
            "if command -v powerprofilesctl >/dev/null 2>&1; then powerprofilesctl set " + next + "; " +
            "elif [ -w /sys/firmware/acpi/platform_profile ]; then echo " + next + " > /sys/firmware/acpi/platform_profile; " +
            "elif sudo -n sh -c 'echo " + next + " > /sys/firmware/acpi/platform_profile' 2>/dev/null; then true; " +
            "else notify-send 'Power Profile' 'Install power-profiles-daemon or allow write access to /sys/firmware/acpi/platform_profile' 2>/dev/null || true; fi"
        ]);
    }

    function toggleNightLight() {
        const next = !nightLightActive;
        nightLightActive = next;
        const target = next ? nightLightShaderPath : "[[EMPTY]]";
        nightLightSetter.exec(["hyprctl", "keyword", "decoration:screen_shader", target]);
    }

    function toggleScreenRecording() {
        if (isScreenRecording) {
            localScreenRecActive = false;
            screenRecToggleProcess.exec(["sh", "-c", "pkill -INT wl-screenrec 2>/dev/null || true; pkill -INT wf-recorder 2>/dev/null || true; notify-send 'Screen Recording' 'Saved to ~/Videos/Recordings' 2>/dev/null || true"]);
            return;
        }
        screenRecToggleProcess.exec(["sh", "-c",
            "mkdir -p \"$HOME/Videos/Recordings\"; " +
            "OUT=\"$HOME/Videos/Recordings/rec-$(date +%Y%m%d-%H%M%S).mp4\"; " +
            "if command -v wl-screenrec >/dev/null 2>&1; then nohup wl-screenrec -f \"$OUT\" >/dev/null 2>&1 & echo started; " +
            "elif command -v wf-recorder >/dev/null 2>&1; then nohup wf-recorder -f \"$OUT\" >/dev/null 2>&1 & echo started; " +
            "else notify-send 'Screen Recording' 'Install wl-screenrec or wf-recorder first' 2>/dev/null || true; echo missing; fi"
        ]);
    }

    Process {
        id: powerProfileGetter
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                const val = controlCenter.trimString(text).toLowerCase();
                if (val.length > 0)
                    controlCenter.powerProfileName = val;
            }
        }
    }

    Process {
        id: powerProfileSetter
        onExited: controlCenter.refreshSystemToggles()
    }

    Process {
        id: nightLightGetter
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                controlCenter.nightLightActive = controlCenter.trimString(text) === "on";
            }
        }
    }

    Process { id: nightLightSetter }

    Process {
        id: screenRecGetter
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                controlCenter.localScreenRecActive = controlCenter.trimString(text) === "on";
            }
        }
    }

    Process {
        id: screenRecToggleProcess
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                if (controlCenter.trimString(text) === "started")
                    controlCenter.localScreenRecActive = true;
            }
        }
    }

    Process { id: actionExec }

    Process {
        id: nmcliWifiStatusProcess
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    let res = JSON.parse(text);
                    controlCenter.nmcliWifiEnabled = res.enabled;
                } catch(e) {}
                controlCenter.nmcliWifiBusy = false;
            }
        }
    }

    Process {
        id: nmcliWifiNetworksProcess
        stdout: StdioCollector {
            waitForEnd: true
            onStreamFinished: {
                try {
                    let res = JSON.parse(text);
                    controlCenter.nmcliWifiNetworks = res;
                    controlCenter.nmcliWifiScanning = false;
                    
                    let activeSsid = "";
                    for(let i=0; i<res.length; ++i) {
                        if (res[i].connected) {
                            activeSsid = res[i].name;
                            break;
                        }
                    }
                    controlCenter.nmcliCurrentSsid = activeSsid;
                } catch(e) {
                    controlCenter.nmcliWifiScanning = false;
                }
            }
        }
    }

    Process {
        id: nmcliWifiToggleProcess
        onExited: controlCenter.requestWifiStateRefresh()
    }

    Process {
        id: nmcliWifiConnectProcess
        onExited: controlCenter.requestWifiListRefresh(true)
    }

    Process {
        id: nmcliWifiDisconnectProcess
        onExited: controlCenter.requestWifiListRefresh(true)
    }

    Timer {
        id: nmcliWifiPollTimer
        interval: 10000
        repeat: true
        running: controlCenter.wifiPanelOpen
        onTriggered: {
            controlCenter.requestWifiStateRefresh();
            controlCenter.requestWifiListRefresh(false);
        }
    }

    property var onTodoToggle: null
    property var onPomodoroToggle: null
    property var onClipboardToggle: null
    property var onVolumeMixerToggle: null
    property var onAppLauncherToggle: null

    Timer {
        id: bluetoothScanStopTimer
        interval: 8000
        repeat: false
        onTriggered: {
            if (controlCenter.bluetoothAdapter && controlCenter.bluetoothAdapter.discovering)
                controlCenter.bluetoothAdapter.discovering = false;
            controlCenter.bluetoothInfoMessage = "";
        }
    }

    onNmcliWifiEnabledChanged: {
        if (!nmcliWifiEnabled)
            controlCenter.clearWifiPrompt();
    }

    onBluetoothDeviceValuesChanged: {
        ensurePairedDevicesTrusted();
    }

    Component.onCompleted: {
        ensurePairedDevicesTrusted();
    }

    Connections {
        target: bluetoothAdapter

        function onEnabledChanged() {
            if (!controlCenter.bluetoothAdapter.enabled) {
                controlCenter.bluetoothPairAndConnectPath = "";
                controlCenter.bluetoothInfoMessage = "";
                controlCenter.bluetoothError = "";
                bluetoothScanStopTimer.stop();
            } else {
                controlCenter.ensurePairedDevicesTrusted();
                if (controlCenter.bluetoothPanelOpen && !controlCenter.bluetoothAdapter.discovering) {
                    controlCenter.bluetoothError = "";
                    controlCenter.bluetoothInfoMessage = "";
                    controlCenter.bluetoothAdapter.discovering = true;
                    bluetoothScanStopTimer.restart();
                }
            }
        }

        function onDiscoveringChanged() {
            if (!controlCenter.bluetoothAdapter.discovering)
                bluetoothScanStopTimer.stop();
        }
    }

    Connections {
        target: bluetoothPairingAgent

        function onRequestChanged() {
            controlCenter.bluetoothPendingSecretValue = "";
            if (controlCenter.bluetoothPairingActive) {
                controlCenter.bluetoothError = "";
                controlCenter.setConnectivityPanelOpen("bluetooth", true);
            }
        }

        function onRegistrationErrorChanged() {
            if (!controlCenter.bluetoothPairingAgent)
                return;

            if (!controlCenter.bluetoothPairingAgent.registered
                    && controlCenter.bluetoothPairingAgent.registrationError.length > 0
                    && controlCenter.bluetoothPanelOpen) {
                controlCenter.bluetoothError = controlCenter.bluetoothPairingAgent.registrationError;
            }
        }
    }

    Connections {
        target: controlCenter.bluetoothPairAndConnectDevice

        function onPairedChanged() {
            const dev = controlCenter.bluetoothPairAndConnectDevice;
            if (!dev)
                return;

            if (dev.paired || dev.bonded) {
                if (!dev.trusted)
                    dev.trusted = true;
                if (!dev.connected && dev.state !== BluetoothDeviceState.Connecting) {
                    dev.connect();
                    controlCenter.bluetoothInfoMessage = "Connecting to " + controlCenter.bluetoothDeviceName(dev) + "...";
                }
            }
        }

        function onBondedChanged() {
            onPairedChanged();
        }

        function onPairingChanged() {
            const dev = controlCenter.bluetoothPairAndConnectDevice;
            if (!dev)
                return;

            if (!dev.pairing && !(dev.paired || dev.bonded)) {
                controlCenter.bluetoothPairAndConnectPath = "";
                controlCenter.bluetoothInfoMessage = "";
                if (!controlCenter.bluetoothPairingActive)
                    controlCenter.bluetoothError = "Pairing failed or was canceled.";
            }
        }

        function onConnectedChanged() {
            const dev = controlCenter.bluetoothPairAndConnectDevice;
            if (!dev)
                return;

            if (dev.connected) {
                if (!dev.trusted)
                    dev.trusted = true;
                controlCenter.bluetoothPairAndConnectPath = "";
                controlCenter.bluetoothInfoMessage = "";
                controlCenter.bluetoothError = "";
            }
        }

        function onStateChanged() {
            const dev = controlCenter.bluetoothPairAndConnectDevice;
            if (!dev)
                return;

            if (dev.connected) {
                controlCenter.bluetoothPairAndConnectPath = "";
                controlCenter.bluetoothInfoMessage = "";
                controlCenter.bluetoothError = "";
            } else if (dev.state === BluetoothDeviceState.Disconnected
                    && !dev.pairing
                    && (dev.paired || dev.bonded)
                    && controlCenter.bluetoothInfoMessage.indexOf("Connecting") === 0) {
                controlCenter.bluetoothPairAndConnectPath = "";
                controlCenter.bluetoothInfoMessage = "";
            }
        }
    }

    Column {
        anchors.fill: parent
        spacing: 12

        Item {
            width: parent.width
            height: 28

            Item {
                anchors.left: parent.left
                anchors.leftMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                width: 220
                height: parent.height

                Text {
                    id: timeLabel
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: currentTime
                    color: "#f7f8fb"
                    font.pixelSize: 19
                    font.family: heroFontFamily
                    font.weight: Font.Bold
                    font.letterSpacing: -0.45
                }

                Text {
                    anchors.left: timeLabel.right
                    anchors.leftMargin: 10
                    anchors.baseline: timeLabel.baseline
                    text: currentDateLabel
                    color: textSecondary
                    font.pixelSize: 12
                    font.family: textFontFamily
                    font.weight: Font.Medium
                }
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 2
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5

                Text {
                    text: UserConfig.controlCenterIcons["charging"]
                    color: "#ffffff"
                    font.pixelSize: 13
                    font.family: iconFontFamily
                    visible: isCharging
                    anchors.verticalCenter: parent.verticalCenter
                }

                Text {
                    text: batteryCapacity + "%"
                    color: "#ffffff"
                    font.pixelSize: 13
                    font.family: textFontFamily
                    font.weight: Font.DemiBold
                    anchors.verticalCenter: parent.verticalCenter
                }

                Item {
                    width: 28
                    height: 14
                    anchors.verticalCenter: parent.verticalCenter

                    Rectangle {
                        anchors.fill: parent
                        anchors.rightMargin: 2
                        radius: 4
                        color: "transparent"
                        border.color: "#8e8e93"
                        border.width: 1

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.margins: 2
                            radius: 2
                            width: (parent.width - 4) * (batteryCapacity / 100.0)
                            color: {
                                if (batteryCapacity <= 10) return "#88ffffff";
                                if (batteryCapacity <= 20) return "#b8ffffff";
                                return "#e6ffffff";
                            }

                            Behavior on width {
                                NumberAnimation {
                                    duration: 300
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }
                    }

                    Rectangle {
                        width: 2
                        height: 6
                        radius: 1
                        color: "#8e8e93"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }

        Item {
            width: parent.width
            height: 80

            Row {
                id: connectivityCardsRow
                anchors.fill: parent
                spacing: 12

                Rectangle {
                    id: wifiCard
                    width: (connectivityCardsRow.width - connectivityCardsRow.spacing) / 2
                    height: connectivityCardsRow.height
                    radius: 20
                    color: (wifiCardMouse.containsMouse || wifiPanelOpen) ? cardFillActive : moduleColor
                    border.width: 1
                    border.color: wifiPanelOpen ? "#48ffffff" : "#26ffffff"

                    Behavior on color {
                        ColorAnimation {
                            duration: 120
                        }
                    }

                    MouseArea {
                        id: wifiCardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.top: parent.top
                        anchors.topMargin: 12
                        text: wifiGlyph
                        color: wifiEnabled ? cardAccent : "#878a92"
                        font.pixelSize: 18
                        font.family: iconFontFamily
                    }

                    Rectangle {
                        id: wifiSwitchTrack
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.top: parent.top
                        anchors.topMargin: 12
                        width: 34
                        height: 20
                        radius: 10
                        color: wifiEnabled ? "#5cffffff" : "#24ffffff"

                        Behavior on color {
                            ColorAnimation {
                                duration: 120
                            }
                        }

                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            y: 2
                            x: wifiEnabled ? 16 : 2
                            color: "#ffffff"

                            Behavior on x {
                                NumberAnimation {
                                    duration: 140
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }

                        MouseArea {
                            id: wifiToggleArea
                            anchors.fill: parent
                            enabled: wifiSupported && wifiAvailable && !wifiBusy
                            onClicked: controlCenter.toggleWifiEnabled()
                        }
                    }

                    Item {
                        id: wifiDetailButton
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.bottomMargin: 8
                        height: 30

                        Text {
                            anchors.left: parent.left
                            anchors.right: wifiChevron.left
                            anchors.rightMargin: 8
                            anchors.top: parent.top
                            text: "Wi-Fi"
                            color: textPrimary
                            font.pixelSize: 13
                            font.family: textFontFamily
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.right: wifiChevron.left
                            anchors.rightMargin: 8
                            anchors.bottom: parent.bottom
                            text: wifiStatusText
                            color: "#9b9da4"
                            font.pixelSize: 10
                            font.family: textFontFamily
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            id: wifiChevron
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: "›"
                            color: wifiPanelOpen ? "#c7c9cf" : "#8f9198"
                            font.pixelSize: 17
                            font.family: textFontFamily
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: controlCenter.toggleConnectivityOverlay("wifi")
                        }
                    }
                }

                Rectangle {
                    id: bluetoothCard
                    width: (connectivityCardsRow.width - connectivityCardsRow.spacing) / 2
                    height: connectivityCardsRow.height
                    radius: 20
                    color: (bluetoothCardMouse.containsMouse || bluetoothPanelOpen) ? cardFillActive : moduleColor
                    border.width: 1
                    border.color: bluetoothPanelOpen ? "#48ffffff" : "#26ffffff"

                    Behavior on color {
                        ColorAnimation {
                            duration: 120
                        }
                    }

                    MouseArea {
                        id: bluetoothCardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.top: parent.top
                        anchors.topMargin: 12
                        text: bluetoothGlyph
                        color: bluetoothEnabled ? cardAccent : "#878a92"
                        font.pixelSize: 18
                        font.family: iconFontFamily
                    }

                    Rectangle {
                        id: bluetoothSwitchTrack
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.top: parent.top
                        anchors.topMargin: 12
                        width: 34
                        height: 20
                        radius: 10
                        color: bluetoothEnabled ? "#5cffffff" : "#24ffffff"

                        Behavior on color {
                            ColorAnimation {
                                duration: 120
                            }
                        }

                        Rectangle {
                            width: 16
                            height: 16
                            radius: 8
                            y: 2
                            x: bluetoothEnabled ? 16 : 2
                            color: "#ffffff"

                            Behavior on x {
                                NumberAnimation {
                                    duration: 140
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }

                        MouseArea {
                            id: bluetoothToggleArea
                            anchors.fill: parent
                            enabled: bluetoothAvailable && !bluetoothBusy
                            onClicked: controlCenter.toggleBluetoothEnabled()
                        }
                    }

                    Item {
                        id: bluetoothDetailButton
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        anchors.bottomMargin: 8
                        height: 30

                        Text {
                            anchors.left: parent.left
                            anchors.right: bluetoothChevron.left
                            anchors.rightMargin: 8
                            anchors.top: parent.top
                            text: "Bluetooth"
                            color: textPrimary
                            font.pixelSize: 13
                            font.family: textFontFamily
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.right: bluetoothChevron.left
                            anchors.rightMargin: 8
                            anchors.bottom: parent.bottom
                            text: bluetoothStatusText
                            color: "#9b9da4"
                            font.pixelSize: 10
                            font.family: textFontFamily
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            id: bluetoothChevron
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: "›"
                            color: bluetoothPanelOpen ? "#c7c9cf" : "#8f9198"
                            font.pixelSize: 17
                            font.family: textFontFamily
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: controlCenter.toggleConnectivityOverlay("bluetooth")
                        }
                    }
                }
            }
        }

        // ── Utility toggles (Power Profile, Screen Rec, Night Light) ─────────
        Row {
            id: utilityRow
            width: parent.width
            height: 62
            spacing: 8

            // Power Profile
            Rectangle {
                id: powerProfileCard
                width: (utilityRow.width - utilityRow.spacing * 2) / 3
                height: utilityRow.height
                radius: 18
                color: powerProfileMouse.containsMouse ? moduleHover : moduleColor
                border.width: 1
                border.color: powerProfileName === "performance" ? "#55ffffff" : "#26ffffff"

                Behavior on color { ColorAnimation { duration: 120 } }

                MouseArea {
                    id: powerProfileMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: controlCenter.cyclePowerProfile()
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 3
                    width: parent.width - 14

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: powerProfileName === "performance" ? "󰓅" : (powerProfileName === "quiet" || powerProfileName === "cool" ? "󰌪" : "󰾅")
                        color: textPrimary
                        font.pixelSize: 16
                        font.family: iconFontFamily
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Power"
                        color: textPrimary
                        font.pixelSize: 11
                        font.family: textFontFamily
                        font.weight: Font.DemiBold
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: powerProfileName.charAt(0).toUpperCase() + powerProfileName.slice(1)
                        color: textSecondary
                        font.pixelSize: 10
                        font.family: textFontFamily
                        elide: Text.ElideRight
                    }
                }
            }

            // Screen Recording
            Rectangle {
                id: screenRecCard
                width: (utilityRow.width - utilityRow.spacing * 2) / 3
                height: utilityRow.height
                radius: 18
                color: isScreenRecording
                    ? "#34ffffff"
                    : (screenRecMouse.containsMouse ? moduleHover : moduleColor)
                border.width: 1
                border.color: isScreenRecording ? "#66ffffff" : "#26ffffff"

                Behavior on color { ColorAnimation { duration: 120 } }

                MouseArea {
                    id: screenRecMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: controlCenter.toggleScreenRecording()
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 3
                    width: parent.width - 14

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "󰑊"
                        color: isScreenRecording ? "#ffffff" : "#d4d4d8"
                        font.pixelSize: 16
                        font.family: iconFontFamily
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Screen Rec"
                        color: textPrimary
                        font.pixelSize: 11
                        font.family: textFontFamily
                        font.weight: Font.DemiBold
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: isScreenRecording ? "Recording" : "Ready"
                        color: isScreenRecording ? "#f5f5f7" : textSecondary
                        font.pixelSize: 10
                        font.family: textFontFamily
                    }
                }
            }

            // Night Light
            Rectangle {
                id: nightLightCard
                width: (utilityRow.width - utilityRow.spacing * 2) / 3
                height: utilityRow.height
                radius: 18
                color: nightLightActive
                    ? "#34ffffff"
                    : (nightLightMouse.containsMouse ? moduleHover : moduleColor)
                border.width: 1
                border.color: nightLightActive ? "#66ffffff" : "#26ffffff"

                Behavior on color { ColorAnimation { duration: 120 } }

                MouseArea {
                    id: nightLightMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: controlCenter.toggleNightLight()
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 3
                    width: parent.width - 14

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "󰖔"
                        color: nightLightActive ? "#ffffff" : "#d4d4d8"
                        font.pixelSize: 16
                        font.family: iconFontFamily
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Night Light"
                        color: textPrimary
                        font.pixelSize: 11
                        font.family: textFontFamily
                        font.weight: Font.DemiBold
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: nightLightActive ? "On" : "Off"
                        color: nightLightActive ? "#f5f5f7" : textSecondary
                        font.pixelSize: 10
                        font.family: textFontFamily
                    }
                }
            }
        }

        // ── Quick action buttons ──────────────────────────────────────────────
        Row {
            id: actionRow
            width: parent.width
            spacing: 8

            Repeater {
                model: UserConfig.controlCenterActions
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width:  (actionRow.width - 24) / 4
                    height: 44
                    radius: 14
                    color: btnMouse.containsMouse ? "#28ffffff" : "#16ffffff"
                    border.width: 1
                    border.color: btnMouse.containsMouse ? "#40ffffff" : "#22ffffff"
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        anchors.centerIn: parent
                        text:  modelData.icon
                        color: "#f5f5f7"
                        font.pixelSize: 18
                        font.family:    controlCenter.iconFontFamily
                    }

                    MouseArea {
                        id: btnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            if (modelData.command === "__todo__") {
                                if (controlCenter.onTodoToggle) controlCenter.onTodoToggle();
                            } else if (modelData.command === "__pomodoro__") {
                                if (controlCenter.onPomodoroToggle) controlCenter.onPomodoroToggle();
                            } else if (modelData.command === "__clipboard__") {
                                if (controlCenter.onClipboardToggle) controlCenter.onClipboardToggle();
                            } else if (modelData.command === "__volume_mixer__") {
                                if (controlCenter.onVolumeMixerToggle) controlCenter.onVolumeMixerToggle();
                            } else if (modelData.command === "__launcher__") {
                                if (controlCenter.onAppLauncherToggle) controlCenter.onAppLauncherToggle();
                            } else {
                                actionExec.exec(["sh", "-c", modelData.command]);
                            }
                        }
                    }
                }
            }
        }
    }

}
