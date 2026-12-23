#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "window/paper/PaperContact.hpp"
#include "window/paper/PaperSurface.hpp"
#include "window/paper/PaperTopology.hpp"

namespace hyprimate {

    // Non-owning; the context must outlive the synchronous operation.
    struct PaperCancellation {
        const void *context = nullptr;
        bool (*requested)(const void *) = nullptr;
        bool stop_requested() const { return requested && requested(context); }
    };

    // Worker-owned, graphics-independent thin sheet. Material coordinates and signed plastic
    // hinge memory survive direction changes; event entropy affects applied forces only.
    class PaperCrumple {
      public:
        // Fresh windows use reset/new state. Active reversals retain the material
        // metric even if capture size changes. Cancellation is checked per preparation
        // tick; a cancelled caller must suppress publication of this inactive state.
        void begin(Transition,
            const PaperParams &,
            std::uint64_t seed,
            Vec2 size,
            Vec2 cursor_uv = {0.5, 0.5},
            PaperCancellation stop = {},
            const PaperSurface *interaction = nullptr);

        // Prepare a fresh Open in place. An active or closed model must use begin()
        // for a reversal; another setup while pending starts over.
        [[nodiscard]] bool setup_open(const PaperParams &,
            std::uint64_t seed,
            Vec2 size,
            Vec2 cursor_uv = {0.5, 0.5},
            PaperCancellation stop = {});
        // No value outside preparation; zero means packed but not yet publishable.
        [[nodiscard]] std::optional<unsigned> pending_open_steps() const noexcept;
        // Complete at most max_steps original packing ticks. This bounds step count,
        // not the cost of a tick. Observed cancellation resets the model as begin() does.
        void resume_open(unsigned max_steps, PaperCancellation stop = {});
        [[nodiscard]] bool finalize_open(PaperCancellation stop = {});

        // While preparing, advance() does nothing and frame() clears geometry and opacity.
        bool advance(double seconds);
        bool active() const noexcept;
        bool closed() const noexcept;
        void frame(PaperSurface &) const;
        void reset();

      private:
        enum class Phase : std::uint8_t { Flat, PreparingOpen, Opening, Closing, Closed };
        enum class OpenRest : std::uint8_t { Moving, Flat, ContactBent };
        struct Grip {
            Vec2 uv;
            double start, angle, lift, strength;
        };
        struct Jaw {
            Vec3 normal;
            double start, scale;
        };
        struct OpeningLoad {
            Vec3 target;
            // Per-iteration share of this region's remaining unfolding removed this tick.
            double rim, gain;
        };

        void choose_forces(std::uint64_t seed, Vec2 cursor);
        bool setup_transition(Transition,
            const PaperParams &,
            std::uint64_t seed,
            Vec2 size,
            Vec2 cursor_uv,
            PaperCancellation,
            const PaperSurface *interaction);
        void start_transition(Transition);
        void step(bool closing, bool adapt = true);
        void project_strain();
        void project_enclosure();
        void project_bends(double support_gap);
        double previous_hinge_angle(std::size_t index);
        void flatten();
        void finish_open();
        bool step_open_flatten();
        bool flat_projection_safe(bool previous = false, const Vec3 *candidate = nullptr) const;
        double flat_error_pixels(bool previous = false) const;
        OpenRest open_rest() const;
        bool open_stalled();
        Vec3 rest(Vec2 uv) const noexcept;
        Vec3 force(const paper::Node &) const noexcept;
        double opacity() const noexcept;

        paper::Topology m_topology;
        paper::ContactSolver m_contacts;
        PaperParams m_params{};
        Vec2 m_size{1, 1}, m_material{1, 1}, m_origin{0.5, 0.5};
        Vec2 m_output_size{1, 1};
        std::array<Grip, 6> m_grips{};
        std::array<Jaw, 16> m_jaws{};
        Phase m_phase = Phase::Flat;
        unsigned m_open_steps_left = 0;
        unsigned m_open_quiet_ticks = 0, m_open_flatten_ticks = 0, m_open_stall_ticks = 0;
        std::vector<Vec3> m_open_stall_anchor;
        double m_fraction = 0, m_previous_fraction = 0, m_accumulator = 0;
        // Strain sweeps per contact solve, read by the elasticity callback.
        unsigned m_elasticity_sweeps = 32;
        double m_step = 1.0 / 240.0;
        // Opening platen starts at the packet's height plus flap headroom.
        double m_press_height = 0;
        float m_initial_shadow = 0;
        std::uint64_t m_tick = 0;
        // Capacity-retained per-tick loads; no grip/transcendental work in solver sweeps.
        std::vector<OpeningLoad> m_opening_loads;
        // Closing hand compliance is driven by material strain.
        std::vector<double> m_grip_compliance;
        std::vector<double> m_previous_angles;
        std::vector<Vec3> m_open_flatten_candidate;
        mutable std::vector<std::pair<std::uint64_t, float>> m_crease_scratch;
    };

}  // namespace hyprimate
