layout(location = 0) in vec4 position_uv;
out vec2 hypr_uv;
out vec2 layer_px;
void main() {
    vec2 target = (position_uv.xy - hypr_domain.xy) / hypr_domain.zw;
    hypr_uv = target;
    layer_px = position_uv.zw * layer_data.xy;
    gl_Position = vec4(target * 2.0 - 1.0, 0.0, 1.0);
}
