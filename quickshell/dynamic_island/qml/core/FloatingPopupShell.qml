import QtQuick

Item {
    id: root

    property bool open: false
    property bool mounted: false
    property real shownX: 0
    property real hiddenX: 0
    property real shownY: 0
    property real hiddenY: 0
    property real scaleOriginX: 0
    property real scaleOriginY: 0
    property real minScaleX: 0
    property real openOvershoot: 0.45
    property Component sourceComponent: null
    property real revealProgress: 0

    readonly property bool hovered: popupHoverHandler.hovered
    readonly property alias item: contentLoader.item

    signal contentLoaded()

    function startPanelAnimation(nextOpen) {
        revealAnimation.stop();
        if (nextOpen) {
            revealAnimation.to = 1;
            revealAnimation.duration = 420;
            revealAnimation.easing.type = Easing.OutBack;
            revealAnimation.easing.overshoot = root.openOvershoot;
        } else {
            revealAnimation.to = 0;
            revealAnimation.duration = 180;
            revealAnimation.easing.type = Easing.InCubic;
        }
        revealAnimation.start();
    }

    x: hiddenX + (shownX - hiddenX) * revealProgress
    y: hiddenY + (shownY - hiddenY) * revealProgress
    opacity: revealProgress
    visible: root.mounted || opacity > 0.001

    Component.onCompleted: revealProgress = root.open ? 1 : 0
    onOpenChanged: startPanelAnimation(root.open)

    HoverHandler {
        id: popupHoverHandler
    }

    NumberAnimation {
        id: revealAnimation
        target: root
        property: "revealProgress"
    }

    Item {
        id: panelBody
        anchors.fill: parent

        Loader {
            id: contentLoader
            anchors.fill: parent
            active: root.mounted
            asynchronous: false
            visible: active
            sourceComponent: root.sourceComponent
            onLoaded: root.contentLoaded()
        }

        transform: Scale {
            origin.x: root.scaleOriginX
            origin.y: root.scaleOriginY
            xScale: root.minScaleX > 0
                ? (root.minScaleX + (1.0 - root.minScaleX) * root.revealProgress)
                : root.revealProgress
            yScale: root.revealProgress
        }
    }
}
