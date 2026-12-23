#include <array>
#include <string>
#include <string_view>

#include "Package.hpp"

namespace hyprimate::shader {
    std::string_view default_vertex() noexcept {
        return R"(out vec2 hypr_uv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    hypr_uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";
    }
    std::string shader_source(const Package &package, std::string_view body, bool vertex,
        std::string_view field_helpers) {
        std::string source = R"(#version 300 es
precision highp float;
precision highp int;
uniform float hypr_progress, hypr_elapsed, hypr_delta, hypr_duration, hypr_scale, hypr_direction;
uniform vec2 hypr_size, hypr_target_size, hypr_pointer;
uniform vec4 hypr_seed, hypr_source_uv, hypr_domain, hypr_destination_uv;
uniform vec4 hypr_geometry, hypr_previous_geometry, hypr_velocity;
uniform int hypr_event, hypr_iteration, hypr_iterations;
uniform bool hypr_pointer_valid, hypr_fullscreen, hypr_held, hypr_settling, hypr_blur_mask;
vec4 hypr_premultiply(vec4 c) { return vec4(c.rgb * c.a, c.a); }
vec4 hypr_unpremultiply(vec4 c) { return vec4(c.a > 0.0 ? c.rgb / c.a : vec3(0.0), c.a); }
)";
        if (package.window_lifecycle || package.workspace_capture.profile != WorkspaceCaptureProfile::Legacy)
            source += "precision highp sampler2D;\n";
        if (package.window_lifecycle)
            source += R"(uniform vec4 hypr_window_body, hypr_window_goal_body;
uniform vec2 hypr_window_cursor, hypr_drag_velocity;
uniform bool hypr_window_cursor_valid, hypr_drag_velocity_valid;
uniform sampler2D hypr_lower_scene;
uniform bool hypr_lower_scene_available;
uniform vec4 hypr_lower_scene_uv;
uniform float hypr_window_rounding;
uniform float hypr_window_rounding_power;
float hypr_window_rounding_coverage(vec2 uv) {
    float radius = hypr_window_rounding;
    if (radius <= 0.0) return 1.0;
    vec2 fullSize = hypr_size;
    vec2 p = abs(uv * fullSize - fullSize * 0.5) - (fullSize * 0.5 - radius) + 1.0 / fullSize;
    if (p.x + p.y <= radius) return 1.0;
    float power = hypr_window_rounding_power;
    float distance = pow(pow(p.x, power) + pow(p.y, power), 1.0 / power);
    const float smoothing = 3.14159265 / 5.34665793;
    return 1.0 - smoothstep(0.0, 1.0, (distance - radius + smoothing) / (2.0 * smoothing));
}
)";
        if (package.workspace_capture.profile == WorkspaceCaptureProfile::Legacy) {
            source += R"(uniform sampler2D hypr_source, hypr_destination;
)";
            if (package.window_lifecycle) {
                source += R"(
uniform ivec2 hypr_snapshot_backing, hypr_snapshot_crop_origin;
uniform vec4 hypr_snapshot_rect;
bool hypr_snapshot_local(ivec2 pixel, ivec2 size, out ivec2 local) {
    ivec2 bounded = min(pixel, hypr_snapshot_backing - ivec2(1));
    local = bounded - hypr_snapshot_crop_origin;
    return !any(lessThan(local, ivec2(0))) && !any(greaterThanEqual(local, size));
}
void hypr_snapshot_plan(vec2 uv, out ivec2 i, out vec2 f) {
    // Clamp in backing coordinates before looking up the authorized crop.
    // Only a host-proven isolated crop may enable transparent exterior taps.
    vec2 p = clamp(hypr_snapshot_rect.xy + uv * hypr_snapshot_rect.zw - vec2(0.5),
        vec2(0.0), vec2(hypr_snapshot_backing - ivec2(1)));
    i = ivec2(p);
    f = p - vec2(i);
}
vec4 hypr_snapshot_mix(vec4 a, vec4 b, vec4 c, vec4 d, vec2 f) {
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}
)";
            }
            source += R"(
