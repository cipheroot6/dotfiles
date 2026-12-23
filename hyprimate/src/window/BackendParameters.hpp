#pragma once

// Parameter mapping for the backend migration contract: existing
// `window.options.<style>.*` / `workspace.options.<style>.*` values are mapped
// onto the bundled package's declared parameters by name. Names a package
// does not declare are ignored and unmapped parameters keep their package
// defaults, so existing user configs keep working unchanged when a style is
// switched to the package backend. Explicit `effect_parameters` JSON wins
// over mapped values for the names it sets.

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "config_settings_generated.hpp"
#include "shader/BackendSelection.hpp"
#include "shader/Package.hpp"
#include "shader/PackageSelection.hpp"

namespace hyprimate::backend {
    using NamedValues = std::vector<std::pair<std::string, shader::Value>>;

    inline shader::Value vec4_value(const std::array<float, 4> &components) {
        shader::Value result;
        result.type = shader::ValueType::Vec4;
        result.numbers = components;
        return result;
    }
    inline shader::Value vec3_value(const std::array<float, 3> &components) {
        shader::Value result;
        result.type = shader::ValueType::Vec3;
        result.numbers = {components[0], components[1], components[2], 0.F};
        return result;
    }
    // Config colors are 0xAARRGGBB; packages declare vec4 RGBA floats.
    inline shader::Value color_value(std::uint32_t color) {
        constexpr float scale = 1.F / 255.F;
        return vec4_value({static_cast<float>((color >> 16) & 0xffU) * scale,
            static_cast<float>((color >> 8) & 0xffU) * scale,
            static_cast<float>(color & 0xffU) * scale,
            static_cast<float>((color >> 24) & 0xffU) * scale});
    }
    inline shader::Value enum_value(auto value) {
        return int_value(static_cast<int>(value));
    }

    namespace detail {
        inline void put(NamedValues &out, std::string name, shader::Value value) {
            out.emplace_back(std::move(name), value);
        }
        inline std::string format_number(float value) {
            if (!std::isfinite(value)) value = 0.F;
            char buffer[32];
            const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
            return {buffer, result.ptr};
        }
        inline std::string serialize(const shader::Value &value) {
            switch (value.type) {
                case shader::ValueType::Float: return format_number(value.numbers[0]);
                case shader::ValueType::Int: return std::to_string(value.integer);
                case shader::ValueType::Bool: return value.integer != 0 ? "true" : "false";
                case shader::ValueType::Vec2:
                    return "[" + format_number(value.numbers[0]) + "," +
                        format_number(value.numbers[1]) + "]";
                case shader::ValueType::Vec3:
                    return "[" + format_number(value.numbers[0]) + "," +
                        format_number(value.numbers[1]) + "," + format_number(value.numbers[2]) +
                        "]";
                case shader::ValueType::Vec4:
                    return "[" + format_number(value.numbers[0]) + "," +
                        format_number(value.numbers[1]) + "," + format_number(value.numbers[2]) +
                        "," + format_number(value.numbers[3]) + "]";
            }
            return "0";
        }
        // Top-level keys of a JSON object text, for explicit-wins merging.
        // Malformed text yields the keys seen so far; parameter_values()
        // remains the authority that rejects malformed overrides.
        inline std::vector<std::string> json_keys(std::string_view text) {
            std::vector<std::string> keys;
            int depth = 0;
            std::size_t start = 0;
            bool in_string = false;
            bool escaped = false;
            for (std::size_t i = 0; i < text.size(); ++i) {
                const char ch = text[i];
                if (in_string) {
                    if (escaped) {
                        escaped = false;
                    } else if (ch == '\\') {
                        escaped = true;
                    } else if (ch == '"') {
                        in_string = false;
                        if (depth == 1) {
                            std::size_t colon = i + 1;
                            while (colon < text.size() &&
                                   (text[colon] == ' ' || text[colon] == '\t' ||
                                       text[colon] == '\n' || text[colon] == '\r'))
                                ++colon;
                            if (colon < text.size() && text[colon] == ':')
                                keys.emplace_back(text.substr(start + 1, i - start - 1));
                        }
                    }
                    continue;
                }
                if (ch == '"') {
                    in_string = true;
                    start = i;
                } else if (ch == '{' || ch == '[') {
                    ++depth;
                } else if (ch == '}' || ch == ']') {
                    --depth;
                }
            }
            return keys;
        }
    }  // namespace detail

