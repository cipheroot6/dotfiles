#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float time;         // animation clock in seconds
    float intensity;    // global envelope (0..1)
    float waveFront;    // 0..1.25 expanding distance from origin
    float waveFade;     // 1 while flowing outward, 0 once filled
    float urgency;      // 0 = normal plasma, 1 = critical plasma
    float mode;         // 0 = origin ripple, 1 = repeating alarm/timer/pomodoro pulse
    vec2 itemSize;      // window width, height in px
    vec2 originPx;      // ignition origin in px
    vec4 innerFrame;    // xy = center, zw = halfSize of inner rounded viewport cutout
    vec4 frameParams;   // x = inner corner radius, y = top h, z = bottom h, w = side w
    vec4 colorA;        // primary color
    vec4 colorB;        // secondary color
    vec4 colorC;        // tertiary color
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
    vec2 rel = p - innerFrame.xy;
    float r = max(0.0, frameParams.x);

    // Strictly inside the quickbar glass (d >= 0)
    float d = sdRoundBox(rel, max(innerFrame.zw, vec2(1.0)), r);
    if (d < 0.0) {
        fragColor = vec4(0.0);
        return;
    }

    float insideBar = smoothstep(0.0, 1.0, d);

    // Normalized radial distance from the event origin
    float maxDist = max(length(itemSize), 1.0);
    float dist = length(p - originPx) / maxDist;

    float ripple = 0.0;
    float rimBoost = 1.0 + exp(-d * 0.45) * 0.45;
    float distFade = 1.0 - smoothstep(0.65, 1.15, dist);

    if (mode > 0.5) {
        // Repeating concentric pulse + breathing inner rim for alarms, timers, and pomodoro
        float pulseSpeed = 0.48 + 0.14 * clamp(urgency, 0.0, 1.0);
        float p1 = fract(time * pulseSpeed);
        float p2 = fract(time * pulseSpeed + 0.5);
        float w = 0.06;
        float r1 = exp(-pow((dist - p1 * 1.15) / w, 2.0)) * (1.0 - p1 * 0.65);
        float r2 = exp(-pow((dist - p2 * 1.15) / w, 2.0)) * (1.0 - p2 * 0.65) * 0.72;
        float breath = 0.5 + 0.5 * sin(time * (2.6 + 1.4 * clamp(urgency, 0.0, 1.0)));
        float rimGlow = exp(-d * 0.35) * (0.28 + 0.34 * breath);
        ripple = max(r1 + r2, rimGlow);
        distFade = 1.0;
        rimBoost = 1.18;
    } else {
        // Standard slow single-pass expanding origin ripple + trailing echo ring
        float ringPos = clamp(waveFront, 0.0, 1.25);
        float width1 = 0.045;
        float ring1 = exp(-pow((dist - ringPos) / width1, 2.0));
        float echoPos = ringPos - 0.11;
        float ring2 = echoPos > 0.0 ? exp(-pow((dist - echoPos) / (width1 * 1.4), 2.0)) * 0.42 : 0.0;
        ripple = ring1 + ring2;
    }

    if (ripple <= 0.004) {
        fragColor = vec4(0.0);
        return;
    }

    vec3 colA = straightRgb(colorA);
    vec3 colB = straightRgb(colorB);
    vec3 colC = straightRgb(colorC);

    vec3 ringCol = mix(colC, mix(colB, colA, clamp(ripple, 0.0, 1.0)), clamp(ripple, 0.0, 1.0));
    vec3 coreWhite = mix(vec3(0.95, 0.98, 1.0), vec3(1.0, 0.94, 0.87), clamp(urgency, 0.0, 1.0));
    vec3 rgb = mix(ringCol, coreWhite, clamp(ripple * 0.38, 0.0, 0.40));

    float env = clamp(intensity, 0.0, 1.0) * distFade;
    float outA = clamp(ripple * rimBoost * 0.54 * env, 0.0, 0.58) * insideBar;

    fragColor = vec4(rgb * outA, outA) * qt_Opacity;
}
