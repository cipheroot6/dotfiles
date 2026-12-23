import QtQuick
import QtQuick.Layouts
import QtQuick.Effects
import SddmComponents 2.0

Rectangle {
    id: root
    width: 1280
    height: 720
    color: cBaseDeep

    // Clear Frosted Glass palette
    readonly property color cBase: "#10121a"
    readonly property color cBaseDeep: "#090b10"
    readonly property color cPanelBg: "#4710121a"
    readonly property color cOverlayBg: "#3d10121a"
    readonly property color cBorder: "#33e6eaf2"
    readonly property color cBorderStrong: "#7affffff"
    readonly property color cSurface: "#24ffffff"
    readonly property color cSurfaceHover: "#33ffffff"
    readonly property color cText: "#e6eaf2"
    readonly property color cSubtext: "#9ca3b8"
    readonly property color cMuted: "#6c7388"
    readonly property color cAccent: "#ffffff"
    readonly property color cDanger: "#f38ba8"
    readonly property color cWarn: "#f9e2af"
    readonly property string uiFont: config.Font || "JetBrainsMono Nerd Font Propo"

    property int userIndex: userModel.lastIndex >= 0 ? userModel.lastIndex : 0
    property int sessionIndex: sessionModel.lastIndex >= 0 ? sessionModel.lastIndex : 0
    property string password: ""
    property string errorMessage: ""
    property bool loggingIn: false
    property date now: new Date()

    FontLoader {
        id: displayFont
        source: config.DisplayFont || "assets/anurati-regular.otf"
    }

    // 0-FPS clock timer (updates every 10s, no second hand)
    Timer {
        interval: 10000
        running: true
        repeat: true
        onTriggered: root.now = new Date()
    }

    function currentUserName() {
        const idx = userModel.index(root.userIndex, 0);
        return userModel.data(idx, Qt.UserRole + 1) || userModel.lastUser || "user";
    }

    function currentSessionName() {
        const idx = sessionModel.index(root.sessionIndex, 0);
        return sessionModel.data(idx, Qt.UserRole + 4) || "Hyprland";
    }

    function submitLogin() {
        if (root.loggingIn || root.password.length === 0)
            return;
        root.errorMessage = "";
        root.loggingIn = true;
        sddm.login(root.currentUserName(), root.password, root.sessionIndex);
    }

    Connections {
        target: sddm
        function onLoginFailed() {
            root.loggingIn = false;
            root.password = "";
            root.errorMessage = "Incorrect password";
            hiddenInput.forceActiveFocus();
        }
        function onLoginSucceeded() {
            root.loggingIn = false;
        }
    }

    Component.onCompleted: hiddenInput.forceActiveFocus()

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.BlankCursor
        onClicked: hiddenInput.forceActiveFocus()
    }

    // Hidden password capture (unlock on Enter)
    TextInput {
        id: hiddenInput
        width: 1
        height: 1
        opacity: 0
        echoMode: TextInput.Password
        enabled: !root.loggingIn
        text: root.password

        onTextChanged: {
            if (root.password !== text) {
                root.password = text;
                if (root.errorMessage.length > 0 && text.length > 0)
                    root.errorMessage = "";
            }
        }

        Keys.onReturnPressed: root.submitLogin()
        Keys.onEnterPressed: root.submitLogin()
        Keys.onEscapePressed: {
            root.password = "";
            root.errorMessage = "";
        }
    }

    // Blurred wallpaper
    Image {
        id: bgImage
        anchors.fill: parent
        source: config.Background || "assets/wallpaper.jpg"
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

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(root.cBaseDeep.r, root.cBaseDeep.g, root.cBaseDeep.b, 0.35) }
            GradientStop { position: 0.5; color: Qt.rgba(root.cBase.r, root.cBase.g, root.cBase.b, 0.22) }
            GradientStop { position: 1.0; color: Qt.rgba(root.cBaseDeep.r, root.cBaseDeep.g, root.cBaseDeep.b, 0.55) }
        }
    }

    // =========================================================================
    // TOP-LEFT: USER + SESSION PILLS (CLICKABLE TO CYCLE)
    // =========================================================================
    RowLayout {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.margins: 20
        spacing: 8

        Rectangle {
            implicitWidth: userRow.implicitWidth + 20
            implicitHeight: 32
            radius: 16
            color: userMouse.containsMouse ? root.cSurfaceHover : root.cOverlayBg
            border.width: 1
            border.color: root.cBorder

            RowLayout {
                id: userRow
                anchors.centerIn: parent
                spacing: 6
                Text {
                    text: "󰀄"
                    color: root.cAccent
                    font.family: root.uiFont
                    font.pixelSize: 13
                }
                Text {
                    text: root.currentUserName()
                    color: root.cText
                    font.family: root.uiFont
                    font.pixelSize: 11
                    font.bold: true
                }
            }

            MouseArea {
                id: userMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (userModel.count > 1)
                        root.userIndex = (root.userIndex + 1) % userModel.count;
                    hiddenInput.forceActiveFocus();
                }
            }
        }

        Rectangle {
            implicitWidth: sessRow.implicitWidth + 20
            implicitHeight: 32
            radius: 16
            color: sessMouse.containsMouse ? root.cSurfaceHover : root.cOverlayBg
            border.width: 1
            border.color: root.cBorder

            RowLayout {
                id: sessRow
                anchors.centerIn: parent
                spacing: 6
                Text {
                    text: "󰍹"
                    color: root.cSubtext
                    font.family: root.uiFont
                    font.pixelSize: 12
                }
                Text {
                    text: root.currentSessionName()
                    color: root.cText
                    font.family: root.uiFont
                    font.pixelSize: 11
                }
            }

            MouseArea {
                id: sessMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (sessionModel.count > 1)
                        root.sessionIndex = (root.sessionIndex + 1) % sessionModel.count;
                    hiddenInput.forceActiveFocus();
                }
            }
        }
    }

    // =========================================================================
    // TOP-RIGHT: POWER PILL
    // =========================================================================
    Rectangle {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 20
        implicitWidth: pwrRow.implicitWidth + 12
        implicitHeight: 32
        radius: 16
        color: root.cOverlayBg
        border.width: 1
        border.color: root.cBorder

        RowLayout {
            id: pwrRow
            anchors.centerIn: parent
            spacing: 2

            Rectangle {
                visible: sddm.canSuspend
                width: 26; height: 26; radius: 13
                color: suspMouse.containsMouse ? root.cSurfaceHover : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "󰤄"
                    color: suspMouse.containsMouse ? root.cAccent : root.cSubtext
                    font.family: root.uiFont
                    font.pixelSize: 13
                }
                MouseArea {
                    id: suspMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: sddm.suspend()
                }
            }

            Rectangle {
                visible: sddm.canReboot
                width: 26; height: 26; radius: 13
                color: rebMouse.containsMouse ? root.cSurfaceHover : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "󰜉"
                    color: rebMouse.containsMouse ? root.cWarn : root.cSubtext
                    font.family: root.uiFont
                    font.pixelSize: 13
                }
                MouseArea {
                    id: rebMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: sddm.reboot()
                }
            }

            Rectangle {
                visible: sddm.canPowerOff
                width: 26; height: 26; radius: 13
                color: offMouse.containsMouse ? root.cSurfaceHover : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "󰐥"
                    color: offMouse.containsMouse ? root.cDanger : root.cSubtext
                    font.family: root.uiFont
                    font.pixelSize: 13
                }
                MouseArea {
                    id: offMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: sddm.powerOff()
                }
            }
        }
    }

    // =========================================================================
    // CENTER: FROSTED ANALOG CLOCK CIRCLE + ANURATI DAY & DATE
    // =========================================================================
    Column {
        id: clockCol
        anchors.centerIn: parent
        spacing: 22

        Item {
            id: analogClock
            width: 224
            height: 224
            anchors.horizontalCenter: parent.horizontalCenter

            readonly property int hours: root.now.getHours()
            readonly property int minutes: root.now.getMinutes()

            ShaderEffectSource {
                id: clockBgGrab
                anchors.fill: parent
                sourceItem: bgImage
                sourceRect: Qt.rect(
                    (root.width - analogClock.width) / 2,
                    clockCol.y + analogClock.y,
                    analogClock.width,
                    analogClock.height
                )
                visible: false
            }

            Rectangle {
                id: clockMask
                anchors.fill: parent
                radius: width / 2
                visible: false
            }

            MultiEffect {
                anchors.fill: parent
                source: clockBgGrab
                blurEnabled: true
                blur: 1.0
                blurMax: 64
                brightness: -0.08
                maskEnabled: true
                maskSource: clockMask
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

        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 6

            Text {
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

        Text {
            visible: root.loggingIn || root.errorMessage.length > 0 || keyboard.capsLock
            anchors.horizontalCenter: parent.horizontalCenter
            text: {
                if (root.loggingIn) return "Signing in...";
                if (root.errorMessage.length > 0) return root.errorMessage;
                if (keyboard.capsLock) return "󰘲 Caps Lock is ON";
                return "";
            }
            color: {
                if (root.errorMessage.length > 0) return root.cDanger;
                if (keyboard.capsLock) return root.cWarn;
                return root.cSubtext;
            }
            font.family: root.uiFont
            font.pixelSize: 11
        }
    }
}
