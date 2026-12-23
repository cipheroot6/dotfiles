layout(location = 0) out vec4 color;

void main() {
    vec2 wuv = hypr_window_uv();
    vec2 P = wuv * hypr_size;
    float aaw = max(max(fwidth(P.x), fwidth(P.y)), 1e-3);
    vec4 src = hypr_sample_source(wuv);
    color = vec4(0.0);
    if (any(lessThan(wuv, vec2(0.0))) || any(greaterThan(wuv, vec2(1.0)))) return;
    int id = clawPieceAt(P);
    float restAlpha = clawRest[id / 4][id % 4];
    if (restAlpha <= 0.0) return;
    float rim, shadow;
    float cov = clawCoverage(id, P, 0.0, aaw, rim, shadow);
    color = clawShadeFront(src, rim, shadow, 1.0) * (cov * restAlpha);
}
