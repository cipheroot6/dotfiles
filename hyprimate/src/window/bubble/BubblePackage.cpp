#include "window/bubble/BubblePackage.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace hyprimate::bubble_package {
    namespace {
        float f(double x) { return static_cast<float>(x); }
        Lane lane(double a, double b, double c, double d) { return {f(a), f(b), f(c), f(d)}; }
        void surface(std::span<Lane, SURFACE_LANES> out, const BubbleSurface &s) {
            out[0] = lane(s.half_size.x, s.half_size.y, s.core.x, s.core.y);
            out[1] = lane(s.corner, s.depth, s.content, s.film);
            out[2] = lane(s.visibility, s.ripple, s.thickness, s.flow);
            out[3] = lane(s.aureole, s.spherical, s.hole_count, s.transparency);
            out[4] = lane(s.motion.drag.x, s.motion.drag.y, s.motion.sheen, s.motion.round);
            out[5] = lane(s.motion.extent.x, s.motion.extent.y, s.motion.carry.x, s.motion.carry.y);
            for (std::size_t i = 0; i < 4; ++i) {
                out[6][i] = f(s.motion.wave_cos[i]);
                out[7][i] = f(s.motion.wave_sin[i]);
                const auto &b = s.motion.buds[i];
                out[8 + i] = lane(b.foot.x, b.foot.y, b.height, b.width);
                const auto &h = s.holes[i];
                out[12 + 4 * i] = lane(h.centre.x, h.centre.y, h.centre.z, h.radius);
                out[13 + 4 * i] = lane(h.rim, h.precursor, 0, 0);
                for (std::size_t j = 0; j < 4; ++j) {
                    out[14 + 4 * i][j] = f(h.amplitude[j]);
                    out[15 + 4 * i][j] = f(h.phase[j]);
                }
            }
        }
        void include(Box &b, double x, double y, double r) {
            const double left = std::min(b.x, x-r), top = std::min(b.y, y-r);
            b.w = std::max(b.x+b.w, x+r)-left;
            b.h = std::max(b.y+b.h, y+r)-top;
            b.x = left; b.y = top;
        }
    }
    Micro pack_micro(const BubbleMicro &b) {
        return {lane(b.centre.x,b.centre.y,b.radius,b.growth),
            lane(b.anchor.x,b.anchor.y,b.attach,b.collapse),
            lane(b.thickness,b.seed,b.flow,b.visibility),lane(b.squash.x,b.squash.y,0,0)};
    }
    Particle pack_particle(const BubbleParticle &p) {
        return {lane(p.centre.x,p.centre.y,p.tail.x,p.tail.y),
            lane(p.radius,p.tail_radius,p.depth,p.blur)};
    }
    void project(const Bubble &bubble, Vec2 size, double pixel_scale, Packet &out) {
        out = {};
        const auto &frame = bubble.frame(size);
        surface(std::span{out.surfaces.lanes}.first<SURFACE_LANES>(), frame.window);
        surface(std::span{out.surfaces.lanes}.subspan<SURFACE_LANES, SURFACE_LANES>(), frame.shell);
        out.bounds = bubble.bounds(size);
        const double pad = 4.0 / pixel_scale;
        const auto &shape = frame.window;
        const auto &deformation = shape.motion;
        if (shape.visibility > 0 && !deformation.still()) {
            const double half_x = std::max({1.0, shape.half_size.x, std::abs(deformation.extent.x)});
            const double half_y = std::max({1.0, shape.half_size.y, std::abs(deformation.extent.y)});
            const auto round_extent = bubble_round_half(shape.half_size, deformation);
            const double drag = std::hypot(deformation.drag.x, deformation.drag.y);
            const double round_reach = 1 + 2 * std::max({-deformation.round, deformation.round - 1, 0.0});
            double reach = (std::hypot(half_x, half_y) * round_reach + 32 + pad) *
                (1 + .35 * drag / std::max(1.0, std::min(round_extent.x, round_extent.y))) + 1.3 * drag;
            for (std::size_t i=0; i<4; ++i) {
                reach += 2 * std::hypot(deformation.wave_cos[i], deformation.wave_sin[i]) +
                    std::abs(deformation.buds[i].height);
            }
            include(out.bounds, size.x*.5 + deformation.carry.x, size.y*.5 + deformation.carry.y, reach + pad);
        }
        for (const auto &b : std::span(frame.formation).first(frame.formation_count)) {
            if (b.visibility <= 0 || b.radius <= 0) continue;
            out.formation[out.formation_count++] = pack_micro(b);
            const double r = b.radius * (1.4 + std::abs(b.squash.x) + std::abs(b.squash.y)) + pad;
            include(out.bounds,size.x*.5+b.centre.x,size.y*.5+b.centre.y,r);
            include(out.bounds,size.x*.5+b.anchor.x,size.y*.5+b.anchor.y,r);
        }
        for (const auto &b : std::span(frame.micro).first(frame.micro_count)) {
            if (b.visibility <= 0 || b.radius <= 0) continue;
            out.micro[out.micro_count++] = pack_micro(b);
            const double r = b.radius * (1.4 + std::abs(b.squash.x) + std::abs(b.squash.y)) + pad;
            include(out.bounds,size.x*.5+b.centre.x,size.y*.5+b.centre.y,r);
            include(out.bounds,size.x*.5+b.anchor.x,size.y*.5+b.anchor.y,r);
        }
        std::array<BubbleParticle, K_BUBBLE_MAX_PARTICLES> particles;
        const std::array<const BubbleSurface *, 2> surfaces{&frame.shell, &frame.window};
        for (const auto *s : surfaces) {
            const auto count = bubble_particles(*s, particles);
            for (const auto &p : std::span(particles).first(count)) {
                out.particles[out.particle_count++] = pack_particle(p);
                const double r = std::max(p.radius,p.tail_radius) + (4 + 2*p.blur)/pixel_scale;
                include(out.bounds,size.x*.5+p.centre.x,size.y*.5+p.centre.y,r);
                include(out.bounds,size.x*.5+p.tail.x,size.y*.5+p.tail.y,r);
            }
        }
        // Runs are kept in native window-then-shell order. Detached sectors are remapped to
        // exactly their original slices; gl_VertexID never forces an upload of a dense grid.
        unsigned runs = 0;
        const std::array<const BubbleSurface *, 2> ordered{&frame.window, &frame.shell};
        for (unsigned si=0; si<2; ++si) {
            const auto &s = *ordered[si];
            std::array<BubbleSheet,K_BUBBLE_MAX_SHEETS> sheets;
            const auto count = bubble_sheets(s,sheets);
            out.curls.meta[1+si] = f(count);
            for (std::size_t i=0; i<count; ++i) {
                const auto &p = sheets[i];
                auto *m = &out.curls.masks[(si*K_BUBBLE_MAX_SHEETS+i)*3];
                m[0] = lane(p.hole,p.phi,p.half_angle,0);
                for (unsigned j=0;j<4;++j) { m[1][j]=f(p.radii[j]); m[2][j]=f(p.onsets[j]); }
            }
            const auto add = [&](unsigned start,unsigned length,unsigned hole,int sheet) {
                if (!length || runs >= CURL_RUNS) return;
                auto *r = &out.curls.runs[runs++*5];
                const unsigned end = out.curl_vertices + length*CURL_SLICE_VERTICES;
                r[0] = lane(end,start,si,hole);
                if (sheet >= 0) {
                    const auto &p = sheets[static_cast<std::size_t>(sheet)];
                    r[1] = lane(sheet+1,p.phi,p.half_angle,std::clamp(1.0-p.age/.05,0.0,1.0));
                    r[2] = lane(p.pivot.x,p.pivot.y,p.pivot.z,p.rotation);
                    r[3] = lane(p.axis.x,p.axis.y,p.axis.z,p.scale);
                    r[4] = lane(p.translation.x,p.translation.y,p.translation.z,s.rupture_visibility);
                }
                // Bound the submitted triangles, not just the membrane. The peel's width is
                // capped at 64 and its turn is at least .8, so its displacement and lift
                // together are below 256 logical pixels. A detached rotation preserves length.
                const auto &h = s.holes[hole];
                const auto &m = s.motion;
                double amplitude = 1;
                for (const auto value : h.amplitude) amplitude += std::abs(value);
                double reach = s.spherical
                    ? std::min(s.half_size.x,s.half_size.y) + 256
                    : std::hypot(h.centre.x,h.centre.y) + std::abs(h.radius)*amplitude + 256;
                if (sheet >= 0) {
                    const auto &p = sheets[static_cast<std::size_t>(sheet)];
                    const double pivot = std::hypot(std::hypot(p.pivot.x,p.pivot.y),p.pivot.z);
                    reach = pivot + std::hypot(std::hypot(p.translation.x,p.translation.y),p.translation.z) +
                        std::abs(p.scale)*(reach+pivot);
                }
                const auto half = bubble_round_half(s.half_size,m);
                const double drag = std::hypot(m.drag.x,m.drag.y);
                double disturbance = drag + std::hypot(m.carry.x,m.carry.y);
                for (unsigned j=0;j<4;++j) {
                    disturbance += 2*std::hypot(m.wave_cos[j],m.wave_sin[j]) + std::abs(m.buds[j].height);
                }
                reach = (reach + std::hypot(m.extent.x,m.extent.y) + 1) *
                    (1 + std::abs(m.round)) *
                    (1 + drag/std::max(1.0,std::min(half.x,half.y))) + disturbance + pad;
                include(out.bounds,size.x*.5,size.y*.5,reach);
                out.curl_vertices = end;
            };
            if (s.visibility > 0 && s.aureole > 0) {
                for (std::size_t i=0;i<s.hole_count;++i) if (s.holes[i].radius>0)
                    add(0,CURL_SLICES,static_cast<unsigned>(i),-1);
            }
            for (std::size_t i=0;i<count;++i) {
                const auto &p=sheets[i];
                if (p.scale<=0 || s.rupture_visibility<=0) continue;
                constexpr double tau=2*std::numbers::pi;
                const double phi=std::fmod(p.phi+tau,tau);
                const int first=static_cast<int>(std::floor((phi-p.half_angle)*CURL_SLICES/tau));
                const int last=static_cast<int>(std::ceil((phi+p.half_angle)*CURL_SLICES/tau));
                const unsigned start=static_cast<unsigned>((first+int(CURL_SLICES))%int(CURL_SLICES));
                // A wrapped sector is one logical run; the vertex shader wraps each slice.
                add(start,static_cast<unsigned>(last-first),static_cast<unsigned>(p.hole),static_cast<int>(i));
            }
        }
        out.curls.meta[0] = f(runs);
        // Include native logical padding as well as the physical AA/filter footprint,
        // including the undeformed membrane when the output scale is fractional.
        const double margin = 2 + pad;
        out.bounds.x -= margin; out.bounds.y -= margin;
        out.bounds.w += 2*margin; out.bounds.h += 2*margin;
    }
}
