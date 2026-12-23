#pragma once

#include <optional>

#include <hyprland/src/desktop/DesktopTypes.hpp>

#include "shader/ContinuationHost.hpp"

namespace Render { class CRenderContext; class IFramebuffer; class IWindowTransformer; }

// Port-facing compositor operations shared by stock and fence-backed hosts.
class IHyprContinuationBinding : public hyprimate::shader::ContinuationHost {
  public:
    struct LowerSceneCrop {
        unsigned texture = 0;
        hyprimate::Box physical{};
        std::uint64_t bytes = 0;
    };
    virtual bool installed() const noexcept = 0;
    virtual std::optional<hyprimate::animation::FrameStamp> last_stamp(hyprimate::animation::MonitorId) const noexcept = 0;
    virtual void interrupt_handle(hyprimate::animation::Handle) noexcept = 0;
    virtual void revoke_handle(hyprimate::animation::Handle) noexcept = 0;
    virtual void approve_observation(hyprimate::animation::Handle, const hyprimate::animation::Observation &,
        const hyprimate::animation::FrameStamp &, const hyprimate::animation::ContinuationObservationGeometry &) noexcept = 0;
    virtual void approve_close_observation(hyprimate::animation::Handle, const hyprimate::animation::FadeoutFacts &,
        const hyprimate::animation::FrameStamp &, const hyprimate::animation::ContinuationObservationGeometry &) noexcept = 0;
    virtual void stage_owner(hyprimate::animation::Handle, const PHLWINDOWREF &, Render::CRenderContext &) noexcept = 0;
    virtual std::optional<hyprimate::animation::ContinuationCloseIdentity> close_identity(
        hyprimate::animation::Handle, hyprimate::animation::WindowId, hyprimate::animation::ScopeKey) const noexcept = 0;
    // Stock evidence only: the owner's own live, real animation draw for this
    // handle succeeded in this render pass. Fence hosts prove the owner natively.
    virtual void owner_live_draw(hyprimate::animation::Handle, const PHLWINDOWREF &, Render::CRenderContext &) noexcept {}
    virtual bool tag_transformer(const PHLWINDOWREF &, Render::IWindowTransformer *) noexcept = 0;
    virtual std::optional<LowerSceneCrop> lower_scene(Render::CRenderContext &, const PHLWINDOWREF &,
        const hyprimate::Box &, const SP<Render::IFramebuffer> &) noexcept = 0;
};
