#include <hyprland/src/render/Renderer.hpp>

#include "gl/FramebufferAllocationState.hpp"
#include "gl/NativeFramebuffer.hpp"

namespace hyprimate::gl {
    namespace {
        [[nodiscard]] SP<Render::IFramebuffer> allocate_work_buffer(
            Render::CRenderContext &context, const Vector2D &size) {
            const FramebufferAllocationState ALLOCATION;
            return g_pHyprRenderer->getWorkBuffer(context, size);
        }
    }  // namespace

    SP<Render::IFramebuffer> get_work_buffer(
        Render::CRenderContext &context, const Vector2D &size) {
        CompositorContextOwner current;
        if (!current.ensure_current()) {
            return nullptr;
        }
        return allocate_work_buffer(context, size);
    }

    SP<Render::IFramebuffer> get_work_buffer(Render::CRenderContext &context,
        const Vector2D &size,
        const CurrentCompositorContext &current) {
        CompositorContextOwner owner;
        if (!owner.ensure_current(current)) {
            return nullptr;
        }
        return allocate_work_buffer(context, size);
    }

    bool allocate_framebuffer(
        Render::IFramebuffer &framebuffer, int width, int height, DRMFormat format) {
        CompositorContextOwner current;
        if (!current.ensure_current()) {
            return false;
        }
        const FramebufferAllocationState ALLOCATION;
        return framebuffer.alloc(width, height, format);
    }
}  // namespace hyprimate::gl
