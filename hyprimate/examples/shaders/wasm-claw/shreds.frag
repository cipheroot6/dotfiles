in vec2 srcPx;
in vec3 shredNormal;
flat in int pieceId;
flat in vec2 shredLook;
layout(location = 0) out vec4 color;

void main() {
    float aaw = max(max(fwidth(srcPx.x), fwidth(srcPx.y)), 1e-3);
    vec4 src = hypr_sample_source(srcPx / hypr_size);
    vec3 nB = normalize(shredNormal);
    bool front = nB.z >= 0.0;
    vec3 nv = front ? -nB : nB;
    vec3 light = normalize(vec3(-0.35, -0.55, -0.75));
    float shade = clamp(1.0 + 0.9 * (dot(nv, light) + light.z), 0.35, 1.25);
    float rim, shadow;
    float cov = clawCoverage(pieceId, srcPx, shredLook.x, aaw, rim, shadow);
    color = (front ? clawShadeFront(src, rim, shadow, shade) : clawShadeBack(src, srcPx, rim, shade)) * (cov * shredLook.y);
}
