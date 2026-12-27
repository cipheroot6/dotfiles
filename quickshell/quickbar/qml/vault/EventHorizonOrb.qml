import QtQuick

Item {
    id: orb

    // ── Public state & theme bindings ───────────────────────────────────────
    property int itemCount: 0
    property bool vaultOpen: false
    property bool pinned: false
    property bool dragHovering: false
    property bool swallowActive: false
    property bool vaporizeHover: false
    property bool hovered: orbHover.hovered

    // Tidal pull direction pointing toward dragged cursor (-1..1) (#5)
    property real pullDirX: 0.0
    property real pullDirY: 0.0

    // Sampled colors of up to 6 stashed items (#3)
    property var moteColors: []

    property color accentColor: "#ffffff"
    property color warmColor: "#fab387"
    property color coolColor: "#89dceb"
    property color dangerColor: "#f38ba8"
    property color bgColor: "#10121a"
    property string barFont: "JetBrainsMono Nerd Font Propo"

    signal clicked()
    signal rightClicked()
    signal dragEntered(var drag, real lx, real ly)
    signal dragMoved(var drag, real lx, real ly)
    signal dragExited()
    signal dropped(var drop, real lx, real ly)

    // ── Internal shader animation state ─────────────────────────────────────
    property real orbPhase: 0.0
    property real curSpin: 0.0
    property real curHover: 0.0
    property real curDrag: 0.0
    property real curPullX: 0.0
    property real curPullY: 0.0
    property real swallowPulse: 0.0
    property real ejectPulse: 0.0
    property real vaporizePulse: 0.0
    property real curVaporize: 0.0

    readonly property bool isInteracting: hovered || vaultOpen || pinned || dragHovering || swallowActive || vaporizeHover
    readonly property bool needsTick: visible && (
        isInteracting ||
        curHover > 0.004 ||
        curDrag > 0.004 ||
        curVaporize > 0.004 ||
        swallowPulse > 0.004 ||
        ejectPulse > 0.004 ||
        vaporizePulse > 0.004 ||
        Math.abs(curPullX) > 0.004 ||
        Math.abs(curPullY) > 0.004 ||
        Math.abs(curSpin) > 0.02
    )

    property real targetSpin: {
        if (vaporizeHover) return -3.8;
        if (dragHovering) return 3.9;
        if (swallowActive) return 3.4;
        if (vaultOpen || hovered) return -2.15;
        if (pinned) return -1.35;
        return 0.0; // coast to a clean halt when idle (0 FPS / 0% idle GPU!)
    }

    function moteColorAt(idx) {
        if (moteColors && idx < moteColors.length && moteColors[idx])
            return moteColors[idx];
        return Qt.rgba(0, 0, 0, 0);
    }

    function triggerSwallow() {
        swallowPulse = 1.0;
        curSpin = Math.max(curSpin, 4.8);
    }

    function triggerEject() {
        ejectPulse = 1.0;
        curSpin = Math.min(curSpin, -2.6);
    }

    function triggerVaporize() {
        vaporizePulse = 1.0;
        curSpin = -4.2;
    }

    implicitWidth: 32
    implicitHeight: 32

    // Only animate while interacting or settling back to rest (0% idle CPU/GPU!)
    FrameAnimation {
        running: orb.needsTick
        onTriggered: {
            const dt = Math.min(0.05, Math.max(0.0, frameTime));
            const spinRate = (orb.dragHovering || orb.vaporizeHover) ? 7.2 : (orb.isInteracting ? 4.2 : 1.25);
            orb.curSpin += (orb.targetSpin - orb.curSpin) * Math.min(1.0, dt * spinRate);
            orb.orbPhase += dt * orb.curSpin;

            if (orb.orbPhase > 10000.0) orb.orbPhase -= 10000.0;
            if (orb.orbPhase < -10000.0) orb.orbPhase += 10000.0;

            const hTarget = (orb.dragHovering || orb.swallowActive || orb.vaporizeHover) ? 0.0 : ((orb.hovered || orb.vaultOpen || orb.pinned) ? 1.0 : 0.0);
            const dTarget = orb.dragHovering ? 1.0 : 0.0;
            const vTarget = orb.vaporizeHover ? 1.0 : 0.0;
            orb.curHover += (hTarget - orb.curHover) * Math.min(1.0, dt * 8.0);
            orb.curDrag  += (dTarget - orb.curDrag)  * Math.min(1.0, dt * 10.0);
            orb.curVaporize += (Math.max(vTarget, orb.vaporizePulse) - orb.curVaporize) * Math.min(1.0, dt * 11.0);

            const pxT = (orb.dragHovering || orb.vaporizeHover) ? orb.pullDirX : 0.0;
            const pyT = (orb.dragHovering || orb.vaporizeHover) ? orb.pullDirY : 0.0;
            orb.curPullX += (pxT - orb.curPullX) * Math.min(1.0, dt * 9.0);
            orb.curPullY += (pyT - orb.curPullY) * Math.min(1.0, dt * 9.0);

            // ~3s lush decay back to serene still pose (then FrameAnimation halts cleanly)
            if (orb.swallowPulse > 0.001)
                orb.swallowPulse = Math.max(0.0, orb.swallowPulse - dt * 0.34);
            if (orb.ejectPulse > 0.001)
                orb.ejectPulse = Math.max(0.0, orb.ejectPulse - dt * 0.36);
            if (orb.vaporizePulse > 0.001)
                orb.vaporizePulse = Math.max(0.0, orb.vaporizePulse - dt * 0.35);

            // Snap cleanly to zero once idle so FrameAnimation halts completely
            if (!orb.isInteracting) {
                if (orb.curHover <= 0.004) orb.curHover = 0.0;
                if (orb.curDrag <= 0.004) orb.curDrag = 0.0;
                if (orb.curVaporize <= 0.004) orb.curVaporize = 0.0;
                if (orb.swallowPulse <= 0.004) orb.swallowPulse = 0.0;
                if (orb.ejectPulse <= 0.004) orb.ejectPulse = 0.0;
                if (orb.vaporizePulse <= 0.004) orb.vaporizePulse = 0.0;
                if (Math.abs(orb.curPullX) <= 0.004) orb.curPullX = 0.0;
                if (Math.abs(orb.curPullY) <= 0.004) orb.curPullY = 0.0;
                if (Math.abs(orb.curSpin) <= 0.02) orb.curSpin = 0.0;
            }
        }
    }

    // Schwarzschild black hole shader (stays crisp inside the 32px left rail)
    // Cache as a static 32x32 texture when idle so unrelated rail repaints don't re-run the fragment shader
    ShaderEffect {
        id: bhShader
        anchors.centerIn: parent
        width: 32
        height: 32
        layer.enabled: !orb.needsTick
        scale: 1.0 + orb.curHover * 0.09 + orb.curDrag * 0.11 + orb.swallowPulse * 0.10 + orb.ejectPulse * 0.08 + orb.curVaporize * 0.14

        property real time: orb.orbPhase
        property real hoverAmt: orb.curHover
        property real dragAmt: orb.curDrag
        property real swallowAmt: orb.swallowPulse
        property real ejectAmt: orb.ejectPulse
        property real vaporizeAmt: orb.curVaporize
        property real itemCount: Math.min(6, orb.itemCount)
        property real spinDir: orb.curSpin
        property vector2d itemSize: Qt.vector2d(Math.max(1, width), Math.max(1, height))
        property vector2d pullDir: Qt.vector2d(orb.curPullX, orb.curPullY)
        property color accentColor: orb.accentColor
        property color warmColor: orb.warmColor
        property color coolColor: orb.coolColor
        property color bgColor: orb.bgColor
        property color dangerColor: orb.dangerColor
        property color mote0: orb.moteColorAt(0)
        property color mote1: orb.moteColorAt(1)
        property color mote2: orb.moteColorAt(2)
        property color mote3: orb.moteColorAt(3)
        property color mote4: orb.moteColorAt(4)
        property color mote5: orb.moteColorAt(5)

        fragmentShader: Qt.resolvedUrl("../../shaders/blackhole.frag.qsb")
    }

    // Subtle pin halo dot at top-right when pinned open (item counter moved above notifBtn)
    Rectangle {
        visible: orb.pinned && !orb.vaporizeHover
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 3
        anchors.rightMargin: 3
        width: 5
        height: 5
        radius: 2.5
        color: orb.coolColor
    }

    HoverHandler {
        id: orbHover
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor
        onClicked: (mouse) => {
            if (mouse.button === Qt.RightButton) {
                orb.rightClicked();
            } else {
                orb.clicked();
            }
        }
    }

    // Drag-and-drop singularity target (accepts external drops AND shelf drag-to-vaporize!)
    DropArea {
        anchors.fill: parent
        anchors.margins: -6
        onEntered: (drag) => {
            if (drag.hasUrls || drag.hasText || drag.hasHtml || (drag.source && drag.source.ehItemId)) {
                drag.acceptProposedAction();
                orb.dragEntered(drag, orb.x + drag.x - 6, orb.y + drag.y - 6);
            } else {
                drag.accepted = false;
            }
        }
        onPositionChanged: (drag) => {
            if (drag.hasUrls || drag.hasText || drag.hasHtml || (drag.source && drag.source.ehItemId)) {
                drag.acceptProposedAction();
                orb.dragMoved(drag, orb.x + drag.x - 6, orb.y + drag.y - 6);
            }
        }
        onExited: orb.dragExited()
        onDropped: (drop) => {
            if (drop.hasUrls || drop.hasText || drop.hasHtml || (drop.source && drop.source.ehItemId)) {
                drop.acceptProposedAction();
                orb.dropped(drop, orb.x + drop.x - 6, orb.y + drop.y - 6);
            }
        }
    }
}
