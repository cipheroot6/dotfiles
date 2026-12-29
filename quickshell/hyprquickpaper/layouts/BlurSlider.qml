import Quickshell
import Quickshell.Io
import QtQuick

Rectangle {
    id: root

    property int value: 0
    property bool initialized: false
    property bool dragging: false

    width: 240
    height: 40
    radius: 16
    color: "#990a0a0e"
    border.width: 1
    border.color: (root.dragging || blurMouse.containsMouse) ? "#88ffffff" : "#26ffffff"

    function clamp(v) {
        return Math.max(0, Math.min(100, Math.round(v)))
    }

    function setValue(v, immediateSave) {
        const next = clamp(v)
        if (next !== root.value) {
            root.value = next
        }
        if (immediateSave) {
            saveTimer.stop()
            persistNow()
        } else {
            saveTimer.restart()
        }
    }

    function persistNow() {
        saveTimer.stop()
        Quickshell.execDetached([
            "bash",
            Quickshell.shellPath("set-blur.sh"),
            Quickshell.shellDir,
            String(root.value)
        ])
    }

    FileView {
        path: Quickshell.shellPath("config.json")
        watchChanges: true
        onFileChanged: reload()

        JsonAdapter {
            id: blurConfig
            property int wallpaper_blur: 0
        }

        onLoaded: {
            if (!root.initialized && !root.dragging) {
                root.value = root.clamp(blurConfig.wallpaper_blur)
                root.initialized = true
            }
        }
    }

    Timer {
        id: saveTimer
        interval: 220
        repeat: false
        onTriggered: root.persistNow()
    }

    Row {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 10

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: "Blur"
            color: root.value > 0 ? "#f4f7ff" : "#949eb8"
            font.family: "JetBrainsMono Nerd Font Propo"
            font.pixelSize: 12
            font.weight: Font.Medium

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.setValue(0, true)
            }
        }

        Item {
            width: parent.width - 82
            height: parent.height
            anchors.verticalCenter: parent.verticalCenter

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 4
                radius: 2
                color: "#33ffffff"

                Rectangle {
                    width: parent.width * (root.value / 100.0)
                    height: parent.height
                    radius: 2
                    color: "#f4f7ff"
                }

                Rectangle {
                    width: root.dragging ? 14 : 12
                    height: root.dragging ? 14 : 12
                    radius: width / 2
                    color: "#ffffff"
                    border.width: 1
                    border.color: "#44000000"
                    anchors.verticalCenter: parent.verticalCenter
                    x: Math.max(0, Math.min(parent.width - width, (parent.width - width) * (root.value / 100.0)))

                    Behavior on width { NumberAnimation { duration: 100 } }
                    Behavior on height { NumberAnimation { duration: 100 } }
                }
            }

            MouseArea {
                id: blurMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor

                function updateFromX(mx) {
                    const ratio = Math.max(0, Math.min(1, mx / width))
                    root.value = root.clamp(ratio * 100)
                }

                onPressed: function (mouse) {
                    root.dragging = true
                    updateFromX(mouse.x)
                }
                onPositionChanged: function (mouse) {
                    if (root.dragging) {
                        updateFromX(mouse.x)
                    }
                }
                onReleased: function () {
                    if (root.dragging) {
                        root.dragging = false
                        root.setValue(root.value, true)
                    }
                }
                onCanceled: function () {
                    root.dragging = false
                }
                onWheel: function (wheel) {
                    const step = wheel.angleDelta.y > 0 ? 5 : -5
                    root.setValue(root.value + step, false)
                    wheel.accepted = true
                }
            }
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: 34
            horizontalAlignment: Text.AlignRight
            text: root.value + "%"
            color: "#f4f7ff"
            font.family: "JetBrainsMono Nerd Font Propo"
            font.pixelSize: 12
        }
    }
}
