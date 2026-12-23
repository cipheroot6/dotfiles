#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "gl/NativeResource.hpp"
#include "shader/GlesRuntime.hpp"
#include "workspace/WorkspaceFrame.hpp"
#include "workspace/WorkspacePackageScene.hpp"
#include "workspace/planet_hop/PlanetScene.hpp"

namespace hyprimate::workspace {
    struct PlanetPackageScene {
        template <class Settings>
        static bool prepare(WorkspacePackageScene &storage, const WorkspaceFrame &frame,
            const Settings &settings, double progress, GLuint live_output, GLuint live_current) {
            auto &inputs = storage.inputs;
            auto &previews = storage.previews;
            auto &foreground = storage.foreground;
            if (!frame.presentation || frame.presentation->m_size.y <= 0) return false;
            const auto output = frame.presentation->getTexture();
            if (!output || !output->m_texID) return false;
            const double aspect = frame.presentation->m_size.x / frame.presentation->m_size.y;
            const auto journey = planet_hop::make_journey(frame.source.endpoint,
                frame.destination.endpoint, settings.scene, aspect);
            const auto scene = planet_hop::evaluate(journey, progress, aspect);
            const auto vec = [](planet_hop::Vec3 v, double w) {
                return std::array<float, 4>{static_cast<float>(v.x), static_cast<float>(v.y),
                    static_cast<float>(v.z), static_cast<float>(w)};
            };
            inputs.projection = scene.view_projection;
            inputs.inverse = scene.inverse_view_projection;
            inputs.from = vec(scene.source_center, scene.source_curvature);
            inputs.to = vec(scene.destination_center, scene.destination_curvature);
            inputs.camera = vec(scene.camera_position, scene.endpoint_envelope);
            inputs.origin = vec(scene.world_origin, scene.travel_progress);
            inputs.options = {static_cast<float>(scene.radius), static_cast<float>(scene.coverage),
                static_cast<float>(settings.scene.rotation_enabled ? settings.scene.rotation_limit : 0),
                static_cast<float>(settings.render.elevation)};
            previews.clear();
            foreground.clear();
            const auto texture = [&](const SP<Render::IFramebuffer> &image) -> GLuint {
                if (!image) return 0;
                const auto tex = image->getTexture();
                if (!image->isAllocated() || !gl::native_current(image) || image->getMirrorTexture() ||
                    !tex || !tex->m_texID || tex->m_type != Render::TEXTURE_RGBA ||
                    tex->m_transform != HYPRUTILS_TRANSFORM_NORMAL || tex->m_texID == output->m_texID ||
                    tex->m_texID == live_output || tex->m_texID == live_current) return 0;
                return tex->m_texID;
            };
            if (settings.scene.planet_layout != planet_hop::Layout::Focused && frame.neighbors) {
                previews.reserve(frame.neighbors->size());
                for (const auto &preview : *frame.neighbors) {
                    if (!planet_hop::scene_member(preview.endpoint, journey.from, journey.to,
                            settings.scene.planet_layout) || preview.endpoint.identity == journey.from.identity ||
                        preview.endpoint.identity == journey.to.identity) continue;
                    const auto pos = planet_hop::layout_position(preview.endpoint, settings.scene, aspect);
                    const planet_hop::Vec3 center{pos.x - scene.world_origin.x,
                        pos.y - scene.world_origin.y, pos.z - scene.world_origin.z};
                    const double owner_aspect = preview.endpoint.monitor_height > 0 ?
                        preview.endpoint.monitor_width / preview.endpoint.monitor_height : 1;
                    const double radius = scene.radius * std::max(0.F, settings.render.solar_background_scale);
                    if (radius <= 0 || !planet_hop::neighbor_visible(scene, center,
                            radius * std::max(1.0, owner_aspect) / std::max(1.0, scene.aspect))) continue;
                    shader::WorkspaceSceneItem item{};
                    item.textures[0] = texture(preview.image);
                    item.textures[2] = texture(preview.previous_image);
                    if ((preview.image && !item.textures[0]) ||
                        (preview.previous_image && !item.textures[2]) ||
                        !std::isfinite(preview.live_mix) || preview.live_mix < 0 || preview.live_mix > 1)
                        return false;
                    const float phase = static_cast<float>((preview.endpoint.placement * 11400714819323198485ULL) >> 56U) / 255.F - .5F;
                    const float limit = settings.scene.rotation_enabled ?
                        std::clamp(static_cast<float>(settings.scene.rotation_limit), 0.F, .5F) : 0.F;
                    const float angle = limit * static_cast<float>(scene.endpoint_envelope) *
                        (.3F * phase + .08F * static_cast<float>(std::sin(progress * 3.141592653589793)));
                    item.geometry = vec(center, radius);
                    item.material = {static_cast<float>(owner_aspect), angle, preview.live_mix,
                        static_cast<float>(preview.endpoint.placement % 3)};
                    const float shared = item.textures[0] == 0 ? 1.F : 0.F;
                    const float old_shared = item.textures[2] == 0 ? 1.F : 0.F;
                    const float shade = preview.live_mix < 1 ? std::lerp(old_shared, shared, preview.live_mix) : shared;
                    const float tint = (.04F + .04F * shade) * static_cast<float>(scene.endpoint_envelope);
                    item.tint[preview.endpoint.placement % 3] = -tint;
                    item.tint[((preview.endpoint.placement / 3) + 1) % 3] -= tint * .5F;
                    item.tint[3] = static_cast<float>((item.textures[0] ? 1 : 0) + (item.textures[2] ? 2 : 0));
                    item.mipmapped = true;
                    previews.push_back(item);
                }
            }
            const auto layer = [&](const WorkspaceLayer &current, const WorkspaceLayer *old,
                                   int kind, int side, float opacity, float mix) {
                shader::WorkspaceSceneItem item{};
                item.textures = {texture(current.accumulated), texture(current.backdrop),
                    old ? texture(old->accumulated) : 0, old ? texture(old->backdrop) : 0};
                if (!item.textures[0] || !item.textures[1] ||
                    (old && (!item.textures[2] || !item.textures[3]))) return false;
                item.material = {static_cast<float>(kind), mix, opacity, static_cast<float>(side)};
                foreground.push_back(item);
                return true;
            };
            const auto endpoint = [&](const WorkspaceCapture &capture, int side) {
                const auto *old = capture.previous.get();
                const float mix = old ? static_cast<float>(capture.live_mix) : 1.F;
                const float d = static_cast<float>(side == 0 ? progress : 1 - progress);
                const float width = std::clamp(settings.render.fade, .02F, 1.F);
                const float f = std::clamp(d / width, 0.F, 1.F);
                const float fade = 1.F - f * f * (3.F - 2.F * f);
                const float shell_opacity = settings.render.overlay_mode == 2 ? fade : 1.F;
                if (!frame.native_hud && !layer(capture.bottom, old ? &old->bottom : nullptr,
                        0, side, shell_opacity, mix)) return false;
                if (settings.render.window_mode != 1 &&
                    !layer(capture.windows, old ? &old->windows : nullptr, 1, side,
                        settings.render.window_mode == 2 ? fade : 1.F, mix)) return false;
                if (capture.floating) for (const auto &window : *capture.floating) {
                    shader::WorkspaceSceneItem item{};
                    item.textures = {texture(window.layer.accumulated), texture(window.layer.backdrop),
                        texture(window.previous_layer.accumulated), texture(window.previous_layer.backdrop)};
                    if (!item.textures[0] || !item.textures[1] ||
                        (window.previous_layer.accumulated && !item.textures[2]) ||
                        (window.previous_layer.backdrop && !item.textures[3]) ||
                        ((item.textures[2] == 0) != (item.textures[3] == 0)) ||
                        !std::isfinite(window.live_mix) || window.live_mix < 0 || window.live_mix > 1 ||
                        (window.live_mix < 1 && !item.textures[2]) ||
                        !std::isfinite(window.opacity) || window.opacity < 0 || window.opacity > 1 ||
                        !std::isfinite(window.rect.x) || !std::isfinite(window.rect.y) ||
                        !std::isfinite(window.rect.w) || !std::isfinite(window.rect.h) ||
                        window.rect.w <= 0 || window.rect.h <= 0) return false;
                    const double u = window.rect.x + window.rect.w * .5;
                    const double v = window.rect.y + window.rect.h * .5;
                    const auto center = side == 0 ? scene.source_center : scene.destination_center;
                    const auto &rotation = side == 0 ? scene.source_rotation : scene.destination_rotation;
                    const double curve = side == 0 ? scene.source_curvature : scene.destination_curvature;
                    const auto project = [&](double x, double elevation) {
                        return planet_hop::project_surface({.u = x, .v = v, .aspect = aspect,
                            .radius = scene.radius, .coverage = scene.coverage, .curvature = curve,
                            .rotation = rotation, .center = center, .elevation = elevation});
                    };
                    const auto anchor = project(u, (settings.render.depth_enabled ?
                        std::abs(settings.render.depth_strength) * .5 : 0) +
                        std::max(0.F, settings.render.elevation));
                    const auto east = project(u + .001, 0).position, west = project(u - .001, 0).position;
                    planet_hop::Vec3 right{east.x-west.x, east.y-west.y, east.z-west.z};
                    const double length = std::hypot(right.x, right.y, right.z);
                    if (length <= 1e-6) continue;
                    right = {right.x/length, right.y/length, right.z/length};
                    const auto n = anchor.normal;
                    const planet_hop::Vec3 up{n.y*right.z-n.z*right.y, n.z*right.x-n.x*right.z,
                        n.x*right.y-n.y*right.x};
                    const float w = static_cast<float>(2 * aspect * window.rect.w), h = static_cast<float>(2 * window.rect.h);
                    item.transform = {float(right.x)*w,float(right.y)*w,float(right.z)*w,0,
                        float(up.x)*h,float(up.y)*h,float(up.z)*h,0,0,0,1,0,
                        float(anchor.position.x),float(anchor.position.y),float(anchor.position.z),1};
                    item.geometry = window.cropped ? std::array<float,4>{0,0,1,1} :
                        std::array<float,4>{float(window.rect.x),float(window.rect.y),float(window.rect.w),float(window.rect.h)};
                    item.material = {2.F, window.live_mix, window.opacity, static_cast<float>(side)};
                    foreground.push_back(item);
                }
                if (!frame.native_hud && !layer(capture.top, old ? &old->top : nullptr,
                        3, side, shell_opacity, mix)) return false;
                return true;
            };
            if (!endpoint(frame.source, 0) || !endpoint(frame.destination, 1)) return false;
            inputs.previews = previews;
            inputs.foreground = foreground;
            return true;
        }
    };
} // namespace hyprimate::workspace