    // Builds the final parameter JSON for a backend-driven package request:
    // package defaults, then explicit effect_parameters, then mapped
    // existing-config values for names the explicit JSON did not set.
    // Returns nullopt when the package cannot even be loaded; callers then
    // pass the explicit JSON through and let normal preparation fail (and
    // fall back to native) with its own error.
    inline std::optional<std::string> mapped_parameters_json(std::string_view selector,
        const NamedValues &mapped, std::string_view explicit_json) {
        const auto resolved = shader::resolve_package_selection(selector);
        if (!resolved) return std::nullopt;
        const auto package = shader::load_package(*resolved);
        if (!package) return std::nullopt;
        auto values = shader::parameter_values(*package, explicit_json);
        if (!values) return std::nullopt;
        const auto explicit_keys = detail::json_keys(explicit_json);
        const auto explicit_set = [&](const std::string &name) {
            return std::ranges::contains(explicit_keys, name);
        };
        for (const auto &[name, value] : mapped) {
            if (!explicit_set(name)) apply_named_parameter(*package, *values, name, value);
        }
        std::string result = "{";
        for (std::size_t i = 0; i < package->parameters.size(); ++i) {
            if (i != 0) result += ",";
            result += "\"" + package->parameters[i].name +
                "\":" + detail::serialize(values->at(i));
        }
        result += "}";
        return result;
    }

