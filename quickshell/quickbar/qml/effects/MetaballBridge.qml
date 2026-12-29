import QtQuick

Item {
    id: bridge

    // ── Public configuration ────────────────────────────────────────────────
    property bool open: false
    // 0 = top bar (oozes down), 1 = left rail (oozes right),
    // 2 = right rail (oozes left), 3 = bottom rail (oozes up)
    property int edge: 0
    property bool attached: true
    property bool renderShader: true
    property real filletRadius: 24
    property real gap: 0
    property real targetWidth: 280
    property real targetHeight: 200
    // Center of popup along the edge (x for top/bottom, y for left/right)
    property real targetCenter: 180
    // Anchor point on the bar where the liquid oozes out from
    property real anchorPos: targetCenter
    property real anchorHalfWidth: 38
    property real cardRadius: 18

    // Visual theme
    property color fillColor: "#c410121a"
    property color borderColor: "#33e6eaf2"
    property color accentColor: "#ffffff"

    // Spring tuning (tactile liquid mercury open, crisp snap close)
    property real openStiffness: 165
    property real openDamping: 13.8
    property real closeStiffness: 290
    property real closeDamping: 24
    property real morphStiffness: 300
    property real morphDamping: 23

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

    property bool running: false
    readonly property bool isVisible: open || progress > 0.004 || Math.abs(vel) > 0.02

    readonly property bool horizontal: edge === 1 || edge === 2
    readonly property real pClamped: Math.max(0.0, Math.min(1.0, progress))
    readonly property real pOver: progress - pClamped // > 0 during overshoot wobble

    // Helper smoothstep in JS
    function sstep(a, b, x) {
        const t = Math.max(0, Math.min(1, (x - a) / (b - a)));
        return t * t * (3 - 2 * t);
    }

    // ── 4-phase liquid mercury kinematics ───────────────────────────────────
    // Phase 1 (0.0 -> 0.42): Compact droplet pulls cleanly OUT from the bar edge,
    // creating real open space so the smooth-min bridge stretches like liquid metal.
    // Phase 2 (0.42 -> 0.72): Neck thins & snaps off; capsule expands with wobble.
    // Phase 3 (0.72 -> 1.00): Damped settle into crisp detached card at `gap`.
    readonly property real expandT: sstep(0.14, 0.94, pClamped)
    readonly property real crossExpandT: sstep(0.18, 0.96, pClamped)
    readonly property real squash: Math.max(-0.18, Math.min(0.24, vel * 0.055))

    readonly property real seedCross: Math.min(horizontal ? curH : curW, 56)
    readonly property real seedMain: 24

    readonly property real drawW: {
        if (attached) {
            if (horizontal) {
                const depth = Math.max(0, curW * pClamped + Math.max(0, pOver) * 28);
                return Math.max(2, depth + dynamicRadius);
            } else {
                const w = curW * (0.94 + 0.06 * sstep(0.0, 0.7, pClamped));
                return Math.max(6, w);
            }
        }
        if (horizontal) {
            const base = seedMain + (curW - seedMain) * expandT;
            return Math.max(6, base * (1.0 + squash * 0.45 + pOver * 0.35));
        } else {
            const base = seedCross + (curW - seedCross) * crossExpandT;
            return Math.max(6, base * (1.0 - squash * 0.25 + pOver * 0.15));
        }
    }

    readonly property real drawH: {
        if (attached) {
            if (horizontal) {
                const h = curH * (0.94 + 0.06 * sstep(0.0, 0.7, pClamped));
                return Math.max(6, h);
            } else {
                const depth = Math.max(0, curH * pClamped + Math.max(0, pOver) * 28);
                return Math.max(2, depth + dynamicRadius);
            }
        }
        if (horizontal) {
            const base = seedCross + (curH - seedCross) * crossExpandT;
            return Math.max(6, base * (1.0 - squash * 0.25 + pOver * 0.15));
        } else {
            const base = seedMain + (curH - seedMain) * expandT;
            return Math.max(6, base * (1.0 + squash * 0.45 + pOver * 0.35));
        }
    }

    // Near edge pulls past `gap` mid-flight (up to +26px stretch!) then rebounds to `gap`
    readonly property real stretchArc: Math.sin(Math.min(1.0, pClamped / 0.88) * Math.PI) * (pClamped < 0.88 ? 1.0 : 0.0)
    readonly property real nearEdge: {
        if (attached) return -dynamicRadius;
        const emerge = sstep(0.0, 0.34, pClamped);
        const overshootPull = stretchArc * 22.0 + Math.max(0, pOver) * 28.0;
        const hiddenStart = -seedMain * 0.9;
        return hiddenStart + (gap - hiddenStart) * emerge + overshootPull;
    }

    readonly property real attachedDepth: attached ? Math.max(0, (horizontal ? curW : curH) * pClamped) : 0
    readonly property real curFillet: attached ? Math.min(filletRadius, Math.max(0, attachedDepth * 0.5)) * sstep(0.0, 0.45, pClamped) : 0

    readonly property real mainCenterFromEdge: nearEdge + (horizontal ? drawW : drawH) * 0.5
    readonly property real cardCX: {
        if (edge === 1) return mainCenterFromEdge;
        if (edge === 2) return width - mainCenterFromEdge;
        // Pull horizontally from anchorPos while small, glide to curCenter as it swells
        return attached ? curCenter : (curAnchor + (curCenter - curAnchor) * sstep(0.10, 0.72, pClamped));
    }
    readonly property real cardCY: {
        if (edge === 0) return mainCenterFromEdge;
        if (edge === 3) return height - mainCenterFromEdge;
        return attached ? curCenter : (curAnchor + (curCenter - curAnchor) * sstep(0.10, 0.72, pClamped));
    }

    // Corner radius morphs from full mercury pill -> crisp cardRadius
    readonly property real dynamicRadius: {
        if (attached) return Math.min(cardRadius, (horizontal ? curH : curW) * 0.5);
        const pillR = Math.min(drawW, drawH) * 0.5;
        return pillR + (cardRadius - pillR) * sstep(0.45, 0.95, pClamped);
    }

    // ── Meniscus anchor & stretched hourglass neck droplet ──────────────────
    // Neck exists clearly while p is in (0.04 .. 0.72) and vanishes cleanly at rest
    readonly property real neckLife: {
        if (pClamped < 0.02 || pClamped > 0.78) return 0.0;
        return Math.sin(sstep(0.02, 0.78, pClamped) * Math.PI);
    }
    readonly property real anchorDepth: Math.max(0.0, neckLife * 14.0 + (pClamped < 0.85 ? Math.min(8, Math.abs(vel) * 1.4) : 0.0))
    readonly property real anchorHalfCur: anchorHalfWidth * (0.45 + 0.55 * neckLife) * (pClamped > 0.82 ? 0.0 : 1.0)

    // Smooth-min blend radius: dramatic liquid neck mid-motion, 0 when detached & settled
    readonly property real dynamicSmoothK: {
        if (pClamped > 0.80 && Math.abs(vel) < 0.08) return 0.0;
        const baseK = neckLife * 38.0;
        const speedK = Math.min(14.0, Math.abs(vel) * 3.0) * (1.0 - sstep(0.65, 0.85, pClamped));
        return baseK + speedK;
    }

    // Droplet sits precisely inside the open gap between the bar edge and the capsule
    readonly property real dropSpanFromEdge: Math.max(0.0, nearEdge)
    readonly property real dropMainPos: Math.max(2.0, dropSpanFromEdge * 0.48)
    readonly property real dropCrossHalf: neckLife > 0.05 ? Math.max(3.0, (18.0 - Math.min(10.0, dropSpanFromEdge * 0.28)) * neckLife) : 0.0
    readonly property real dropMainHalf: neckLife > 0.05 ? Math.max(3.0, (dropSpanFromEdge * 0.58 + 5.0) * neckLife) : 0.0

    // Specular mercury sheen peaks dramatically during ooze & pinch-off
    readonly property real dynamicSheen: Math.min(1.0, 0.22 + neckLife * 0.78 + Math.min(0.45, Math.abs(vel) * 0.22))

    // ── Content transform (rides cleanly inside settled/expanding card) ─────
    readonly property real sizeErr: Math.abs(targetWidth - curW) + Math.abs(targetHeight - curH)
    readonly property real centerErr: Math.abs(targetCenter - curCenter)
    readonly property real morphFade: 1.0 - sstep(24, 95, sizeErr + centerErr * 0.25)
    readonly property real contentOpacity: attached
        ? (sstep(0.28, 0.78, pClamped) * morphFade)
        : (sstep(0.46, 0.86, pClamped) * morphFade)
    readonly property real contentScale: attached
        ? 1.0
        : (0.88 + 0.12 * Math.max(0, Math.min(1.04, sstep(0.32, 1.0, progress) + pOver * 0.2)))
    readonly property real contentX: horizontal
        ? (edge === 2 ? width - (attached ? 0 : gap) - targetWidth : (attached ? 0 : gap))
        : (curCenter - targetWidth * 0.5)
    readonly property real contentY: horizontal
        ? (curCenter - targetHeight * 0.5)
        : (edge === 3 ? height - (attached ? 0 : gap) - targetHeight : (attached ? 0 : gap))
    readonly property real contentOffsetX: {
        if (attached) {
            if (!horizontal) return 0;
            const slide = (1.0 - pClamped) * -Math.min(28, curW * 0.18);
            return edge === 2 ? -slide : slide;
        }
        return horizontal
            ? (edge === 2 ? -(nearEdge - gap) : (nearEdge - gap)) * 0.6
            : 0;
    }
    readonly property real contentOffsetY: {
        if (attached) {
            if (horizontal) return 0;
            const slide = (1.0 - pClamped) * -Math.min(28, curH * 0.18);
            return edge === 3 ? -slide : slide;
        }
        return horizontal
            ? 0
            : (edge === 3 ? -(nearEdge - gap) : (nearEdge - gap)) * 0.6;
    }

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
            // Immediate first-frame bud so the mercury starts oozing with zero dead delay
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

    FrameAnimation {
        running: bridge.running
        onTriggered: {
            const dt = Math.min(0.032, Math.max(0.001, frameTime));
            const targetP = bridge.open ? 1.0 : 0.0;
            const k = bridge.open ? bridge.openStiffness : bridge.closeStiffness;
            const d = bridge.open ? bridge.openDamping : bridge.closeDamping;

            // Main emerge/retract damped spring
            const fP = (targetP - bridge.progress) * k - bridge.vel * d;
            bridge.vel += fP * dt;
            bridge.progress += bridge.vel * dt;
            if (!bridge.open && bridge.progress < 0) {
                bridge.progress = 0;
                bridge.vel = 0;
            }

            // Secondary morph springs (slide + resize when switching open popups)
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

            const pDone = Math.abs(targetP - bridge.progress) < 0.002 && Math.abs(bridge.vel) < 0.008;
            const cDone = Math.abs(bridge.targetCenter - bridge.curCenter) < 0.25 && Math.abs(bridge.velCenter) < 0.5;
            const aDone = Math.abs(bridge.anchorPos - bridge.curAnchor) < 0.25 && Math.abs(bridge.velAnchor) < 0.5;
            const wDone = Math.abs(bridge.targetWidth - bridge.curW) < 0.25 && Math.abs(bridge.velW) < 0.5;
            const hDone = Math.abs(bridge.targetHeight - bridge.curH) < 0.25 && Math.abs(bridge.velH) < 0.5;
            if (pDone && cDone && aDone && wDone && hDone) {
                bridge.progress = targetP;
                bridge.vel = 0;
                bridge.curCenter = bridge.targetCenter;
                bridge.curAnchor = bridge.anchorPos;
                bridge.curW = bridge.targetWidth;
                bridge.curH = bridge.targetHeight;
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
        property vector4d anchorExtra: bridge.attached
            ? Qt.vector4d(0, 0, 1, bridge.curFillet)
            : Qt.vector4d(bridge.anchorDepth, bridge.neckLife, 0, 0)
        property color fillColor: bridge.fillColor
        property color borderColor: bridge.borderColor
        property color accentColor: bridge.accentColor

        fragmentShader: Qt.resolvedUrl("../../shaders/metaball.frag.qsb")
    }
}
