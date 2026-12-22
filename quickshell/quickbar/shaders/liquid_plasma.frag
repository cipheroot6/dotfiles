#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float time;         // animation clock in seconds
    float intensity;    // global envelope (0..1)
    float waveFront;    // 0..1.25 tide front distance from origin
    float waveFade;     // 1 while flowing outward, 0 once filled
    float urgency;      // 0 = normal plasma, 1 = critical plasma
    vec2 itemSize;      // window width, height in px
    vec2 originPx;      // ignition origin in px (bottom-left notif bell)
    vec4 innerFrame;    // xy = center, zw = halfSize of inner rounded viewport cutout
    vec4 frameParams;   // x = inner corner radius, y = top h, z = bottom h, w = side w
    vec4 colorA;        // primary plasma color
    vec4 colorB;        // secondary plasma color
    vec4 colorC;        // tertiary plasma color
};

float sdRoundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + vec2(r);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

vec3 straightRgb(vec4 c) {
    return c.a > 0.001 ? clamp(c.rgb / c.a, 0.0, 1.0) : vec3(0.0);
}

void main() {
    if (intensity <= 0.001) {
        fragColor = vec4(0.0);
        return;
    }

    vec2 p = qt_TexCoord0 * itemSize;

    // Exact signed distance to quickbar's rounded inner bezel
    // Hard-clipped at d = 0 so ZERO pixels ever outflow into the viewport
    float r = max(0.0, frameParams.x);
    float d = sdRoundBox(p - innerFrame.xy, max(innerFrame.zw, vec2(1.0)), r);

    if (d < 0.0) {
        fragColor = vec4(0.0);
        return;
    }

    // Crisp anti-aliased edge strictly inside the bar glass
    float insideBar = smoothstep(0.0, 1.1, d);
    if (insideBar <= 0.001) {
        fragColor = vec4(0.0);
        return;
    }

    // Minimal, slow liquid-plasma currents inside the bar
    vec2 q = (p - innerFrame.xy) * 0.0048;
    float t = time * 0.85;

    vec2 w = q;
    w.x += 0.50 * sin(w.y * 1.8 + t * 0.72) + 0.22 * cos(w.x * 1.4 - t * 0.50);
    w.y += 0.50 * cos(w.x * 1.7 - t * 0.68) + 0.22 * sin(w.y * 1.3 + t * 0.52);

    vec2 w2 = w * 1.35 + vec2(t * 0.22, -t * 0.18);
    float f1 = sin(w.x * 2.0 + w.y * 1.7 + t * 0.8) * 0.5 + 0.5;
    float f2 = sin(w2.x * 1.8 - w2.y * 2.0 - t * 0.85 + sin(w.x * 2.0 + t * 0.5)) * 0.5 + 0.5;

    float nebula = mix(f1, f2, 0.5);
    float ribbon = pow(1.0 - abs(f2 * 2.0 - 1.0), 2.2);

    // Gentle tide originating from the bottom-left notification bell
    float maxDist = max(itemSize.x + itemSize.y, 1.0);
    float travel = length(p - originPx) / maxDist + (nebula - 0.5) * 0.04;
    float surgeMask = mix(1.0, smoothstep(waveFront + 0.08, waveFront - 0.20, travel), waveFade);

    float env = clamp(intensity, 0.0, 1.0) * surgeMask;
    if (env <= 0.001) {
        fragColor = vec4(0.0);
        return;
    }

    // Subtle glass-contained layers:
    // 1. Brighter hairline iridescent edge kissing the inside of the border seam (d ~ 0..3px)
    float innerRim = exp(-d * 0.90) * (0.85 + 0.45 * ribbon);
    // 2. Luminous translucent wash floating through the frosted bar glass
    float barWash = (0.22 + 0.30 * nebula + 0.22 * ribbon);

    // Smooth plasma color ramp
    vec3 colA = straightRgb(colorA);
    vec3 colB = straightRgb(colorB);
    vec3 colC = straightRgb(colorC);

    float phase = fract(nebula * 0.72 + f1 * 0.28 + sin(t * 0.4 + (q.x - q.y) * 0.3) * 0.12 + t * 0.05);
    vec3 plasmaCol;
    if (phase < 0.333) {
        plasmaCol = mix(colA, colB, phase * 3.0);
    } else if (phase < 0.666) {
        plasmaCol = mix(colB, colC, (phase - 0.333) * 3.0);
    } else {
        plasmaCol = mix(colC, colA, (phase - 0.666) * 3.0);
    }

    // Brighter luminous lift on the inner seam & liquid ribbons
    vec3 softCore = mix(vec3(0.94, 0.98, 1.0), vec3(1.0, 0.95, 0.88), clamp(urgency, 0.0, 1.0));
    vec3 rgb = mix(plasmaCol, softCore, clamp((innerRim * 0.38 + ribbon * 0.12) * env, 0.0, 0.55));
    rgb = clamp(rgb * 1.18, 0.0, 1.0);

    // Brighter while staying strictly inside the bar glass and keeping text readable
    float outA = clamp((barWash * 0.78 + innerRim * 0.56) * env, 0.0, 0.62) * insideBar;

    fragColor = vec4(rgb * outA, outA) * qt_Opacity;
}
