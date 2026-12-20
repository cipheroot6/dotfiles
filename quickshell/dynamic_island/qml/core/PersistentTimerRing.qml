import QtQuick

Item {
    id: root

    required property bool active
    required property color ringColor
    required property real ringProgress
    required property string ringTime
    required property string heroFontFamily
    required property bool stateVisible

    width: 36
    height: 36
    visible: root.active && root.stateVisible
    opacity: visible ? 1 : 0

    Canvas {
        anchors.fill: parent
        antialiasing: true
        Component.onCompleted: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            const cx = width / 2;
            const cy = height / 2;
            const r = cx - 3;
            ctx.clearRect(0, 0, width, height);
            ctx.lineWidth = 2.5;
            ctx.strokeStyle = "#33ffffff";
            ctx.beginPath();
            ctx.arc(cx, cy, r, 0, Math.PI * 2);
            ctx.stroke();
        }
    }

    Canvas {
        property real prog: root.ringProgress
        property color col: root.ringColor

        anchors.fill: parent
        antialiasing: true
        onProgChanged: requestPaint()
        onColChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            const cx = width / 2;
            const cy = height / 2;
            const r = cx - 3;
            const s = -Math.PI / 2;
            const e = s + Math.PI * 2 * Math.max(0, Math.min(1, prog));
            ctx.clearRect(0, 0, width, height);
            if (prog <= 0)
                return;

            ctx.lineWidth = 2.5;
            ctx.lineCap = "round";
            ctx.strokeStyle = col;
            ctx.beginPath();
            ctx.arc(cx, cy, r, s, e, false);
            ctx.stroke();
        }
    }

    Text {
        anchors.centerIn: parent
        text: root.ringTime
        color: root.ringColor
        font.pixelSize: 8
        font.family: root.heroFontFamily
        font.weight: Font.Bold
        horizontalAlignment: Text.AlignHCenter
    }

    Rectangle {
        width: 4
        height: 4
        radius: 2
        color: root.ringColor
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        anchors.margins: 1
        visible: root.active

        SequentialAnimation on opacity {
            running: root.active
            loops: Animation.Infinite

            NumberAnimation {
                to: 0.2
                duration: 600
                easing.type: Easing.InOutSine
            }

            NumberAnimation {
                to: 1
                duration: 600
                easing.type: Easing.InOutSine
            }
        }
    }

    Behavior on opacity {
        NumberAnimation {
            duration: 250
        }
    }
}
