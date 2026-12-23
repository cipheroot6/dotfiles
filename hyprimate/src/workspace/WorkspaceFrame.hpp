#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <hyprland/src/render/Framebuffer.hpp>
#include <hyprutils/math/Box.hpp>

#include "workspace/WorkspaceJourney.hpp"

namespace hyprimate::workspace {
    // Full transformed-monitor textures, using the native framebuffer orientation.
    // RGB keeps the native accumulated backdrop (including blur and shadows).
    // Foreground premultiplied RGB = accumulated.rgb - backdrop.rgb * (1-alpha).
    struct WorkspaceLayer {
        SP<Render::IFramebuffer> accumulated;
        SP<Render::IFramebuffer> backdrop;
    };

    // Cropped planes sample local UV [0,1]. Rectangles and temporal geometry are
    // presentation-only: rendering must never rewrite the retained native capture.
    struct WorkspaceFloating {
        std::int64_t identity = 0;
        CBox rect;  // Normalized monitor coordinates, x right and y down; includes decorations.
        WorkspaceLayer layer;
        bool cropped = true;
        float opacity = 1.F;
        WorkspaceLayer previous_layer;
        float live_mix = 1.F;
        double order = 0.0;  // Native stacking order, interpolated only in presentation metadata.
    };

    struct WorkspaceCapture {
        std::int64_t identity = 0;
        JourneyEndpoint endpoint;
        SP<Render::IFramebuffer> composite;
        SP<Render::IFramebuffer> wallpaper;
        WorkspaceLayer bottom;
        WorkspaceLayer windows;
        WorkspaceLayer top;
        std::shared_ptr<std::vector<WorkspaceFloating>> floating;
        bool layered = false;
        // Only composites rendered with a capture-local blur cache may be shader inputs.
        bool shader_readable = false;
        // Changes whenever the physical capture slots are repopulated. Zero
        // means no approved named scene views for this endpoint.
        std::uint64_t shader_receipt = 0;
        // Set only by the wallpaper boundary copy. Procedural replay has no
        // comparable pixel generation across independently executed captures.
        bool wallpaper_comparable = false;
        std::shared_ptr<const WorkspaceCapture> previous;
        // At most one immutable prior generation; never a linked history.
        double live_mix = 1.0;
    };

    // Tickets carry only provenance and presentation parameters, not texture
    // references. A stale queued pass cannot keep a retired bank alive.
    struct WorkspaceViewGeneration {
        std::uint64_t receipt = 0;
        std::int64_t identity = 0;
        JourneyEndpoint endpoint;

        bool operator==(const WorkspaceViewGeneration &) const = default;
    };

    struct WorkspaceViewStamp {
        WorkspaceViewGeneration current;
        WorkspaceViewGeneration previous;
        float mix = 1.F;
    };

    struct WorkspacePreview {
        // Both images, when present, are plugin-owned, mip-complete thumbnails.
        JourneyEndpoint endpoint;
        SP<Render::IFramebuffer> image;
        SP<Render::IFramebuffer> previous_image;
        float live_mix = 1.F;
    };

    struct WorkspaceFrame {
        WorkspaceCapture source;
        WorkspaceCapture destination;
        SP<Render::IFramebuffer> presentation;
        std::shared_ptr<const std::vector<WorkspacePreview>> neighbors;
        bool native_hud = false;
        WorkspaceViewStamp source_view;
        WorkspaceViewStamp destination_view;
    };
}  // namespace hyprimate::workspace
