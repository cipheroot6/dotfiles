pragma ComponentBehavior: Bound

import QtQuick
import IslandBackend
import "../core"


Item {
    id: root


    property string lyricText: ""
    property string timeText: ""
    property string textFontFamily: UserConfig.textFontFamily
    property string timeFontFamily: UserConfig.timeFontFamily
    property bool showCondition: false
    property bool showSecondaryText: true
    property bool persistentRingActive: false
    property bool bothRunning: false
    property real transitionProgress: 0
    property int textPixelSize: 16
    property real minimumWidth: 220
    property real maximumWidth: minimumWidth
    property real horizontalPadding: 14
    property real hiddenLeftPadding: 18
    property real hiddenRightPadding: 16
    property string activeLyricText: lyricText
    property string previousLyricText: ""
    property real lyricChangeProgress: 1
    FontLoader {
        id: asimovianFontLoader
        source: "file:///home/cipheroot/.local/share/fonts/Asimovian/Asimovian-Regular.ttf"
    }

    readonly property string lyricFontFamily: asimovianFontLoader.name !== "" ? asimovianFontLoader.name : "Asimovian"
    readonly property int lyricPixelSize: root.textPixelSize + 2

    readonly property real timeClampedProgress: Math.max(0, Math.min(1, transitionProgress))
    readonly property real lyricClampedProgress: Math.max(0, Math.min(1, transitionProgress - 1))
    readonly property bool lyricMostlyVisible: lyricClampedProgress > 0.92
    readonly property real leftContentPadding: root.bothRunning ? 56 : (UserConfig.petEnabled ? 58 : horizontalPadding)
    readonly property real rightContentPadding: root.persistentRingActive ? 56 : horizontalPadding
    readonly property real textWidth: Math.max(0, width - leftContentPadding - rightContentPadding)
    readonly property real centeredX: leftContentPadding
    readonly property real lyricHiddenLeftX: -textWidth - hiddenLeftPadding
    readonly property real timeHiddenRightX: width + hiddenRightPadding
    readonly property real lyricEntryDistance: Math.max(0, centeredX - lyricHiddenLeftX)
    readonly property real timeExitDistance: Math.max(0, timeHiddenRightX - centeredX)
    readonly property real dragDistance: Math.max(lyricEntryDistance, timeExitDistance)
    readonly property real lyricX: centeredX - (1 - lyricClampedProgress) * dragDistance
    readonly property real timeX: centeredX + timeClampedProgress * dragDistance
    readonly property real preferredWidth: Math.max(
        minimumWidth,
        Math.min(Math.max(minimumWidth, maximumWidth), lyricMetrics.advanceWidth + leftContentPadding + rightContentPadding + 28)
    )

    onLyricTextChanged: {
        if (lyricText === activeLyricText) return;

        if (activeLyricText === "" || !lyricMostlyVisible) {
            lyricChangeAnimation.stop();
            previousLyricText = "";
            activeLyricText = lyricText;
            lyricChangeProgress = 1;
            return;
        }

        previousLyricText = activeLyricText;
        activeLyricText = lyricText;
        lyricChangeProgress = 0;
        lyricChangeAnimation.restart();
    }

    onShowConditionChanged: {
        if (showCondition) return;
        lyricChangeAnimation.stop();
        previousLyricText = "";
        activeLyricText = lyricText;
        lyricChangeProgress = 1;
    }

    onTransitionProgressChanged: {
        if (lyricMostlyVisible) return;
        lyricChangeAnimation.stop();
        previousLyricText = "";
        activeLyricText = lyricText;
        lyricChangeProgress = 1;
    }

    anchors.fill: parent
    clip: true
    opacity: root.showCondition ? 1 : 0

    Behavior on opacity {
        NumberAnimation {
            duration: root.showCondition ? 220 : 140
            easing.type: Easing.InOutQuad
        }
    }

    TextMetrics {
        id: lyricMetrics
        font.family: root.lyricFontFamily
        font.pixelSize: root.lyricPixelSize
        font.italic: false
        font.weight: Font.Normal
        font.letterSpacing: 0
        text: root.activeLyricText !== "" ? root.activeLyricText : root.lyricText
    }

    SequentialAnimation {
        id: lyricChangeAnimation

        NumberAnimation {
            target: root
            property: "lyricChangeProgress"
            from: 0
            to: 1
            duration: 260
            easing.type: Easing.OutCubic
        }

        ScriptAction {
            script: root.previousLyricText = ""
        }
    }

    Text {
        visible: root.previousLyricText !== ""
        x: root.lyricX
        width: root.textWidth
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: -14 * root.lyricChangeProgress
        text: root.previousLyricText
        color: StyleTokens.white
        opacity: root.lyricClampedProgress * (1 - root.lyricChangeProgress)
        font.pixelSize: root.lyricPixelSize
        font.family: root.lyricFontFamily
        font.italic: false
        font.weight: Font.Normal
        font.letterSpacing: 0
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
    }

    Text {
        visible: root.activeLyricText !== ""
        x: root.lyricX
        width: root.textWidth
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: root.previousLyricText !== "" ? 12 * (1 - root.lyricChangeProgress) : 0
        text: root.activeLyricText
        color: StyleTokens.white
        opacity: root.lyricClampedProgress * (root.previousLyricText !== "" ? root.lyricChangeProgress : 1)
        font.pixelSize: root.lyricPixelSize
        font.family: root.lyricFontFamily
        font.italic: false
        font.weight: Font.Normal
        font.letterSpacing: 0
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
    }

    Text {
        visible: root.timeText !== "" && root.showSecondaryText
        id: timeTextItem
        x: (root.timeClampedProgress > 0 && root.activeLyricText.trim() !== "")
            ? root.timeX
            : (UserConfig.petEnabled ? 58 : (root.bothRunning ? 56 : (root.persistentRingActive ? 16 : root.leftContentPadding)))
        width: (root.timeClampedProgress > 0 && root.activeLyricText.trim() !== "")
            ? root.textWidth
            : (UserConfig.petEnabled ? (parent.width - 58 - 16) : root.textWidth)
        anchors.verticalCenter: parent.verticalCenter
        text: root.timeText
        color: StyleTokens.white
        opacity: root.activeLyricText.trim() !== "" ? 1 - root.timeClampedProgress : 1
        font.pixelSize: root.textPixelSize + 1
        font.family: root.timeFontFamily
        font.weight: Font.Bold
        font.letterSpacing: -0.25
        horizontalAlignment: (root.timeClampedProgress > 0 && root.activeLyricText.trim() !== "" || UserConfig.petEnabled || root.persistentRingActive || root.bothRunning)
            ? Text.AlignLeft
            : Text.AlignHCenter
        elide: Text.ElideRight
        wrapMode: Text.NoWrap
    }
}
