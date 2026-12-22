#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float time;         // integrated orbital phase (smoothly reverses on hover!)
    float hoverAmt;     // 0..1 hover / shelf-open flare
    float dragAmt;      // 0..1 drag-over gravitational pull intensification
    float swallowAmt;   // 0..1 inward accretion flash pulse on drop
    float ejectAmt;     // 0..1 outward Hawking burst when spin reverses to eject
    float vaporizeAmt;  // 0..1 crimson/white vaporize flare when dragging shelf card back to orb
    float itemCount;    // 0..6 stashed items -> orbiting color-sampled motes
    float spinDir;      // signed spin speed (-2.6..+5.5) for frame-dragging & Doppler flip
    vec2 itemSize;      // ShaderEffect pixel dimensions
    vec2 pullDir;       // tidal warp vector pointing toward dragged cursor (-1..1)
    vec4 accentColor;   // primary photon-ring tint (Qt premultiplied RGBA)
    vec4 warmColor;     // approaching-side Doppler beam (amber/gold)
    vec4 coolColor;     // receding / reverse-spin Hawking tint (cyan/ice)
    vec4 bgColor;       // bar tint for subtle seamless lensing backdrop
    vec4 dangerColor;   // vaporize warning tint
    vec4 mote0;         // sampled colors of up to 6 stashed items
    vec4 mote1;
    vec4 mote2;
    vec4 mote3;
    vec4 mote4;
    vec4 mote5;
};

vec3 straightRgb(vec4 c) {
    return c.a > 0.001 ? clamp(c.rgb / c.a, 0.0, 1.0) : vec3(0.0);
}

vec3 getMoteColor(int i, vec3 fallback) {
    if (i == 0) return mote0.a > 0.01 ? straightRgb(mote0) : fallback;
    if (i == 1) return mote1.a > 0.01 ? straightRgb(mote1) : fallback;
    if (i == 2) return mote2.a > 0.01 ? straightRgb(mote2) : fallback;
    if (i == 3) return mote3.a > 0.01 ? straightRgb(mote3) : fallback;
    if (i == 4) return mote4.a > 0.01 ? straightRgb(mote4) : fallback;
    return mote5.a > 0.01 ? straightRgb(mote5) : fallback;
}

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 3; i++) {
        v += a * noise(p);
        p = rot * p * 2.04;
        a *= 0.5;
    }
    return v;
}

mat2 rot2(float a) {
    float s = sin(a), c = cos(a);
    return mat2(c, -s, s, c);
}

