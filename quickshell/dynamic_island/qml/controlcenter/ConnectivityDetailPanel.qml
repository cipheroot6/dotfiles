pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io
import IslandBackend
import Quickshell.Bluetooth


Item {
    id: root

    property var provider: null
    property string panelKind: "wifi"
    property string iconFontFamily: ""
    property string textFontFamily: ""
    property string heroFontFamily: textFontFamily
    property real presentationProgress: 1

    readonly property bool isWifi: panelKind === "wifi"
    readonly property bool isBluetooth: panelKind === "bluetooth"

    function safeString(value) {
        return value === undefined || value === null ? "" : String(value);
    }

    function wifiEntryVisible(connected) {
        if (!root.provider) return false;
        return !(connected && root.provider.wifiEnabled && safeString(root.provider.wifiCurrentSsid).length > 0);
    }

    function bluetoothDeviceVisible(device, section) {
        return root.provider && root.provider.bluetoothDeviceMatchesSection
            ? root.provider.bluetoothDeviceMatchesSection(device, section)
            : false;
    }

    function focusPromptField() {
        if (wifiPasswordPrompt.visible) {
            wifiPasswordField.forceActiveFocus();
            return;
        }

        if (bluetoothPairingPrompt.visible && bluetoothSecretField.visible) {
            bluetoothSecretField.forceActiveFocus();
            return;
        }

        if (bluetoothRenamePrompt.visible) {
            bluetoothRenameField.forceActiveFocus();
            bluetoothRenameField.selectAll();
        }
    }

    Timer {
        id: promptFocusTimer
        interval: 0
        repeat: false
        onTriggered: root.focusPromptField()
    }

    Connections {
        target: root.provider
        ignoreUnknownSignals: true

        function onWifiPendingPasswordSsidChanged() {
            promptFocusTimer.restart();
        }

        function onBluetoothPairingActiveChanged() {
            promptFocusTimer.restart();
        }
    }

    property color themePanelBg: "#c710121a"
    property color themeBorder: "#24e6eaf2"
    property bool externalSurface: false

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
                if (th.panelBg) themePanelBg = th.panelBg;
                if (th.border) themeBorder = th.border;
            } catch (e) {}
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 28
        color: root.externalSurface ? "transparent" : themePanelBg
        border.width: 0
        border.color: "transparent"
        clip: true

        // Prevent clicks on the panel background from propagating to dismissArea
        MouseArea {
            anchors.fill: parent
            onPressed: (mouse) => { mouse.accepted = true; }
        }
    }

    Item {
        id: contentRoot
        anchors.fill: parent
        anchors.margins: 16
        opacity: 0.45 + root.presentationProgress * 0.55

        Behavior on opacity {
            NumberAnimation {
                duration: 140
                easing.type: Easing.OutCubic
            }
        }

        Item {
            id: headerRow
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 24

            Text {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: root.isWifi ? "Wi-Fi" : "Bluetooth"
                color: "#f5f5f7"
                font.pixelSize: 15
                font.family: root.heroFontFamily
                font.weight: Font.Bold
            }

            Rectangle {
                id: wifiScanButton
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 24
                width: wifiScanLabel.implicitWidth + 18
                radius: 12
                visible: root.isWifi && root.provider && root.provider.wifiSupported && root.provider.wifiAvailable && root.provider.wifiEnabled
                color: wifiScanMouse.pressed
                    ? "#3a3a3e"
                    : (wifiScanMouse.containsMouse ? "#2c2c30" : "#242428")

                readonly property bool isScanning: !!(root.provider && root.provider.wifiListRunning)

                Text {
                    id: wifiScanLabel
                    anchors.centerIn: parent
                    text: wifiScanButton.isScanning ? "Scanning" : "Scan"
                    color: "#f5f5f7"
                    font.pixelSize: 11
                    font.family: root.textFontFamily
                    font.weight: Font.DemiBold
                }

                MouseArea {
                    id: wifiScanMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    enabled: root.provider && !wifiScanButton.isScanning
                    onClicked: {
                        if (root.provider)
                            root.provider.requestWifiListRefresh(true);
                    }
                }
            }

            Rectangle {
                id: btScanButton
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 24
                width: btScanLabel.implicitWidth + 18
                radius: 12
                visible: root.isBluetooth && root.provider && root.provider.bluetoothEnabled
                color: btScanMouse.pressed
                    ? "#3a3a3e"
                    : (btScanMouse.containsMouse ? "#2c2c30" : "#242428")

                readonly property bool isScanning: !!(root.provider
                    && root.provider.bluetoothAdapter
                    && root.provider.bluetoothAdapter.discovering)

                Text {
                    id: btScanLabel
                    anchors.centerIn: parent
                    text: btScanButton.isScanning ? "Stop" : "Scan"
                    color: btScanButton.isScanning ? "#f5f5f7" : "#f5f5f7"
                    font.pixelSize: 11
                    font.family: root.textFontFamily
                    font.weight: Font.DemiBold
                }

                MouseArea {
                    id: btScanMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (root.provider)
                            root.provider.toggleBluetoothScan();
                    }
                }
            }
        }

        Column {
            id: topSection
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: headerRow.bottom
            anchors.topMargin: 14
            spacing: 10

            Rectangle {
                width: parent.width
                height: visible ? 64 : 0
                radius: 16
                color: "transparent"
                visible: root.isWifi && root.provider && root.provider.wifiEnabled && root.provider.wifiCurrentSsid.length > 0

                MouseArea {
                    anchors.fill: parent
                    enabled: root.provider
                        && root.provider.wifiSupported
                        && root.provider.wifiAvailable
                        && !root.provider.wifiBusy
                    onClicked: {
                        if (root.provider)
                            root.provider.disconnectWifi();
                    }
                }

                Item {
                    anchors.fill: parent
                    anchors.margins: 14

                    Text {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.provider ? root.provider.wifiGlyph : ""
                        color: "#f5f5f7"
                        font.pixelSize: 16
                        font.family: root.iconFontFamily
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 28
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.rightMargin: 24
                        text: root.provider ? root.provider.wifiCurrentSsid : ""
                        color: "#f5f5f7"
                        font.pixelSize: 12
                        font.family: root.textFontFamily
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 28
                        anchors.bottom: parent.bottom
                        text: "Connected"
                        color: "#9da0a8"
                        font.pixelSize: 11
                        font.family: root.textFontFamily
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: "✓"
                        color: "#f5f5f7"
                        font.pixelSize: 18
                        font.family: root.textFontFamily
                        font.weight: Font.DemiBold
                    }
                }
            }

            Text {
                width: parent.width
                visible: root.provider && root.provider.wifiAvailabilityMessage.length > 0 && root.isWifi
                text: root.provider ? root.provider.wifiAvailabilityMessage : ""
                color: "#9b9da4"
                font.pixelSize: 11
                font.family: root.textFontFamily
                wrapMode: Text.Wrap
            }

            Text {
                width: parent.width
                visible: root.provider && root.provider.wifiInfoMessage.length > 0 && root.isWifi
                text: root.provider ? root.provider.wifiInfoMessage : ""
                color: "#e5e5e7"
                font.pixelSize: 11
                font.family: root.textFontFamily
                wrapMode: Text.Wrap
            }

            Text {
                width: parent.width
                visible: root.provider && root.provider.wifiError.length > 0 && root.isWifi
                text: root.provider ? root.provider.wifiError : ""
                color: "#d4d4d8"
                font.pixelSize: 11
                font.family: root.textFontFamily
                wrapMode: Text.Wrap
            }

            Text {
                width: parent.width
                visible: root.provider && root.provider.bluetoothAvailabilityMessage.length > 0 && root.isBluetooth
                text: root.provider ? root.provider.bluetoothAvailabilityMessage : ""
                color: "#9b9da4"
                font.pixelSize: 11
                font.family: root.textFontFamily
                wrapMode: Text.Wrap
            }

            Text {
                width: parent.width
                visible: root.provider && root.provider.bluetoothInfoMessage.length > 0 && root.isBluetooth
                text: root.provider ? root.provider.bluetoothInfoMessage : ""
                color: "#e5e5e7"
                font.pixelSize: 11
                font.family: root.textFontFamily
                wrapMode: Text.Wrap
            }

            Text {
                width: parent.width
                visible: root.provider && root.provider.bluetoothError.length > 0 && root.isBluetooth
                text: root.provider ? root.provider.bluetoothError : ""
                color: "#d4d4d8"
                font.pixelSize: 11
                font.family: root.textFontFamily
                wrapMode: Text.Wrap
            }

            Rectangle {
                id: bluetoothPairingPrompt
                width: parent.width
                height: visible
                    ? ((root.provider && root.provider.bluetoothPairingRequiresInput)
                        ? 122
                        : ((root.provider && root.provider.bluetoothPairingRequiresConfirmation) ? 110 : 82))
                    : 0
                radius: 16
                color: "#323236"
                visible: root.isBluetooth && root.provider && root.provider.bluetoothPairingActive
                clip: true

                onVisibleChanged: {
                    if (visible)
                        promptFocusTimer.restart();
                }

                Item {
                    anchors.fill: parent
                    anchors.margins: 12

                    Column {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        spacing: 10

                        Text {
                            width: parent.width
                            text: root.provider ? root.provider.bluetoothPairingTitle : ""
                            color: "#f5f5f7"
                            font.pixelSize: 12
                            font.family: root.textFontFamily
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }

                        Text {
                            width: parent.width
                            text: root.provider ? root.provider.bluetoothPairingMessage : ""
                            color: "#d2d4da"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            wrapMode: Text.Wrap
                        }
                    }

                    Row {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        spacing: 8
                        visible: root.provider
                            && (root.provider.bluetoothPairingRequiresInput
                                || root.provider.bluetoothPairingRequiresConfirmation)

                        Rectangle {
                            id: bluetoothSecretFieldFrame
                            width: visible
                                ? Math.max(0, parent.width - bluetoothPrimaryButton.width - bluetoothCancelButton.width - 16)
                                : 0
                            height: 34
                            radius: 12
                            color: "#212226"
                            border.color: "#3f4046"
                            border.width: 1
                            visible: root.provider && root.provider.bluetoothPairingRequiresInput

                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.provider && root.provider.bluetoothPairingNumericInput
                                    ? "Passkey"
                                    : "PIN"
                                color: "#adb1bb"
                                font.pixelSize: 11
                                font.family: root.textFontFamily
                                visible: bluetoothSecretField.text.length === 0 && !bluetoothSecretField.activeFocus
                            }

                            TextInput {
                                id: bluetoothSecretField
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.leftMargin: 12
                                anchors.rightMargin: 12
                                height: Math.min(parent.height - 8, implicitHeight + 2)
                                color: "#f5f5f7"
                                font.pixelSize: 11
                                font.family: root.textFontFamily
                                verticalAlignment: TextInput.AlignVCenter
                                topPadding: 0
                                bottomPadding: 0
                                leftPadding: 0
                                rightPadding: 0
                                clip: true
                                selectByMouse: true
                                cursorVisible: activeFocus
                                inputMethodHints: root.provider && root.provider.bluetoothPairingNumericInput
                                    ? Qt.ImhDigitsOnly
                                    : Qt.ImhNoPredictiveText
                                maximumLength: root.provider && root.provider.bluetoothPairingNumericInput ? 6 : 16
                                text: root.provider ? root.provider.bluetoothPendingSecretValue : ""
                                onTextChanged: {
                                    if (root.provider)
                                        root.provider.bluetoothPendingSecretValue = text;
                                }
                                Keys.onReturnPressed: {
                                    if (root.provider)
                                        root.provider.submitBluetoothPairingSecret();
                                }
                            }
                        }

                        Rectangle {
                            id: bluetoothPrimaryButton
                            width: root.provider && root.provider.bluetoothPairingRequiresInput ? 50 : 76
                            height: 34
                            radius: 12
                            color: "#f5f5f7"

                            Text {
                                anchors.centerIn: parent
                                text: root.provider && root.provider.bluetoothPairingRequiresConfirmation
                                    ? "Confirm"
                                    : "Pair"
                                color: "#0d111a"
                                font.pixelSize: 11
                                font.family: root.textFontFamily
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    if (!root.provider)
                                        return;

                                    if (root.provider.bluetoothPairingRequiresConfirmation)
                                        root.provider.confirmBluetoothPairing();
                                    else
                                        root.provider.submitBluetoothPairingSecret();
                                }
                            }
                        }

                        Rectangle {
                            id: bluetoothCancelButton
                            width: 58
                            height: 34
                            radius: 12
                            color: "#4a4b50"

                            Text {
                                anchors.centerIn: parent
                                text: "Cancel"
                                color: "#f5f5f7"
                                font.pixelSize: 11
                                font.family: root.textFontFamily
                                font.weight: Font.DemiBold
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    if (root.provider)
                                        root.provider.cancelBluetoothPairing();
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: bluetoothRenamePrompt
                width: parent.width
                height: visible ? 92 : 0
                radius: 16
                color: "#323236"
                visible: root.isBluetooth && root.provider && root.provider.bluetoothRenameAddress.length > 0
                clip: true

                onVisibleChanged: {
                    if (visible) promptFocusTimer.restart();
                }

                Item {
                    anchors.fill: parent
                    anchors.margins: 12

                    Text {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.right: parent.right
                        text: "Rename " + (root.provider ? root.provider.bluetoothRenameCurrentName : "")
                        color: "#f5f5f7"
                        font.pixelSize: 12
                        font.family: root.textFontFamily
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: renameSaveBtn.left
                        anchors.rightMargin: 8
                        anchors.bottom: parent.bottom
                        height: 34
                        radius: 12
                        color: "#212226"
                        border.color: "#3f4046"
                        border.width: 1

                        TextInput {
                            id: bluetoothRenameField
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            height: Math.min(parent.height - 8, implicitHeight + 2)
                            color: "#f5f5f7"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            verticalAlignment: TextInput.AlignVCenter
                            clip: true
                            selectByMouse: true
                            cursorVisible: activeFocus
                            text: root.provider ? root.provider.bluetoothRenameValue : ""
                            onTextChanged: {
                                if (root.provider) root.provider.bluetoothRenameValue = text;
                            }
                            Keys.onReturnPressed: {
                                if (root.provider) root.provider.submitBluetoothRename();
                            }
                            Keys.onEscapePressed: {
                                if (root.provider) root.provider.cancelBluetoothRename();
                            }
                        }
                    }

                    Rectangle {
                        id: renameSaveBtn
                        anchors.right: renameCancelBtn.left
                        anchors.rightMargin: 8
                        anchors.bottom: parent.bottom
                        width: 50
                        height: 34
                        radius: 12
                        color: "#f5f5f7"

                        Text {
                            anchors.centerIn: parent
                            text: "Save"
                            color: "#0d111a"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.provider) root.provider.submitBluetoothRename();
                            }
                        }
                    }

                    Rectangle {
                        id: renameCancelBtn
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        width: 58
                        height: 34
                        radius: 12
                        color: "#4a4b50"

                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: "#f5f5f7"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (root.provider) root.provider.cancelBluetoothRename();
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: wifiPasswordPrompt
                width: parent.width
                height: visible ? 92 : 0
                radius: 16
                color: "#323236"
                visible: root.isWifi && root.provider && root.provider.wifiPendingPasswordSsid.length > 0
                clip: true

                onVisibleChanged: {
                    if (visible)
                        promptFocusTimer.restart();
                }

                Item {
                    anchors.fill: parent
                    anchors.margins: 12

                    Text {
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.right: parent.right
                        text: "Enter password for " + (root.provider ? root.provider.wifiPendingPasswordSsid : "")
                        color: "#f5f5f7"
                        font.pixelSize: 12
                        font.family: root.textFontFamily
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: joinButton.left
                        anchors.rightMargin: 8
                        anchors.bottom: parent.bottom
                        height: 34
                        radius: 12
                        color: "#212226"
                        border.color: "#3f4046"
                        border.width: 1

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Password"
                            color: "#adb1bb"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            visible: root.provider && root.provider.wifiPendingPasswordValue.length === 0 && !wifiPasswordField.activeFocus
                        }

                        TextInput {
                            id: wifiPasswordField
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            height: Math.min(parent.height - 8, implicitHeight + 2)
                            color: "#f5f5f7"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            echoMode: TextInput.Password
                            verticalAlignment: TextInput.AlignVCenter
                            topPadding: 0
                            bottomPadding: 0
                            leftPadding: 0
                            rightPadding: 0
                            clip: true
                            selectByMouse: true
                            cursorVisible: activeFocus
                            text: root.provider ? root.provider.wifiPendingPasswordValue : ""
                            onTextChanged: {
                                if (root.provider)
                                    root.provider.wifiPendingPasswordValue = text;
                            }
                            Keys.onReturnPressed: {
                                if (root.provider)
                                    root.provider.submitWifiPassword();
                            }
                        }
                    }

                    Rectangle {
                        id: joinButton
                        anchors.right: cancelButton.left
                        anchors.rightMargin: 8
                        anchors.bottom: parent.bottom
                        width: 50
                        height: 34
                        radius: 12
                        color: "#f5f5f7"

                        Text {
                            anchors.centerIn: parent
                            text: "Join"
                            color: "#0d111a"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                if (root.provider)
                                    root.provider.submitWifiPassword();
                            }
                        }
                    }

                    Rectangle {
                        id: cancelButton
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        width: 50
                        height: 34
                        radius: 12
                        color: "#4a4b50"

                        Text {
                            anchors.centerIn: parent
                            text: "Cancel"
                            color: "#f5f5f7"
                            font.pixelSize: 11
                            font.family: root.textFontFamily
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                if (root.provider)
                                    root.provider.clearWifiPrompt();
                            }
                        }
                    }
                }
            }
        }

        Flickable {
            id: contentFlick
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: topSection.bottom
            anchors.bottom: parent.bottom
            clip: true
            contentWidth: width
            contentHeight: contentColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: contentColumn
                width: contentFlick.width
                spacing: 8

                Text {
                    width: parent.width
                    visible: root.isWifi && root.provider
                        && root.provider.wifiSupported
                        && root.provider.wifiAvailable
                        && !root.provider.wifiEnabled
                    text: "Turn on Wi-Fi to see nearby networks."
                    color: "#9b9da4"
                    font.pixelSize: 12
                    font.family: root.textFontFamily
                    wrapMode: Text.Wrap
                }

                Text {
                    width: parent.width
                    visible: root.isWifi && root.provider && root.provider.wifiListRunning
                    text: "Scanning nearby networks..."
                    color: "#9b9da4"
                    font.pixelSize: 12
                    font.family: root.textFontFamily
                }

                Repeater {
                    model: root.isWifi && root.provider ? root.provider.wifiNetworks : null

                    delegate: Rectangle {
                        id: wifiDelegate
                        required property string ssid
                        required property string displayName
                        required property int signal
                        required property bool secure
                        required property bool savedConnection
                        required property bool connected
                        required property string type

                        width: contentColumn.width
                        height: visible ? 52 : 0
                        radius: 14
                        color: "transparent"
                        visible: root.wifiEntryVisible(wifiDelegate.connected)
                        clip: true

                        MouseArea {
                            anchors.fill: parent
                            enabled: root.provider
                                && root.provider.wifiSupported
                                && root.provider.wifiAvailable
                                && root.provider.wifiEnabled
                                && !root.provider.wifiBusy
                            onClicked: {
                                if (!root.provider) return;
                                root.provider.connectWifiNetwork({
                                    "ssid": wifiDelegate.ssid,
                                    "displayName": wifiDelegate.displayName,
                                    "signal": wifiDelegate.signal,
                                    "secure": wifiDelegate.secure,
                                    "savedConnection": wifiDelegate.savedConnection,
                                    "connected": wifiDelegate.connected,
                                    "type": wifiDelegate.type
                                });
                            }
                        }

                        Item {
                            anchors.fill: parent
                            anchors.margins: 12

                            Text {
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.provider ? root.provider.wifiGlyph : ""
                                color: wifiDelegate.connected ? "#f5f5f7" : "#b4b8c2"
                                font.pixelSize: 14
                                font.family: root.iconFontFamily
                            }

                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 26
                                anchors.top: parent.top
                                anchors.right: rightInfo.left
                                anchors.rightMargin: 8
                                text: wifiDelegate.displayName
                                color: "#f5f5f7"
                                font.pixelSize: 12
                                font.family: root.textFontFamily
                                font.weight: Font.DemiBold
                                elide: Text.ElideRight
                            }

                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 26
                                anchors.bottom: parent.bottom
                                anchors.right: rightInfo.left
                                anchors.rightMargin: 8
                                text: wifiDelegate.savedConnection
                                    ? "Saved"
                                    : (wifiDelegate.secure ? "Secure network" : "Open network")
                                color: "#9b9da4"
                                font.pixelSize: 10
                                font.family: root.textFontFamily
                                elide: Text.ElideRight
                            }

                            Row {
                                id: rightInfo
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                Text {
                                    text: Math.round(wifiDelegate.signal) + "%"
                                    color: "#f0f0f3"
                                    font.pixelSize: 11
                                    font.family: root.textFontFamily
                                    visible: wifiDelegate.signal >= 0
                                }

                                Text {
                                    text: ""
                                    color: "#b4b8c2"
                                    font.pixelSize: 11
                                    font.family: root.iconFontFamily
                                    visible: wifiDelegate.secure
                                }
                            }
                        }
                    }
                }

                Text {
                    width: parent.width
                    visible: root.isBluetooth && root.provider && root.provider.bluetoothAvailable && !root.provider.bluetoothEnabled
                    text: "Turn on Bluetooth to see nearby devices."
                    color: "#9b9da4"
                    font.pixelSize: 12
                    font.family: root.textFontFamily
                    wrapMode: Text.Wrap
                }

                Text {
                    width: parent.width
                    visible: root.isBluetooth && root.provider
                        && root.provider.bluetoothEnabled
                        && root.provider.bluetoothAdapter
                        && root.provider.bluetoothAdapter.discovering
                    text: "Scanning nearby devices..."
                    color: "#9b9da4"
                    font.pixelSize: 12
                    font.family: root.textFontFamily
                }

                Item {
                    width: parent.width
                    height: btConnectedSection.visible ? btConnectedSection.implicitHeight : 0
                    visible: root.isBluetooth && root.provider && root.provider.countBluetoothDevices("connected") > 0

                    Column {
                        id: btConnectedSection
                        width: parent.width
                        spacing: 8

                        Repeater {
                            model: root.provider ? root.provider.bluetoothDeviceValues || [] : []

                            delegate: Rectangle {
                                id: btConnectedDelegate
                                required property var modelData
                                width: btConnectedSection.width
                                height: visible ? 52 : 0
                                radius: 14
                                color: StyleTokens.transparent
                                visible: root.bluetoothDeviceVisible(btConnectedDelegate.modelData, "connected")

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: root.provider && root.provider.bluetoothEnabled
                                    onClicked: {
                                        if (root.provider)
                                            root.provider.handleBluetoothDevicePressed(btConnectedDelegate.modelData);
                                    }
                                }

                                Item {
                                    anchors.fill: parent
                                    anchors.margins: 12

                                    Text {
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: root.provider ? root.provider.bluetoothGlyph : ""
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 14
                                        font.family: root.iconFontFamily
                                    }

                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 26
                                        anchors.top: parent.top
                                        anchors.right: connectedRenameBtn.left
                                        anchors.rightMargin: 6
                                        text: root.provider ? root.provider.bluetoothDeviceName(btConnectedDelegate.modelData) : ""
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 12
                                        font.family: root.textFontFamily
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 26
                                        anchors.bottom: parent.bottom
                                        anchors.right: connectedRenameBtn.left
                                        anchors.rightMargin: 6
                                        text: "Connected"
                                        color: StyleTokens.textMuted
                                        font.pixelSize: 10
                                        font.family: root.textFontFamily
                                        elide: Text.ElideRight
                                    }

                                    Rectangle {
                                        id: connectedRenameBtn
                                        anchors.right: connectedCheck.left
                                        anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 8
                                        color: connRenameMouse.containsMouse ? "#28ffffff" : "transparent"

                                        Text {
                                            anchors.centerIn: parent
                                            text: "󰏫"
                                            color: connRenameMouse.containsMouse ? "#ffffff" : StyleTokens.textMuted
                                            font.pixelSize: 12
                                            font.family: root.iconFontFamily
                                        }

                                        MouseArea {
                                            id: connRenameMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: (mouse) => {
                                                mouse.accepted = true;
                                                if (root.provider) root.provider.openBluetoothRename(btConnectedDelegate.modelData);
                                            }
                                        }
                                    }

                                    Text {
                                        id: connectedCheck
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "✓"
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 18
                                        font.family: root.textFontFamily
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }
                    }
                }

                Item {
                    width: parent.width
                    height: btPairedSection.visible ? btPairedSection.implicitHeight : 0
                    visible: root.isBluetooth && root.provider && root.provider.countBluetoothDevices("paired") > 0

                    Column {
                        id: btPairedSection
                        width: parent.width
                        spacing: 8

                        Repeater {
                            model: root.provider ? root.provider.bluetoothDeviceValues || [] : []

                            delegate: Rectangle {
                                id: btPairedDelegate
                                required property var modelData
                                width: btPairedSection.width
                                height: visible ? 52 : 0
                                radius: 14
                                color: StyleTokens.transparent
                                visible: root.bluetoothDeviceVisible(btPairedDelegate.modelData, "paired")

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: root.provider && root.provider.bluetoothEnabled
                                    onClicked: {
                                        if (root.provider)
                                            root.provider.handleBluetoothDevicePressed(btPairedDelegate.modelData);
                                    }
                                }

                                Item {
                                    anchors.fill: parent
                                    anchors.margins: 12

                                    Text {
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: root.provider ? root.provider.bluetoothGlyph : ""
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 14
                                        font.family: root.iconFontFamily
                                    }

                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 26
                                        anchors.top: parent.top
                                        anchors.right: pairedRenameBtn.left
                                        anchors.rightMargin: 6
                                        text: root.provider ? root.provider.bluetoothDeviceName(btPairedDelegate.modelData) : ""
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 12
                                        font.family: root.textFontFamily
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 26
                                        anchors.bottom: parent.bottom
                                        anchors.right: pairedRenameBtn.left
                                        anchors.rightMargin: 6
                                        text: root.provider ? root.provider.bluetoothDeviceSubtitle(btPairedDelegate.modelData) : ""
                                        color: StyleTokens.textMuted
                                        font.pixelSize: 10
                                        font.family: root.textFontFamily
                                        elide: Text.ElideRight
                                    }

                                    Rectangle {
                                        id: pairedRenameBtn
                                        anchors.right: pairedActionLabel.left
                                        anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 24
                                        height: 24
                                        radius: 8
                                        color: pairedRenameMouse.containsMouse ? "#28ffffff" : "transparent"

                                        Text {
                                            anchors.centerIn: parent
                                            text: "󰏫"
                                            color: pairedRenameMouse.containsMouse ? "#ffffff" : StyleTokens.textMuted
                                            font.pixelSize: 12
                                            font.family: root.iconFontFamily
                                        }

                                        MouseArea {
                                            id: pairedRenameMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: (mouse) => {
                                                mouse.accepted = true;
                                                if (root.provider) root.provider.openBluetoothRename(btPairedDelegate.modelData);
                                            }
                                        }
                                    }

                                    Text {
                                        id: pairedActionLabel
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: btPairedDelegate.modelData && btPairedDelegate.modelData.state === BluetoothDeviceState.Connecting
                                            ? "Connecting..."
                                            : "Connect"
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 11
                                        font.family: root.textFontFamily
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }
                    }
                }

                Item {
                    width: parent.width
                    height: btAvailableSection.visible ? btAvailableSection.implicitHeight : 0
                    visible: root.isBluetooth && root.provider && root.provider.countBluetoothDevices("available") > 0

                    Column {
                        id: btAvailableSection
                        width: parent.width
                        spacing: 8

                        Repeater {
                            model: root.provider ? root.provider.bluetoothDeviceValues || [] : []

                            delegate: Rectangle {
                                id: btAvailableDelegate
                                required property var modelData
                                width: btAvailableSection.width
                                height: visible ? 52 : 0
                                radius: 14
                                color: StyleTokens.transparent
                                visible: root.bluetoothDeviceVisible(btAvailableDelegate.modelData, "available")

                                MouseArea {
                                    anchors.fill: parent
                                    enabled: root.provider && root.provider.bluetoothEnabled
                                    onClicked: {
                                        if (root.provider)
                                            root.provider.handleBluetoothDevicePressed(btAvailableDelegate.modelData);
                                    }
                                }

                                Item {
                                    anchors.fill: parent
                                    anchors.margins: 12

                                    Text {
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: root.provider ? root.provider.bluetoothGlyph : ""
                                        color: "#adb1bb"
                                        font.pixelSize: 14
                                        font.family: root.iconFontFamily
                                    }

                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 26
                                        anchors.top: parent.top
                                        anchors.right: availableActionLabel.left
                                        anchors.rightMargin: 8
                                        text: root.provider ? root.provider.bluetoothDeviceName(btAvailableDelegate.modelData) : ""
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 12
                                        font.family: root.textFontFamily
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 26
                                        anchors.bottom: parent.bottom
                                        anchors.right: availableActionLabel.left
                                        anchors.rightMargin: 8
                                        text: root.provider ? root.provider.bluetoothDeviceSubtitle(btAvailableDelegate.modelData) : ""
                                        color: StyleTokens.textMuted
                                        font.pixelSize: 10
                                        font.family: root.textFontFamily
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        id: availableActionLabel
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: btAvailableDelegate.modelData && btAvailableDelegate.modelData.pairing ? "Pairing" : "Pair"
                                        color: StyleTokens.textPrimary
                                        font.pixelSize: 11
                                        font.family: root.textFontFamily
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

    }
}
