layout(location = 0) in vec4 position_uv;
out vec2 hypr_uv;
out vec2 tex_uv;
void main() {
    // Preserve the native normalized coordinates wherever the backing axis is exact.
    vec2 target = position_uv.xy * (layer_data.xy / hypr_target_size);
    hypr_uv = target;
    tex_uv = position_uv.zw;
    gl_Position = vec4(target * 2.0 - 1.0, 0.0, 1.0);
    if (standing_present == 0 && gl_VertexID >= 6)
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
}
