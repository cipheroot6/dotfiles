out highp vec2 hypr_uv;

const vec2 positions[6] = vec2[6](
    vec2(-0.88, -0.58), vec2(-0.12, -0.58), vec2(-0.50, 0.58),
    vec2(0.12, -0.58), vec2(0.88, -0.58), vec2(0.50, 0.58));

void main() {
    gl_Position = vec4(positions[gl_VertexID], 0.0, 1.0);
    hypr_uv = gl_Position.xy * 0.5 + 0.5;
}
