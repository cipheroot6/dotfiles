layout(location = 0) in vec2 corner;
layout(location = 1) in vec4 relative_rect;
layout(location = 2) in vec4 pivot_angle;
layout(location = 3) in vec4 uv_rect;
out vec2 hypr_uv;
out vec2 layer_px;
void main() {
    vec2 relative = vec2(corner.x < 0.0 ? relative_rect.x : relative_rect.z,
                         corner.y < 0.0 ? relative_rect.y : relative_rect.w);
    float c = cos(pivot_angle.z), s = sin(pivot_angle.z);
    vec2 rotated = vec2(relative.x * c - relative.y * s, relative.x * s + relative.y * c);
    vec2 position = pivot_angle.xy + rotated * output_inverse_size;
    vec2 target = (position - hypr_domain.xy) / hypr_domain.zw;
    hypr_uv = target;
    vec2 uv = vec2(corner.x < 0.0 ? uv_rect.x : uv_rect.z,
                   corner.y < 0.0 ? uv_rect.y : uv_rect.w);
    layer_px = uv * layer_data.xy;
    gl_Position = vec4(target * 2.0 - 1.0, 0.0, 1.0);
}
