import QtQuick

Item {
    id: bridge

    // ── Public configuration ────────────────────────────────────────────────
    property bool open: false
    // 0 = top bar (oozes down), 1 = left edge (oozes right),
    // 2 = right edge (oozes left), 3 = bottom edge (oozes up)
    property int edge: 0
    property bool renderShader: true
    property real gap: 10
    property real targetWidth: 360
    property real targetHeight: 160
    property real targetCenter: 640
    property real anchorPos: targetCenter
    property real anchorHalfWidth: 52
    property real cardRadius: 24

    // Visual theme
    property color fillColor: "#8c10121a"
    property color borderColor: "#2ee6eaf2"
    property color accentColor: "#ffffff"

    // Spring tuning (viscous liquid mercury open, crisp snap close)
    property real openStiffness: 175
    property real openDamping: 14.2
    property real closeStiffness: 300
    property real closeDamping: 25
    property real morphStiffness: 280
    property real morphDamping: 22

    // Optional live shader URL override
    property url shaderSource: Qt.resolvedUrl("../../shaders/metaball.frag.qsb")

    // ── Simulated spring state ──────────────────────────────────────────────
    property real progress: 0.0
    property real vel: 0.0
    property real curCenter: targetCenter
    property real velCenter: 0.0
    property real curW: targetWidth
    property real velW: 0.0
    property real curH: targetHeight
    property real velH: 0.0
    property real curAnchor: anchorPos
    property real velAnchor: 0.0
    property real curRadius: cardRadius
    property real velRadius: 0.0

    property bool running: false
    readonly property bool isVisible: open || progress > 0.004 || Math.abs(vel) > 0.02

    readonly property bool horizontal: edge === 1 || edge === 2
    readonly property real pClamped: Math.max(0.0, Math.min(1.0, progress))
    readonly property real pOver: progress - pClamped

    function sstep(a, b, x) {
        const t = Math.max(0, Math.min(1, (x - a) / (b - a)));
        return t * t * (3 - 2 * t);
    }

    // ── 4-phase liquid mercury kinematics ───────────────────────────────────
    readonly property real expandT: sstep(0.12, 0.94, pClamped)
    readonly property real crossExpandT: sstep(0.16, 0.96, pClamped)
    readonly property real squash: Math.max(-0.18, Math.min(0.24, vel * 0.052))

    readonly property real seedCross: Math.min(horizontal ? curH : curW, 64)
    readonly property real seedMain: 22

    readonly property real drawW: {
        if (horizontal) {
            const base = seedMain + (curW - seedMain) * expandT;
            return Math.max(6, base * (1.0 + squash * 0.42 + pOver * 0.30));
        } else {
            const base = seedCross + (curW - seedCross) * crossExpandT;
            return Math.max(6, base * (1.0 - squash * 0.22 + pOver * 0.14));
        }
    }

    readonly property real drawH: {
        if (horizontal) {
            const base = seedCross + (curH - seedCross) * crossExpandT;
            return Math.max(6, base * (1.0 - squash * 0.22 + pOver * 0.14));
        } else {
            const base = seedMain + (curH - seedMain) * expandT;
            return Math.max(6, base * (1.0 + squash * 0.42 + pOver * 0.30));
        }
    }

    readonly property real stretchArc: Math.sin(Math.min(1.0, pClamped / 0.88) * Math.PI) * (pClamped < 0.88 ? 1.0 : 0.0)
    readonly property real nearEdge: {
        const emerge = sstep(0.0, 0.34, pClamped);
        const overshootPull = stretchArc * 20.0 + Math.max(0, pOver) * 26.0;
        const hiddenStart = -seedMain * 0.9;
        return hiddenStart + (gap - hiddenStart) * emerge + overshootPull;
    }

    readonly property real mainCenterFromEdge: nearEdge + (horizontal ? drawW : drawH) * 0.5
    readonly property real cardCX: {
        if (edge === 1) return mainCenterFromEdge;
        if (edge === 2) return width - mainCenterFromEdge;
        return curAnchor + (curCenter - curAnchor) * sstep(0.10, 0.72, pClamped);
    }
    readonly property real cardCY: {
        if (edge === 0) return mainCenterFromEdge;
        if (edge === 3) return height - mainCenterFromEdge;
        return curAnchor + (curCenter - curAnchor) * sstep(0.10, 0.72, pClamped);
    }

    readonly property real dynamicRadius: {
        const pillR = Math.min(drawW, drawH) * 0.5;
        return Math.min(pillR, pillR + (curRadius - pillR) * sstep(0.42, 0.95, pClamped));
    }

    // ── Meniscus anchor & stretched hourglass neck droplet ──────────────────
    readonly property real neckLife: {
        if (pClamped < 0.02 || pClamped > 0.78) return 0.0;
        return Math.sin(sstep(0.02, 0.78, pClamped) * Math.PI);
    }
    readonly property real anchorDepth: Math.max(0.0, neckLife * 14.0 + (pClamped < 0.85 ? Math.min(8, Math.abs(vel) * 1.35) : 0.0))
    readonly property real anchorHalfCur: anchorHalfWidth * (0.48 + 0.52 * neckLife) * (pClamped > 0.82 ? 0.0 : 1.0)

    readonly property real dynamicSmoothK: {
        if (pClamped > 0.80 && Math.abs(vel) < 0.08) return 0.0;
        const baseK = neckLife * 38.0;
        const speedK = Math.min(14.0, Math.abs(vel) * 2.8) * (1.0 - sstep(0.65, 0.85, pClamped));
        return baseK + speedK;
    }

    readonly property real dropSpanFromEdge: Math.max(0.0, nearEdge)
    readonly property real dropMainPos: Math.max(2.0, dropSpanFromEdge * 0.48)
    readonly property real dropCrossHalf: neckLife > 0.05 ? Math.max(3.0, (22.0 - Math.min(11.0, dropSpanFromEdge * 0.28)) * neckLife) : 0.0
    readonly property real dropMainHalf: neckLife > 0.05 ? Math.max(3.0, (dropSpanFromEdge * 0.58 + 5.0) * neckLife) : 0.0

    readonly property real dynamicSheen: Math.min(1.0, 0.20 + neckLife * 0.80 + Math.min(0.45, Math.abs(vel) * 0.22))

    // ── Content transform (ducks smoothly during emerge/close/resize morph) ─
    readonly property real sizeErr: Math.abs(targetWidth - curW) + Math.abs(targetHeight - curH)
    readonly property real centerErr: Math.abs(targetCenter - curCenter)
    readonly property real morphFade: 1.0 - sstep(28, 115, sizeErr + centerErr * 0.25)
    readonly property real contentOpacity: sstep(0.62, 0.94, pClamped) * morphFade
    readonly property real contentScale: 0.86 + 0.14 * Math.max(0, Math.min(1.03, sstep(0.38, 1.0, progress) + pOver * 0.18))
    readonly property real contentOffsetX: horizontal
        ? (edge === 2 ? -(nearEdge - gap) : (nearEdge - gap)) * 0.55
        : 0
    readonly property real contentOffsetY: horizontal
        ? 0
        : (edge === 3 ? -(nearEdge - gap) : (nearEdge - gap)) * 0.55

    onOpenChanged: {
        if (open && progress < 0.35) {
            curCenter = targetCenter;
            velCenter = 0;
            curAnchor = anchorPos;
            velAnchor = 0;
            curW = targetWidth;
            velW = 0;
            curH = targetHeight;
            velH = 0;
            curRadius = cardRadius;
            velRadius = 0;
            if (progress < 0.06) progress = 0.06;
            vel = Math.max(vel, 1.65);
        }
        running = true;
    }

    onTargetCenterChanged: {
        if (open && progress > 0.02) running = true;
        else { curCenter = targetCenter; velCenter = 0; }
    }
    onAnchorPosChanged: {
        if (open && progress > 0.02) running = true;
        else { curAnchor = anchorPos; velAnchor = 0; }
    }
    onTargetWidthChanged: {
        if (open && progress > 0.02) running = true;
        else { curW = targetWidth; velW = 0; }
    }
    onTargetHeightChanged: {
        if (open && progress > 0.02) running = true;
        else { curH = targetHeight; velH = 0; }
    }
    onCardRadiusChanged: {
        if (open && progress > 0.02) running = true;
        else { curRadius = cardRadius; velRadius = 0; }
    }

    FrameAnimation {
        running: bridge.running
        onTriggered: {
            const dt = Math.min(0.032, Math.max(0.001, frameTime));
            const targetP = bridge.open ? 1.0 : 0.0;
            const k = bridge.open ? bridge.openStiffness : bridge.closeStiffness;
            const d = bridge.open ? bridge.openDamping : bridge.closeDamping;

            const fP = (targetP - bridge.progress) * k - bridge.vel * d;
            bridge.vel += fP * dt;
            bridge.progress += bridge.vel * dt;
            if (!bridge.open && bridge.progress < 0) {
                bridge.progress = 0;
                bridge.vel = 0;
            }

            const mk = bridge.morphStiffness;
            const md = bridge.morphDamping;

            bridge.velCenter += ((bridge.targetCenter - bridge.curCenter) * mk - bridge.velCenter * md) * dt;
            bridge.curCenter += bridge.velCenter * dt;

            bridge.velAnchor += ((bridge.anchorPos - bridge.curAnchor) * mk - bridge.velAnchor * md) * dt;
            bridge.curAnchor += bridge.velAnchor * dt;

            bridge.velW += ((bridge.targetWidth - bridge.curW) * mk - bridge.velW * md) * dt;
            bridge.curW += bridge.velW * dt;

            bridge.velH += ((bridge.targetHeight - bridge.curH) * mk - bridge.velH * md) * dt;
            bridge.curH += bridge.velH * dt;

            bridge.velRadius += ((bridge.cardRadius - bridge.curRadius) * mk - bridge.velRadius * md) * dt;
            bridge.curRadius += bridge.velRadius * dt;

            const pDone = Math.abs(targetP - bridge.progress) < 0.002 && Math.abs(bridge.vel) < 0.008;
            const cDone = Math.abs(bridge.targetCenter - bridge.curCenter) < 0.25 && Math.abs(bridge.velCenter) < 0.5;
            const aDone = Math.abs(bridge.anchorPos - bridge.curAnchor) < 0.25 && Math.abs(bridge.velAnchor) < 0.5;
            const wDone = Math.abs(bridge.targetWidth - bridge.curW) < 0.25 && Math.abs(bridge.velW) < 0.5;
            const hDone = Math.abs(bridge.targetHeight - bridge.curH) < 0.25 && Math.abs(bridge.velH) < 0.5;
            const rDone = Math.abs(bridge.cardRadius - bridge.curRadius) < 0.25 && Math.abs(bridge.velRadius) < 0.5;
            if (pDone && cDone && aDone && wDone && hDone && rDone) {
                bridge.progress = targetP;
                bridge.vel = 0;
                bridge.curCenter = bridge.targetCenter;
                bridge.curAnchor = bridge.anchorPos;
                bridge.curW = bridge.targetWidth;
                bridge.curH = bridge.targetHeight;
                bridge.curRadius = bridge.cardRadius;
                bridge.running = false;
            }
        }
    }

    ShaderEffect {
        anchors.fill: parent
        visible: bridge.renderShader && bridge.isVisible

        property real smoothK: bridge.dynamicSmoothK
        property real cardRadius: bridge.dynamicRadius
        property real edgeDir: bridge.edge
        property real sheenStrength: bridge.dynamicSheen
        property vector2d itemSize: Qt.vector2d(Math.max(1, width), Math.max(1, height))
        property vector2d anchorSpan: Qt.vector2d(bridge.curAnchor, bridge.anchorHalfCur)
        property vector4d cardRect: Qt.vector4d(
            bridge.cardCX,
            bridge.cardCY,
            bridge.drawW * 0.5,
            bridge.drawH * 0.5
        )
        property vector4d dropRect: bridge.dropCrossHalf > 0.5 && bridge.dropMainHalf > 0.5
            ? Qt.vector4d(
                bridge.edge === 1 ? bridge.dropMainPos : (bridge.edge === 2 ? bridge.width - bridge.dropMainPos : bridge.curAnchor + (bridge.cardCX - bridge.curAnchor) * 0.35),
                bridge.edge === 0 ? bridge.dropMainPos : (bridge.edge === 3 ? bridge.height - bridge.dropMainPos : bridge.curAnchor + (bridge.cardCY - bridge.curAnchor) * 0.35),
                bridge.horizontal ? bridge.dropMainHalf : bridge.dropCrossHalf,
                bridge.horizontal ? bridge.dropCrossHalf : bridge.dropMainHalf
              )
            : Qt.vector4d(0, 0, 0, 0)
        property vector4d anchorExtra: Qt.vector4d(bridge.anchorDepth, bridge.neckLife, 0, 0)
        property color fillColor: bridge.fillColor
        property color borderColor: bridge.borderColor
        property color accentColor: bridge.accentColor

        fragmentShader: bridge.shaderSource
    }
}
