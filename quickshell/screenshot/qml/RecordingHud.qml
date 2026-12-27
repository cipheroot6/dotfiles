pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Wayland
import "."

PanelWindow {
    id: root

    required property var screenshot

    visible: true
    anchors {
        top: true
        bottom: true
        left: true
        right: true
    }

    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "qs_record_hud"
    WlrLayershell.keyboardFocus: root.screenshot.countingDown ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None
    color: "transparent"

    mask: Region {
        item: root.screenshot.countingDown ? countdownPill : hudPill
    }

    function formatElapsed(sec: int): string {
        const m = Math.floor(sec / 60);
        const s = sec % 60;
        return String(m).padStart(2, "0") + ":" + String(s).padStart(2, "0");
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.screenshot.countingDown
        onActivated: root.screenshot.cancelCountdown()
    }

    // Click-through recording frame outline (placed outside captured pixels)
    Rectangle {
        visible: root.screenshot.recordingActive && Theme.recordShowOutline && root.screenshot.recordingIsRegion
        x: root.screenshot.recordingX - 3
        y: root.screenshot.recordingY - 3
        width: root.screenshot.recordingWidth + 6
        height: root.screenshot.recordingHeight + 6
        color: "transparent"
        border.width: 2
        border.color: root.screenshot.recordingPaused ? "#f9e2af" : Theme.errorColor
        radius: 2
        opacity: 0.85
    }

    // Countdown pill (recorder only)
    Rectangle {
        id: countdownPill
        visible: root.screenshot.countingDown
        anchors.centerIn: parent
        width: countdownLayout.implicitWidth + Theme.padding * 6
        height: countdownLayout.implicitHeight + Theme.padding * 4
        radius: Theme.radiusLarge
        color: Theme.backgroundColor
        border.width: 1
        border.color: Theme.surface2Color

        ColumnLayout {
            id: countdownLayout
            anchors.centerIn: parent
            spacing: Theme.spacing

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: String(root.screenshot.countdownRemaining)
                font.family: Theme.font
                font.pixelSize: 48
                font.bold: true
                color: Theme.errorColor
            }

            Text {
                Layout.alignment: Qt.AlignHCenter
                text: "Recording starting…"
                font.family: Theme.font
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.subtextColor
            }

            ActionBtn {
                Layout.alignment: Qt.AlignHCenter
                icon: "\u{f0156}"
                text: "Cancel"
                size: Theme.fontSizeIconSmall * 2
                baseColor: Qt.alpha(Theme.errorColor, 0.15)
                hoverColor: Qt.alpha(Theme.errorColor, 0.3)
                textColor: Theme.errorColor
                onClicked: root.screenshot.cancelCountdown()
            }
        }
    }

    // Floating recording timer / pause / stop pill (draggable)
    Rectangle {
        id: hudPill
        visible: root.screenshot.recordingActive

        property real customX: -1
        property real customY: -1

        x: customX >= 0 ? customX : Math.round((parent.width - width) / 2)
        y: customY >= 0 ? customY : Theme.barReservedHeight + Theme.spacing
        width: hudLayout.implicitWidth + Theme.padding * 3
        height: hudLayout.implicitHeight + Theme.padding * 2
        radius: Theme.radiusLarge
        color: Theme.backgroundColor
        border.width: 1
        border.color: root.screenshot.recordingPaused ? "#f9e2af" : Theme.surface2Color

        MouseArea {
            id: dragArea
            anchors.fill: parent
            property point pressPos
            property point startPos

            onPressed: mouse => {
                pressPos = mapToItem(root.contentItem, mouse.x, mouse.y);
                startPos = Qt.point(hudPill.x, hudPill.y);
            }
            onPositionChanged: mouse => {
                if (!pressed)
                    return;
                const pos = mapToItem(root.contentItem, mouse.x, mouse.y);
                hudPill.customX = Math.max(8, Math.min(root.width - hudPill.width - 8, startPos.x + pos.x - pressPos.x));
                hudPill.customY = Math.max(8, Math.min(root.height - hudPill.height - 8, startPos.y + pos.y - pressPos.y));
            }
        }

        RowLayout {
            id: hudLayout
            anchors.centerIn: parent
            spacing: Theme.spacing

            // Pulsing recording dot
            Rectangle {
                width: 10
                height: 10
                radius: 5
                color: root.screenshot.recordingPaused ? "#f9e2af" : Theme.errorColor

                SequentialAnimation on opacity {
                    running: root.screenshot.recordingActive && !root.screenshot.recordingPaused
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.25; duration: 650 }
                    NumberAnimation { to: 1.0; duration: 650 }
                }
            }

            Text {
                text: (root.screenshot.recordingPaused ? "PAUSED " : "") + root.formatElapsed(root.screenshot.recordingElapsedSec)
                font.family: Theme.font
                font.pixelSize: Theme.fontSizeSmall
                font.bold: true
                color: root.screenshot.recordingPaused ? "#f9e2af" : Theme.textColor
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: Theme.fontSizeIconSmall
                color: Theme.surface2Color
            }

            ActionBtn {
                icon: root.screenshot.recordingPaused ? "\u{f040a}" : "\u{f03e4}"
                size: Theme.fontSizeIconSmall * 1.75
                onClicked: root.screenshot.togglePauseRecording()
            }

            ActionBtn {
                visible: root.screenshot.replayMode
                icon: "\u{f0450}"
                text: "Save"
                size: Theme.fontSizeIconSmall * 1.75
                onClicked: root.screenshot.saveReplay()
            }

            ActionBtn {
                icon: "\u{f04db}"
                size: Theme.fontSizeIconSmall * 1.75
                baseColor: Qt.alpha(Theme.errorColor, 0.2)
                hoverColor: Qt.alpha(Theme.errorColor, 0.35)
                textColor: Theme.errorColor
                onClicked: root.screenshot.stopRecording()
            }
        }
    }
}
