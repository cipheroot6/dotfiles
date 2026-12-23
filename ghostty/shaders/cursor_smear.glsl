// Smooth Neovide-style sliding cursor trail for Ghostty.
// Uses iCurrentCursorColor so it automatically follows your central theme.

const float DURATION = 0.35;    // Trail animation duration in seconds
const float OPACITY = 0.95;     // Peak trail opacity (0.0 - 1.0)
const float MIN_DIST = 1.5;     // Ignore sub-pixel jitter (px)
const float MAX_DIST = 1500.0;  // Skip trail on huge jumps (e.g. pane switches)

float easeOutCubic(float t) {
    float u = 1.0 - t;
    return 1.0 - u * u * u;
}

float easeOutQuint(float t) {
    float u = 1.0 - t;
    return 1.0 - u * u * u * u * u;
}

float sdBox(vec2 p, vec2 topLeft, vec2 size) {
    vec2 center = vec2(topLeft.x + size.x * 0.5, topLeft.y - size.y * 0.5);
    vec2 q = abs(p - center) - size * 0.5;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

float sdQuad(vec2 p, vec2 v0, vec2 v1, vec2 v2, vec2 v3) {
    vec2 v[4] = vec2[4](v0, v1, v2, v3);
    float d = dot(p - v[0], p - v[0]);
    float s = 1.0;
    for (int i = 0, j = 3; i < 4; j = i, i++) {
        vec2 e = v[j] - v[i];
        vec2 w = p - v[i];
        vec2 b = w - e * clamp(dot(w, e) / max(dot(e, e), 1e-6), 0.0, 1.0);
        d = min(d, dot(b, b));
        bvec3 c = bvec3(p.y >= v[i].y, p.y < v[j].y, e.x * w.y > e.y * w.x);
        if (all(c) || all(not(c))) s *= -1.0;
    }
    return s * sqrt(d);
}

void mainImage(out vec4 fragColor, in vec2 fragCoord) {
    vec2 uv = fragCoord / iResolution.xy;
    vec4 base = texture(iChannel0, uv);
    fragColor = base;

    if (iFocus == 0 || iCursorVisible == 0) return;

    float elapsed = iTime - iTimeCursorChange;
    if (elapsed < 0.0 || elapsed >= DURATION) return;

    vec2 currPos = iCurrentCursor.xy;
    vec2 currSize = iCurrentCursor.zw;
    vec2 prevPos = iPreviousCursor.xy;
    vec2 prevSize = iPreviousCursor.zw;

    vec2 currCenter = vec2(currPos.x + currSize.x * 0.5, currPos.y - currSize.y * 0.5);
    vec2 prevCenter = vec2(prevPos.x + prevSize.x * 0.5, prevPos.y - prevSize.y * 0.5);
    float dist = length(currCenter - prevCenter);
    if (dist < MIN_DIST || dist > MAX_DIST) return;

    float progress = clamp(elapsed / DURATION, 0.0, 1.0);

    // Leading edge glides to the destination; trailing edge follows smoothly behind.
    float headT = easeOutCubic(clamp(progress * 1.15, 0.0, 1.0));
    float tailT = smoothstep(0.08, 1.0, progress);

    vec2 headPos = mix(prevPos, currPos, headT);
    vec2 headSize = mix(prevSize, currSize, headT);
    vec2 tailPos = mix(prevPos, currPos, tailT);
    vec2 tailSize = mix(prevSize, currSize, tailT);

    // Corners for tail and head cursor rectangles (y increases upward in GLSL).
    vec2 tTL = tailPos;
    vec2 tTR = vec2(tailPos.x + tailSize.x, tailPos.y);
    vec2 tBL = vec2(tailPos.x, tailPos.y - tailSize.y);
    vec2 tBR = vec2(tailPos.x + tailSize.x, tailPos.y - tailSize.y);

    vec2 hTL = headPos;
    vec2 hTR = vec2(headPos.x + headSize.x, headPos.y);
    vec2 hBL = vec2(headPos.x, headPos.y - headSize.y);
    vec2 hBR = vec2(headPos.x + headSize.x, headPos.y - headSize.y);

    vec2 delta = currCenter - prevCenter;
    float dQuad;
    if (abs(delta.x) < 0.5) {
        // Pure vertical move (e.g. changing lines)
        dQuad = sdQuad(fragCoord, tTL, tTR, hTR, hTL);
    } else if (abs(delta.y) < 0.5) {
        // Pure horizontal move
        dQuad = sdQuad(fragCoord, tTL, hTL, hBL, tBL);
    } else if ((delta.x >= 0.0 && delta.y >= 0.0) || (delta.x < 0.0 && delta.y < 0.0)) {
        // Up-right or down-left diagonal
        dQuad = sdQuad(fragCoord, tTL, hTL, hBR, tBR);
    } else {
        // Down-right or up-left diagonal
        dQuad = sdQuad(fragCoord, tBL, hBL, hTR, tTR);
    }

    float dTail = sdBox(fragCoord, tailPos, tailSize);
    float dHead = sdBox(fragCoord, headPos, headSize);
    float d = min(dQuad, min(dTail, dHead));

    float coverage = smoothstep(1.0, 0.0, d);
    if (coverage <= 0.0) return;

    // Subtle directional gradient from trailing edge (softer) to leading edge (brighter).
    vec2 dir = delta / dist;
    float tailProj = dot(vec2(tailPos.x + tailSize.x * 0.5, tailPos.y - tailSize.y * 0.5) - prevCenter, dir);
    float headProj = dot(vec2(headPos.x + headSize.x * 0.5, headPos.y - headSize.y * 0.5) - prevCenter, dir);
    float pProj = dot(fragCoord - prevCenter, dir);
    float along = clamp((pProj - tailProj) / max(headProj - tailProj, 1.0), 0.0, 1.0);

    float fade = 1.0 - smoothstep(0.7, 1.0, progress);
    float alpha = coverage * OPACITY * mix(0.5, 1.0, along) * fade;

    vec4 trailColor = vec4(iCurrentCursorColor.rgb, 1.0);
    fragColor = mix(base, trailColor, alpha);
}
