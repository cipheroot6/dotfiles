layout(location = 0) in vec2 corner;
layout(location = 1) in vec4 position_rect;
layout(location = 2) in vec4 uv_rect;
out vec2 hypr_uv;
out vec2 tex_uv;
void main() {
    vec2 position = vec2(corner.x < 0.0 ? position_rect.x : position_rect.z,
                         corner.y < 0.0 ? position_rect.y : position_rect.w);
    vec2 target = position * (layer_data.xy / hypr_target_size);
    hypr_uv = target;
    tex_uv = vec2(corner.x < 0.0 ? uv_rect.x : uv_rect.z,
                  corner.y < 0.0 ? uv_rect.y : uv_rect.w);
    gl_Position = vec4(target * 2.0 - 1.0, 0.0, 1.0);
}
