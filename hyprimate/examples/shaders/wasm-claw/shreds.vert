layout(location = 0) in vec4 shredBox;
layout(location = 1) in vec4 shredRest;
layout(location = 2) in vec4 shredPlace;
layout(location = 3) in vec4 shredTurn;
layout(location = 4) in vec4 shredBend;
out vec2 hypr_uv;
out vec2 srcPx;
out vec3 shredNormal;
flat out int pieceId;
flat out vec2 shredLook;

const vec2 CORNERS[6] = vec2[6](vec2(0, 0), vec2(1, 0), vec2(0, 1),
                                vec2(0, 1), vec2(1, 0), vec2(1, 1));

vec3 rot(vec4 q, vec3 v) {
    vec3 twice = 2.0 * cross(q.xyz, v);
    return v + q.w * twice + cross(q.xyz, twice);
}

void main() {
    int cell = gl_VertexID / 6;
    vec2 st = (vec2(cell % 8, cell / 8) + CORNERS[gl_VertexID % 6]) / 8.0;
    srcPx = mix(shredBox.xy, shredBox.zw, st);
    vec2 q = srcPx - shredRest.xy;
    float d = dot(q, shredBend.yz);
    vec3 local = vec3(q, 0.5 * shredBend.x * d * d);
    vec3 nl = normalize(vec3(-shredBend.x * d * shredBend.yz, 1.0));
    vec3 world = shredPlace.xyz + rot(shredTurn, local);
    shredNormal = rot(shredTurn, nl);

    float w = (clawView.z + world.z) / clawView.z;
    vec2 screen = clawView.xy + (world.xy - clawView.xy) / w;
    vec2 tuv = (screen / hypr_size - hypr_domain.xy) / hypr_domain.zw;
    hypr_uv = tuv;
    gl_Position = vec4((tuv * 2.0 - 1.0) * w, 0.0, w);
    pieceId = int(shredRest.z + 0.5);
    shredLook = vec2(shredRest.w, shredPlace.w);
}