    // Existing-config values for the bundled package of `style`/`which`.
    // Only names the bundled packages declare are listed; anything else in
    // the config keeps its native meaning and is ignored here.
    inline NamedValues window_parameters(const config::SConfig &config, config::Style style,
        Case which) {
        using namespace config;
        using detail::put;
        NamedValues out;
        switch (style) {
            case Style::Liquid: {
                const auto &liquid = config.liquid;
                if (which == Case::Open) {
                    put(out, "open_strength", real_value(liquid.open.strength));
                    put(out, "open_elasticity", real_value(liquid.open.elasticity));
                    put(out, "open_momentum", real_value(liquid.open.momentum));
                    put(out, "open_color", color_value(liquid.open.color));
                    put(out, "emerge_drag", real_value(liquid.open.emergeDrag));
                    put(out, "natural_timing", bool_value(liquid.open.duration < 0));
                } else if (which == Case::Close) {
                    put(out, "close_strength", real_value(liquid.close.strength));
                    put(out, "close_elasticity", real_value(liquid.close.elasticity));
                    put(out, "close_momentum", real_value(liquid.close.momentum));
                    put(out, "close_color", color_value(liquid.close.color));
                    put(out, "close_splash", bool_value(liquid.close.splash));
                    put(out, "natural_timing", bool_value(liquid.close.duration < 0));
                } else {
                    put(out, "movement_strength", real_value(liquid.movement.strength));
                    put(out, "movement_viscosity", real_value(liquid.movement.viscosity));
                    put(out, "movement_elasticity", real_value(liquid.movement.elasticity));
                    put(out, "movement_momentum", real_value(liquid.movement.momentum));
                    put(out, "movement_variation", real_value(liquid.movement.variation));
                }
                break;
            }
            case Style::Paper: {
                const auto &paper = config.paper;
                if (which == Case::Open || which == Case::Close) {
                    const auto &transition = which == Case::Open ? paper.open : paper.close;
                    put(out, "crumpliness", real_value(transition.crumpliness));
                    put(out, "shading", real_value(transition.shading));
                    put(out, "variation", real_value(transition.variation));
                    put(out, "fold_density", real_value(transition.foldDensity));
                    put(out, "paper_stiffness", real_value(transition.paperStiffness));
                    put(out, "crumple_size", real_value(transition.crumpleSize));
                    put(out, "crumple_origin", enum_value(transition.crumpleOrigin));
                    put(out, "force_direction", enum_value(transition.forceDirection));
                    put(out, "rotation_intensity", real_value(transition.rotationIntensity));
                    put(out, "settling", real_value(transition.settling));
                    put(out, "simulation_quality", enum_value(transition.simulationQuality));
                    put(out, "duration_ms", real_value(transition.duration));
                    if (which == Case::Open) {
                        put(out, "unfold_tension", real_value(transition.unfoldTension));
                        put(out, "crease_persistence", real_value(transition.creasePersistence));
                    }
                } else {
                    const auto &shared = paper.shared;
                    put(out, "flutter_air_resistance", real_value(paper.move.flutter.airResistance));
                    put(out, "flutter_intensity", real_value(paper.move.flutter.intensity));
                    put(out, "flutter_frequency", real_value(paper.move.flutter.frequency));
                    put(out, "flutter_lift", real_value(paper.move.flutter.lift));
                    put(out, "flutter_torsion", real_value(paper.move.flutter.torsion));
                    put(out, "glide_friction", real_value(paper.move.glide.friction));
                    put(out, "glide_corner_lift", real_value(paper.move.glide.cornerLift));
                    put(out, "glide_edge_curl", real_value(paper.move.glide.edgeCurl));
                    put(out, "glide_shadow_separation", real_value(paper.move.glide.shadowSeparation));
                    put(out, "move_style", enum_value(paper.move.style));
                    put(out, "stiffness", real_value(shared.stiffness));
                    put(out, "inertia", real_value(shared.inertia));
                    put(out, "settle_damping", real_value(shared.settleDamping));
                    put(out, "shading", real_value(shared.shading));
                    if (which == Case::Resize) {
                        put(out, "resize_fold_intensity", real_value(paper.resize.foldIntensity));
                        put(out, "resize_curl_intensity", real_value(paper.resize.curlIntensity));
                        put(out, "resize_crease_density", real_value(paper.resize.creaseDensity));
                    }
                }
                break;
            }
            case Style::Cloth: {
                const auto &cloth = config.cloth;
                if (which == Case::Move || which == Case::Resize) {
                    put(out, "strength", real_value(cloth.movement.strength));
                    put(out, "springiness", real_value(cloth.movement.springiness));
                    put(out, "gravity", real_value(cloth.movement.gravity));
                    put(out, "flutter", real_value(cloth.movement.flutter));
                    put(out, "shading", real_value(cloth.movement.shading));
                    put(out, "shine", real_value(cloth.movement.shine));
                    put(out, "variation", real_value(cloth.movement.variation));
                } else {
                    const auto &transition = which == Case::Open ? cloth.open : cloth.close;
                    put(out, "flutter", real_value(transition.flutter));
                    put(out, "shading", real_value(transition.shading));
                    put(out, "shine", real_value(transition.shine));
                    put(out, "variation", real_value(transition.variation));
                }
                break;
            }
            case Style::Bubble: {
                const auto &bubble = config.bubble;
                if (which == Case::Move) {
                    put(out, "movement_strength", real_value(bubble.movement.strength));
                    put(out, "movement_microbubbles", real_value(bubble.movement.microbubbles));
                    put(out, "movement_trail", real_value(bubble.movement.trail));
                    put(out, "movement_shape", enum_value(bubble.movement.shape));
                    put(out, "movement_roundness", real_value(bubble.movement.roundness));
                    put(out, "movement_shape_speed", real_value(bubble.movement.shapeSpeed));
                    put(out, "movement_transparency", real_value(bubble.movement.transparency));
                } else if (which == Case::Open) {
                    put(out, "open_count", int_value(bubble.open.count));
                    put(out, "open_birth_rate", real_value(bubble.open.birthRate));
                    put(out, "open_size_variation", real_value(bubble.open.sizeVariation));
                    put(out, "open_growth_variation", real_value(bubble.open.growthVariation));
                    put(out, "open_interaction", real_value(bubble.open.interaction));
                    put(out, "open_damping", real_value(bubble.open.damping));
                    put(out, "open_buoyancy", real_value(bubble.open.buoyancy));
                    put(out, "open_linger", real_value(bubble.open.linger));
                }
                break;
            }
            case Style::Burn: {
                const auto &burn = config.burn;
                put(out, "variation", real_value(burn.shared.variation));
                put(out, "fragment_density", real_value(burn.shared.fragmentDensity));
                put(out, "ember_density", real_value(burn.shared.emberDensity));
                put(out, "wind_direction", real_value(burn.shared.windDirection));
                put(out, "wind_strength", real_value(burn.shared.windStrength));
                put(out, "gravity_strength", real_value(burn.shared.gravityStrength));
                put(out, "scorch_lifetime", real_value(burn.shared.scorchLifetime));
                put(out, "healing_duration", real_value(burn.shared.healingDuration));
                if (which == Case::Move || which == Case::Resize)
                    put(out, "smoke_density", real_value(burn.movement.smokeDensity));
                if (which == Case::Close) {
                    put(out, "closing", enum_value(burn.close.closingStyle));
                    put(out, "debris_direction", enum_value(burn.close.debrisDirection));
                    put(out, "curl", real_value(burn.close.curlIntensity));
                }
                break;
            }
            case Style::Construction: {
                // The unified guest needs one transport across the lifecycle,
                // so map the movement variant onto every event. The Variant
                // codes match the package transport parameter (0 native
                // opt-out, 1 crew carry, 2 crane, 3 piece by piece).
                const auto &construction = config.construction;
                put(out, "worker_size", real_value(construction.shared.workerSize));
                put(out, "transport", enum_value(construction.movement.variant));
                break;
            }
            case Style::Smoke:
            case Style::Swarm:
            case Style::Shader:
                break;
        }
        return out;
    }