bool hypr_source_contains(vec2 uv) {
    return !any(lessThan(uv, vec2(0.0))) && !any(greaterThan(uv, vec2(1.0)));
}
vec2 hypr_source_coordinate(vec2 uv, ivec2 size) {
    vec2 half_texel = 0.5 / vec2(size);
    vec2 lo = hypr_source_uv.xy + half_texel;
    vec2 hi = max(lo, hypr_source_uv.xy + hypr_source_uv.zw - half_texel);
    return clamp(hypr_source_uv.xy + uv * hypr_source_uv.zw, lo, hi);
}
)";
            const auto sample_helper = [&](bool named) {
                const std::string_view sampler = named ? "src" : "hypr_source";
                const std::string_view suffix = named ? "_named" : "";
                if (package.window_lifecycle) {
                    source += "vec4 hypr_snapshot_texel";
                    source += suffix;
                    source += named ? "(lowp sampler2D src, ivec2 pixel) {\n" : "(ivec2 pixel) {\n";
                    source += "    ivec2 local;\n    if (!hypr_snapshot_local(pixel, textureSize(";
                    source += sampler;
                    source += ", 0), local)) return vec4(0.0);\n    return texelFetch(";
                    source += sampler;
                    source += ", local, 0);\n}\n";
                }
                source += named ? "vec4 hypr_sample_source(lowp sampler2D src, vec2 uv) {\n" :
                                  "vec4 hypr_sample_source(vec2 uv) {\n";
                source += "    if (!hypr_source_contains(uv)) return vec4(0.0);\n";
                if (package.window_lifecycle) {
                    source += R"(    if (hypr_snapshot_backing.x > 0) {
        ivec2 i;
        vec2 f;
        hypr_snapshot_plan(uv, i, f);
)";
                    const auto tap = [&](std::string_view offset) {
                        source += "hypr_snapshot_texel";
                        source += suffix;
                        source += '(';
                        if (named) source += "src, ";
                        source += "i";
                        source += offset;
                        source += ')';
                    };
                    source += "        return hypr_snapshot_mix(";
                    tap("");
                    source += ", ";
                    tap(" + ivec2(1, 0)");
                    source += ", ";
                    tap(" + ivec2(0, 1)");
                    source += ", ";
                    tap(" + ivec2(1, 1)");
                    source += ", f);\n    }\n";
                }
                source += "    vec2 mapped = hypr_source_coordinate(uv, textureSize(";
                source += sampler;
                source += ", 0));\n    return ";
                source += vertex ? "textureLod(" : "texture(";
                source += sampler;
                source += vertex ? ", mapped, 0.0);\n}\n" : ", mapped);\n}\n";
            };
            sample_helper(false);
            sample_helper(true);
            if (!vertex) source += R"(
in vec2 hypr_uv;
vec2 hypr_window_uv() { return hypr_domain.xy + hypr_uv * hypr_domain.zw; }
)";
        source += R"(vec4 hypr_sample_destination(vec2 uv) {
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec4(0.0);
    return textureLod(hypr_destination, hypr_destination_uv.xy + uv * hypr_destination_uv.zw, 0.0);
}
)";
        } else if (!vertex) {
            source += "in vec2 hypr_uv;\nvec2 hypr_window_uv() { return hypr_domain.xy + hypr_uv * hypr_domain.zw; }\n";
        }
        const auto &env = package.environment;
        if (env.used())
            source += R"(
uniform vec2 hypr_output_size, hypr_output_origin;
uniform vec4 hypr_output_rect;
vec2 hypr_environment_uv(vec2 windowUv) { return hypr_output_rect.xy + windowUv * hypr_output_rect.zw; }
bool hypr_inside_output(vec2 uv) {
    return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0)));
}
)";
        if (env.original)
            source += R"(
uniform sampler2D hypr_wallpaper_original;
uniform bool hypr_wallpaper_original_available;
uniform vec4 hypr_wallpaper_uv;
vec4 hypr_sample_wallpaper_original(vec2 uv) {
    if (!hypr_wallpaper_original_available || !hypr_inside_output(uv)) return vec4(0.0);
    vec2 imageUv = hypr_wallpaper_uv.xy + uv * hypr_wallpaper_uv.zw;
    return hypr_inside_output(imageUv) ? textureLod(hypr_wallpaper_original, imageUv, 0.0) : vec4(0.0);
}
)";
        if (env.processed)
            source += R"(
uniform sampler2D hypr_wallpaper_processed;
uniform bool hypr_wallpaper_processed_available;
vec4 hypr_sample_wallpaper_processed(vec2 uv) {
    if (!hypr_wallpaper_processed_available || !hypr_inside_output(uv)) return vec4(0.0);
    return textureLod(hypr_wallpaper_processed, uv, 0.0);
}
)";
        if (env.sample_state)
            source +=
                "uniform sampler2D hypr_environment_state; uniform bool "
                "hypr_environment_state_available;\n";
        if (env.interactions) {
            source += "uniform int hypr_interaction_count; uniform vec4 hypr_interactions[" +
                      std::to_string(MAX_INTERACTIONS * 4) + "];\n";
            if (!env.channel.empty())
                source +=
                    "uniform sampler2D hypr_disturbances; uniform bool "
                    "hypr_disturbances_available;\n";
        }
        constexpr std::array<std::string_view, 6> types{
            "float", "int", "bool", "vec2", "vec3", "vec4"};
        for (const auto &p : package.parameters) {
            const auto type = static_cast<unsigned>(p.initial.type);
            if (type < types.size())
                source += "uniform " + std::string(types[type]) + " " + p.name + ";\n";
        }
        source.append(field_helpers);
        if (!field_helpers.empty()) source += '\n';
        if (!vertex && field_helpers.find("hypr_physical_origin") != std::string_view::npos)
            source += "vec2 hypr_physical_window_uv() { vec2 pixel = gl_FragCoord.xy + "
                      "hypr_physical_origin; return (pixel - hypr_physical_source.xy) / "
                      "hypr_physical_source.zw; }\n";
        source += "#line 1\n";
        source.append(body);
        return source;
    }
}  // namespace hyprimate::shader
