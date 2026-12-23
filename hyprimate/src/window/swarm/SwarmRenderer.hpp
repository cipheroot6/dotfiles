#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprland/src/render/Texture.hpp>

#include "gl/CompositorContext.hpp"
#include "window/swarm/SwarmAtlas.hpp"
#include "window/swarm/SwarmLiveState.hpp"
#include "window/swarm/SwarmSurface.hpp"

// Creature sheets resampled into an atlas of walking frames, a solid tile and a disc for
// detached-piece rounding. Only alpha is used. Each sheet is decoded and measured once.
class CSwarmSprites {
  public:
    using SSheet = hyprimate::SwarmSpriteSheet;

    // The creature's measurements; null when its sheet cannot be decoded. Touches no GL state.
    const SSheet *sheet(const std::string &creature);
    // The creature's atlas; null when unavailable or outside its creating context.
    // Creates GL objects on first use, so call it only while rendering.
    SP<Render::ITexture> texture(const std::string &creature);
    CSwarmSurface &surface() {
        return m_surface;
    }

  private:
    struct SEntry {
        hyprimate::gl::CompositorContextOwner owner;
        bool tried = false;
        SSheet sheet;
        std::vector<std::uint8_t> pixels;  // premultiplied BGRA until uploaded
        SP<Render::ITexture> texture;
    };
    SEntry &entry(const std::string &creature);

    std::map<std::string, SEntry, std::less<>> m_entries;
    CSwarmSurface m_surface;
};

// The layer has two halves: untouched walking creatures and the combined standing mass.
// Merge analytic body distance fields before applying window contents, preserving animated
// creatures over them. The final mesh places the standing mass once and each walker independently.

// The box either half of the layer covers: `source` grown to whole device pixels, so its texels are
// the window texture's own.
CBox swarm_layer_box(const CBox &source);
// The size of the whole layer for that box.
Vector2D swarm_layer_size(const CBox &source);

// Refills the meshes. `source` is the window's capture box inside its texture and `output` the box
// the pieces mesh is normalised to, both in device px of one space; `textureOrigin` is that space's
// position of the texture's first texel and `textureSize` the texture's size.
void fill_swarm_meshes(const hyprimate::Swarm &swarm,
    const CSwarmSprites::SSheet &sheet,
    const CBox &source,
    const CBox &output,
    hyprimate::Vec2 texture_origin,
    hyprimate::Vec2 texture_size,
    SSwarmMeshes &meshes);

// Renders the layer into a work buffer of `size` (swarm_layer_size) and returns it, or nullptr when
// the work buffer or an input is unavailable. Must be called during rendering; it binds and
// restores the framebuffer, the draw state and the blend state itself.
SP<Render::IFramebuffer> render_swarm_layer(Render::CRenderContext &ctx,
    const SP<Render::ITexture> &window,
    const SP<Render::ITexture> &atlas,
    const Vector2D &size,
    const SSwarmMeshes &meshes,
    CSwarmSurface &surface);
