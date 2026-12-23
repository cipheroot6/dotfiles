#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <new>
#include <numbers>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <GLES3/gl32.h>
#include <cairo/cairo.h>
#include <drm_fourcc.h>
#include <hyprland/src/helpers/DeformableMesh.hpp>
#include <hyprland/src/helpers/memory/Memory.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/Texture.hpp>
#include <hyprland/src/render/pass/ClearPassElement.hpp>
#include <hyprland/src/render/pass/PassElement.hpp>
#include <hyprland/src/render/types.hpp>
#include <hyprutils/math/Box.hpp>

#include "gl/CompositorContext.hpp"
#include "gl/NativeFramebuffer.hpp"
#include "gl/NativeResource.hpp"
#include "gl/Storage.hpp"
#include "shared/Core.hpp"
#include "window/swarm/Swarm.hpp"
#include "window/swarm/SwarmGeometry.hpp"
#include "window/swarm/SwarmLiveState.hpp"
#include "window/swarm/SwarmRenderer.hpp"
#include "window/swarm/SwarmSpriteLoader.hpp"
#include "window/swarm/SwarmSurface.hpp"
#include "window/swarm/SwarmSurfaceBody.hpp"

using hyprimate::Vec2;

namespace {

    // Atlas layout, px: a row of cells, each holding one frame with a transparent gutter around it.
    // A solid cell completes merged tiles; a disc rounds detached, shrinking pieces.
    constexpr int FRAME_PX = hyprimate::swarm_geometry::FRAME_PX;
    constexpr int GUTTER_PX = hyprimate::swarm_geometry::GUTTER_PX;
    constexpr int CELL_PX = hyprimate::swarm_geometry::CELL_PX;
    constexpr int SHAPE_CELLS = hyprimate::swarm_geometry::SHAPE_CELLS;



}  // namespace

CSwarmSprites::SEntry &CSwarmSprites::entry(const std::string &creature) {
    SEntry &sprite_entry = m_entries[creature];
    if (!sprite_entry.tried) {
        const auto STATUS = hyprimate::bake_swarm_atlas(creature, HYPRIMATE_SPRITE_DIR,
            HYPRIMATE_EMBED_BUILTIN_SPRITES, sprite_entry.sheet, sprite_entry.pixels);
        if (STATUS != CAIRO_STATUS_SUCCESS) {
            sprite_entry.sheet.frames.clear();
            sprite_entry.pixels.clear();
        }
        sprite_entry.tried = STATUS != CAIRO_STATUS_NO_MEMORY;
    }
    return sprite_entry;
}

const CSwarmSprites::SSheet *CSwarmSprites::sheet(const std::string &creature) {
    const SEntry &sprite_entry = entry(creature);
    return sprite_entry.sheet.frames.empty() ? nullptr : &sprite_entry.sheet;
}

SP<Render::ITexture> CSwarmSprites::texture(const std::string &creature) {
    SEntry &sprite_entry = entry(creature);
    if (sprite_entry.texture)
        return sprite_entry.owner.ensure_current() ? sprite_entry.texture : nullptr;
    if (sprite_entry.pixels.empty() || !g_pHyprRenderer) return nullptr;
    const int WIDTH = (static_cast<int>(sprite_entry.sheet.frames.size()) + SHAPE_CELLS) * CELL_PX;
    const hyprimate::gl::ScopedCompositorContext CONTEXT{};
    if (!CONTEXT || !sprite_entry.owner.ensure_current()) {
        return nullptr;
    }
    const hyprimate::gl::TextureUploadBinding BINDING;
    const hyprimate::gl::ClientPixelUnpack UNPACK;
    auto candidate = g_pHyprRenderer->createTexture(DRM_FORMAT_ARGB8888,
        sprite_entry.pixels.data(),
        WIDTH * 4,
        Vector2D{static_cast<double>(WIDTH), static_cast<double>(CELL_PX)},
        false,
        false);
    if (!candidate || !hyprimate::gl::has_color_storage(candidate->m_texID)) {
        return nullptr;
    }
    candidate = hyprimate::gl::retain_native(std::move(candidate));
    if (!candidate) return nullptr;
    sprite_entry.texture = std::move(candidate);
    sprite_entry.pixels = {};
    return sprite_entry.texture;
}

CBox swarm_layer_box(const CBox &source) {
    const auto BOX = hyprimate::swarm_geometry::layer_box(
        hyprimate::swarm_geometry::Box{source.x, source.y, source.w, source.h});
    return CBox{BOX.x, BOX.y, BOX.w, BOX.h};
}

Vector2D swarm_layer_size(const CBox &source) {
    const auto SIZE = hyprimate::swarm_geometry::layer_size(
        hyprimate::swarm_geometry::Box{source.x, source.y, source.w, source.h});
    return Vector2D{SIZE.x, SIZE.y};
}

void fill_swarm_meshes(const hyprimate::Swarm &swarm,
    const CSwarmSprites::SSheet &sheet,
    const CBox &source,
    const CBox &output,
    Vec2 texture_origin,
    Vec2 texture_size,
    SSwarmMeshes &meshes) {
    hyprimate::swarm_geometry::fill(swarm,
        sheet.frames,
        sheet.forward,
        sheet.stride,
        sheet.core_share,
        {source.x, source.y, source.w, source.h},
        {output.x, output.y, output.w, output.h},
        texture_origin,
        texture_size,
        meshes);
}

