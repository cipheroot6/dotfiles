pragma ComponentBehavior: Bound

import QtQuick
import IslandBackend
import "../core"


Item {
    id: root


    property var items: []
    property var cavaLevels: []
    property string timeText: ""
    property string iconFontFamily: UserConfig.iconFontFamily
    property string textFontFamily: UserConfig.textFontFamily
    property string timeFontFamily: UserConfig.timeFontFamily
    property bool showCondition: false
    property bool showSecondaryText: true
    property bool persistentRingActive: false
    property bool bothRunning: false
    property real transitionProgress: 0
    property real minimumWidth: 220
    property real maximumWidth: minimumWidth
    property real horizontalPadding: 14
    property real hiddenLeftPadding: 18
    property real hiddenRightPadding: 18
    property real groupSpacing: 16
    property real iconSpacing: 8
    property int textPixelSize: 16
    property int iconPixelSize: 16
    property int iconBoxSize: 18
    property int batteryIconWidth: 30
    property int batteryIconHeight: 15
    property int batteryTipWidth: 3
    property int batteryTipHeight: 7
    property int batteryOuterRadius: 5
    property int batteryInnerRadius: 3
    property real iconVerticalOffset: 1

    property bool hovered: false
    property real cpuUsage: 0
    property real cpuTemp: 0
    property real fanRpm: -1
    property real fanMaxRpm: 0
    property real gpuUsage: -1
    property real gpuTemp: -1
    property real gpuFreqMHz: 0
    property real systemWatts: -1
    property string systemWattsSource: ""
    property real batteryWatts: -1
    property string batteryPowerStatus: ""
    property bool acPlugged: false
    property real chargerWatts: 0
    property string cpuFreq: "0.00 GHz"
    property string cpuProcesses: "0/0"
    property real ramUsage: 0
    property real ramTotalGB: 0
    property real ramUsedGB: 0
    property real diskUsage: 0
    property real diskTotalGB: 0
    property real diskUsedGB: 0

    readonly property real clampedProgress: Math.max(0, Math.min(1, -transitionProgress))
    readonly property real textWidth: Math.max(0, width - horizontalPadding * 2)
    readonly property real centeredTimeX: horizontalPadding
    readonly property real centeredItemsX: (width - contentRow.implicitWidth) / 2
    readonly property real timeHiddenLeftX: -textWidth - hiddenLeftPadding
    readonly property real itemsHiddenRightX: width + hiddenRightPadding
    readonly property real timeExitDistance: Math.max(0, centeredTimeX - timeHiddenLeftX)
    readonly property real itemsEntryDistance: Math.max(0, itemsHiddenRightX - centeredItemsX)
    readonly property real dragDistance: Math.max(timeExitDistance, itemsEntryDistance)
    readonly property real itemsX: centeredItemsX + (1 - clampedProgress) * dragDistance
    readonly property real timeX: centeredTimeX - clampedProgress * dragDistance
    readonly property real preferredWidth: Math.max(
        minimumWidth,
        Math.min(Math.max(minimumWidth, maximumWidth), contentRow.implicitWidth + horizontalPadding * 2 + 28)
    )

    anchors.fill: parent
    clip: true
    opacity: root.showCondition ? 1 : 0

    Behavior on opacity {
        NumberAnimation {
            duration: root.showCondition ? 220 : 140
            easing.type: Easing.InOutQuad
        }
    }

    Row {
        id: contentRow
        x: root.itemsX
        height: parent.height
        anchors.verticalCenter: parent.verticalCenter
        opacity: root.clampedProgress * (root.hovered ? 0 : 1)
        spacing: root.groupSpacing

        Behavior on opacity {
            NumberAnimation {
                duration: 150
                easing.type: Easing.InOutQuad
            }
        }

        Repeater {
            model: root.items

            delegate: Item {
                id: metricDelegate
                required property var modelData
                readonly property bool hasIcon: modelData.icon !== ""
                readonly property bool isCava: modelData.kind === "cava"
                readonly property bool isBattery: modelData.kind === "battery"
                readonly property bool hasLeadingVisual: hasIcon || isBattery
                implicitWidth: isCava
                    ? cavaBars.implicitWidth
                    : leadingVisual.width + (hasLeadingVisual ? root.iconSpacing : 0) + valueText.implicitWidth
                implicitHeight: root.height
                width: implicitWidth
                height: implicitHeight

                SwipeCavaBars {
                    id: cavaBars
                    visible: metricDelegate.isCava
                    anchors.centerIn: parent
                    levels: root.cavaLevels
                }

                Item {
                    id: leadingVisual
                    visible: !metricDelegate.isCava && metricDelegate.hasLeadingVisual
                    width: metricDelegate.isBattery ? root.batteryIconWidth : (metricDelegate.hasIcon ? root.iconBoxSize : 0)
                    height: metricDelegate.isBattery ? Math.max(root.batteryIconHeight, valueText.implicitHeight) : root.iconBoxSize
                    anchors.left: metricDelegate.isBattery ? valueText.right : metricDelegate.left
                    anchors.leftMargin: metricDelegate.isBattery ? root.iconSpacing : 0
                    anchors.verticalCenter: metricDelegate.verticalCenter

                    Text {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: root.iconVerticalOffset
                        visible: metricDelegate.hasIcon && !metricDelegate.isBattery
                        text: metricDelegate.modelData.icon || ""
                        color: StyleTokens.white
                        font.pixelSize: root.iconPixelSize
                        font.family: root.iconFontFamily
                    }

                    Item {
                        visible: metricDelegate.isBattery
                        width: root.batteryIconWidth
                        height: root.batteryIconHeight
                        anchors.verticalCenter: parent.verticalCenter

                        Rectangle {
                            anchors.fill: parent
                            anchors.rightMargin: root.batteryTipWidth
                            radius: root.batteryOuterRadius
                            color: StyleTokens.transparent
                            border.color: "#b0b3bb"
                            border.width: 1

                            Rectangle {
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.margins: 2
                                radius: root.batteryInnerRadius
                                width: Math.max(0, (parent.width - 4) * (Math.max(0, Math.min(100, Number(metricDelegate.modelData.level || 0))) / 100.0))
                                color: {
                                    const level = Math.max(0, Math.min(100, Number(metricDelegate.modelData.level || 0)));
                                    if (level <= 10) return "#ff3b30";
                                    if (level <= 20) return "#ffcc00";
                                    return "#34c759";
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
                            width: root.batteryTipWidth
                            height: root.batteryTipHeight
                            radius: Math.round(root.batteryTipWidth / 2)
                            color: "#b0b3bb"
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }
                }

                Text {
                    visible: !metricDelegate.isCava
                    id: valueText
                    anchors.left: metricDelegate.isBattery ? metricDelegate.left : leadingVisual.right
                    anchors.leftMargin: metricDelegate.hasLeadingVisual && !metricDelegate.isBattery ? root.iconSpacing : 0
                    anchors.verticalCenter: metricDelegate.verticalCenter
                    text: metricDelegate.modelData.text || ""
                    color: StyleTokens.white
                    font.pixelSize: root.textPixelSize
                    font.family: root.textFontFamily
                    font.weight: Font.DemiBold
                    font.letterSpacing: -0.15
                    wrapMode: Text.NoWrap
                }
            }
        }
    }

    Text {
        visible: root.timeText !== "" && root.showSecondaryText
        id: timeTextItem
        x: (root.clampedProgress > 0)
            ? root.timeX
            : (UserConfig.petEnabled ? 58 : (root.bothRunning ? 56 : (root.persistentRingActive ? 16 : (parent.width - implicitWidth) / 2)))
        width: (root.clampedProgress > 0)
            ? root.textWidth
            : (UserConfig.petEnabled ? (parent.width - 58 - 16) : implicitWidth)
        anchors.verticalCenter: parent.verticalCenter
        text: root.timeText
        color: StyleTokens.white
        opacity: (1 - root.clampedProgress) * (root.hovered ? 0 : 1)
        font.pixelSize: root.textPixelSize + 1
        font.family: root.timeFontFamily
        font.weight: Font.Bold
        font.letterSpacing: -0.25
        horizontalAlignment: (root.clampedProgress > 0 || UserConfig.petEnabled || root.persistentRingActive || root.bothRunning)
            ? Text.AlignLeft
            : Text.AlignHCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap

        Behavior on opacity {
            NumberAnimation {
                duration: 150
                easing.type: Easing.InOutQuad
            }
        }
    }

    Column {
        id: detailedColumn
        anchors.centerIn: parent
        spacing: 14
        opacity: root.hovered ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation {
                duration: 200
                easing.type: Easing.InOutQuad
            }
        }

        Grid {
            id: detailedGrid
            columns: 2
            columnSpacing: 20
            rowSpacing: 14

        // CPU Usage Cell
        Item {
            width: 150
            height: 48

            Row {
                id: cpuRow
                spacing: 8
                anchors.top: parent.top
                anchors.left: parent.left

                Text {
                    text: UserConfig.statusIcons["cpu"]
                    font.family: root.iconFontFamily
                    font.pixelSize: 16
                    color: "#3498db" // Modern Blue
                    anchors.verticalCenter: parent.verticalCenter
                }

                Column {
                    spacing: 2
                    Text {
                        text: "CPU: " + Math.round(root.cpuUsage * 100) + "%"
                        font.family: root.textFontFamily
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: "white"
                    }
                    Text {
                        text: "Freq: " + root.cpuFreq
                        font.family: root.textFontFamily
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
                    width: parent.width * root.cpuUsage
                    height: parent.height
                    radius: 2
                    color: "#3498db"

                    Behavior on width {
                        NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                    }
                }
            }
        }

        // RAM Usage Cell
        Item {
            width: 150
            height: 48

            Row {
                id: ramRow
                spacing: 8
                anchors.top: parent.top
                anchors.left: parent.left

                Text {
                    text: UserConfig.statusIcons["ram"]
                    font.family: root.iconFontFamily
                    font.pixelSize: 16
                    color: "#9b59b6" // Modern Purple
                    anchors.verticalCenter: parent.verticalCenter
                }

                Column {
                    spacing: 2
                    Text {
                        text: "RAM: " + Math.round(root.ramUsage * 100) + "%"
                        font.family: root.textFontFamily
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: "white"
                    }
                    Text {
                        text: root.ramUsedGB.toFixed(1) + " / " + root.ramTotalGB.toFixed(1) + " GB"
                        font.family: root.textFontFamily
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
                    width: parent.width * root.ramUsage
                    height: parent.height
                    radius: 2
                    color: "#9b59b6"

                    Behavior on width {
                        NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                    }
                }
            }
        }

        // Disk Usage Cell
        Item {
            width: 150
            height: 48

            Row {
                id: diskRow
                spacing: 8
                anchors.top: parent.top
                anchors.left: parent.left

                Text {
                    text: UserConfig.statusIcons["disk"]
                    font.family: root.iconFontFamily
                    font.pixelSize: 16
                    color: "#f1c40f" // Modern Yellow
                    anchors.verticalCenter: parent.verticalCenter
                }

                Column {
                    spacing: 2
                    Text {
                        text: "Disk: " + Math.round(root.diskUsage * 100) + "%"
                        font.family: root.textFontFamily
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: "white"
                    }
                    Text {
                        text: (root.diskTotalGB - root.diskUsedGB).toFixed(0) + " GB free of " + root.diskTotalGB.toFixed(0) + " GB"
                        font.family: root.textFontFamily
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
                    width: parent.width * root.diskUsage
                    height: parent.height
                    radius: 2
                    color: "#f1c40f"

                    Behavior on width {
                        NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                    }
                }
            }
        }

        // Temp Cell
        Item {
            width: 150
            height: 48

            Row {
                id: tempRow
                spacing: 8
                anchors.top: parent.top
                anchors.left: parent.left

                Text {
                    text: UserConfig.statusIcons["temp"]
                    font.family: root.iconFontFamily
                    font.pixelSize: 16
                    color: "#e74c3c" // Modern Red
                    anchors.verticalCenter: parent.verticalCenter
                }

                Column {
                    spacing: 2
                    Text {
                        text: root.cpuTemp > 0 ? "Temp: " + Math.round(root.cpuTemp) + "°C" : "Temp: N/A"
                        font.family: root.textFontFamily
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: "white"
                    }
                    Text {
                        text: "Proc: " + root.cpuProcesses
                        font.family: root.textFontFamily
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
                    width: parent.width * Math.min(1.0, Math.max(0, root.cpuTemp / 100.0))
                    height: parent.height
                    radius: 2
                    color: "#e74c3c"

                    Behavior on width {
                        NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                    }
                }
            }
        }

        // Fan Cell
        Item {
            width: 150
            height: 48

            Row {
                id: fanRow
                spacing: 8
                anchors.top: parent.top
                anchors.left: parent.left

                Text {
                    text: UserConfig.statusIcons["fan"]
                    font.family: root.iconFontFamily
                    font.pixelSize: 16
                    color: "#1abc9c" // Modern Teal
                    anchors.verticalCenter: parent.verticalCenter
                }

                Column {
                    spacing: 2
                    Text {
                        text: root.fanRpm >= 0 ? "Fan: " + Math.round(root.fanRpm) + " RPM" : "Fan: N/A"
                        font.family: root.textFontFamily
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: "white"
                    }
                    Text {
                        text: {
                            if (root.fanRpm < 0)
                                return "No sensor";
                            if (root.fanMaxRpm > 0)
                                return Math.round(Math.min(100, Math.max(0, (root.fanRpm / root.fanMaxRpm) * 100))) + "% of " + Math.round(root.fanMaxRpm) + " RPM";
                            return "Active speed";
                        }
                        font.family: root.textFontFamily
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
                        if (root.fanRpm < 0)
                            return 0;
                        const maxVal = root.fanMaxRpm > 0 ? root.fanMaxRpm : 5000.0;
                        return parent.width * Math.min(1.0, Math.max(0, root.fanRpm / maxVal));
                    }
                    height: parent.height
                    radius: 2
                    color: "#1abc9c"

                    Behavior on width {
                        NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                    }
                }
            }
        }

        // GPU Usage & Temp Cell
        Item {
            width: 150
            height: 48

            Row {
                id: gpuRow
                spacing: 8
                anchors.top: parent.top
                anchors.left: parent.left

                Text {
                    text: "󰢮"
                    font.family: root.iconFontFamily
                    font.pixelSize: 16
                    color: "#9b59b6" // Modern Purple
                    anchors.verticalCenter: parent.verticalCenter
                }

                Column {
                    spacing: 2
                    Text {
                        text: root.gpuUsage >= 0 ? "GPU: " + Math.round(root.gpuUsage * 100) + "%" : "GPU: N/A"
                        font.family: root.textFontFamily
                        font.pixelSize: 12
                        font.weight: Font.Bold
                        color: "white"
                    }
                    Text {
                        text: {
                            if (root.gpuUsage < 0 && root.gpuTemp < 0)
                                return "No sensor";
                            if (root.gpuFreqMHz > 0 && root.gpuTemp >= 0)
                                return Math.round(root.gpuFreqMHz) + " MHz • " + Math.round(root.gpuTemp) + "°C";
                            if (root.gpuTemp >= 0)
                                return "Temp: " + Math.round(root.gpuTemp) + "°C";
                            if (root.gpuFreqMHz > 0)
                                return Math.round(root.gpuFreqMHz) + " MHz";
                            return "Active";
                        }
                        font.family: root.textFontFamily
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

                    Behavior on width {
                        NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                    }
                }
            }
        }
        }

        // Equal-sized 3-column Power Stats Row (Laptop Draw, Battery, Charger In)
        Row {
            id: powerStatsRow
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
                        text: UserConfig.statusIcons["power"]
                        font.family: root.iconFontFamily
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
                            font.family: root.textFontFamily
                            font.pixelSize: 11
                            font.weight: Font.Bold
                            color: "white"
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            text: root.systemWatts < 0 ? "No sensor" : (root.systemWattsSource === "psys" ? "Laptop (psys)" : "Laptop draw")
                            font.family: root.textFontFamily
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

                        Behavior on width {
                            NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                        }
                    }
                }
            }

            // 2. Battery Draw
            Item {
                id: batteryDrawItem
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
                        text: UserConfig.statusIcons["discharging"]
                        font.family: root.iconFontFamily
                        font.pixelSize: 14
                        color: batteryDrawItem.barColor
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Column {
                        spacing: 2
                        width: parent.width - 20
                        Text {
                            width: parent.width
                            text: {
                                if (root.batteryWatts < 0)
                                    return "Batt: N/A";
                                if (!root.acPlugged || root.batteryPowerStatus === "Discharging")
                                    return "Batt: -" + root.batteryWatts.toFixed(1) + "W";
                                if (root.batteryPowerStatus === "Charging")
                                    return "Batt: +" + root.batteryWatts.toFixed(1) + "W";
                                return "Batt: 0.0W";
                            }
                            font.family: root.textFontFamily
                            font.pixelSize: 11
                            font.weight: Font.Bold
                            color: StyleTokens.white
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            text: {
                                if (root.batteryWatts < 0)
                                    return "No sensor";
                                if (!root.acPlugged)
                                    return "Supplying";
                                if (root.batteryPowerStatus === "Charging")
                                    return "Charging";
                                if (root.batteryPowerStatus === "Discharging")
                                    return "Helping AC";
                                return "Idle / full";
                            }
                            font.family: root.textFontFamily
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
                        color: batteryDrawItem.barColor

                        Behavior on width {
                            NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                        }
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
                        font.family: root.iconFontFamily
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
                            font.family: root.textFontFamily
                            font.pixelSize: 11
                            font.weight: Font.Bold
                            color: "white"
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            text: {
                                if (!root.acPlugged)
                                    return "Unplugged";
                                if (root.batteryPowerStatus === "Charging")
                                    return "+~10% loss";
                                if (root.batteryPowerStatus === "Discharging")
                                    return "Maxed out";
                                return "+~10% loss";
                            }
                            font.family: root.textFontFamily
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

                        Behavior on width {
                            NumberAnimation { duration: 250; easing.type: Easing.OutQuad }
                        }
                    }
                }
            }
        }
    }
}
