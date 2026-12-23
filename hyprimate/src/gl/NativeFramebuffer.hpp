#pragma once

#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Renderer.hpp>

#include "gl/CompositorContext.hpp"
#include "gl/FramebufferAllocationState.hpp"

namespace hyprimate::gl {
    [[nodiscard]] SP<Render::IFramebuffer> get_work_buffer(
        Render::CRenderContext &context, const Vector2D &size);
    [[nodiscard]] SP<Render::IFramebuffer> get_work_buffer(Render::CRenderContext &context,
        const Vector2D &size,
        const CurrentCompositorContext &current);
    [[nodiscard]] bool allocate_framebuffer(
        Render::IFramebuffer &framebuffer, int width, int height, DRMFormat format);
}  // namespace hyprimate::gl
