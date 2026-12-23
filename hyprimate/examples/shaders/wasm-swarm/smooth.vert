layout(location = 0) in vec2 position;
out vec2 hypr_uv;
void main() {
    float standingAt = min(layer_data.z, hypr_target_size.x);
    hypr_uv = vec2(mix(standingAt, hypr_target_size.x, position.x) / hypr_target_size.x, position.y);
    gl_Position = vec4(hypr_uv * 2.0 - 1.0, 0.0, 1.0);
}
