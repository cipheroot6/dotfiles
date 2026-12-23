layout(location = 0) in vec2 offset;
flat out int card;
out vec2 hypr_uv;

const vec2 corners[4] = vec2[4](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(1, 1));

void main() {
    card = gl_InstanceID;
    hypr_uv = corners[gl_VertexID];
    gl_Position = vec4(offset + vec2(0.19, 0.26) * hypr_uv, 0.0, 1.0);
}
