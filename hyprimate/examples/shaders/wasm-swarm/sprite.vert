layout(location = 0) in vec2 corner;
layout(location = 1) in vec4 position_rect;
layout(location = 2) in vec4 relative_tile;
layout(location = 3) in vec4 sizing;
layout(location = 4) in vec4 orientation;
layout(location = 5) in vec4 atlas_mapping;
out vec2 hypr_uv;
out highp vec2 tex_uv;
flat out highp vec4 sprite_bounds;
void main() {
    vec2 position = vec2(corner.x < 0.0 ? position_rect.x : position_rect.z,
                         corner.y < 0.0 ? position_rect.y : position_rect.w);
    vec2 target = position * (layer_data.xy / hypr_target_size);
    hypr_uv = target;
    if (orientation.y >= 1.0) {
        tex_uv = vec2(atlas_mapping.x, 0.5);
        sprite_bounds = vec4(0.0, 0.0, 1.0, 1.0);
    } else {
        float side = 0.0;
        if (sizing.x > 0.0 && sizing.z > 0.0 && sizing.w > 0.0) {
            if (orientation.y == 0.0) {
                side = min(sizing.x / sizing.z, 1e9);
            } else {
                float loose = log(sizing.x) - log(sizing.z);
                float whole = sizing.y > 0.0
                    ? max(loose, log(1.06) + log(sizing.y) - log(sizing.w)) : loose;
                side = exp(min(mix(loose, whole, clamp(orientation.y, 0.0, 1.0)), log(1e9)));
            }
        }
        if (!(side > 0.0) || isinf(side) || isnan(side)) {
            tex_uv = vec2(0.0);
            sprite_bounds = vec4(0.0);
            gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
            return;
        }
        vec2 offset = relative_tile.xy + (corner + 1.0) * 0.5 * relative_tile.zw;
        float c = cos(orientation.x), s = sin(orientation.x);
        vec2 frame = orientation.zw + vec2(c * offset.x + s * offset.y,
                                           -s * offset.x + c * offset.y) / side;
        tex_uv = atlas_mapping.xz + frame * atlas_mapping.yw;
        sprite_bounds = vec4(atlas_mapping.xz - (1.0 / 192.0) * atlas_mapping.yw,
                             atlas_mapping.xz + (1.0 + 1.0 / 192.0) * atlas_mapping.yw);
        if (any(isnan(tex_uv)) || any(isinf(tex_uv))) {
            tex_uv = vec2(0.0);
            gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
            return;
        }
    }
    gl_Position = vec4(target * 2.0 - 1.0, 0.0, 1.0);
}
