pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import IslandBackend
import Quickshell.Bluetooth
import Quickshell.Io
import "../core"


Item {
    id: controlCenter

    signal connectivityPanelRequested(string kind, bool open)


    property bool showCondition: false
    property string iconFontFamily: UserConfig.iconFontFamily
    property string textFontFamily: UserConfig.textFontFamily
    property string heroFontFamily: UserConfig.heroFontFamily
    // ... rest of properties ...

    scale: showCondition ? 1.0 : 0.12
    transformOrigin: Item.Top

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
    property int currentWorkspace: 1
    property string currentTrack: ""
    property string currentArtist: ""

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

    property string powerProfileName: ""
    property var powerProfileChoices: ["performance", "power-saver", "ultra-saver"]

    FileView {
        id: sharedPowerProfileFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/power-profile.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                if (parsed && typeof parsed.profile === "string" && parsed.profile.length > 0)
                    controlCenter.powerProfileName = parsed.profile.trim().toLowerCase();
            } catch (e) {}
        }
    }
    property bool nightLightActive: false
    property bool localScreenRecActive: false
    property bool sharedScreenRecActive: false
    readonly property bool isScreenRecording: SystemServices.screenRecordingActive || localScreenRecActive || sharedScreenRecActive

    FileView {
        id: sharedRecordingStateFile
        path: Quickshell.env("HOME") + "/.local/state/quickshell/recording-state.json"
        watchChanges: true
        preload: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: {
            try {
                const parsed = JSON.parse(String(text() || "").trim() || "{}");
                controlCenter.sharedScreenRecActive = Boolean(parsed && parsed.active);
            } catch (e) {
                controlCenter.sharedScreenRecActive = false;
            }
        }
    }
    readonly property string nightLightShaderPath: decodeURIComponent(String(Qt.resolvedUrl("../../shaders/nightlight.glsl")).replace(/^file:\/\//, ""))

    readonly property var wifiNetworks: WifiController.networks

    readonly property color panelColor: StyleTokens.transparent
    readonly property color moduleColor: "#18ffffff"
    readonly property color moduleHover: "#26ffffff"
    readonly property color trackColor: "#22ffffff"
    readonly property color textPrimary: StyleTokens.textPrimary
    readonly property color textSecondary: "#b6bac3"
    readonly property color cardAccent: StyleTokens.textPrimary
    readonly property color cardAccentPressed: "#d4d4d8"
    readonly property color cardFillActive: "#28ffffff"
    readonly property color cardFillHover: "#22ffffff"
    readonly property color buttonFill: StyleTokens.textPrimary
    readonly property color buttonFillHover: StyleTokens.white
    readonly property color buttonFillPressed: "#e9e9ec"
    readonly property string wifiGlyph: ""
    readonly property string bluetoothGlyph: ""
    readonly property bool bluetoothAvailable: !!bluetoothAdapter
    readonly property var bluetoothAdapter: Bluetooth.defaultAdapter
    readonly property var bluetoothDeviceValues: deduplicateBluetoothDevices(bluetoothAdapter ? bluetoothAdapter.devices.values : [])
    readonly property var bluetoothPairAndConnectDevice: findBluetoothDeviceByPath(bluetoothPairAndConnectPath)
    readonly property bool wifiSupported: WifiController.supported
    readonly property bool wifiReadOnly: WifiController.readOnly
    readonly property bool wifiAvailable: WifiController.available
    readonly property bool wifiEnabled: WifiController.enabled
    readonly property bool wifiBusy: WifiController.busy
    readonly property bool wifiListRunning: WifiController.scanning
    readonly property string wifiCurrentSsid: WifiController.currentSsid
    readonly property string wifiInfoMessage: wifiLocalInfoMessage.length > 0 ? wifiLocalInfoMessage : WifiController.infoMessage
    readonly property string wifiError: wifiLocalError.length > 0 ? wifiLocalError : WifiController.errorMessage
    readonly property string wifiUnsupportedReason: WifiController.unsupportedReason
    readonly property string wifiAvailabilityMessage: (!wifiSupported || !wifiAvailable) ? wifiUnsupportedReason : ""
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
    readonly property bool hasConnectivityPrompt: wifiPendingPasswordSsid.length > 0 || bluetoothPairingActive || bluetoothRenameAddress.length > 0
    property string bluetoothRenameAddress: ""
    property string bluetoothRenameCurrentName: ""
    property string bluetoothRenameValue: ""
    readonly property bool anyConnectivityPanelOpen: wifiPanelOpen || bluetoothPanelOpen
    readonly property string wifiStatusText: {
        if (!wifiSupported && wifiUnsupportedReason.length > 0) return WifiController.statusText;
        if (!wifiEnabled) return "Off";
        if (wifiCurrentSsid.length > 0) return wifiCurrentSsid;
        if (wifiListRunning) return "Scanning...";
        return "Not Connected";
    }
    readonly property string bluetoothStatusText: buildBluetoothStatusText()
    readonly property string bluetoothAvailabilityMessage: bluetoothAvailable ? "" : "No Bluetooth adapter is available."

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
        WifiController.clearMessages();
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
        cancelBluetoothRename();
        clearBluetoothMessages();
    }

    function requestWifiStateRefresh() {
        if (!showCondition) return;
        WifiController.refreshState();
    }

    function requestWifiListRefresh(rescan) {
        if (!showCondition) return;
        if (!wifiAvailable || !wifiEnabled) return;
        WifiController.refreshNetworks(!!rescan);
    }

    function toggleWifiEnabled() {
        clearWifiPrompt();
        clearWifiMessages();
        WifiController.setEnabled(!wifiEnabled);
    }

    function disconnectWifi() {
        clearWifiPrompt();
        clearWifiMessages();
        WifiController.disconnectCurrent();
    }

    function connectWifiNetwork(network) {
        if (!network) return;
        if (!wifiSupported || wifiReadOnly) {
            wifiLocalError = wifiUnsupportedReason || "Wi-Fi control is unavailable.";
            return;
        }
        if (!wifiEnabled) {
            wifiLocalError = "Turn on Wi-Fi first.";
            return;
        }
        if (network.connected) return;

        const rawSsid = network.ssid !== undefined ? network.ssid : network.name;
        const ssid = trimString(rawSsid);
        const secure = network.secure !== undefined ? !!network.secure : (network.security !== 0);
        const savedConnection = !!network.savedConnection;

        if (!ssid) {
            wifiLocalError = "Hidden networks are not supported in this panel yet.";
            return;
        }

        clearWifiPrompt();
        clearWifiMessages();

        if (secure && !savedConnection) {
            wifiPendingPasswordSsid = ssid;
            wifiPendingPasswordValue = "";
            wifiLocalInfoMessage = "Enter the password for " + ssid + ".";
            return;
        }

        WifiController.connectToNetwork(ssid);
    }

    function submitWifiPassword() {
        const ssid = trimString(wifiPendingPasswordSsid);
        if (!ssid) return;

        const password = trimString(wifiPendingPasswordValue);
        if (password.length === 0) {
            wifiLocalError = "Enter a password first.";
            return;
        }

        clearWifiPrompt();
        clearWifiMessages();
        WifiController.connectToNetwork(ssid, password);
    }

    function bluetoothDeviceName(device) {
        if (!device) return "Unknown device";
        // Prefer BlueZ Alias (device.name) over factory Name (device.deviceName) so renames show immediately!
        const alias = trimString(device.name);
        if (alias.length > 0) return alias;

        const preferred = trimString(device.deviceName);
        if (preferred.length > 0) return preferred;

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

    function openBluetoothRename(device) {
        if (!device) return;
        const addr = trimString(device.address);
        if (!addr) return;
        bluetoothRenameAddress = addr;
        bluetoothRenameCurrentName = bluetoothDeviceName(device);
        bluetoothRenameValue = bluetoothRenameCurrentName;
    }

    function cancelBluetoothRename() {
        bluetoothRenameAddress = "";
        bluetoothRenameCurrentName = "";
        bluetoothRenameValue = "";
    }

    function submitBluetoothRename() {
        const addr = trimString(bluetoothRenameAddress);
        const newAlias = trimString(bluetoothRenameValue);
        if (!addr || !newAlias) {
            cancelBluetoothRename();
            return;
        }
        const devPath = "/org/bluez/hci0/dev_" + addr.toUpperCase().replace(/:/g, "_");
        Quickshell.execDetached([
            "busctl", "set-property", "org.bluez", devPath,
            "org.bluez.Device1", "Alias", "s", newAlias
        ]);
        cancelBluetoothRename();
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
            duration: controlCenter.showCondition ? 240 : 100
            easing.type: Easing.InOutQuad
        }
    }

    function refreshSystemToggles() {
        powerProfileGetter.exec(["sh", "-c", "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-saver.active\" ]; then echo ultra-saver; elif [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-perf.active\" ]; then echo performance; elif command -v powerprofilesctl >/dev/null 2>&1; then powerprofilesctl get; elif [ -r /sys/firmware/acpi/platform_profile ]; then cat /sys/firmware/acpi/platform_profile; fi"]);
        nightLightGetter.exec(["sh", "-c", "hyprctl getoption decoration:screen_shader 2>/dev/null | grep -q nightlight.glsl && echo on || echo off"]);
        screenRecGetter.exec(["sh", "-c", "(pgrep -f '^gpu-screen-recorder ' >/dev/null 2>&1 || pgrep -x wl-screenrec >/dev/null 2>&1 || pgrep -x wf-recorder >/dev/null 2>&1) && echo on || echo off"]);
    }

    function labelForPowerProfile(name) {
        if (name === "performance") return "Performance";
        if (name === "ultra-saver") return "Battery Saver";
        return "Balanced";
    }

    function writeSharedPowerProfile(name) {
        const clean = String(name || "power-saver").trim().toLowerCase();
        const label = labelForPowerProfile(clean);
        const payload = JSON.stringify({ profile: clean, label: label });
        Quickshell.execDetached([
            "sh", "-c",
            "mkdir -p \"$(dirname \"$1\")\" && printf '%s' \"$2\" > \"$1.tmp\" && mv -f \"$1.tmp\" \"$1\"",
            "sh",
            Quickshell.env("HOME") + "/.local/state/quickshell/power-profile.json",
            payload
        ]);
    }

    function setPowerProfile(next) {
        const acpiNext = next === "power-saver" ? "quiet" : next;
        powerProfileName = next;
        writeSharedPowerProfile(next);
        if (next === "ultra-saver") {
            powerProfileSetter.exec(["sh", "-c",
                "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-perf.active\" ]; then ULTRA_PERF_GUI=1 \"$HOME/.local/bin/ultra-perf\" off >/dev/null 2>&1 || true; fi; " +
                "ULTRA_SAVER_GUI=1 \"$HOME/.local/bin/ultra-saver\" on >/dev/null 2>&1 || true"
            ]);
            return;
        }
        if (next === "performance") {
            powerProfileSetter.exec(["sh", "-c",
                "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-saver.active\" ]; then ULTRA_SAVER_GUI=1 \"$HOME/.local/bin/ultra-saver\" off >/dev/null 2>&1 || true; fi; " +
                "ULTRA_PERF_GUI=1 \"$HOME/.local/bin/ultra-perf\" on >/dev/null 2>&1 || true"
            ]);
            return;
        }
        const restorePrefix =
            "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-saver.active\" ]; then ULTRA_SAVER_GUI=1 \"$HOME/.local/bin/ultra-saver\" off >/dev/null 2>&1 || true; fi; " +
            "if [ -f \"${XDG_RUNTIME_DIR:-/tmp}/ultra-perf.active\" ]; then ULTRA_PERF_GUI=1 \"$HOME/.local/bin/ultra-perf\" off >/dev/null 2>&1 || true; fi; ";
        powerProfileSetter.exec(["sh", "-c",
            restorePrefix +
            "if command -v powerprofilesctl >/dev/null 2>&1; then powerprofilesctl set " + next + "; " +
            "elif [ -w /sys/firmware/acpi/platform_profile ]; then echo " + acpiNext + " > /sys/firmware/acpi/platform_profile; " +
            "elif sudo -n sh -c 'echo " + acpiNext + " > /sys/firmware/acpi/platform_profile' 2>/dev/null; then true; " +
            "else notify-send 'Power Profile' 'Install power-profiles-daemon or allow write access to /sys/firmware/acpi/platform_profile' 2>/dev/null || true; fi"
        ]);
    }

    function cyclePowerProfile() {
        const choices = powerProfileChoices && powerProfileChoices.length > 0 ? powerProfileChoices : ["performance", "power-saver", "ultra-saver"];
        const idx = choices.indexOf(powerProfileName);
        setPowerProfile(choices[(idx + 1) % choices.length]);
    }

    function toggleNightLight() {
        const next = !nightLightActive;
        nightLightActive = next;
        const target = next ? nightLightShaderPath : "[[EMPTY]]";
        const escaped = target.replace(/\\/g, "\\\\").replace(/'/g, "\\'");
        nightLightSetter.exec(["sh", "-c",
            "if hyprctl eval \"hl.config({ decoration = { screen_shader = '" + escaped + "' } })\" 2>/dev/null | grep -q '^ok'; then true; " +
            "else hyprctl keyword decoration:screen_shader \"" + target + "\"; fi"
        ]);
    }

    function toggleScreenRecording() {
        if (isScreenRecording) {
            localScreenRecActive = false;
            sharedScreenRecActive = false;
            screenRecToggleProcess.exec(["sh", "-c",
                "if pgrep -f '^gpu-screen-recorder ' >/dev/null 2>&1; then \"$HOME/.config/quickshell/screenshot/scripts/record.sh\" stop; " +
                "else pkill -INT wl-screenrec 2>/dev/null || true; pkill -INT wf-recorder 2>/dev/null || true; notify-send 'Screen Recording' 'Saved to ~/Videos/Recordings' 2>/dev/null || true; fi"
            ]);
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
                const raw = controlCenter.trimString(text).toLowerCase();
                const val = (raw === "quiet" || raw === "cool" || raw === "low-power") ? "power-saver" : raw;
                if (val.length > 0) {
                    controlCenter.powerProfileName = val;
                    controlCenter.writeSharedPowerProfile(val);
                }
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

    Process {
        id: nightLightSetter
        onExited: controlCenter.refreshSystemToggles()
    }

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

    Connections {
        target: WifiController

        function onEnabledChanged() {
            if (!WifiController.enabled)
                controlCenter.clearWifiPrompt();
        }
    }

    onBluetoothDeviceValuesChanged: {
        ensurePairedDevicesTrusted();
    }

    Component.onCompleted: {
        ensurePairedDevicesTrusted();
    }

    Connections {
        target: controlCenter.bluetoothAdapter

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
        target: controlCenter.bluetoothPairingAgent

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
                    text: controlCenter.currentTime
                    color: "#f7f8fb"
                    font.pixelSize: 19
                    font.family: controlCenter.heroFontFamily
                    font.weight: Font.Bold
                    font.letterSpacing: -0.45
                }

                Text {
                    anchors.left: timeLabel.right
                    anchors.leftMargin: 10
                    anchors.baseline: timeLabel.baseline
                    text: controlCenter.currentDateLabel
                    color: controlCenter.textSecondary
                    font.pixelSize: 12
                    font.family: controlCenter.textFontFamily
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
                    color: StyleTokens.white
                    font.pixelSize: 13
                    font.family: controlCenter.iconFontFamily
                    visible: controlCenter.isCharging
                    anchors.verticalCenter: parent.verticalCenter
                }

                Text {
                    text: controlCenter.batteryCapacity + "%"
                    color: StyleTokens.white
                    font.pixelSize: 13
                    font.family: controlCenter.textFontFamily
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
                        color: StyleTokens.transparent
                        border.color: "#b4b8c2"
                        border.width: 1

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.margins: 2
                            radius: 2
                            width: (parent.width - 4) * (controlCenter.batteryCapacity / 100.0)
                            color: {
                                if (controlCenter.batteryCapacity <= 10) return "#88ffffff";
                                if (controlCenter.batteryCapacity <= 20) return "#b8ffffff";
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
                        color: "#b4b8c2"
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
                    color: (wifiCardMouse.containsMouse || controlCenter.wifiPanelOpen) ? controlCenter.cardFillActive : controlCenter.moduleColor
                    border.width: 1
                    border.color: controlCenter.wifiPanelOpen ? "#48ffffff" : "#26ffffff"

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
                        text: controlCenter.wifiGlyph
                        color: controlCenter.wifiEnabled ? controlCenter.cardAccent : "#b0b4be"
                        font.pixelSize: 18
                        font.family: controlCenter.iconFontFamily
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
                        color: controlCenter.wifiEnabled ? "#5cffffff" : "#24ffffff"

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
                            x: controlCenter.wifiEnabled ? 16 : 2
                            color: StyleTokens.white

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
                            enabled: controlCenter.wifiSupported && controlCenter.wifiAvailable && !controlCenter.wifiBusy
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
                            color: controlCenter.textPrimary
                            font.pixelSize: 13
                            font.family: controlCenter.textFontFamily
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.right: wifiChevron.left
                            anchors.rightMargin: 8
                            anchors.bottom: parent.bottom
                            text: controlCenter.wifiStatusText
                            color: StyleTokens.textMuted
                            font.pixelSize: 10
                            font.family: controlCenter.textFontFamily
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            id: wifiChevron
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: "›"
                            color: controlCenter.wifiPanelOpen ? "#d4d6dc" : "#b4b8c2"
                            font.pixelSize: 17
                            font.family: controlCenter.textFontFamily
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
                    color: (bluetoothCardMouse.containsMouse || controlCenter.bluetoothPanelOpen) ? controlCenter.cardFillActive : controlCenter.moduleColor
                    border.width: 1
                    border.color: controlCenter.bluetoothPanelOpen ? "#48ffffff" : "#26ffffff"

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
                        text: controlCenter.bluetoothGlyph
                        color: controlCenter.bluetoothEnabled ? controlCenter.cardAccent : "#b0b4be"
                        font.pixelSize: 18
                        font.family: controlCenter.iconFontFamily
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
                        color: controlCenter.bluetoothEnabled ? "#5cffffff" : "#24ffffff"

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
                            x: controlCenter.bluetoothEnabled ? 16 : 2
                            color: StyleTokens.white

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
                            enabled: controlCenter.bluetoothAvailable && !controlCenter.bluetoothBusy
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
                            color: controlCenter.textPrimary
                            font.pixelSize: 13
                            font.family: controlCenter.textFontFamily
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.right: bluetoothChevron.left
                            anchors.rightMargin: 8
                            anchors.bottom: parent.bottom
                            text: controlCenter.bluetoothStatusText
                            color: StyleTokens.textMuted
                            font.pixelSize: 10
                            font.family: controlCenter.textFontFamily
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }

                        Text {
                            id: bluetoothChevron
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            text: "›"
                            color: controlCenter.bluetoothPanelOpen ? "#d4d6dc" : "#b4b8c2"
                            font.pixelSize: 17
                            font.family: controlCenter.textFontFamily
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

        // ── Power Profiles (3 separate buttons) ───────────────────────────────
        Row {
            id: powerProfileRow
            width: parent.width
            height: 44
            spacing: 8

            Repeater {
                model: [
                    { id: "performance", label: "Performance", icon: "󰓅" },
                    { id: "power-saver", label: "Balanced", icon: "󰌪" },
                    { id: "ultra-saver", label: "Battery Saver", icon: "󰁺" }
                ]

                delegate: Rectangle {
                    id: profileBtn
                    required property var modelData
                    readonly property bool isActive: controlCenter.powerProfileName === modelData.id
                    width: (powerProfileRow.width - powerProfileRow.spacing * 2) / 3
                    height: powerProfileRow.height
                    radius: 15
                    color: isActive
                        ? "#34ffffff"
                        : (profileMouse.containsMouse ? controlCenter.moduleHover : controlCenter.moduleColor)
                    border.width: 1
                    border.color: isActive ? "#88ffffff" : "#26ffffff"

                    Behavior on color { ColorAnimation { duration: 120 } }

                    MouseArea {
                        id: profileMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: controlCenter.setPowerProfile(profileBtn.modelData.id)
                    }

                    Row {
                        anchors.centerIn: parent
                        spacing: 6

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: profileBtn.modelData.icon
                            color: profileBtn.isActive ? StyleTokens.white : "#d4d4d8"
                            font.pixelSize: 14
                            font.family: controlCenter.iconFontFamily
                        }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: profileBtn.modelData.label
                            color: profileBtn.isActive ? StyleTokens.white : controlCenter.textSecondary
                            font.pixelSize: 11
                            font.family: controlCenter.textFontFamily
                            font.weight: profileBtn.isActive ? Font.DemiBold : Font.Medium
                        }
                    }
                }
            }
        }

        // ── Utility toggles (Screen Rec, Night Light) ─────────────────────────
        Row {
            id: utilityRow
            width: parent.width
            height: 54
            spacing: 8

            // Screen Recording
            Rectangle {
                id: screenRecCard
                width: (utilityRow.width - utilityRow.spacing) / 2
                height: utilityRow.height
                radius: 18
                color: controlCenter.isScreenRecording
                    ? "#34ffffff"
                    : (screenRecMouse.containsMouse ? controlCenter.moduleHover : controlCenter.moduleColor)
                border.width: 1
                border.color: controlCenter.isScreenRecording ? "#66ffffff" : "#26ffffff"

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
                        color: controlCenter.isScreenRecording ? StyleTokens.white : "#d4d4d8"
                        font.pixelSize: 16
                        font.family: controlCenter.iconFontFamily
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Screen Rec"
                        color: controlCenter.textPrimary
                        font.pixelSize: 11
                        font.family: controlCenter.textFontFamily
                        font.weight: Font.DemiBold
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: controlCenter.isScreenRecording ? "Recording" : "Ready"
                        color: controlCenter.isScreenRecording ? StyleTokens.textPrimary : controlCenter.textSecondary
                        font.pixelSize: 10
                        font.family: controlCenter.textFontFamily
                    }
                }
            }

            // Night Light
            Rectangle {
                id: nightLightCard
                width: (utilityRow.width - utilityRow.spacing) / 2
                height: utilityRow.height
                radius: 18
                color: controlCenter.nightLightActive
                    ? "#34ffffff"
                    : (nightLightMouse.containsMouse ? controlCenter.moduleHover : controlCenter.moduleColor)
                border.width: 1
                border.color: controlCenter.nightLightActive ? "#66ffffff" : "#26ffffff"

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
                        color: controlCenter.nightLightActive ? StyleTokens.white : "#d4d4d8"
                        font.pixelSize: 16
                        font.family: controlCenter.iconFontFamily
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Night Light"
                        color: controlCenter.textPrimary
                        font.pixelSize: 11
                        font.family: controlCenter.textFontFamily
                        font.weight: Font.DemiBold
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: controlCenter.nightLightActive ? "On" : "Off"
                        color: controlCenter.nightLightActive ? StyleTokens.textPrimary : controlCenter.textSecondary
                        font.pixelSize: 10
                        font.family: controlCenter.textFontFamily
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
                    id: actionDelegate
                    required property var modelData
                    required property int index
                    width:  (actionRow.width - actionRow.spacing * (UserConfig.controlCenterActions.length - 1)) / Math.max(1, UserConfig.controlCenterActions.length)
                    height: 44
                    radius: 14
                    color: btnMouse.containsMouse ? "#28ffffff" : "#16ffffff"
                    border.width: 1
                    border.color: btnMouse.containsMouse ? "#40ffffff" : "#22ffffff"
                    Behavior on color { ColorAnimation { duration: 120 } }

                    Text {
                        anchors.centerIn: parent
                        text:  actionDelegate.modelData.icon
                        color: StyleTokens.textPrimary
                        font.pixelSize: 18
                        font.family:    controlCenter.iconFontFamily
                    }

                    MouseArea {
                        id: btnMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            if (actionDelegate.modelData.command === "__todo__") {
                                if (controlCenter.onTodoToggle) controlCenter.onTodoToggle();
                            } else if (actionDelegate.modelData.command === "__pomodoro__") {
                                if (controlCenter.onPomodoroToggle) controlCenter.onPomodoroToggle();
                            } else if (actionDelegate.modelData.command === "__clipboard__") {
                                if (controlCenter.onClipboardToggle) controlCenter.onClipboardToggle();
                            } else if (actionDelegate.modelData.command === "__volume_mixer__") {
                                if (controlCenter.onVolumeMixerToggle) controlCenter.onVolumeMixerToggle();
                            } else if (actionDelegate.modelData.command === "__launcher__") {
                                if (controlCenter.onAppLauncherToggle) controlCenter.onAppLauncherToggle();
                            } else {
                                actionExec.exec(["sh", "-c", actionDelegate.modelData.command]);
                            }
                        }
                    }
                }
            }
        }
    }

}
