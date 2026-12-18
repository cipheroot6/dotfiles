import QtQuick
import IslandBackend
import "../core"


Item {
    id: root

    property string iconText: ""
    property real progress: -1
    property string customText: ""
    property string iconFontFamily: UserConfig.iconFontFamily
    property string textFontFamily: UserConfig.textFontFamily
    property string heroFontFamily: UserConfig.heroFontFamily
    property string slideDirection: "none"
    property real transitionProgress: 0
    readonly property bool showProgress: progress >= 0
    readonly property bool showText: progress < 0 && customText !== ""
    property bool showCondition: false
    property real hiddenLeftPadding: 16
    property real hiddenRightPadding: 16
    readonly property real clampedProgress: slideDirection === "right"
        ? Math.max(0, Math.min(1, transitionProgress))
        : (slideDirection === "left"
            ? Math.max(0, Math.min(1, -transitionProgress))
            : 0)
    readonly property real revealProgress: slideDirection === "none" ? 1 : (1 - clampedProgress)
    readonly property real contentX: slideDirection === "right"
        ? (width + hiddenRightPadding) * clampedProgress
        : (slideDirection === "left"
            ? -(width + hiddenLeftPadding) * clampedProgress
            : 0)

    anchors.fill: parent
    clip: true
    opacity: showCondition ? revealProgress : 0

    Behavior on opacity {
        enabled: root.slideDirection === "none"

        NumberAnimation {
            duration: root.showCondition ? 280 : 200
            easing.type: Easing.InOutQuad
        }
    }

    Item {
        x: root.contentX
        width: parent.width
        height: parent.height
        visible: root.showProgress

        Row {
            anchors.left: parent.left
            anchors.leftMargin: 18
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12

            Text {
                text: root.iconText
                color: StyleTokens.white
                font.pixelSize: 18
                font.family: root.iconFontFamily
                anchors.verticalCenter: parent.verticalCenter
            }

            Text {
                text: Math.round(root.progress * 100) + "%"
                color: StyleTokens.white
                font.pixelSize: 20
                font.family: root.heroFontFamily
                font.weight: Font.Bold
                font.letterSpacing: -0.35
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Item {
            width: 30
            height: 30
            anchors.right: parent.right
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter

            Rectangle {
                anchors.centerIn: parent
                width: 16
                height: 16
                radius: 8
                color: "#111111"
                border.color: "#1f1f1f"
                border.width: 1
            }

            Canvas {
                anchors.fill: parent
                antialiasing: true
                property real progressValue: Math.max(0, Math.min(1, root.progress))

                onProgressValueChanged: requestPaint()
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()

                onPaint: {
                    var ctx = getContext("2d");
                    var size = Math.min(width, height);
                    var lineWidth = 3.5;
                    var center = size / 2;
                    var radius = (size - lineWidth) / 2 - 0.5;
                    var startAngle = -Math.PI / 2;
                    var endAngle = startAngle + (Math.PI * 2 * progressValue);

                    ctx.clearRect(0, 0, width, height);
                    ctx.lineCap = "round";
                    ctx.lineWidth = lineWidth;

                    ctx.strokeStyle = "rgba(255, 255, 255, 0.16)";
                    ctx.beginPath();
                    ctx.arc(center, center, radius, 0, Math.PI * 2, false);
                    ctx.stroke();

                    ctx.strokeStyle = StyleTokens.white;
                    ctx.beginPath();
                    ctx.arc(center, center, radius, startAngle, endAngle, false);
                    ctx.stroke();
                }
            }
        }
    }

    Item {
        x: root.contentX
        width: parent.width
        height: parent.height
        visible: root.showText

        Row {
            anchors.centerIn: parent
            spacing: 14

            Text {
                text: root.iconText
                color: StyleTokens.white
                font.pixelSize: 18
                font.family: root.iconFontFamily
                anchors.verticalCenter: parent.verticalCenter
            }

            Text {
                text: root.customText
                color: StyleTokens.white
                font.pixelSize: 16
                font.family: root.textFontFamily
                font.weight: Font.DemiBold
                font.letterSpacing: -0.15
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
