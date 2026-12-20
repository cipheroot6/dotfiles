pragma ComponentBehavior: Bound
import QtQuick
import "."

Row {
    id: root

    property string keys: ""
    property string label: ""

    spacing: Theme.padding

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: keyText.implicitWidth + Theme.padding * 2
        height: keyText.implicitHeight + 4
        radius: 4
        color: Theme.surface0Color
        border.width: 1
        border.color: Theme.surface2Color

        Text {
            id: keyText
            anchors.centerIn: parent
            text: root.keys
            font.family: Theme.font
            font.pixelSize: 10
            font.bold: true
            color: Theme.textColor
        }
    }

    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: root.label
        font.family: Theme.font
        font.pixelSize: 10
        color: Theme.subtextColor
    }
}
