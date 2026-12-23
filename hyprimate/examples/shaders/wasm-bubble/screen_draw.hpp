#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "hyprimate_screen_layer_v1.hpp"
#include "window/bubble/BubbleScreen.hpp"

namespace bubble_draw {
using hyprimate::bubble_screen::Lane;
using hyprimate::bubble_screen::View;
// Runs partition a strand's edges; adjacent runs may share their endpoint.
constexpr std::size_t PER_PRODUCER = hyprimate::K_BUBBLE_WAKE_NODES * 6 +
    (hyprimate::K_BUBBLE_WAKE_BUBBLES + hyprimate::bubble_screen::MAX_BEADS) * 3;
constexpr std::size_t MAX_PRODUCERS = 8, MAX_VERTICES = MAX_PRODUCERS * PER_PRODUCER;
struct Vertex { Lane position{}, data0{}, data1{}, data2{}, data3{}; };
static_assert(sizeof(Vertex) == 80);
inline hyprimate::screen::Vertices<Vertex, MAX_VERTICES> buffer{};
inline hyprimate::screen::Frame<MAX_PRODUCERS> frame{};
inline bool append(const Vertex &v) { return buffer.append(v); }
inline bool pack(const View &v, const HyprimateContinuationOutputV1 &output,
                 const HyprimateContinuationScreenV1 &screen) {
    const float scale = static_cast<float>(output.scale);
    const float ox = static_cast<float>(output.logical[0]), oy = static_cast<float>(output.logical[1]);
    const float cx = v.wake_bounds[0] + v.wake_bounds[2]*.5f;
    const float cy = v.wake_bounds[1] + v.wake_bounds[3]*.5f;
    const auto point = [&](float x, float y) -> std::array<float,2> {
        return {(x-ox)*scale, (y-oy)*scale};
    };
    for (std::size_t s=0; s<static_cast<std::size_t>(v.counts[1]); ++s) {
        const auto &segment=v.segments[s];
        const auto first=static_cast<std::size_t>(segment[0]), count=static_cast<std::size_t>(segment[1]);
        if (count<2 || first+count>static_cast<std::size_t>(v.counts[0])) return false;
        const auto film_vertex = [&](std::size_t i, float side) {
            const auto &n=v.nodes[2*i], &state=v.nodes[2*i+1];
            const float reach=std::max(state[0]*1.15f,1.5f/scale);
            const auto p=point(cx+n[0]-n[3]*side*reach,cy+n[1]+n[2]*side*reach);
            Vertex out{}; out.position={p[0],p[1],0,0};
            out.data0={state[1],side*reach/std::max(state[0],.001f),state[2],state[3]};
            out.data1={state[0],v.material[0],segment[2],segment[3]}; return out;
        };
        for (std::size_t i=0; i+1<count; ++i) {
            const auto a=film_vertex(first+i,-1), b=film_vertex(first+i,1);
            const auto c=film_vertex(first+i+1,-1), d=film_vertex(first+i+1,1);
            if (!append(a)||!append(b)||!append(c)||!append(c)||!append(b)||!append(d)) return false;
        }
    }
    const auto triangle = [&](Vertex base, float x0, float y0, float x1, float y1) {
        base.position={x0,y0,base.position[2],0}; if (!append(base)) return false;
        base.position[0]=x0+2*(x1-x0); if (!append(base)) return false;
        base.position[0]=x0; base.position[1]=y0+2*(y1-y0); return append(base);
    };
    for (std::size_t i=0; i<static_cast<std::size_t>(v.counts[2]); ++i) {
        const auto &b=v.bubbles[i];
        const auto c=point(cx+b[0][0],cy+b[0][1]), a=point(cx+b[1][0],cy+b[1][1]);
        const float radius=b[0][2]*scale, pad=radius*(1.4f+std::abs(b[3][0])+std::abs(b[3][1]))+3;
        Vertex out{}; out.position[2]=1; out.data0={c[0],c[1],a[0],a[1]};
        out.data1={radius,b[0][3],b[1][2],b[1][3]}; out.data2=b[2]; out.data3=b[3];
        if (!triangle(out,std::min(c[0],a[0])-pad,std::min(c[1],a[1])-pad,
                std::max(c[0],a[0])+pad,std::max(c[1],a[1])+pad)) return false;
    }
    for (std::size_t i=0; i<static_cast<std::size_t>(v.counts[3]); ++i) {
        const auto &b=v.beads[i]; const auto c=point(b[0][0],b[0][1]), tail=point(b[0][2],b[0][3]);
        const float r=std::max(b[1][0],b[1][1])*scale+2+b[1][3]*2;
        Vertex out{}; out.position[2]=2; out.data0={c[0],c[1],tail[0],tail[1]};
        out.data1={b[1][0]*scale,b[1][1]*scale,b[1][2],b[1][3]};
        if (!triangle(out,std::min(c[0],tail[0])-r,std::min(c[1],tail[1])-r,
                std::max(c[0],tail[0])+r,std::max(c[1],tail[1])+r)) return false;
    }
    (void)screen;
    return true;
}
} // namespace bubble_draw
