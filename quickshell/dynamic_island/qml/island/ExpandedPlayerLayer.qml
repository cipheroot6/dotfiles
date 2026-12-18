pragma ComponentBehavior: Bound

import QtQuick
import IslandBackend
import Quickshell.Services.Mpris
import "../core"


Item {
    id: root
    signal controlPressed()
    signal cyclePlayerRequested()

    property string activePlayerName: ""


    property bool showCondition: false
    property string currentArtUrl: ""
    property string currentTrack: ""
    property string currentArtist: ""
    property string timePlayed: "0:00"
    property string timeTotal: "0:00"
    property real trackProgress: 0
    property var activePlayer: null
    property string iconFontFamily: UserConfig.iconFontFamily
    property string textFontFamily: UserConfig.textFontFamily
    property real visualizerPhase: 0

    readonly property bool isPlaying: activePlayer && activePlayer.playbackState === MprisPlaybackState.Playing

    function visualizerLevel(index) {
        const phase = visualizerPhase + index * 0.78;
        const primary = (Math.sin(phase) + 1) * 0.5;
        const secondary = (Math.sin(phase * 2 + index * 0.95) + 1) * 0.5;
        return 0.22 + primary * 0.42 + secondary * 0.24;
    }

    function pausedVisualizerLevel(index) {
        const levels = [0.34, 0.58, 0.82, 0.58, 0.34];
        return levels[index] || 0.4;
    }

    function togglePlayback() {
        if (!activePlayer || !activePlayer.canControl) return;

        if (activePlayer.canTogglePlaying) {
            activePlayer.togglePlaying();
            return;
        }

        if (activePlayer.playbackState === MprisPlaybackState.Playing) {
            if (activePlayer.canPause) activePlayer.pause();
            return;
        }

        if (activePlayer.canPlay) activePlayer.play();
    }

    anchors.fill: parent
    anchors.margins: 20
    opacity: root.showCondition ? 1 : 0

    Behavior on opacity {
        NumberAnimation {
            duration: root.showCondition ? 300 : 100
            easing.type: Easing.InOutQuad
        }
    }

    Timer {
        interval: 32
        repeat: true
        running: root.showCondition && root.isPlaying
        onTriggered: {
            root.visualizerPhase += 0.18;
            if (root.visualizerPhase > Math.PI * 2) root.visualizerPhase -= Math.PI * 2;
        }
    }

    Column {
        anchors.fill: parent
        spacing: 14

        Item {
            width: parent.width
            height: 60

            Row {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                spacing: 16

                Rectangle {
                    id: albumArtRect
                    width: 60
                    height: 60
                    radius: 14
                    color: "#2c2c2e"
                    clip: true
                    scale: albumArtMouseArea.pressed ? 0.92 : (albumArtMouseArea.containsMouse ? 1.05 : 1.0)

                    Behavior on scale {
                        NumberAnimation { duration: 100 }
                    }

                    Image {
                        anchors.fill: parent
                        source: root.currentArtUrl
                        fillMode: Image.PreserveAspectCrop
                        visible: source.toString() !== ""
                        sourceSize: Qt.size(120, 120)
                    }

                    Rectangle {
                        anchors.fill: parent
                        color: "#88000000"
                        opacity: albumArtMouseArea.containsMouse ? 1 : 0

                        Behavior on opacity {
                            NumberAnimation { duration: 150 }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: "󰑐"
                            color: StyleTokens.white
                            font.pixelSize: 22
                            font.family: root.iconFontFamily
                        }
                    }

                    MouseArea {
                        id: albumArtMouseArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            root.cyclePlayerRequested();
                        }
                    }
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        text: root.activePlayerName.toUpperCase()
                        color: "#b56cff"
                        font.pixelSize: 10
                        font.family: root.textFontFamily
                        font.weight: Font.Bold
                        font.letterSpacing: 1.0
                        visible: root.activePlayerName !== ""
                    }

                    Text {
                        text: root.currentTrack
                        color: StyleTokens.white
                        font.pixelSize: 16
                        font.family: root.textFontFamily
                        font.weight: Font.DemiBold
                        font.letterSpacing: -0.15
                        width: 180
                        elide: Text.ElideRight
                    }

                    Text {
                        text: root.currentArtist
                        color: "#b0b3bb"
                        font.pixelSize: 14
                        font.family: root.textFontFamily
                        font.weight: Font.Medium
                        width: 200
                        elide: Text.ElideRight
                    }
                }
            }

            Item {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 44
                height: 22

                Row {
                    id: visualizerRow
                    anchors.centerIn: parent
                    height: parent.height
                    spacing: 4

                    Repeater {
                        model: 5

                        delegate: Rectangle {
                            required property int index
                            width: 4
                            height: root.isPlaying
                                ? 6 + (visualizerRow.height - 6) * root.visualizerLevel(index)
                                : 6 + (visualizerRow.height - 6) * root.pausedVisualizerLevel(index)
                            radius: 2
                            color: root.isPlaying ? "#b56cff" : "#7b6294"
                            anchors.verticalCenter: visualizerRow.verticalCenter

                            Behavior on height {
                                NumberAnimation {
                                    duration: root.isPlaying ? 120 : 260
                                    easing.type: Easing.InOutQuad
                                }
                            }

                            Behavior on color {
                                ColorAnimation {
                                    duration: root.isPlaying ? 140 : 280
                                    easing.type: Easing.InOutQuad
                                }
                            }
                        }
                    }
                }
            }
        }

        Item {
            width: parent.width
            height: 16

            Text {
                id: timeL
                anchors.left: parent.left
                text: root.timePlayed
                color: "#b0b3bb"
                font.pixelSize: 12
                font.family: root.textFontFamily
                font.weight: Font.Medium
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: timeL.right
                anchors.right: timeR.left
                anchors.margins: 12
                height: 6
                radius: 3
                color: "#383a42"

                Rectangle {
                    height: parent.height
                    radius: 3
                    color: StyleTokens.white
                    width: parent.width * root.trackProgress

                    Behavior on width {
                        NumberAnimation {
                            duration: 500
                            easing.type: Easing.OutCubic
                        }
                    }
                }
            }

            Text {
                id: timeR
                anchors.right: parent.right
                text: root.timeTotal
                color: "#b0b3bb"
                font.pixelSize: 12
                font.family: root.textFontFamily
                font.weight: Font.Medium
            }
        }

        Item {
            width: parent.width
            height: 36

            Row {
                anchors.centerIn: parent
                spacing: 50

                Item {
                    width: 28
                    height: 28
                    scale: prevArea.pressed ? 0.8 : 1.0

                    Behavior on scale {
                        NumberAnimation { duration: 100 }
                    }

                    Canvas {
                        anchors.fill: parent
                        property color fillColor: prevArea.pressed ? "#888" : StyleTokens.white

                        onFillColorChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            ctx.fillStyle = fillColor;
                            ctx.strokeStyle = fillColor;
                            ctx.lineJoin = "round";
                            ctx.lineWidth = 2;
                            ctx.beginPath();
                            ctx.rect(3, 5, 3, 18);
                            ctx.moveTo(14, 5);
                            ctx.lineTo(6, 14);
                            ctx.lineTo(14, 23);
                            ctx.closePath();
                            ctx.moveTo(23, 5);
                            ctx.lineTo(15, 14);
                            ctx.lineTo(23, 23);
                            ctx.closePath();
                            ctx.fill();
                            ctx.stroke();
                        }
                    }

                    MouseArea {
                        id: prevArea
                        anchors.fill: parent
                        anchors.margins: -15
                        preventStealing: true
                        onPressed: (mouse) => {
                            root.controlPressed();
                            mouse.accepted = true;
                        }
                        onClicked: if (root.activePlayer) root.activePlayer.previous()
                    }
                }

                Item {
                    width: 28
                    height: 28
                    scale: playArea.pressed ? 0.8 : 1.0

                    Behavior on scale {
                        NumberAnimation { duration: 100 }
                    }

                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        visible: root.activePlayer && root.activePlayer.playbackState === MprisPlaybackState.Playing

                        Rectangle { width: 6; height: 20; radius: 2; color: playArea.pressed ? "#888" : StyleTokens.white }
                        Rectangle { width: 6; height: 20; radius: 2; color: playArea.pressed ? "#888" : StyleTokens.white }
                    }

                    Canvas {
                        anchors.fill: parent
                        visible: !root.activePlayer || root.activePlayer.playbackState !== MprisPlaybackState.Playing
                        property color fillColor: playArea.pressed ? "#888" : StyleTokens.white

                        onFillColorChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            ctx.fillStyle = fillColor;
                            ctx.strokeStyle = fillColor;
                            ctx.lineJoin = "round";
                            ctx.lineWidth = 2;
                            ctx.beginPath();
                            ctx.moveTo(8, 4);
                            ctx.lineTo(24, 14);
                            ctx.lineTo(8, 24);
                            ctx.closePath();
                            ctx.fill();
                            ctx.stroke();
                        }
                    }

                    MouseArea {
                        id: playArea
                        anchors.fill: parent
                        anchors.margins: -15
                        preventStealing: true
                        onPressed: (mouse) => {
                            root.controlPressed();
                            mouse.accepted = true;
                        }
                        onClicked: root.togglePlayback()
                    }
                }

                Item {
                    width: 28
                    height: 28
                    scale: nextArea.pressed ? 0.8 : 1.0

                    Behavior on scale {
                        NumberAnimation { duration: 100 }
                    }

                    Canvas {
                        anchors.fill: parent
                        property color fillColor: nextArea.pressed ? "#888" : StyleTokens.white

                        onFillColorChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.clearRect(0, 0, width, height);
                            ctx.fillStyle = fillColor;
                            ctx.strokeStyle = fillColor;
                            ctx.lineJoin = "round";
                            ctx.lineWidth = 2;
                            ctx.beginPath();
                            ctx.moveTo(5, 5);
                            ctx.lineTo(13, 14);
                            ctx.lineTo(5, 23);
                            ctx.closePath();
                            ctx.moveTo(14, 5);
                            ctx.lineTo(22, 14);
                            ctx.lineTo(14, 23);
                            ctx.closePath();
                            ctx.rect(22, 5, 3, 18);
                            ctx.fill();
                            ctx.stroke();
                        }
                    }

                    MouseArea {
                        id: nextArea
                        anchors.fill: parent
                        anchors.margins: -15
                        preventStealing: true
                        onPressed: (mouse) => {
                            root.controlPressed();
                            mouse.accepted = true;
                        }
                        onClicked: if (root.activePlayer) root.activePlayer.next()
                    }
                }
            }
        }
    }
}
