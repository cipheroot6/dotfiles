#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "window/paper/PaperSurface.hpp"

namespace hyprimate::paper {
    class Topology;

    // Self-contact for a linearly predicted substep. prev is never modified.
    // Cached edges are reused only while every face index remains identical.
    class ContactSolver {
      public:
        enum class Quality { Standard, Compact };

        // Optional elastic projection is interleaved between changed contact
        // passes. It may modify x only: no remeshing, prev or mass changes.
        // Fresh swept discovery always follows it; final projection is contact.
        void solve(Topology &mesh,
            double thickness,
            double friction,
            void (*elasticity)(void *) = nullptr,
            void *context = nullptr,
            Quality quality = Quality::Standard);
        void reset();

      private:
        struct Bounds {
            Vec3 lo{}, hi{};
            std::uint32_t face = 0;
        };
        // Six fixed diagonal separating axes supplement the XYZ sweep boxes.
        struct DiagonalBounds {
            std::array<double, 6> lo{}, hi{};
        };
        struct Constraint {
            std::array<std::uint32_t, 4> node{};
            std::array<double, 4> weight{};
            Vec3 normal{}, tangent{};
            double impulse = 0;
            // Relative material position at TOI; pre-impact free slip is excluded.
            Vec3 previous{};
            double inverse_mass = 0;
        };
        std::vector<Bounds> bounds_;
        std::vector<Bounds> node_bounds_;
        std::vector<DiagonalBounds> node_diagonal_, face_diagonal_, edge_diagonal_;
        // Direct VF and unique-edge sweeps emit each physical feature once.
        std::vector<std::array<std::uint32_t, 5>> features_;
        std::vector<std::array<std::uint32_t, 2>> edges_;
        std::vector<std::array<std::uint32_t, 3>> edge_faces_;
        bool edge_faces_valid_ = false;
        // Sweep order keys and the live interval list stay compact; sorting
        // moves 24 bytes per box instead of the full 56-byte record.
        struct SweepKey {
            double lo, hi;
            std::uint32_t face, source;
        };
        // Interval that may still overlap later boxes: its end along the sweep axis,
        // its extent across the other two axes, and its box id.
        struct ActiveBox {
            double hi, across_lo[2], across_hi[2];
            std::uint32_t face;
        };
        std::vector<SweepKey> sweep_keys_;
        std::vector<Bounds> sweep_sorted_;
        // Vertex-face sweeps pair boxes of opposite kinds only, so faces and vertices
        // keep separate lists (active_ holds faces, or every edge in an edge sweep).
        std::vector<ActiveBox> active_, active_vertices_;
        std::vector<Constraint> contacts_;
        std::vector<unsigned char> protected_;
        // Per-solve impact zones; retain capacity, never reuse node identities.
        std::vector<Vec3> impact_goal_, impact_transport_;
        std::vector<std::uint32_t> impact_parent_;
        std::vector<double> impact_fraction_, impact_mass_;
        std::vector<unsigned char> impact_fixed_;

        void broadphase(const Topology &mesh, double thickness);
        void narrowphase(const Topology &mesh, double thickness);
        void resolve_impacts(Topology &mesh, double thickness);
    };
}  // namespace hyprimate::paper
