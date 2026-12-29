pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import IslandBackend
import "../core"


Item {
    id: root

    property var items: []
    property bool interactive: false
    property string iconFontFamily: UserConfig.iconFontFamily
    property string timeFontFamily: UserConfig.timeFontFamily
    property int textPixelSize: 16
    property bool showCondition: false
    property real transitionProgress: 0
    property real minimumWidth: 156
    property real maximumWidth: 640
    property real horizontalPadding: 18
    property real itemSpacing: 12
    property real nowMs: Date.now()

    readonly property real leftContentPadding: UserConfig.petEnabled ? 58 : horizontalPadding
    readonly property real rightContentPadding: horizontalPadding
    readonly property bool hasStopwatch: {
        const list = root.items || [];
        for (let i = 0; i < list.length; i++) {
            if (list[i] && list[i].type === "stopwatch")
                return true;
        }
        return false;
    }
    readonly property real clampedAbsProgress: Math.max(0, Math.min(1, Math.abs(transitionProgress)))
    readonly property real swipeOpacity: 1 - clampedAbsProgress
    readonly property real swipeOffsetX: {
        if (transitionProgress === 0)
            return 0;
        const dist = Math.max(width, minimumWidth);
        return transitionProgress > 0
            ? Math.min(1, transitionProgress) * dist
            : -Math.min(1, -transitionProgress) * dist;
    }
    readonly property real preferredWidth: {
        const raw = contentRow.implicitWidth + leftContentPadding + rightContentPadding + 10;
        return Math.max(minimumWidth, Math.min(Math.max(minimumWidth, maximumWidth), raw));
    }

    function iconForType(type) {
        switch (type) {
        case "alarm":
            return "󰀠";
        case "timer":
            return "󰔛";
        case "pomodoro":
            return "󱎫";
        case "stopwatch":
            return "󰔟";
        case "snooze":
            return "󰒲";
        default:
            return "󰔛";
        }
    }

    function callSideNotch(args) {
        const cmd = [
            "qs", "ipc", "-p",
            Quickshell.env("HOME") + "/.config/quickshell/sidenotch/shell.qml",
            "call", "sidenotch"
        ].concat(args);
        Quickshell.execDetached(cmd);
    }

    function toggleItem(type) {
        switch (type) {
        case "timer":
            callSideNotch(["timerToggle"]);
            break;
        case "pomodoro":
            callSideNotch(["pomoToggle"]);
            break;
        case "stopwatch":
            callSideNotch(["swToggle"]);
            break;
        case "alarm":
            callSideNotch(["openTab", "3"]);
            break;
        case "snooze":
            callSideNotch(["openTab", "3"]);
            break;
        default:
            callSideNotch(["toggle"]);
            break;
        }
    }

    function openItemInSideNotch(type) {
        switch (type) {
        case "timer":
            callSideNotch(["openFocus", "0"]);
            break;
        case "stopwatch":
            callSideNotch(["openFocus", "1"]);
            break;
        case "pomodoro":
            callSideNotch(["openFocus", "2"]);
            break;
        case "alarm":
        case "snooze":
            callSideNotch(["openTab", "3"]);
            break;
        default:
            callSideNotch(["toggle"]);
            break;
        }
    }

    function formatItemTime(item) {
        if (!item)
            return "";
        if (item.type === "stopwatch" && typeof item.decis === "number" && typeof item.ts === "number") {
            const elapsedDecis = Math.max(0, Math.floor((root.nowMs - item.ts) / 100));
            const totalDecis = Math.max(0, Math.floor(item.decis) + elapsedDecis);
            const d = totalDecis % 10;
            const totalSecs = Math.floor(totalDecis / 10);
            const h = Math.floor(totalSecs / 3600);
            const m = Math.floor((totalSecs % 3600) / 60);
            const s = totalSecs % 60;
            const sStr = (s < 10 ? "0" : "") + s;
            if (h > 0) {
                const mStr = (m < 10 ? "0" : "") + m;
                return h + ":" + mStr + ":" + sStr + "." + d;
            }
            return m + ":" + sStr + "." + d;
        }
        return item.time !== undefined && item.time !== null ? String(item.time) : "";
    }

    onItemsChanged: root.nowMs = Date.now()
    onShowConditionChanged: {
        if (showCondition)
            root.nowMs = Date.now();
    }

    anchors.fill: parent
    clip: true
    opacity: root.showCondition ? root.swipeOpacity : 0

    Behavior on opacity {
        enabled: root.transitionProgress === 0
        NumberAnimation {
            duration: root.showCondition ? 220 : 140
            easing.type: Easing.InOutQuad
        }
    }

    Timer {
        id: stopwatchTick
        interval: 100
        repeat: true
        running: root.showCondition && root.hasStopwatch
        onTriggered: root.nowMs = Date.now()
    }

    Row {
        id: contentRow
        x: {
            const availW = Math.max(0, root.width - root.leftContentPadding - root.rightContentPadding);
            return root.leftContentPadding + (availW - width) / 2 + root.swipeOffsetX;
        }
        height: parent.height
        anchors.verticalCenter: parent.verticalCenter
        spacing: root.itemSpacing

        Repeater {
            model: root.items

            delegate: Row {
                id: itemEntry
                required property int index
                required property var modelData
                readonly property color itemColor: (modelData && modelData.color) ? modelData.color : StyleTokens.white
                readonly property bool isUrgent: !!(modelData && modelData.urgent)

                height: contentRow.height
                spacing: root.itemSpacing

                Rectangle {
                    visible: itemEntry.index > 0
                    width: 1
                    height: 14
                    radius: 0.5
                    color: Qt.rgba(1, 1, 1, 0.22)
                    anchors.verticalCenter: parent.verticalCenter
                }

                Row {
                    id: badgeContent
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    readonly property string itemType: itemEntry.modelData ? String(itemEntry.modelData.type || "") : ""
                    readonly property bool isRingingAlarm: itemType === "alarm" && itemEntry.isUrgent

                    SequentialAnimation on opacity {
                        running: itemEntry.isUrgent && root.showCondition
                        loops: Animation.Infinite
                        alwaysRunToEnd: false

                        NumberAnimation {
                            to: 0.35
                            duration: 500
                            easing.type: Easing.InOutSine
                        }

                        NumberAnimation {
                            to: 1.0
                            duration: 500
                            easing.type: Easing.InOutSine
                        }
                    }

                    Item {
                        anchors.verticalCenter: parent.verticalCenter
                        width: innerBadgeRow.implicitWidth
                        height: Math.max(20, innerBadgeRow.implicitHeight)

                        Row {
                            id: innerBadgeRow
                            anchors.centerIn: parent
                            spacing: 6

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.iconForType(badgeContent.itemType)
                                color: itemEntry.itemColor
                                font.family: root.iconFontFamily
                                font.pixelSize: Math.max(12, root.textPixelSize - 1)
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.formatItemTime(itemEntry.modelData)
                                color: itemEntry.itemColor
                                font.family: root.timeFontFamily
                                font.pixelSize: root.textPixelSize + 1
                                font.weight: Font.Bold
                                font.letterSpacing: -0.2
                                font.features: ({ "tnum": 1 })
                                wrapMode: Text.NoWrap
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -3
                            enabled: root.interactive && !badgeContent.isRingingAlarm
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mouse => {
                                if (mouse.button === Qt.RightButton)
                                    root.openItemInSideNotch(badgeContent.itemType);
                                else
                                    root.toggleItem(badgeContent.itemType);
                            }
                        }
                    }

                    Text {
                        visible: root.interactive && badgeContent.isRingingAlarm
                        anchors.verticalCenter: parent.verticalCenter
                        text: "󰒲"
                        color: "#f9e2af"
                        font.family: root.iconFontFamily
                        font.pixelSize: Math.max(12, root.textPixelSize - 1)

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.callSideNotch(["alarmSnooze", "5"])
                        }
                    }

                    Text {
                        visible: root.interactive && badgeContent.isRingingAlarm
                        anchors.verticalCenter: parent.verticalCenter
                        text: "󰅖"
                        color: "#f38ba8"
                        font.family: root.iconFontFamily
                        font.pixelSize: Math.max(12, root.textPixelSize - 1)

                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -4
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.callSideNotch(["alarmDismiss"])
                        }
                    }
                }
            }
        }
    }
}
