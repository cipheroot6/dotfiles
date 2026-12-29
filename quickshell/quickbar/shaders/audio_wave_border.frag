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
};

float sdRoundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + vec2(r);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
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

    if (d < 0.0) {
        fragColor = vec4(0.0);
        return;
    }

    // Idle state: crisp seamless rounded frame with zero animation
    if (intensity <= 0.001) {
        float aa = smoothstep(0.0, 1.0, d);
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
    float wMid  = 0.5 + 0.5 * sin(angle * 10.0 - t * 6.8 + sin(angle * 3.0 + t * 2.2) * 0.9);
    float wHigh = 0.5 + 0.5 * sin(angle * 20.0 + t * 9.5);

    float rawWave = (
        wBass * (0.35 + bass * 1.15 + beat * 1.35) +
        wMid  * (0.18 + mid * 0.85 + beat * 0.45) +
        wHigh * (treble * 0.50)
    );

    float shaped = pow(clamp(rawWave / 1.55, 0.0, 1.0), 1.0);
    float carvePx = shaped * maxCut * cornerCalm * clamp(intensity, 0.0, 1.0);

    // Crisp anti-aliased edge of the single unified quickbar frame
    float keep = smoothstep(carvePx - 0.75, carvePx + 0.75, d);

    // Boost glass density while music is playing so the waves read clearly on any wallpaper,
    // plus a subtle frosted-glass meniscus sheen hugging the moving wave edge (not a harsh white line)
    float activeAlpha = mix(fillAlpha, max(fillAlpha, 0.58), clamp(intensity, 0.0, 1.0));
    float distEdge = d - carvePx;
    float meniscus = exp(-pow(distEdge / 2.4, 2.0)) * step(-1.0, distEdge) * (0.28 + 0.22 * bass + 0.18 * beat) * clamp(intensity, 0.0, 1.0);

    vec3 glassRgb = mix(fillRgb, vec3(0.88, 0.91, 0.98), meniscus);
    float outA = clamp(activeAlpha + meniscus * 0.22, 0.0, 0.85) * keep;
    fragColor = vec4(glassRgb * outA, outA) * qt_Opacity;
}
