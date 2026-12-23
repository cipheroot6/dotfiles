precision highp float;
precision highp int;

flat in vec2 rotation_source_cos_sin;
flat in vec2 rotation_destination_cos_sin;
layout(location = 0) out vec4 color;

bool inside(vec2 p) {
    return all(greaterThanEqual(p, vec2(0.0))) && all(lessThanEqual(p, hypr_target_size));
}

vec2 inverse_rotation(vec2 p, vec2 cos_sin) {
    vec2 center = vec2(hypr_target_size.x * 0.5,
                       hypr_target_size.y + 2.0 * hypr_target_size.x);
    vec2 relative = p - center;
    return vec2(cos_sin.x * relative.x + cos_sin.y * relative.y,
                -cos_sin.y * relative.x + cos_sin.x * relative.y) + center;
}

vec2 uv(vec2 p) {
    return p / hypr_target_size;
}

vec4 wall(highp sampler2D image, vec2 p, float radius) {
    vec2 q = clamp(uv(p), vec2(0.0), vec2(1.0));
    if (radius <= 0.0) return textureLod(image, q, 0.0);
    vec4 sum = textureLod(image, q, 0.0) * 4.0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            if (x == 0 && y == 0) continue;
            vec2 offset = vec2(float(x), float(y)) * radius / (2.0 * hypr_target_size);
            sum += textureLod(image, clamp(q + offset, vec2(0.0), vec2(1.0)), 0.0);
        }
    }
    return sum / 28.0;
}

float coverage_at(highp sampler2D bottom, highp sampler2D windows,
                  highp sampler2D shell, ivec2 texel, ivec2 extent) {
    ivec2 point = clamp(texel, ivec2(0), extent - ivec2(1));
    float a_bottom = texelFetch(bottom, point, 0).a;
    float a_windows = texelFetch(windows, point, 0).a;
    float a_top = texelFetch(shell, point, 0).a;
    return 1.0 - (1.0 - a_bottom) * (1.0 - a_windows) * (1.0 - a_top);
}

float scene_coverage(highp sampler2D bottom, highp sampler2D windows,
                     highp sampler2D shell, vec2 p) {
    ivec2 extent = textureSize(shell, 0);
    vec2 texel_position = p * vec2(extent) / hypr_target_size - 0.5;
    ivec2 lower = ivec2(floor(texel_position));
    vec2 fraction = fract(texel_position);
    float top_left = coverage_at(bottom, windows, shell, lower, extent);
    float top_right = coverage_at(bottom, windows, shell, lower + ivec2(1, 0), extent);
    float bottom_left = coverage_at(bottom, windows, shell, lower + ivec2(0, 1), extent);
    float bottom_right = coverage_at(bottom, windows, shell, lower + ivec2(1, 1), extent);
    return mix(mix(top_left, top_right, fraction.x),
               mix(bottom_left, bottom_right, fraction.x), fraction.y);
}
vec4 still_scene(highp sampler2D shell, highp sampler2D bottom,
                 highp sampler2D windows, highp sampler2D original_wall,
                 vec2 local, vec2 p, bool use_b) {
    vec4 scene = textureLod(shell, uv(local), 0.0);
    vec3 wallpaper = textureLod(original_wall, uv(local), 0.0).rgb;
    float coverage = scene_coverage(bottom, windows, shell, local);
    vec3 background = textureLod(sourceWall, uv(p), 0.0).rgb;
    if (use_b && !hypr_workspace_same_wallpaper) background = wallpaper;
    vec3 foreground = max(scene.rgb - wallpaper * (1.0 - coverage), vec3(0.0));
    return vec4(foreground + background * (1.0 - coverage), 1.0);
}

vec3 scene_rgb(highp sampler2D image, vec2 local) {
    return textureLod(image, uv(local), 0.0).rgb;
}

vec3 still_wall(highp sampler2D image, vec2 p) {
    return textureLod(image, uv(p), 0.0).rgb;
}

vec4 still_gap() {
    return vec4(still_wall(sourceWall, hypr_uv * hypr_target_size), 1.0);
}

vec4 compose_still(vec2 local, vec2 p, bool use_b) {
    if (use_b) {
        return still_scene(destinationImage, destinationBottom, destinationWindows,
                           destinationWall, local, p, true);
    }
    return still_scene(sourceImage, sourceBottom, sourceWindows, sourceWall, local, p, false);
}

vec3 content_rgb(vec2 local, bool use_b) {
    if (use_b) return scene_rgb(destinationImage, local);
    return scene_rgb(sourceImage, local);
}

void main() {
    vec2 p = hypr_uv * hypr_target_size;
    if (hypr_progress <= 0.0 || hypr_progress >= 1.0) {
        vec3 endpoint = hypr_progress <= 0.0
            ? textureLod(sourceImage, uv(p), 0.0).rgb
            : textureLod(destinationImage, uv(p), 0.0).rgb;
        color = vec4(endpoint, 1.0);
        return;
    }

    vec2 a = inverse_rotation(p, rotation_source_cos_sin);
    vec2 b = inverse_rotation(p, rotation_destination_cos_sin);
    bool in_a = inside(a);
    bool in_b = inside(b);
    if (in_a || in_b) {
        bool use_b = in_b && !in_a;
        vec2 local = use_b ? b : a;
        if (gap_fill_style == 3) {
            color = compose_still(local, p, use_b);
        } else {
            color = vec4(content_rgb(local, use_b), 1.0);
        }
        return;
    }

    if (gap_fill_style == 1) {
        color = vec4(gap_fill_color.rgb * gap_fill_color.a, gap_fill_color.a);
        return;
    }
    if (gap_fill_style == 3) {
        color = still_gap();
        return;
    }

    vec2 edge_a = clamp(a, vec2(0.0), hypr_target_size);
    vec2 edge_b = clamp(b, vec2(0.0), hypr_target_size);
    float distance_a = length(a - edge_a);
    float distance_b = length(b - edge_b);
    float across = distance_a / max(distance_a + distance_b, 0.0001);
    float mix_amount = smoothstep(0.0, 1.0, across);
    if (gap_fill_style == 0) {
        float incoming_edge = hypr_direction > 0.0 ? 0.0 : hypr_target_size.x;
        float taper = 4.0 * hypr_progress * (1.0 - hypr_progress);
        vec2 bridge = mix(edge_b, vec2(incoming_edge, 0.0), (1.0 - across) * taper);
        color = vec4(mix(textureLod(sourceWall, uv(edge_a), 0.0).rgb,
                         textureLod(destinationWall, uv(bridge), 0.0).rgb, mix_amount), 1.0);
    } else {
        float fade_a = smoothstep(0.0, hypr_target_size.x * 0.15, distance_a);
        float fade_b = smoothstep(0.0, hypr_target_size.x * 0.15, distance_b);
        vec2 expanded_a = mix(edge_a, (a - hypr_target_size * 0.5) / 1.5 + hypr_target_size * 0.5, fade_a);
        vec2 expanded_b = mix(edge_b, (b - hypr_target_size * 0.5) / 1.5 + hypr_target_size * 0.5, fade_b);
        color = vec4(mix(wall(sourceWall, expanded_a, gap_fill_blur * fade_a).rgb,
                         wall(destinationWall, expanded_b, gap_fill_blur * fade_b).rgb, mix_amount), 1.0);
    }
}
