out vec2 hypr_uv;
flat out int panel;

const vec2 corners[6] = vec2[6](vec2(0, 0), vec2(1, 0), vec2(0, 1),
                             vec2(0, 1), vec2(1, 0), vec2(1, 1));

void main() {
    panel = gl_VertexID / 6;
    hypr_uv = corners[gl_VertexID % 6];
    vec2 lo = panel == 0 ? vec2(-0.75, -0.75) : vec2(-0.40, -0.52);
    vec2 hi = panel == 0 ? vec2(0.40, 0.52) : vec2(0.75, 0.75);
    float depth = (hypr_progress - 0.5) * (panel == 0 ? 1.0 : -1.0);
    gl_Position = vec4(mix(lo, hi, hypr_uv), depth, 1.0);
}
