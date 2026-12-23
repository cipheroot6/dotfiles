// Standalone native mesh-size probe; not linked into the WASI package.
#include <algorithm>
#include <cstdio>
#include "window/paper/PaperCrumple.hpp"

int main() {
    using namespace hyprimate;
    for (auto size : {Vec2{320,240}, Vec2{640,480}, Vec2{960,540}, Vec2{960,960}}) {
        for (auto quality : {PaperQuality::Low, PaperQuality::Medium}) {
            PaperParams p;
            p.duration = .6;
            p.simulation_quality = quality;
            PaperCrumple solver;
            PaperSurface surface;
            if (!solver.setup_open(p, 1, size)) return 1;
            while (*solver.pending_open_steps()) solver.resume_open(1);
            if (!solver.finalize_open()) return 1;
            std::size_t points = 0, faces = 0;
            do {
                solver.frame(surface);
                points = std::max(points, surface.points.size());
                faces = std::max(faces, surface.faces.size());
            } while (solver.advance(1. / 240));
            // Twelve native reconstructed vertices and twelve u16 indices per
            // physical face, plus the 96-byte material block.
            std::printf("%.0fx%.0f %s points=%zu faces=%zu packet=%zu\n", size.x, size.y,
                quality == PaperQuality::Low ? "low" : "medium", points, faces, faces * 408 + 96);
        }
    }
}
