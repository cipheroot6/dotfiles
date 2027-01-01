#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float time;         // animation clock in seconds
    float intensity;    // fade envelope (0..1)
    float bass;         // smoothed low-frequency level (0..1)
    float mid;          // smoothed mid-frequency level (0..1)
    float treble;       // smoothed high-frequency level (0..1)
    float energy;       // smoothed overall energy (0..1)
    float beat;         // sharp transient beat-punch impulse (0..1)
    float fillAlpha;    // explicit straight alpha (root.cPillBg.a)
    vec2 itemSize;      // full screen width, height in px
    vec4 innerFrame;    // xy = center, zw = halfSize of inner rounded viewport cutout
    vec4 frameParams;   // x = inner corner radius, y = top h, z = bottom h, w = side w
    vec3 fillRgb;       // explicit straight sRGB (root.cPillBg.rgb)
    vec4 panelRect;     // xy = center, zw = halfSize (expanded active panel in screen coords)
    vec4 panelParams;   // x = corner radius, y = smooth fillet k, z = enabled (0..1), w = unused
    vec4 statsRect;     // xy = center, zw = halfSize (expanded left stats panel in screen coords)
    vec4 statsParams;   // x = corner radius, y = smooth fillet k, z = enabled (0..1), w = unused
    vec4 vaultRect;     // xy = center, zw = halfSize (expanded Event Horizon vault in screen coords)
    vec4 vaultParams;   // x = corner radius, y = smooth fillet k, z = enabled (0..1), w = unused
    vec4 notifRect;     // xy = center, zw = halfSize (expanded Notification Center in screen coords)
    vec4 notifParams;   // x = corner radius, y = smooth fillet k, z = enabled (0..1), w = unused
    vec4 islandRect;    // xy = center, zw = halfSize (expanded Dynamic Island in screen coords)
    vec4 islandParams;  // x = corner radius, y = smooth fillet k, z = enabled (0..1), w = unused
    vec4 todoRect;      // xy = center, zw = halfSize (expanded Todo List in screen coords)
    vec4 todoParams;    // x = corner radius, y = smooth fillet k, z = enabled (0..1), w = unused
};

float sdRoundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + vec2(r);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float smin(float a, float b, float k) {
    if (k <= 0.001) return min(a, b);
    float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

float smax(float a, float b, float k) {
    return -smin(-a, -b, k);
}

void main() {
    vec2 p = qt_TexCoord0 * itemSize;
    vec2 rel = p - innerFrame.xy;
    float r = max(0.0, frameParams.x);
    vec4 solid = vec4(fillRgb * fillAlpha, fillAlpha);

    // Exact signed distance to the unified rounded inner frame:
    // d >= 0 : inside the quickbar frame (top, bottom, left, right, and all 4 corners)
    // d < 0  : inside the desktop viewport (transparent — never touches app windows!)
    float d = sdRoundBox(rel, max(innerFrame.zw, vec2(1.0)), r);

    // Seamlessly expand the quickbar frame inward to swallow any open popup panel
    // (Vitreus-style single unified glass surface — zero seam, zero second blur pass!)
    float panelProtect = 0.0;
    if (panelParams.z > 0.001 && panelRect.z > 0.5 && panelRect.w > 0.5) {
        float pr = clamp(panelParams.x, 0.0, min(panelRect.z, panelRect.w));
        float dPanel = sdRoundBox(p - panelRect.xy, max(panelRect.zw, vec2(0.001)), pr);
        d = smax(d, -dPanel, max(0.0, panelParams.y));
        panelProtect = max(panelProtect, 1.0 - smoothstep(0.0, 56.0, dPanel));
    }
    if (statsParams.z > 0.001 && statsRect.z > 0.5 && statsRect.w > 0.5) {
        float sr = clamp(statsParams.x, 0.0, min(statsRect.z, statsRect.w));
        float dStats = sdRoundBox(p - statsRect.xy, max(statsRect.zw, vec2(0.001)), sr);
        d = smax(d, -dStats, max(0.0, statsParams.y));
        panelProtect = max(panelProtect, 1.0 - smoothstep(0.0, 56.0, dStats));
    }
    if (vaultParams.z > 0.001 && vaultRect.z > 0.5 && vaultRect.w > 0.5) {
        float vr = clamp(vaultParams.x, 0.0, min(vaultRect.z, vaultRect.w));
        float dVault = sdRoundBox(p - vaultRect.xy, max(vaultRect.zw, vec2(0.001)), vr);
        d = smax(d, -dVault, max(0.0, vaultParams.y));
        panelProtect = max(panelProtect, 1.0 - smoothstep(0.0, 56.0, dVault));
    }
    if (notifParams.z > 0.001 && notifRect.z > 0.5 && notifRect.w > 0.5) {
        float nr = clamp(notifParams.x, 0.0, min(notifRect.z, notifRect.w));
        float dNotif = sdRoundBox(p - notifRect.xy, max(notifRect.zw, vec2(0.001)), nr);
        d = smax(d, -dNotif, max(0.0, notifParams.y));
        panelProtect = max(panelProtect, 1.0 - smoothstep(0.0, 56.0, dNotif));
    }
    if (islandParams.z > 0.001 && islandRect.z > 0.5 && islandRect.w > 0.5) {
        float ir = clamp(islandParams.x, 0.0, min(islandRect.z, islandRect.w));
        float dIsland = sdRoundBox(p - islandRect.xy, max(islandRect.zw, vec2(0.001)), ir);
        d = smax(d, -dIsland, max(0.0, islandParams.y));
        panelProtect = max(panelProtect, 1.0 - smoothstep(0.0, 56.0, dIsland));
    }
    if (todoParams.z > 0.001 && todoRect.z > 0.5 && todoRect.w > 0.5) {
        float tr = clamp(todoParams.x, 0.0, min(todoRect.z, todoRect.w));
        float dTodo = sdRoundBox(p - todoRect.xy, max(todoRect.zw, vec2(0.001)), tr);
        d = smax(d, -dTodo, max(0.0, todoParams.y));
        panelProtect = max(panelProtect, 1.0 - smoothstep(0.0, 56.0, dTodo));
    }

    if (d < -1.0) {
        fragColor = vec4(0.0);
        return;
    }

    // Idle state: crisp seamless rounded frame with zero animation
    if (intensity <= 0.001) {
        float aa = smoothstep(-0.75, 0.75, d);
        fragColor = solid * aa * qt_Opacity;
        return;
    }

    // Continuous angle around the entire unified perimeter (no rail seams, no corners!)
    float angle = atan(rel.y / max(innerFrame.w, 1.0), rel.x / max(innerFrame.z, 1.0));
    float t = time;

    // Full-range immersive wave: from 1px remaining all the way to full 32px (10px on bottom)
    float localThickness = min(frameParams.y, frameParams.w); // 32px on top/sides
    float isBottom = smoothstep(innerFrame.w - 4.0, innerFrame.w + 4.0, rel.y);
    float maxCut = mix(max(1.0, localThickness - 1.0), max(1.0, frameParams.z - 1.0), isBottom);

    // Keep corners fluid and connected while staying tasteful
    float cornerFactor = abs(sin(angle * 2.0));
    float cornerCalm = 1.0 - 0.25 * pow(cornerFactor, 3.0);

    float wBass = 0.5 + 0.5 * sin(angle * 4.0 + t * 4.4);
    float wMid  = 0.5 + 0.5 * sin(angle * 8.0 - t * 6.8 + sin(angle * 2.0 + t * 2.2) * 0.45);
    float wHigh = 0.5 + 0.5 * sin(angle * 12.0 + t * 9.5);

    // Direct per-band wave heights (no weight normalization that cancels out loudness)
    float bassAmp = clamp(bass * 1.35 + beat * 1.15, 0.0, 2.2);
    float midAmp  = clamp(mid  * 1.05 + beat * 0.35, 0.0, 1.5);
    float highAmp = clamp(treble * 0.65, 0.0, 0.9);

    float idleRipple = (0.12 + 0.14 * energy) * (0.45 * wBass + 0.35 * wMid + 0.20 * wHigh);
    float bandWave = (wBass * bassAmp + wMid * midAmp + wHigh * highAmp) * 0.52;

    // Smooth soft-knee via tanh: linear & punchy at low/mid levels, rounded crests below 1.0 (zero spikes)
    float shaped = tanh((idleRipple + bandWave) * 1.15);

    // Pause cava waves smoothly around any expanded panel area so the panel stays crisp & calm
    float waveMask = clamp(1.0 - panelProtect, 0.0, 1.0);
    float fade = clamp(intensity, 0.0, 1.0) * waveMask;
    float beatLift = beat * 0.22 * maxCut * cornerCalm * fade;
    float carvePx = min(maxCut, shaped * maxCut * cornerCalm * fade + beatLift);

    // Crisp anti-aliased edge of the single unified quickbar frame
    float keep = smoothstep(carvePx - 0.75, carvePx + 0.75, d);

    // Boost glass density while music is playing so the waves read clearly on any wallpaper,
    // plus a subtle frosted-glass meniscus sheen hugging the moving wave edge (not a harsh white line)
    float activeAlpha = mix(fillAlpha, max(fillAlpha, 0.58), clamp(intensity, 0.0, 1.0) * waveMask);
    float distEdge = d - carvePx;
    float meniscus = exp(-pow(distEdge / 2.4, 2.0)) * step(-1.0, distEdge) * (0.28 + 0.22 * bass + 0.18 * beat) * clamp(intensity, 0.0, 1.0) * waveMask;

    vec3 glassRgb = mix(fillRgb, vec3(0.88, 0.91, 0.98), meniscus);
    float outA = clamp(activeAlpha + meniscus * 0.22, 0.0, 0.85) * keep;
    fragColor = vec4(glassRgb * outA, outA) * qt_Opacity;
}