    // Existing workspace-config values for the bundled workspace package.
    inline NamedValues workspace_parameters(const config::SWorkspaceSettings &settings) {
        using namespace config;
        using detail::put;
        NamedValues out;
        switch (settings.style) {
            case WorkspaceStyle::Rotation:
                put(out, "gap_fill_style", enum_value(settings.rotation.gapFillStyle));
                put(out, "gap_fill_color", color_value(settings.rotation.gapFillColor));
                put(out, "gap_fill_blur", real_value(settings.rotation.gapFillBlur));
                break;
            case WorkspaceStyle::PlanetHop: {
                const auto &planet = settings.planetHop;
                put(out, "stars_enabled", bool_value(planet.starsEnabled));
                put(out, "star_density", real_value(planet.starDensity));
                put(out, "star_parallax", real_value(planet.starParallax));
                put(out, "atmosphere_enabled", bool_value(planet.atmosphereEnabled));
                put(out, "atmosphere_intensity", real_value(planet.atmosphereIntensity));
                put(out, "atmosphere_thickness", real_value(planet.atmosphereThickness));
                put(out, "lighting_enabled", bool_value(planet.lightingEnabled));
                put(out, "light_direction",
                    vec3_value({static_cast<float>(planet.lightDirectionX),
                        static_cast<float>(planet.lightDirectionY),
                        static_cast<float>(planet.lightDirectionZ)}));
                put(out, "night_brightness", real_value(planet.nightBrightness));
                put(out, "indirect_brightness", real_value(planet.indirectBrightness));
                put(out, "clouds_enabled", bool_value(planet.cloudsEnabled));
                put(out, "cloud_coverage", real_value(planet.cloudCoverage));
                put(out, "cloud_opacity", real_value(planet.cloudOpacity));
                put(out, "cloud_speed", real_value(planet.cloudSpeed));
                put(out, "depth_enabled", bool_value(planet.depthEnabled));
                put(out, "depth_strength", real_value(planet.depthStrength));
                put(out, "sampling_quality", int_value(planet.samplingQuality));
                put(out, "elevation", real_value(planet.elevation));
                put(out, "fade", real_value(planet.fade));
                put(out, "planet_coverage", real_value(planet.planetCoverage));
                put(out, "rotation_enabled", bool_value(planet.rotationEnabled));
                put(out, "rotation_limit", real_value(planet.rotationLimit));
                break;
            }
            case WorkspaceStyle::Cube:
                put(out, "variant", enum_value(settings.cube.variant));
                if (settings.cube.variant == CubeVariant::Solid) {
                    put(out, "tiltDegrees", real_value(settings.cube.solid.cubeTilt));
                    put(out, "zoom", real_value(settings.cube.solid.zoom));
                } else {
                    put(out, "tiltDegrees", real_value(settings.cube.insideOut.cubeTilt));
                    put(out, "zoom", real_value(settings.cube.insideOut.zoom));
                }
                break;
            case WorkspaceStyle::Lava: {
                const auto &lava = settings.lava;
                put(out, "variant", enum_value(lava.variant));
                put(out, "viscosity", real_value(lava.viscosity));
                put(out, "cooling_rate", real_value(lava.coolingRate));
                put(out, "crust_amount", real_value(lava.crustAmount));
                put(out, "glow_intensity", real_value(lava.glowIntensity));
                put(out, "detail_preservation", real_value(lava.detailPreservation));
                put(out, "trail_smear", real_value(lava.trailSmear));
                put(out, "edge_drip", real_value(lava.edgeDrip));
                put(out, "ash_amount", real_value(lava.ashAmount));
                put(out, "cooling_flow_leading_bulge", real_value(lava.coolingFlow.leadingBulge));
                put(out, "cooling_flow_trailing_stretch",
                    real_value(lava.coolingFlow.trailingStretch));
                put(out, "cooling_flow_molten_turbulence",
                    real_value(lava.coolingFlow.moltenTurbulence));
                put(out, "basalt_flow_crust_thickness",
                    real_value(lava.basaltFlow.crustThickness));
                put(out, "basalt_flow_fissure_width", real_value(lava.basaltFlow.fissureWidth));
                put(out, "basalt_flow_ember_visibility",
                    real_value(lava.basaltFlow.emberVisibility));
                put(out, "basalt_flow_mass_density", real_value(lava.basaltFlow.massDensity));
                put(out, "pahoehoe_rope_strength", real_value(lava.pahoehoe.ropeStrength));
                put(out, "pahoehoe_fold_scale", real_value(lava.pahoehoe.foldScale));
                put(out, "pahoehoe_ripple_speed", real_value(lava.pahoehoe.rippleSpeed));
                put(out, "pahoehoe_surface_roll", real_value(lava.pahoehoe.surfaceRoll));
                put(out, "crust_plates_plate_size", real_value(lava.crustPlates.plateSize));
                put(out, "crust_plates_plate_rigidity", real_value(lava.crustPlates.plateRigidity));
                put(out, "crust_plates_seam_glow", real_value(lava.crustPlates.seamGlow));
                put(out, "crust_plates_plate_drift", real_value(lava.crustPlates.plateDrift));
                put(out, "crust_plates_plate_compression",
                    real_value(lava.crustPlates.plateCompression));
                put(out, "crust_plates_submelt_visibility",
                    real_value(lava.crustPlates.submeltVisibility));
                break;
            }
        }
        return out;
    }

