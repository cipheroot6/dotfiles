#pragma once

#include <array>
#include <optional>
#include <string>

#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/transformer/Transformer.hpp>

#include "HyprWindowAnimations.hpp"
#include "window/WindowAnimationEntry.hpp"
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
#include "perf/WorkerReceiptMarker.hpp"
#endif

inline hyprimate::Box to_box(const CBox &box) {
    return {.x = box.x, .y = box.y, .w = box.w, .h = box.h};
}
inline CBox to_cbox(const hyprimate::Box &box) {
    return CBox{box.x, box.y, box.w, box.h};
}

class CAnimationTransformer final : public Render::IWindowTransformer {
  public:
    CAnimationTransformer(PHLWINDOWREF window,
        HyprWindowAnimations &animations,
        CHyprWindowPort &port,
        hyprimate::animation::Handle handle);
    ~CAnimationTransformer() override;
    CAnimationTransformer(const CAnimationTransformer &) = delete;
    CAnimationTransformer &operator=(const CAnimationTransformer &) = delete;
    CAnimationTransformer(CAnimationTransformer &&) = delete;
    CAnimationTransformer &operator=(CAnimationTransformer &&) = delete;

    Render::SWindowTransformBuffer transform(Render::CRenderContext &ctx,
        const Render::SWindowTransformBuffer &input,
        const Render::SWindowTransformContext &context) override;
    // A matching method is virtual only in the private native receipt SDK.
    void onSceneComposite(Render::CRenderContext &, const Render::SWindowTransformBuffer &) noexcept;
    [[nodiscard]] int priority() const override;
    [[nodiscard]] bool active() const override;
    [[nodiscard]] bool blocksDirectScanout() const override;
    [[nodiscard]] CBox transformedExtents(const CBox &current_box) const override;
    [[nodiscard]] CBox sourceBoxForOutput(
        const CBox &output_box, const CBox &input_box) const override;
    void preWindowRender(Render::CRenderContext &ctx, CSurfacePassElement::SRenderData *) override;
    // Backdrop effects can sample in the parent pass, then put only their
    // finished window-owned paint into the nested window source.
    static void prepare_window_underlay(const PHLWINDOW &, Render::CRenderContext &);
    struct UnderlayTarget {
        SP<Render::IFramebuffer> image;
        CBox box;
    };
    [[nodiscard]] std::optional<UnderlayTarget> window_underlay_target(
        Render::CRenderContext &, const SP<Render::IFramebuffer> &parent_target);
    [[nodiscard]] hyprimate::animation::Handle handle() const noexcept {
        return m_handle;
    }
    void mark_detached() noexcept {
        m_detached = true;
    }

  private:
    class CContentSourcePass;
    struct BlurShape {
        CBox box;
        int rounding = 0;
        float rounding_power = 2;
        double scale = 0;
        PHLWINDOWREF owner;
        PHLMONITORREF monitor;
    };
    struct ContentSource {
        WP<Render::IFramebuffer> framebuffer;
        Render::CRenderContext *context = nullptr;
        CContentSourcePass *passes = nullptr;
        CContentSourcePass *receipt = nullptr;
        CContentSourcePass *underlay_pass = nullptr;
        bool includes_underlay = false;
        bool requires_blur = false;
        std::optional<BlurShape> shape;
        std::uint64_t serial = 0;
    };
    ContentSource m_content_source;
    struct MappedBlurPair {
        Render::CRenderContext *context = nullptr;
        CContentSourcePass *receipt = nullptr;
        std::uint64_t serial = 0, tick = 0;
        unsigned event = 0;
        Render::SWindowTransformContext placement;
        CBox input_box, output_box;
        SP<Render::IFramebuffer> native_color, native_shape, color, matte;
        double scale = 0;
        std::uint32_t transform = 0;
    };
    std::optional<MappedBlurPair> m_blur_pair;
    struct MappedSceneCandidate {
        WP<Render::IFramebuffer> input, output;
        Render::CRenderContext *context = nullptr;
        hyprimate::Box source, output_box, canvas_box;
        hyprimate::Vec2 image_origin, image_size;
        hyprimate::animation::MonitorId monitor = 0;
        double scale = 0;
        hyprimate::animation::MappedWorkerRaster raster;
        std::uint32_t transform = 0;
        hyprimate::Vec2 output_extent{};
        std::uint32_t input_texture = 0, output_texture = 0;
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        hyprimate::perf::worker_receipt::Receipt marker;
#endif
    };
    std::optional<MappedSceneCandidate> m_scene_candidate;
#ifndef HYPRLAND_TRANSFORM_SCENE_RECEIPT_ABI
    struct PendingPresent {
        std::uint64_t serial = 0, monitor = 0, frame = 0;
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        hyprimate::perf::worker_receipt::Receipt marker{};
#endif
    };
    std::array<PendingPresent, 8> m_pending_present{};
    PHLMONITORREF m_present_monitor;
    CHyprSignalListener m_present_listener;
    void stock_best_effort_draw(const PHLMONITOR &monitor, std::uint64_t serial,
        std::uint64_t frame);
#endif
    Render::CRenderContext *m_underlay_context = nullptr;
    std::string m_underlay_pass_name;
    PHLWINDOWREF m_window;
    HyprWindowAnimations &m_animations;
    CHyprWindowPort &m_port;
    hyprimate::animation::Handle m_handle;
    bool m_detached = false;
};