void main() {
    vec2 uv = qt_TexCoord0 * 2.0 - 1.0;
    float aspect = itemSize.x / max(itemSize.y, 1.0);
    uv.x *= aspect;

    // Slight zoom to leave room for the outer lensing aura inside the rail
    vec2 p = uv * 1.02;

    // ── Tidal "Gravity Well" Wobble Toward Cursor (#5) ───────────────────────
    float pullLen = length(pullDir);
    vec2 pd = pullLen > 0.001 ? pullDir / pullLen : vec2(0.0);
    float pullStrength = clamp(pullLen, 0.0, 1.0) * clamp(dragAmt + vaporizeAmt * 0.6, 0.0, 1.0);
    if (pullStrength > 0.001) {
        float rawR = length(p);
        float along = dot(p, pd);
        // Subtly bulge the gravity well along the cursor direction
        p -= pd * along * (0.16 * pullStrength * smoothstep(0.16, 0.88, rawR));
        p -= pd * (0.045 * pullStrength);
    }

    float r = length(p);
    if (r > 1.14) {
        fragColor = vec4(0.0);
        return;
    }

    vec2 dir = r > 0.0001 ? p / r : vec2(1.0, 0.0);
    float ang = atan(p.y, p.x);

    // Colors from theme
    vec3 cAccent = straightRgb(accentColor);
    vec3 cWarm   = straightRgb(warmColor);
    vec3 cCool   = straightRgb(coolColor);
    vec3 cBg     = straightRgb(bgColor);
    vec3 cDanger = straightRgb(dangerColor);

    // Blend subtle average palette of swallowed items into the outer accretion aura (#3)
    int nItems = int(clamp(floor(itemCount + 0.5), 0.0, 6.0));
    vec3 avgMote = cWarm;
    if (nItems > 0) {
        vec3 sumCol = vec3(0.0);
        for (int i = 0; i < 6; i++) {
            if (i >= nItems) break;
            sumCol += getMoteColor(i, cWarm);
        }
        avgMote = sumCol / float(nItems);
    }

    float vap = clamp(vaporizeAmt, 0.0, 1.0);
    float revBlend = smoothstep(0.3, -0.6, spinDir); // 0 = forward accretion, 1 = reversed Hawking spin

    vec3 hotCore = mix(vec3(1.0, 0.97, 0.92), vec3(0.88, 0.98, 1.0), clamp(ejectAmt * 0.8 + max(0.0, -spinDir) * 0.25, 0.0, 1.0));
    hotCore = mix(hotCore, vec3(1.0, 0.90, 0.92), vap * 0.7);

    vec3 diskBaseNear = mix(cWarm, avgMote, nItems > 0 ? 0.36 : 0.0);
    vec3 diskTintNear = mix(diskBaseNear, cCool, revBlend * 0.82);
    diskTintNear = mix(diskTintNear, cDanger, vap * 0.88);

    vec3 diskTintFar  = mix(mix(cAccent, cCool, 0.55), mix(cWarm, cAccent, 0.4), revBlend * 0.65);
    diskTintFar = mix(diskTintFar, mix(cDanger, cWarm, 0.3), vap * 0.78);

    // Event horizon Schwarzschild radius (breathes with drag, eject & vaporize)
    float activeEnergy = clamp(hoverAmt * 0.55 + dragAmt * 1.0 + swallowAmt * 0.85 + ejectAmt * 0.7 + vap * 1.1, 0.0, 1.5);
    float rs = 0.22 + 0.022 * sin(time * 0.9) * dragAmt + 0.024 * swallowAmt - 0.012 * ejectAmt + 0.03 * vap;

    // ── 1. Gravitational lensing + Kerr frame-dragging field ─────────────────
    float safeR = max(r, 0.06);
    float bend = (rs * rs * (2.15 + 0.95 * dragAmt + 0.45 * hoverAmt + 0.7 * vap)) / (safeR * safeR + 0.035);
    float swirlAmt = clamp(spinDir, -3.5, 4.5) * 0.085 / (safeR + 0.16);
    vec2 lensedUv = rot2(swirlAmt) * (dir * max(0.0, r - bend * 0.16));

    float gridRad = length(lensedUv * 6.0);
    float ringLines = pow(abs(sin(gridRad * 3.14159)), 18.0);
    float spokeLines = pow(abs(sin(atan(lensedUv.y, lensedUv.x) * 6.0 + swirlAmt * 2.0)), 22.0);
    float lensFieldMask = smoothstep(rs * 0.95, rs * 1.55, r) * smoothstep(1.06, 0.42, r);
    float lensStrength = (0.10 + 0.22 * hoverAmt + 0.36 * dragAmt + 0.20 * ejectAmt + 0.32 * vap) * lensFieldMask;
    float grid = (ringLines * 0.7 + spokeLines * 0.55) * lensStrength;

    float dustAngle = ang - time * 0.35 - swirlAmt * 1.6;
    vec2 dustCoord = vec2(dustAngle * 3.8, log(safeR + 0.08) * 5.2);
    float arcNoise = fbm(dustCoord * vec2(0.85, 1.8));
    float arcBand = exp(-pow((r - rs * 1.62) / (0.28 + 0.08 * dragAmt), 2.0));
    float einsteinArcs = pow(max(0.0, arcNoise - 0.36), 2.0) * arcBand * (0.45 + 0.95 * activeEnergy);

    // ── 2. Tilted Gargantua Accretion Disk (turns subtly toward cursor!) ─────
    float tiltAngle = -0.32 + 0.22 * pullStrength * pd.y + 0.10 * dragAmt * sin(time * 0.5);
    vec2 pt = rot2(tiltAngle) * p;

    float diskTiltY = 3.25 - 0.65 * dragAmt - 0.35 * vap;
    vec2 dp = vec2(pt.x, pt.y * diskTiltY);
    float dr = length(dp);
    float da = atan(dp.y, dp.x);

    float kepler = 1.65 / (dr + 0.22);
    float spiralCoord = da * 2.0 - time * (1.2 + kepler * 0.45) + dr * (7.5 + 3.0 * dragAmt) * sign(spinDir == 0.0 ? 1.0 : spinDir);
    float diskFil = fbm(vec2(cos(spiralCoord) * 1.8 + dr * 3.2, sin(spiralCoord) * 1.8 - time * 0.22));
    float diskStreak = 0.55 + 0.45 * sin(spiralCoord * 2.0 + diskFil * 4.2);

    float diskInner = rs * 1.08;
    float diskOuter = 0.92 + 0.10 * dragAmt + 0.06 * hoverAmt + 0.06 * vap;
    float diskRadial = smoothstep(diskInner * 0.88, diskInner * 1.25, dr) * smoothstep(diskOuter, diskInner * 1.35, dr);
    float diskMask = diskRadial * exp(-pow((dr - rs * 1.75) / 0.36, 2.0) * 0.45);

    // Relativistic Doppler beaming + directional tidal brightening toward cursor
    float dopplerAxis = pt.x / max(dr, 0.08);
    float spinSign = spinDir >= 0.0 ? 1.0 : -1.0;
    float cursorBias = pullStrength > 0.01 ? max(0.0, dot(dir, pd)) * 0.32 * pullStrength : 0.0;
    float doppler = clamp(0.62 + 0.58 * dopplerAxis * spinSign + cursorBias, 0.20, 1.45);

    float diskEnergy = diskMask * (0.58 + 0.95 * diskFil * diskStreak) * doppler * (1.0 + 0.55 * hoverAmt + 0.90 * dragAmt + 0.85 * swallowAmt + 0.55 * ejectAmt + 0.95 * vap);
    vec3 diskColor = mix(diskTintFar, diskTintNear, clamp(0.5 + 0.5 * dopplerAxis * spinSign, 0.0, 1.0));
    diskColor = mix(diskColor, hotCore, smoothstep(0.65, 1.35, diskEnergy) * 0.55);

    // Far-side bent arch behind shadow
    float haloR = rs * 1.18 + 0.03 * dragAmt;
    float haloBand = exp(-pow((r - haloR) / (0.145 + 0.04 * dragAmt + 0.03 * hoverAmt + 0.03 * vap), 2.0));
    float haloArc = fbm(vec2(ang * 3.0 - time * 0.9, r * 12.0));
    float verticalEmphasis = 0.42 + 0.58 * abs(pt.y) / max(r, 0.08);
    float lensedArch = haloBand * verticalEmphasis * (0.55 + 0.65 * haloArc) * (0.58 + 0.45 * hoverAmt + 0.72 * dragAmt + 0.65 * swallowAmt + 0.65 * ejectAmt + 0.8 * vap);
    vec3 archColor = mix(diskTintNear, hotCore, 0.35 + 0.35 * ejectAmt);

    // ── 3. Crisp Photon Ring + Shadow Occlusion ──────────────────────────────
    float frontDisk = step(0.0, pt.y) * diskRadial;
    float shadow = 1.0 - smoothstep(rs * 0.86, rs * 1.03, r);
    float occludeBack = shadow * (1.0 - clamp(frontDisk * 0.72, 0.0, 0.72));

    float photonRingR = rs * 1.03;
    float photonRing = exp(-pow((r - photonRingR) / (0.042 + 0.015 * dragAmt + 0.015 * swallowAmt + 0.02 * vap), 2.0));
    float photonShimmer = 0.85 + 0.25 * sin(ang * 3.0 - time * 3.0);
    vec3 photonCol = mix(mix(diskTintNear, cAccent, 0.45), hotCore, 0.68) * photonRing * photonShimmer * (1.15 + 0.55 * hoverAmt + 0.85 * dragAmt + 1.45 * swallowAmt + 1.25 * ejectAmt + 1.4 * vap);

    // Swallow / Eject / Vaporize radial shockwave ripple
    float waveAmt = 0.0;
    vec3 waveCol = vec3(0.0);
    if (swallowAmt > 0.01) {
        float swR = mix(0.95, rs * 0.95, 1.0 - swallowAmt);
        float ring = exp(-pow((r - swR) / 0.075, 2.0)) * swallowAmt;
        waveAmt += ring * 1.1;
        waveCol += mix(avgMote, hotCore, 0.62) * ring * 1.25;
    }
    if (ejectAmt > 0.01) {
        float ejR = mix(rs * 1.02, 0.98, 1.0 - ejectAmt);
        float ring = exp(-pow((r - ejR) / 0.085, 2.0)) * ejectAmt;
        waveAmt += ring * 1.2;
        waveCol += mix(cCool, hotCore, 0.72) * ring * 1.3;
    }
    if (vap > 0.01) {
        float vr = mix(rs * 1.0, 0.96, 1.0 - vap);
        float ring = exp(-pow((r - vr) / 0.08, 2.0)) * vap;
        waveAmt += ring * 1.15;
        waveCol += mix(cDanger, hotCore, 0.5) * ring * 1.35;
    }

    // ── 4. Color-Sampled Orbiting Stashed-Item Motes (#3) ────────────────────
    float moteGlow = 0.0;
    vec3 moteCol = vec3(0.0);
    for (int i = 0; i < 6; i++) {
        if (i >= nItems) break;
        float fi = float(i);
        float mAng = fi * (6.283185 / max(1.0, float(nItems))) + time * (0.95 + 0.08 * fi);
        float mRad = rs * 1.72 + mod(fi, 2.0) * 0.14;
        vec2 mp = vec2(cos(mAng) * mRad, sin(mAng) * (mRad / diskTiltY));
        float d = length(pt - mp);
        float g = exp(-d * d * 185.0) * (0.9 + 0.35 * sin(time * 2.5 + fi * 1.9));
        vec3 mc = getMoteColor(i, mod(fi, 2.0) < 0.5 ? cCool : cWarm);
        moteGlow += g;
        moteCol += mix(mc, hotCore, 0.25) * g * 1.15;
    }

    // ── 5. Compose final color + alpha ───────────────────────────────────────
    vec3 col = vec3(0.0);
    float haloFade = smoothstep(1.06, 0.0, r);
    col += mix(cBg * 0.3, diskTintFar * 0.24, einsteinArcs) * haloFade;
    col += mix(mix(cAccent, cCool, revBlend * 0.5), cDanger, vap * 0.7) * (grid * 0.85 + einsteinArcs * 0.9);

    col += archColor * lensedArch * (1.0 - shadow * 0.92);
    col += diskColor * diskEnergy * (1.0 - occludeBack);

    float eventCore = smoothstep(rs * 0.96, rs * 0.72, r);
    col = mix(col, vec3(0.01, 0.012, 0.02), eventCore * (1.0 - clamp(frontDisk * 0.42, 0.0, 0.42)));

    col += photonCol;
    col += moteCol * (0.95 + 0.45 * hoverAmt);
    col += waveCol;

    float dragRim = exp(-pow((r - 0.82) / 0.14, 2.0)) * max(dragAmt, vap) * (0.35 + 0.35 * sin(ang * 4.0 - time * 6.0));
    col += mix(mix(avgMote, cDanger, vap), hotCore, 0.45) * dragRim * 0.58;

    float glowAlpha = clamp(diskEnergy * 0.92 + lensedArch * 0.78 + photonRing * 1.1 + einsteinArcs * 0.7 + grid * 0.65 + moteGlow * 1.0 + waveAmt + dragRim * 0.6, 0.0, 1.0);
    float outerClip = smoothstep(1.08, 0.76, r);
    float outA = clamp(max(eventCore * 0.96, glowAlpha), 0.0, 1.0) * outerClip;

    col = clamp(col, 0.0, 1.0);
    fragColor = vec4(col * outA, outA) * qt_Opacity;
}