SP<Render::IFramebuffer> render_swarm_layer(Render::CRenderContext &ctx,
    const SP<Render::ITexture> &window,
    const SP<Render::ITexture> &atlas,
    const Vector2D &size,
    const SSwarmMeshes &meshes,
    CSwarmSurface &surface) try {
    if (!window || !atlas || meshes.content.empty() || !(size.x > 0.0) || !(size.y > 0.0)) {
        return nullptr;
    }
    hyprimate::gl::CompositorContextOwner current;
    if (!current.ensure_current()) return nullptr;

    // Entry blend state, restored on exit; the wrapper does not expose the blend function, so GL is
    // queried for it.
    const bool ENTRY_BLEND = Render::GL::g_pHyprOpenGL->blendEnabled();
    GLint entry_src = 0;
    GLint entry_dst = 0;
    GLint entry_src_alpha = 0;
    GLint entry_dst_alpha = 0;
    glGetIntegerv(GL_BLEND_SRC_RGB, &entry_src);
    glGetIntegerv(GL_BLEND_DST_RGB, &entry_dst);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &entry_src_alpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &entry_dst_alpha);
    const auto RESTORE_BLEND = [&] {
        Render::GL::g_pHyprOpenGL->blend(ENTRY_BLEND);
        Render::GL::g_pHyprOpenGL->blendFunc(
            static_cast<GLenum>(entry_src), static_cast<GLenum>(entry_dst));
        glBlendFuncSeparate(static_cast<GLenum>(entry_src),
            static_cast<GLenum>(entry_dst),
            static_cast<GLenum>(entry_src_alpha),
            static_cast<GLenum>(entry_dst_alpha));
    };
    struct BlendRestore {
        const decltype(RESTORE_BLEND) &restore;
        ~BlendRestore() { restore(); }
    } blend_restore{RESTORE_BLEND};

    const Render::GL::CFramebufferBindingGuard BINDINGS{g_pHyprRenderer->glBackend()};
    const auto STATE = ctx.saveDrawState();
    auto &data = ctx.m_data;

    const auto LAYER = hyprimate::gl::get_work_buffer(ctx, size);
    if (!LAYER) {
        return nullptr;
    }

    g_pHyprRenderer->bindFB(ctx, LAYER);
    data.damage = CRegion{0.0, 0.0, size.x, size.y};
    data.fbSize = size;
    g_pHyprRenderer->setProjectionType(ctx, Render::RPT_EXPORT);
    g_pHyprRenderer->draw(ctx, CClearPassElement::SClearData{CHyprColor(0, 0, 0, 0)});

    Render::GL::CHyprOpenGLImpl::STextureRenderData texture_data{};
    texture_data.damage = &data.damage;
    texture_data.allowCustomUV = true;
    const CBox BOX{0.0, 0.0, size.x, size.y};
    const hyprimate::gl::NativeMeshSamplers SAMPLERS;

    // Silhouettes, unblended: tiles never overlap in the layer, and only the alpha they leave is
    // used.
    texture_data.allowDim = false;
    Render::GL::g_pHyprOpenGL->blend(false);
    if (!meshes.mask.empty()) {
        Render::GL::g_pHyprOpenGL->renderTextureMesh(ctx, atlas, BOX, meshes.mask, texture_data);
    }
    if (!meshes.walking_cut.empty()) {
        Render::GL::g_pHyprOpenGL->blend(true);
        Render::GL::g_pHyprOpenGL->blendFunc(GL_ZERO, GL_SRC_ALPHA);
        glBlendFunc(GL_ZERO, GL_SRC_ALPHA);
        Render::GL::g_pHyprOpenGL->renderTextureMesh(
            ctx, atlas, BOX, meshes.walking_cut, texture_data);
    }

    auto smooth = surface.filter(ctx,
        LAYER,
        size,
        meshes.standing_at,
        meshes.smoothing_radius,
        meshes.corner_radius,
        meshes.bodies);
    if (!smooth) {
        return nullptr;
    }
    g_pHyprRenderer->bindFB(ctx, smooth);
    Render::GL::g_pHyprOpenGL->blend(true);
    Render::GL::g_pHyprOpenGL->blendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    if (!meshes.creatures.empty()) {
        Render::GL::g_pHyprOpenGL->renderTextureMesh(
            ctx, atlas, BOX, meshes.creatures, texture_data);
    }

    // The window, weighted by that alpha: pixels outside every silhouette stay transparent.
    texture_data.allowDim = true;
    Render::GL::g_pHyprOpenGL->blend(true);
    Render::GL::g_pHyprOpenGL->blendFunc(GL_DST_ALPHA, GL_ZERO);
    glBlendFunc(GL_DST_ALPHA, GL_ZERO);
    Render::GL::g_pHyprOpenGL->renderTextureMesh(ctx, window, BOX, meshes.content, texture_data);

    return std::exchange(smooth, SP<Render::IFramebuffer>{});
} catch (const std::bad_alloc &) {
    return nullptr;
}