    inline Backend to_backend(config::Backend value) {
        return value == config::Backend::Package ? Backend::Package : Backend::Native;
    }

    // The effective backend for one window case of the selected style. The
    // generated reader resolves per-case flags over the shared flag, so the
    // per-case field is authoritative. Paper has no movement settings group;
    // its move/resize cases use the shared flag.
    inline Backend window_backend(const config::SConfig &config, config::Style style,
        Case which) {
        using namespace config;
        switch (style) {
            case Style::Liquid: {
                const auto &liquid = config.liquid;
                // The bundled edge rules qualify the screen/bottom/auto
                // configuration. Keep user-selected edge rules on Liquid itself.
                if (which == Case::Open)
                    return liquid.open.edgeBounds == EdgeBounds::Screen &&
                            liquid.open.defaultAnimationEdge == DefaultAnimationEdge::Bottom
                        ? to_backend(liquid.open.backend) : Backend::Native;
                if (which == Case::Close)
                    return liquid.close.edgeBounds == EdgeBounds::Screen && liquid.close.side == Side::Auto &&
                            liquid.close.defaultAnimationEdge == DefaultAnimationEdge::Bottom
                        ? to_backend(liquid.close.backend) : Backend::Native;
                return which == Case::Move ? to_backend(liquid.movement.backend) : Backend::Native;
            }
            case Style::Paper:
                if (which == Case::Open) return to_backend(config.paper.open.backend);
                if (which == Case::Close) return to_backend(config.paper.close.backend);
                return to_backend(config.paper.shared.backend);
            case Style::Cloth:
                if (which == Case::Open) return to_backend(config.cloth.open.backend);
                if (which == Case::Close) return to_backend(config.cloth.close.backend);
                return to_backend(config.cloth.movement.backend);
            case Style::Bubble:
                if (which == Case::Open) return to_backend(config.bubble.open.backend);
                if (which == Case::Close) return to_backend(config.bubble.close.backend);
                return to_backend(config.bubble.movement.backend);
            case Style::Smoke:
                if (which == Case::Open) return to_backend(config.smoke.open.backend);
                if (which == Case::Close) return to_backend(config.smoke.close.backend);
                return to_backend(config.smoke.movement.backend);
            case Style::Burn:
                if (which == Case::Open) return to_backend(config.burn.open.backend);
                if (which == Case::Close) return to_backend(config.burn.close.backend);
                return to_backend(config.burn.movement.backend);
            case Style::Construction:
                return Backend::Package;
            case Style::Swarm:
            case Style::Shader:
                // Swarm is package-backed already; Shader is the package
                // route itself. Neither takes an opt-in backend flag.
                return Backend::Native;
        }
        return Backend::Native;
    }

