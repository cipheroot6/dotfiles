#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float smoothK;
    float cardRadius;
    float edgeDir;
    float sheenStrength;
    vec2 itemSize;
    vec2 anchorSpan;    // x = center along edge, y = half-width of anchor meniscus pill
    vec4 cardRect;      // xy = center, zw = halfSize
    vec4 dropRect;      // xy = center, zw = halfSize (stretched neck droplet)
    vec4 anchorExtra;   // x = protrusion depth into viewport, y = neck strength, z = attached mode (0/1), w = concave fillet radius
    vec4 fillColor;     // Qt premultiplied RGBA
    vec4 borderColor;   // Qt premultiplied RGBA
    vec4 accentColor;   // Qt premultiplied RGBA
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

vec3 straightRgb(vec4 c) {
    return c.a > 0.001 ? clamp(c.rgb / c.a, 0.0, 1.0) : vec3(0.0);
}

void main() {
    vec2 p = qt_TexCoord0 * itemSize;

    // 1. Anchor meniscus bulge flush with parent bar edge
    float depth = max(0.0, anchorExtra.x);
    bool attached = anchorExtra.z > 0.5;
    float dAnchor = 1e5;
    float edgeDist;
    float alongCoord;
    float cardAlong;
    float cardHalfAlong;
    float cardDepth;
    if (edgeDir < 0.5) {
        // Top bar: oozing downward from y = 0
        edgeDist = p.y;
        alongCoord = p.x;
        cardAlong = cardRect.x;
        cardHalfAlong = cardRect.z;
        cardDepth = cardRect.y + cardRect.w;
        if (!attached && anchorSpan.y > 0.5 && depth > 0.1) {
            float halfH = 8.0 + depth * 0.5;
            vec2 ap = p - vec2(anchorSpan.x, depth * 0.5 - 8.0);
            dAnchor = sdRoundBox(ap, vec2(anchorSpan.y, halfH), min(anchorSpan.y, halfH));
        }
    } else if (edgeDir < 1.5) {
        // Left rail: oozing rightward from x = 0
        edgeDist = p.x;
        alongCoord = p.y;
        cardAlong = cardRect.y;
        cardHalfAlong = cardRect.w;
        cardDepth = cardRect.x + cardRect.z;
        if (!attached && anchorSpan.y > 0.5 && depth > 0.1) {
            float halfW = 8.0 + depth * 0.5;
            vec2 ap = p - vec2(depth * 0.5 - 8.0, anchorSpan.x);
            dAnchor = sdRoundBox(ap, vec2(halfW, anchorSpan.y), min(halfW, anchorSpan.y));
        }
    } else if (edgeDir < 2.5) {
        // Right rail: oozing leftward from x = itemSize.x
        edgeDist = itemSize.x - p.x;
        alongCoord = p.y;
        cardAlong = cardRect.y;
        cardHalfAlong = cardRect.w;
        cardDepth = (itemSize.x - cardRect.x) + cardRect.z;
        if (!attached && anchorSpan.y > 0.5 && depth > 0.1) {
            float halfW = 8.0 + depth * 0.5;
            vec2 ap = p - vec2(itemSize.x - depth * 0.5 + 8.0, anchorSpan.x);
            dAnchor = sdRoundBox(ap, vec2(halfW, anchorSpan.y), min(halfW, anchorSpan.y));
        }
    } else {
        // Bottom rail: oozing upward from y = itemSize.y
        edgeDist = itemSize.y - p.y;
        alongCoord = p.x;
        cardAlong = cardRect.x;
        cardHalfAlong = cardRect.z;
        cardDepth = (itemSize.y - cardRect.y) + cardRect.w;
        if (!attached && anchorSpan.y > 0.5 && depth > 0.1) {
            float halfH = 8.0 + depth * 0.5;
            vec2 ap = p - vec2(anchorSpan.x, itemSize.y - depth * 0.5 + 8.0);
            dAnchor = sdRoundBox(ap, vec2(anchorSpan.y, halfH), min(anchorSpan.y, halfH));
        }
    }

    // 2. Main capsule SDF
    float r = clamp(cardRadius, 0.0, min(cardRect.z, cardRect.w));
    float dCard = sdRoundBox(p - cardRect.xy, max(cardRect.zw, vec2(0.001)), r);

    // 3. Intermediate stretched meniscus droplet OR exact concave bar fillets
    float d = dCard;
    float neckMask = 0.0;
    if (attached) {
        float fr = max(0.0, anchorExtra.w);
        if (fr > 0.2 && cardDepth > 1.0) {
            float sideDist = abs(alongCoord - cardAlong) - cardHalfAlong;
            if (sideDist >= -0.5 && sideDist <= fr && edgeDist >= -0.5 && edgeDist <= fr) {
                float sx = max(0.0, sideDist);
                float ey = max(0.0, edgeDist);
                float dFillet = fr - length(vec2(fr - sx, fr - ey));
                d = min(d, dFillet);
                neckMask = clamp(1.0 - (sx + ey) / (fr * 2.0), 0.0, 1.0);
            }
        }
    } else {
        if (dropRect.z > 0.5 && dropRect.w > 0.5) {
            float dr = min(dropRect.z, dropRect.w);
            float dDrop = sdRoundBox(p - dropRect.xy, dropRect.zw, dr);
            float dBefore = d;
            d = smin(d, dDrop, smoothK * 0.92);
            neckMask = max(neckMask, clamp(1.0 - abs(dDrop - dBefore) / max(smoothK, 8.0), 0.0, 1.0));
        }

        // 4. Smooth-min union with the bar anchor meniscus
        if (dAnchor < 1e4) {
            float dBefore = d;
            d = smin(d, dAnchor, smoothK);
            neckMask = max(neckMask, clamp(1.0 - abs(dAnchor - dBefore) / max(smoothK, 8.0), 0.0, 1.0));
        }
    }

    // Clip cleanly at the bar seam so semi-transparent bar & popup never double-alpha
    float edgeMask = smoothstep(-0.2, 0.8, edgeDist);

    // Anti-aliased SDF silhouette
    float aa = max(fwidth(d) * 0.8, 0.65);
    float fillMask = (1.0 - smoothstep(-aa, aa, d)) * edgeMask;

    if (fillMask <= 0.001) {
        fragColor = vec4(0.0);
        return;
    }

    // Un-premultiply Qt color uniforms
    vec3 fRgb = straightRgb(fillColor);
    vec3 bRgb = straightRgb(borderColor);
    vec3 aRgb = straightRgb(accentColor);

    // Crisp hairline contour border (fades cleanly into the bar seam & concave fillets)
    float borderFade = attached ? smoothstep(0.0, max(12.0, anchorExtra.w * 0.85), edgeDist) : smoothstep(0.0, 2.5, edgeDist);
    float borderBand = (1.0 - smoothstep(0.0, 1.25, abs(d + 0.6))) * fillMask * borderFade;

    // 2D SDF gradient normal for subtle glass rim sheen
    vec2 grad = vec2(dFdx(d), dFdy(d));
    float gLen = max(length(grad), 0.0001);
    vec2 n = grad / gLen;
    vec2 lightDir = normalize(vec2(-0.5, -0.86));
    vec2 rimDir = normalize(vec2(0.65, 0.76));
    float ndl1 = max(dot(n, lightDir), 0.0);
    float ndl2 = max(dot(n, rimDir), 0.0);

    float rim = exp(-max(-d, 0.0) * 0.11) * fillMask;
    float edgeHighlight = (pow(ndl1, 2.4) * 0.75 + pow(ndl2, 3.2) * 0.35) * rim * sheenStrength;
    float neckSheen = neckMask * anchorExtra.y * (0.28 + 0.45 * rim) * sheenStrength;
    float specBand = (1.0 - smoothstep(0.0, 2.6, abs(d + 1.4))) * sheenStrength * (attached ? 0.25 : 0.45) * fillMask * borderFade;

    // Composite straight RGB & alpha
    vec3 rgb = fRgb;
    float a = fillColor.a * fillMask;

    // Inner glass sheen tinted slightly toward accent (kept zero at bar seam for invisible join)
    vec3 mercuryRgb = mix(vec3(0.92, 0.95, 1.0), aRgb, 0.2);
    float sAmt = clamp(edgeHighlight * (attached ? 0.30 : 0.55) + neckSheen * 0.55 + specBand * 0.45, 0.0, attached ? 0.38 : 0.72) * borderFade;
    rgb = mix(rgb, mercuryRgb, sAmt);
    a = clamp(a + sAmt * (attached ? 0.14 : 0.32) * (1.0 - a), 0.0, 1.0);

    // Hairline border on top
    float bAlpha = borderColor.a * borderBand;
    float outA = a + bAlpha * (1.0 - a);
    rgb = outA > 0.001 ? (rgb * a * (1.0 - bAlpha) + bRgb * bAlpha) / outA : vec3(0.0);
    a = outA;

    // Output premultiplied RGBA once
    fragColor = vec4(rgb * a, a) * qt_Opacity;
}
