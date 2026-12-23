layout(location = 0) in float generated_shift;
out vec2 hypr_uv;
out float generated_value;

void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    hypr_uv = p;
    generated_value = generated_shift;
    gl_Position = vec4(p * 2.0 - 1.0 + vec2(generated_shift, 0.0), 0.0, 1.0);
}