    // Duration for a backend-driven package request: the style's own
    // per-case duration when it has one, else the case's effect duration.
    inline double window_backend_duration_ms(const config::SConfig &config, config::Style style,
        Case which, double fallback_ms) {
        using namespace config;
        double duration = fallback_ms;
        switch (style) {
            case Style::Liquid:
                if (which == Case::Open) return config.liquid.open.duration >= 0 ? config.liquid.open.duration : fallback_ms;
                if (which == Case::Close) return config.liquid.close.duration >= 0 ? config.liquid.close.duration : fallback_ms;
                break;
            case Style::Paper:
                if (which == Case::Open) duration = config.paper.open.duration;
                else if (which == Case::Close) duration = config.paper.close.duration;
                break;
            case Style::Cloth:
                if (which == Case::Open) duration = config.cloth.open.duration;
                else if (which == Case::Close) duration = config.cloth.close.duration;
                break;
            case Style::Bubble:
                if (which == Case::Open) duration = config.bubble.open.duration;
                else if (which == Case::Close) duration = config.bubble.close.duration;
                break;
            case Style::Smoke:
                if (which == Case::Open) duration = config.smoke.open.duration;
                else if (which == Case::Close) duration = config.smoke.close.duration;
                break;
            case Style::Burn:
                if (which == Case::Open) duration = config.burn.open.duration;
                else if (which == Case::Close) duration = config.burn.close.duration;
                break;
            case Style::Construction:
                if (which == Case::Open) duration = config.construction.open.duration;
                else if (which == Case::Close) duration = config.construction.close.duration;
                break;
            case Style::Swarm:
            case Style::Shader:
                break;
        }
        return duration > 0.0 && std::isfinite(duration) ? duration : fallback_ms;
    }

    // Duration for a backend-driven workspace package request.
    inline double workspace_backend_duration_ms(
        const config::SWorkspaceSettings &settings) {
        using namespace config;
        switch (settings.style) {
            case WorkspaceStyle::Rotation: return settings.rotation.duration;
            case WorkspaceStyle::PlanetHop: return settings.planetHop.duration;
            case WorkspaceStyle::Cube: return settings.cube.duration;
            case WorkspaceStyle::Lava: break;
        }
        return settings.effectDuration > 0.0 ? settings.effectDuration : 600.0;
    }
}  // namespace hyprimate::backend
