import QtQuick

Item {
    id: wave

    // Driven by quickbar's existing MPRIS + cavaProc state (or BPM synth for remote phone playback)
    property bool active: false
    property string cavaText: ""
    property bool remoteMode: false
    property real bpm: 0.0

    // Beat synth clock state (used when remoteMode is true)
    property real beatClock: 0.0
    property int lastBeatIdx: -1

    // Target audio levels parsed from cavaText (12 bars, 0..7)
    property real targetBass: 0.0
    property real targetMid: 0.0
    property real targetTreble: 0.0
    property real targetEnergy: 0.0

    // Beat detector state
    property real bassBaseline: 0.0
    property real curBeat: 0.0

    // Smoothed shared animation state
    property real clock: 0.0
    property real curIntensity: 0.0
    property real curBass: 0.0
    property real curMid: 0.0
    property real curTreble: 0.0
    property real curEnergy: 0.0

    readonly property bool isVisible: active || curIntensity > 0.004

    visible: false
    width: 0
    height: 0

    function parseCava(text) {
        const glyphs = "▁▂▃▄▅▆▇█";
        const s = String(text || "").trim();
        if (s === "") {
            targetBass = 0.0;
            targetMid = 0.0;
            targetTreble = 0.0;
            targetEnergy = 0.0;
            return;
        }
        const vals = [];
        for (let i = 0; i < s.length; i++) {
            const idx = glyphs.indexOf(s.charAt(i));
            if (idx >= 0)
                vals.push(idx / 7.0);
        }
        if (vals.length === 0) return;

        const avg = (from, to) => {
            const end = Math.min(vals.length, to);
            const start = Math.min(end, from);
            if (end <= start) return 0.0;
            let sum = 0.0;
            for (let i = start; i < end; i++) sum += vals[i];
            return sum / (end - start);
        };

        const n = vals.length;
        const bEnd = Math.max(1, Math.round(n * 0.25));
        const mEnd = Math.max(bEnd + 1, Math.round(n * 0.67));

        const nextBass = avg(0, bEnd);
        targetBass = nextBass;
        targetMid = avg(bEnd, mEnd);
        targetTreble = avg(mEnd, n);
        targetEnergy = avg(0, n);

        // Kick / beat transient detection: jump above slow bass baseline
        const delta = nextBass - bassBaseline;
        if (delta > 0.14 && nextBass > 0.28) {
            curBeat = Math.min(1.0, Math.max(curBeat, 0.45 + delta * 1.6));
        }
    }

    onCavaTextChanged: {
        if (!remoteMode)
            parseCava(cavaText);
    }
    onRemoteModeChanged: {
        beatClock = 0.0;
        lastBeatIdx = -1;
        if (!remoteMode && active)
            parseCava(cavaText);
    }
    onBpmChanged: {
        lastBeatIdx = -1;
    }
    onActiveChanged: {
        if (!active) {
            targetBass = 0.0;
            targetMid = 0.0;
            targetTreble = 0.0;
            targetEnergy = 0.0;
            bassBaseline = 0.0;
            beatClock = 0.0;
            lastBeatIdx = -1;
        } else if (!remoteMode) {
            parseCava(cavaText);
        }
    }

    // Only ticks while music is playing or fading out (0 FPS when idle)
    FrameAnimation {
        running: wave.isVisible
        onTriggered: {
            const dt = Math.min(0.05, Math.max(0.001, frameTime));

            // Remote phone playback: drive beat-locked synth oscillator from track BPM
            if (wave.active && wave.remoteMode) {
                const effBpm = (wave.bpm >= 40 && wave.bpm <= 240) ? wave.bpm : 115.0;
                const beatRate = effBpm / 60.0;
                wave.beatClock += dt * beatRate;

                const beatIdx = Math.floor(wave.beatClock);
                const beatPhase = wave.beatClock - beatIdx;
                // Gentle macro energy curve (verse/chorus swell)
                const macro = 0.72 + 0.28 * Math.sin(wave.beatClock * 0.12);

                if (beatIdx !== wave.lastBeatIdx) {
                    wave.lastBeatIdx = beatIdx;
                    const isDownbeat = (beatIdx % 4 === 0);
                    wave.curBeat = Math.min(1.0, (isDownbeat ? 1.0 : 0.78) * (0.8 + 0.2 * macro));
                }

                // Synthesize organic bass/mid/treble envelopes locked to the tempo
                const kickEnv = Math.exp(-beatPhase * 4.8);
                const offBeatEnv = Math.exp(-Math.pow((beatPhase - 0.5) / 0.22, 2.0));
                const hatEnv = 0.35 + 0.65 * Math.abs(Math.sin(wave.beatClock * Math.PI * 2.0));

                wave.targetBass = Math.min(1.0, (0.28 + kickEnv * 0.72) * macro);
                wave.targetMid = Math.min(1.0, (0.22 + offBeatEnv * 0.58 + kickEnv * 0.20) * macro);
                wave.targetTreble = Math.min(1.0, hatEnv * 0.62 * macro);
                wave.targetEnergy = Math.min(1.0, (0.38 + kickEnv * 0.36 + offBeatEnv * 0.18) * macro);
            }

            wave.clock += dt * (1.25 + wave.curEnergy * 1.4 + wave.curBeat * 1.8);

            const fadeRate = wave.active ? 7.0 : 4.0;
            const targetFade = wave.active ? 1.0 : 0.0;
            wave.curIntensity += (targetFade - wave.curIntensity) * Math.min(1.0, dt * fadeRate);
            if (!wave.active && wave.curIntensity < 0.003)
                wave.curIntensity = 0.0;

            const smooth = (cur, tgt, attack, release) => {
                const rate = tgt > cur ? attack : release;
                return cur + (tgt - cur) * Math.min(1.0, dt * rate);
            };
            // Snappy beat-locked envelopes
            wave.curBass = smooth(wave.curBass, wave.targetBass, 28.0, 10.0);
            wave.curMid = smooth(wave.curMid, wave.targetMid, 24.0, 11.0);
            wave.curTreble = smooth(wave.curTreble, wave.targetTreble, 30.0, 13.0);
            wave.curEnergy = smooth(wave.curEnergy, wave.targetEnergy, 22.0, 9.0);

            // Slow bass baseline + fast exponential beat-pulse decay
            wave.bassBaseline += (wave.targetBass - wave.bassBaseline) * Math.min(1.0, dt * 3.0);
            wave.curBeat *= Math.exp(-dt * 9.5);
            if (wave.curBeat < 0.005)
                wave.curBeat = 0.0;
        }
    }
}
