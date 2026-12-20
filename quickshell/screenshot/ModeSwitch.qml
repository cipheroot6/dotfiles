pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import "."

Rectangle {
    id: root

    property var options: []   // [{ label, icon }]
    property int currentIndex: 0

    signal selected(int index)

    implicitWidth: row.implicitWidth + 4
    implicitHeight: Theme.fontSizeIconSmall * 2
    radius: Theme.radiusSmall
    color: Theme.surface0Color

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 2
        spacing: 2

        Repeater {
            model: root.options

            Rectangle {
                id: tab
                required property var modelData
                required property int index
                readonly property bool active: index === root.currentIndex

                Layout.fillHeight: true
                Layout.preferredWidth: tabRow.implicitWidth + Theme.padding * 3
                radius: Theme.radiusSmall - 2
                color: active ? Theme.accentColor : (tabMouse.containsMouse ? Theme.surface1Color : "transparent")

                Behavior on color {
                    ColorAnimation {
                        duration: Theme.animDurationShort
                    }
                }

                Row {
                    id: tabRow
                    anchors.centerIn: parent
                    spacing: Theme.padding

                    Text {
                        visible: (tab.modelData.icon ?? "") !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: tab.modelData.icon ?? ""
                        font.family: Theme.font
                        font.pixelSize: Theme.fontSizeIconSmall - 1
                        color: tab.active ? Theme.textReverseColor : Theme.subtextColor
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: tab.modelData.label ?? ""
                        font.family: Theme.font
                        font.pixelSize: Theme.fontSizeSmall
                        font.bold: tab.active
                        color: tab.active ? Theme.textReverseColor : Theme.textColor
                    }
                }

                MouseArea {
                    id: tabMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.selected(tab.index)
                }
            }
        }
    }
}
