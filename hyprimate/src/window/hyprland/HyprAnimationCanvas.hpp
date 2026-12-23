#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/helpers/DeformableMesh.hpp>
#include <hyprland/src/render/Context.hpp>
#include <hyprland/src/render/Framebuffer.hpp>

#include "window/WindowAnimationFacts.hpp"
#include "window/bubble/BubbleWallpaper.hpp"
#include "window/shared/SheetRenderer.hpp"
#include "window/shared/SolidFill.hpp"
class IHyprContinuationBinding;


class CHyprAnimationCanvas {
  public:
    using Image = SP<Render::IFramebuffer>;
    using Backdrop = SP<SBubbleWallpaper>;
    using Vertex = SMeshRenderVertex;

    struct Resources {
        CSheetShade shade;
        CSolidFill solid;
        struct WorkspaceSwitch {
            PHLMONITORREF monitor;
            bool active = false;
        };
        std::vector<WorkspaceSwitch> workspace_switches;
    };
    CHyprAnimationCanvas(Render::CRenderContext &ctx, Resources &resources,
        bool blur_mask = false, double mask_rounding = 0, double mask_rounding_power = 2)
        : m_context(&ctx), m_resources(&resources), m_blur_mask(blur_mask),
          m_mask_rounding(mask_rounding), m_mask_rounding_power(mask_rounding_power) {
    }
    [[nodiscard]] hyprimate::animation::PassKind pass() const;
    [[nodiscard]] bool captures_pixels() const;
    [[nodiscard]] static bool exports_output(const Render::CRenderContext &);
    [[nodiscard]] bool workspace_switch() const;
    [[nodiscard]] bool blur_mask() const { return m_blur_mask; }
    // Optional private fixture provider; owner and provider are borrowed only
    // for this synchronous transformer call.
    void set_lower_scene_provider(IHyprContinuationBinding *provider, const PHLWINDOWREF &owner) {
        m_scene_provider = provider;
        m_scene_owner = owner;
    }
    [[nodiscard]] IHyprContinuationBinding *lower_scene_provider() const { return m_scene_provider; }
    [[nodiscard]] const PHLWINDOWREF &lower_scene_owner() const { return m_scene_owner; }
    [[nodiscard]] double mask_rounding() const { return m_mask_rounding; }
    [[nodiscard]] double mask_rounding_power() const { return m_mask_rounding_power; }
    void allow_direct() { m_allow_direct = true; }
    [[nodiscard]] bool direct_allowed() const { return m_allow_direct; }
    void direct_presented() { m_direct_presented = true; }
    [[nodiscard]] bool presented_directly() const { return m_direct_presented; }
    // True when mesh generators should emit indexed window meshes for this process.
    [[nodiscard]] static bool indexed_meshes();
    bool submit_mesh(const hyprimate::animation::Mesh<Vertex> &mesh,
        const hyprimate::animation::Draw<CHyprAnimationCanvas> &draw);
    static hyprimate::Vec2 image_size(const Image &image);
    [[nodiscard]] static bool same_image(const Image &left, const Image &right) {
        return left == right;
    }
    [[nodiscard]] Backdrop capture_wallpaper(const CBox &source, const CBox &bounds);
    [[nodiscard]] Image mapped_shape(const CBox &source_box, const CBox &shape_box,
        Vector2D backing_size, int rounding, float rounding_power);
    void request_mapped_blur(const CBox &source, const CBox &shape, Vector2D backing,
        int rounding, float power) {
        m_blur_request = {source, shape, backing, rounding, power};
        m_pair_requested = true;
    }
    [[nodiscard]] bool mapped_blur_requested() const { return m_pair_requested; }
    bool prepare_mapped_blur(std::optional<CBox> isolated_source = {}) {
        auto r = m_blur_request;
        if (isolated_source) {
            r.source = *isolated_source;
            r.backing = isolated_source->size();
            if (r.source.intersection(r.shape) != r.shape) return false;
        }
        m_pair_shape = mapped_shape(r.source, r.shape, r.backing, r.rounding, r.power);
        return static_cast<bool>(m_pair_shape);
    }
    [[nodiscard]] const Image &mapped_blur_shape() const { return m_pair_shape; }
    [[nodiscard]] Image &matte_layer() { return m_matte_layer; }
    [[nodiscard]] unsigned &paired_event() { return m_paired_event; }
    [[nodiscard]] std::uint64_t &paired_tick() { return m_paired_tick; }
    bool copy_native_layer(const Image &target, const Image &source,
        const CBox &source_box, const CBox &output_box);

    [[nodiscard]] Render::CRenderContext &context() const {
        return *m_context;
    }
    [[nodiscard]] Image &layer() {
        return m_layer;
    }
    [[nodiscard]] const Image &layer() const {
        return m_layer;
    }

  private:
    // Non-null borrows; the render context and port resources outlive this canvas.
    Render::CRenderContext *m_context;
    Resources *m_resources;
    IHyprContinuationBinding *m_scene_provider = nullptr;
    PHLWINDOWREF m_scene_owner;
    Image m_layer, m_pair_shape, m_matte_layer;
    struct MappedBlurRequest {
        CBox source, shape;
        Vector2D backing;
        int rounding = 0;
        float power = 2;
    };
    MappedBlurRequest m_blur_request;
    bool m_pair_requested = false;
    std::uint64_t m_paired_tick = 0;
    unsigned m_paired_event = 0;
    bool m_blur_mask = false;
    double m_mask_rounding = 0;
    double m_mask_rounding_power = 2;
    bool m_allow_direct = false, m_direct_presented = false;
};
