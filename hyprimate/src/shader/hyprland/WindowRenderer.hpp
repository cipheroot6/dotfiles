#pragma once

#include <memory>
#include <string>

#include "shader/Package.hpp"
#include "shader/GlesRuntime.hpp"
#include "shader/hyprland/HyprShaderProgram.hpp"

#include "window/hyprland/HyprAnimationCanvas.hpp"

namespace hyprimate::shader {
    // One instance per window transition. The render callback borrows the mapped
    // framebuffer or an isolated copy of the authorized native close snapshot.
    class WindowRenderer {
      public:
        explicit WindowRenderer(std::shared_ptr<WindowProgram> program, std::uint64_t diagnostic_seed);
        ~WindowRenderer();
        WindowRenderer(const WindowRenderer &) = delete;
        WindowRenderer &operator=(const WindowRenderer &) = delete;

        Box bounds(const Box &capture) const noexcept;
        bool requests_retained_close_recenter() const noexcept;
        bool requires_retained_close_recenter() const noexcept;
        bool uses_window_lifecycle() const noexcept;
        bool accepts_partial_close_source() const noexcept;
        bool uses_window_worker() const noexcept;
        bool uses_normalized_worker() const noexcept;
        bool settles_open_alpha() const noexcept;
        bool uses_capture_projection() const noexcept;
        static bool accepts_mapped_capture(const Box &capture, double scale) noexcept;
        bool validate_window_capture(const Box &capture, double scale, std::string &error) const;
        bool rebind_window_lifecycle(const Box &capture, double scale,
            std::uint64_t first_valid_tick, std::string &error);
        bool set_window_obstacles(const HyprimateWindowWorkerObstaclesV3 &obstacles);
        bool observe_window(const HyprimateWindowObservationV1 &observation, const Values &values,
            HyprimateWindowStepResultV1 &result, std::string &error, std::uint32_t edge_sides,
            const HyprimateWindowOutputLayoutV1 *layout = nullptr);
        bool observe_window_with_continuations(const HyprimateWindowObservationV1 &observation,
            const Values &values, HyprimateWindowStepResultV1 &result, ContinuationIngress &ingress,
            std::string &error, std::uint32_t edge_sides, const HyprimateWindowOutputLayoutV1 *layout = nullptr);
        bool project_window(const HyprimateWindowObservationV1 &observation, const Frame &frame,
            std::string &error);
        bool project_window_with_continuations(const HyprimateWindowObservationV1 &observation,
            const Frame &frame, ContinuationIngress &ingress, std::string &error);
        WindowProjectStatus project_worker_window(const HyprimateWindowObservationV1 &observation,
            const Frame &frame, std::string &error);
        bool stage_worker_continuations(ContinuationIngress &ingress, std::string &error);
        bool authorize_worker_window(std::uint64_t tick, wasm::WindowWorkerPool &pool,
            const Box &source_device, std::string &error, std::uint64_t source_token = 0,
            std::uint8_t source_declarations = 0, bool *source_queued = nullptr);
        void revoke_window_worker() noexcept;
        bool suspend_window_worker_for_close() noexcept;
        bool suspend_window_worker_for_drawn_close(std::uint64_t serial) noexcept;
        bool accept_window_worker_raster(std::uint64_t serial) noexcept;
        bool note_owner_draw(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame) noexcept;
        bool confirm_presented(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame,
            PresentationProvenance provenance) noexcept;
        void discard_pending_presentation(std::uint64_t serial, std::uint64_t monitor, std::uint64_t frame) noexcept;
        std::uint64_t select_continuation() const noexcept;
        std::uint64_t pending_drawn_serial() const noexcept;
        std::uint64_t committed_worker_serial() const noexcept;
        WindowHandoff retire_window_worker_for_close(std::uint64_t serial) noexcept;
        const WindowPose *retired_window_pose(std::uint64_t serial) const noexcept;
        Box retired_window_bounds(std::uint64_t serial, const Box &capture) const noexcept;
        bool bridge_eligible() const noexcept;
        bool draw_close_bridge(const animation::Draw<CHyprAnimationCanvas> &draw,
            WindowRenderer &predecessor, std::string &error);
#ifdef HYPRIMATE_WORKER_RECEIPT_MARKER
        std::uint64_t drawn_worker_serial() const noexcept;
#endif
        WindowHandoff take_window_handoff() noexcept;
        bool set_window_handoff(WindowHandoff handoff) noexcept;
        const WindowPose *window_pose(WindowPoseSelection selection) const noexcept;
        Box window_bounds(const Box &capture) const noexcept;
        bool resize(const Box &capture, double scale, std::string &error);
        bool bind_close_source(const Box &source, const CHyprAnimationCanvas::Image &image,
            std::string &error);
        bool bind_recentered_close_source(const Box &source, const Box &paint, Vec2 backing_size,
            const CHyprAnimationCanvas::Image &image, std::string &error);
        bool bind_interior_close_source(const Box &source, Vec2 backing_size,
            const CHyprAnimationCanvas::Image &image, std::string &error);
        void advance(const Frame &frame) noexcept;
        const HyprimateWindowObservationV1 *capture_model_observation() const noexcept;
        bool draw(const animation::Draw<CHyprAnimationCanvas> &draw, bool closing, std::string &error,
            WindowRenderer *predecessor = nullptr, const HyprimateWindowObservationV1 *capture_input = nullptr,
            const Frame *capture_frame = nullptr);

      private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}  // namespace hyprimate::shader
