pragma ComponentBehavior: Bound
import QtQuick
import "."

Rectangle {
    id: root

    property string icon: ""
    property string text: ""
    property int size: Theme.fontSizeIconSmall * 2
    property color baseColor: Theme.surface1Color
    property color hoverColor: Theme.surface2Color
    property color textColor: Theme.textColor
    property color hoverTextColor: root.textColor

    signal clicked()

    implicitWidth: root.text !== "" ? row.implicitWidth + Theme.padding * 4 : root.size
    implicitHeight: root.size
    radius: Theme.radiusSmall
    color: mouse.containsMouse && root.enabled ? root.hoverColor : root.baseColor

    Behavior on color {
        ColorAnimation {
            duration: Theme.animDurationShort
        }
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: Theme.padding

        Text {
            visible: root.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: root.icon
            font.family: Theme.font
            font.pixelSize: Theme.fontSizeIconSmall
            color: mouse.containsMouse && root.enabled ? root.hoverTextColor : root.textColor
        }

        Text {
            visible: root.text !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            font.family: Theme.font
            font.pixelSize: Theme.fontSizeSmall
            font.bold: true
            color: mouse.containsMouse && root.enabled ? root.hoverTextColor : root.textColor
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: root.enabled
        enabled: root.enabled
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: root.clicked()
    }
}
