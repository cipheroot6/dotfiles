import QtQuick

Item {
    id: plasma

    // ── Public configuration (matches quickbar frame geometry) ──────────────
    property real topThickness: 32
    property real bottomThickness: 10
    property real sideThickness: 32
    property real cornerRadius: 16.5

    // Default ignition origin (bottom-left notif bell)
    property real originX: 16
    property real originY: Math.max(0, height - 28)

    // Theme-bound color palettes
    property color normalColorA: "#ffffff" // pure frosted accent
    property color normalColorB: "#e6eaf2" // silver-white text
    property color normalColorC: "#7c849f" // cool slate wave contrast

    property color criticalColorA: "#f38ba8" // theme danger rose
    property color criticalColorB: "#f9e2af" // theme warn amber
    property color criticalColorC: "#ffffff" // bright frosted core

    property color successColorA: "#a6e3a1" // theme success mint
    property color successColorB: "#e6eaf2" // silver-white text
    property color successColorC: "#ffffff" // bright frosted core

    property color infoColorA: "#89dceb" // theme info sky
    property color infoColorB: "#e6eaf2" // silver-white text
    property color infoColorC: "#ffffff" // bright frosted core

    // Timing (seconds) — slow, silky ripple
    property real normalDuration: 3.4
    property real criticalDuration: 4.0
    property real surgeDuration: 2.6
    property real cooldownDuration: 1.2

    // ── Live animation state ────────────────────────────────────────────────
    property bool active: false
    property real elapsed: 0.0
    property real clock: 0.0
    property real totalDuration: normalDuration
    property real targetUrgency: 0.0
    property real urgencyBlend: 0.0
    property string activeTone: "normal"
    property color targetColorA: normalColorA
    property color targetColorB: normalColorB
    property color targetColorC: normalColorC
    property color curColorA: normalColorA
    property color curColorB: normalColorB
    property color curColorC: normalColorC
    property real curOriginX: originX
    property real curOriginY: originY
    property real waveProgress: 0.0
    property real baseIntensity: 0.0
    property real currentIntensity: 0.0
    property real currentWaveFront: 0.0
    property real currentWaveFade: 0.0
    property real curMode: 0.0

    readonly property bool isVisible: active || currentIntensity > 0.002

    function sstep(a, b, x) {
        const t = Math.max(0.0, Math.min(1.0, (x - a) / Math.max(0.0001, b - a)));
        return t * t * (3.0 - 2.0 * t);
    }

    function easeOutCubic(t) {
        const u = 1.0 - Math.max(0.0, Math.min(1.0, t));
        return 1.0 - u * u * u;
    }

    function lerpColor(a, b, t) {
        const k = Math.max(0.0, Math.min(1.0, t));
        return Qt.rgba(
            a.r + (b.r - a.r) * k,
            a.g + (b.g - a.g) * k,
            a.b + (b.b - a.b) * k,
            1.0
        );
    }

    function paletteForTone(tone) {
        if (tone === "critical") return { a: criticalColorA, b: criticalColorB, c: criticalColorC, urg: 1.0, baseDur: criticalDuration };
        if (tone === "success")  return { a: successColorA,  b: successColorB,  c: successColorC,  urg: 0.0, baseDur: normalDuration };
        if (tone === "info")     return { a: infoColorA,     b: infoColorB,     c: infoColorC,     urg: 0.0, baseDur: normalDuration };
        return                          { a: normalColorA,   b: normalColorB,   c: normalColorC,   urg: 0.0, baseDur: normalDuration };
    }

    function triggerEvent(tone, ox, oy, durationScale, mode) {
        const cleanTone = (tone === "critical" || tone === "success" || tone === "info") ? tone : "normal";
        const pal = paletteForTone(cleanTone);
        const scale = (typeof durationScale === "number" && durationScale > 0.25) ? durationScale : 1.0;
        const nextMode = (typeof mode === "number" && mode > 0.5) ? 1.0 : 0.0;
        curMode = nextMode;

        const nextOx = (typeof ox === "number" && isFinite(ox)) ? Math.max(0, Math.min(width > 0 ? width : 9999, ox)) : originX;
        const nextOy = (typeof oy === "number" && isFinite(oy)) ? Math.max(0, Math.min(height > 0 ? height : 9999, oy)) : originY;

        curOriginX = nextOx;
        curOriginY = nextOy;

        if (active) {
            // Re-ignite smoothly mid-glow without dipping or downgrading an active critical alert
            baseIntensity = Math.max(currentIntensity, 0.35);
            elapsed = 0.0;
            waveProgress = 0.0;
            if (cleanTone === "critical" || activeTone !== "critical") {
                activeTone = cleanTone;
                targetUrgency = pal.urg;
                targetColorA = pal.a;
                targetColorB = pal.b;
                targetColorC = pal.c;
                totalDuration = Math.max(1.4, pal.baseDur * scale);
            }
        } else {
            baseIntensity = 0.0;
            elapsed = 0.0;
            waveProgress = 0.0;
            activeTone = cleanTone;
            targetUrgency = pal.urg;
            urgencyBlend = pal.urg;
            targetColorA = pal.a;
            targetColorB = pal.b;
            targetColorC = pal.c;
            curColorA = pal.a;
            curColorB = pal.b;
            curColorC = pal.c;
            totalDuration = Math.max(1.4, pal.baseDur * scale);
            active = true;
        }

        currentIntensity = Math.max(currentIntensity, 0.25);
        currentWaveFront = 0.04;
        currentWaveFade = 1.0;
    }

    function trigger(urgencyLevel) {
        const isCritical = Number(urgencyLevel) >= 2;
        triggerEvent(isCritical ? "critical" : "normal", originX, originY, 1.0);
    }

    function clear() {
        active = false;
        elapsed = 0.0;
        baseIntensity = 0.0;
        currentIntensity = 0.0;
        currentWaveFront = 0.0;
        currentWaveFade = 0.0;
        activeTone = "normal";
        curMode = 0.0;
    }

    FrameAnimation {
        running: plasma.active
        onTriggered: {
            const dt = Math.min(0.04, Math.max(0.001, frameTime));
            plasma.elapsed += dt;
            plasma.clock += dt;
            plasma.waveProgress += dt;

            // Smooth palette transitions when switching event tones mid-glow
            const blendK = Math.min(1.0, dt * 6.5);
            plasma.urgencyBlend += (plasma.targetUrgency - plasma.urgencyBlend) * blendK;
            plasma.curColorA = plasma.lerpColor(plasma.curColorA, plasma.targetColorA, blendK);
            plasma.curColorB = plasma.lerpColor(plasma.curColorB, plasma.targetColorB, blendK);
            plasma.curColorC = plasma.lerpColor(plasma.curColorC, plasma.targetColorC, blendK);

            const t = plasma.elapsed;
            const dur = Math.max(1.4, plasma.totalDuration);
            const coolStart = Math.min(dur - 0.35, Math.max(0.65, dur - plasma.cooldownDuration * Math.min(1.0, dur / 2.8)));

            // Surge wave propagates outward from the event's origin icon
            const surgeT = Math.min(1.0, plasma.waveProgress / Math.max(0.25, plasma.surgeDuration));
            plasma.currentWaveFront = plasma.easeOutCubic(surgeT) * 1.24;
            plasma.currentWaveFade = 1.0 - plasma.sstep(0.60, 1.0, surgeT);

            // Smooth rise -> calm breathing -> soft fade
            let env = 0.72;
            if (t < 0.36) {
                const rise = plasma.easeOutCubic(t / 0.36);
                env = Math.max(plasma.baseIntensity * (1.0 - rise), rise * 0.86);
            } else if (t < 0.65) {
                const settle = plasma.sstep(0.36, 0.65, t);
                env = 0.86 - 0.14 * settle;
            } else if (t < coolStart) {
                const pulseFreq = plasma.targetUrgency > 0.5 ? 3.8 : 2.4;
                const pulseAmp = plasma.targetUrgency > 0.5 ? 0.10 : 0.07;
                env = 0.72 + pulseAmp * Math.sin((t - 0.65) * pulseFreq);
            } else {
                const coolT = Math.min(1.0, (t - coolStart) / Math.max(0.25, dur - coolStart));
                const fade = 1.0 - plasma.sstep(0.0, 1.0, coolT);
                env = fade * (0.72 + 0.05 * Math.sin((t - 0.65) * 2.4));
            }

            plasma.currentIntensity = Math.max(0.0, env);

            if (t >= dur) {
                plasma.clear();
            }
        }
    }

    ShaderEffect {
        anchors.fill: parent
        visible: plasma.isVisible

        readonly property real innerLeft: plasma.sideThickness
        readonly property real innerRight: Math.max(innerLeft + 2, width - plasma.sideThickness)
        readonly property real innerTop: plasma.topThickness
        readonly property real innerBottom: Math.max(innerTop + 2, height - plasma.bottomThickness)

        property real time: plasma.clock
        property real intensity: plasma.currentIntensity
        property real waveFront: plasma.currentWaveFront
        property real waveFade: plasma.currentWaveFade
        property real urgency: plasma.urgencyBlend
        property real mode: plasma.curMode
        property vector2d itemSize: Qt.vector2d(Math.max(1, width), Math.max(1, height))
        property vector2d originPx: Qt.vector2d(plasma.curOriginX, plasma.curOriginY)
        property vector4d innerFrame: Qt.vector4d(
            (innerLeft + innerRight) * 0.5,
            (innerTop + innerBottom) * 0.5,
            (innerRight - innerLeft) * 0.5,
            (innerBottom - innerTop) * 0.5
        )
        property vector4d frameParams: Qt.vector4d(
            plasma.cornerRadius,
            plasma.topThickness,
            plasma.bottomThickness,
            plasma.sideThickness
        )
        property color colorA: plasma.curColorA
        property color colorB: plasma.curColorB
        property color colorC: plasma.curColorC

        fragmentShader: Qt.resolvedUrl("../../shaders/liquid_plasma.frag.qsb")
    }
}
