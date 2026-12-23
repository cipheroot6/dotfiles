layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in vec2 patchUV;
layout(location=3) in vec3 normal;
layout(location=4) in vec4 material;
out vec2 hypr_uv;
out vec2 materialUV, localUV;
out vec3 surfacePosition, surfaceNormal;
out vec4 properties;
// NATIVE_COMMON
// NATIVE_SHEET
void main() {
    vec3 p = position;
    vec3 n = normal;
    if (material.x < 0.5) {
        p = vec3(uv * hypr_size, 0.0);
        if (closing != 0 && material_curl > 0.0 && threshold > 0.0 && threshold < 1.0) {
            p = sheet(uv);
            float edge = threshold - burnArrival(uv, seed_phase, variation);
            if (abs(edge) < 0.055 * 1.05) {
                float e = 0.0002;
                n = normalize(cross(sheet(uv + vec2(e, 0.0)) - sheet(uv - vec2(e, 0.0)),
                                    sheet(uv + vec2(0.0, e)) - sheet(uv - vec2(0.0, e))));
            }
        }
    }
    vec2 canvas = hypr_size * hypr_domain.zw;
    float eye = max(canvas.x, canvas.y) * 3.0;
    vec2 pixel = hypr_size * 0.5 + (p.xy - hypr_size * 0.5) * eye / (eye - p.z);
    vec2 target = (pixel / hypr_size - hypr_domain.xy) / hypr_domain.zw;
    hypr_uv = target;
    gl_Position = vec4(target * 2.0 - 1.0, -p.z / max(canvas.x, canvas.y), 1.0);
    surfacePosition = p;
    surfaceNormal = n;
    materialUV = uv;
    localUV = patchUV;
    properties = material;
}
