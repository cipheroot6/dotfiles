#pragma once

#include <array>
#include <cmath>
#include <optional>

#include <hyprgraphics/egl/Egl.hpp>
#include <hyprland/src/render/Texture.hpp>

#include "gl/NativeResource.hpp"
#include "shader/GlesRuntime.hpp"
#include "workspace/WorkspaceFrame.hpp"

namespace hyprimate::workspace {
    // This is the accumulated scene layout, not independent layer images.
    // Legacy individual captures alias bottom/windows. Scene-stack individual
    // captures also retain the aggregate boundaries and can lease those views.
    bool aggregate_endpoint_layout(
        const WorkspaceCapture &capture, bool history = false, bool individual = false);

    using WorkspaceViewNames = std::array<GLuint, shader::WORKSPACE_VIEW_COUNT>;

    // Called only after the current output turn establishes the receipt and
    // capture owner for both endpoints. The resulting names cannot escape the
    // synchronous render; the caller pins the owning capture slots until return.
    std::optional<WorkspaceViewNames> lease_workspace_views(const WorkspaceCapture &source,
        const WorkspaceCapture &destination,
        const SP<Render::IFramebuffer> &presentation,
        Vector2D extent,
        shader::WorkspaceCaptureProfile profile,
        const SP<Render::IFramebuffer> &live_output = {},
        const SP<Render::IFramebuffer> &live_current = {},
        bool individual = false);
}  // namespace hyprimate::workspace
