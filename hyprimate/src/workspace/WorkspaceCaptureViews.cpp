#include <cmath>

#include <hyprgraphics/egl/Egl.hpp>
#include <hyprland/src/render/Texture.hpp>

#include "gl/NativeResource.hpp"
#include "workspace/WorkspaceCaptureViews.hpp"

namespace hyprimate::workspace {
    bool aggregate_endpoint_layout(const WorkspaceCapture &capture, bool history, bool individual) {
        return capture.layered && (history || capture.live_mix == 1.0) &&
               (individual || !capture.floating || capture.floating->empty()) &&
               capture.top.accumulated == capture.composite &&
               capture.windows.backdrop == capture.bottom.accumulated &&
               capture.top.backdrop == capture.windows.accumulated &&
               capture.composite != capture.windows.accumulated &&
               capture.composite != capture.bottom.accumulated &&
               capture.windows.accumulated != capture.bottom.accumulated;
    }

    std::optional<WorkspaceViewNames> lease_workspace_views(const WorkspaceCapture &source,
        const WorkspaceCapture &destination,
        const SP<Render::IFramebuffer> &presentation,
        Vector2D extent,
        shader::WorkspaceCaptureProfile profile,
        const SP<Render::IFramebuffer> &live_output,
        const SP<Render::IFramebuffer> &live_current,
        bool individual) {
        using shader::WorkspaceCaptureProfile;
        using shader::WorkspaceView;
        const bool coverage = profile == WorkspaceCaptureProfile::WindowCoverage;
        const bool stack = profile == WorkspaceCaptureProfile::SceneStack;
        if (profile == WorkspaceCaptureProfile::Legacy || !source.shader_receipt ||
            !destination.shader_receipt || source.shader_receipt == destination.shader_receipt ||
            source.identity == destination.identity || !presentation ||
            !presentation->isAllocated() || !gl::native_current(presentation) ||
            presentation->m_size != extent || presentation->getMirrorTexture())
            return {};
        const auto encoding = presentation->imageDescription();
        const auto output = presentation->getTexture();
        const auto format = Hyprgraphics::Egl::getPixelFormatFromDRM(presentation->m_drmFormat);
        if (!encoding || !output || !output->m_texID || !format || !format->withAlpha) return {};
        const auto output_texture = [](const SP<Render::IFramebuffer> &fb) -> GLuint {
            const auto texture = fb ? fb->getTexture() : nullptr;
            return texture ? texture->m_texID : 0;
        };
        const auto live_output_name = output_texture(live_output);
        const auto live_current_name = output_texture(live_current);
        if (presentation == live_output || presentation == live_current ||
            (live_output_name && output->m_texID == live_output_name) ||
            (live_current_name && output->m_texID == live_current_name))
            return {};
        WorkspaceViewNames names{};
        const auto add = [&](bool target,
                             bool previous,
                             WorkspaceView view,
                             const SP<Render::IFramebuffer> &image) {
            if (!image || image == presentation || image == live_output || image == live_current ||
                !gl::native_current(image) || !image->isAllocated() || image->m_size != extent ||
                image->getMirrorTexture() || image->m_drmFormat != presentation->m_drmFormat)
                return false;
            const auto description = image->imageDescription();
            const auto texture = image->getTexture();
            if (!description || description->value() != encoding->value() || !texture ||
                texture->m_size != extent || texture->m_type != Render::TEXTURE_RGBA ||
                texture->m_drmFormat != image->m_drmFormat ||
                texture->m_transform != HYPRUTILS_TRANSFORM_NORMAL || !texture->m_texID ||
                texture->m_texID == output->m_texID ||
                (live_output_name && texture->m_texID == live_output_name) ||
                (live_current_name && texture->m_texID == live_current_name))
                return false;
            for (const auto existing : names)
                if (existing == texture->m_texID) return false;
            names[shader::workspace_view_index(target, view, previous)] = texture->m_texID;
            return true;
        };
        const auto lease_generation =
            [&](bool target, bool previous, const WorkspaceCapture &capture) {
                if (stack || coverage) {
                    return aggregate_endpoint_layout(capture, stack, stack && individual) &&
                           (!stack || (capture.bottom.backdrop == capture.wallpaper &&
                                          add(target,
                                              previous,
                                              WorkspaceView::Wallpaper,
                                              capture.wallpaper))) &&
                           add(target,
                               previous,
                               WorkspaceView::BeforeWindows,
                               capture.bottom.accumulated) &&
                           add(target,
                               previous,
                               WorkspaceView::AfterWindows,
                               capture.windows.accumulated) &&
                           add(target, previous, WorkspaceView::AfterShell, capture.composite);
                }
                return !capture.layered &&
                       add(target, previous, WorkspaceView::Composite, capture.composite);
            };
        const auto lease = [&](bool target, const WorkspaceCapture &capture) {
            if (!lease_generation(target, false, capture)) return false;
            if (!stack) return !capture.previous && capture.live_mix == 1.0;
            if (!std::isfinite(capture.live_mix) || capture.live_mix < 0.0 ||
                capture.live_mix > 1.0)
                return false;
            if (!capture.previous) return capture.live_mix == 1.0;
            const auto &old = *capture.previous;
            return old.shader_receipt && old.shader_receipt != capture.shader_receipt &&
                   old.identity == capture.identity &&
                   old.endpoint.identity == capture.endpoint.identity &&
                   old.endpoint.owner == capture.endpoint.owner && !old.previous &&
                   old.live_mix == 1.0 && lease_generation(target, true, old);
        };
        if (source.previous && destination.previous &&
            source.previous->shader_receipt == destination.previous->shader_receipt)
            return {};
        if ((source.previous && source.previous->shader_receipt == destination.shader_receipt) ||
            (destination.previous && destination.previous->shader_receipt == source.shader_receipt))
            return {};
        if (!lease(false, source) || !lease(true, destination)) return {};
        return names;
    }
}  // namespace hyprimate::workspace
