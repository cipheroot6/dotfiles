#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>
#include <utility>

#include "hyprimate_window_worker_v1.h"
#include "hyprimate_window_worker_v3.h"
#include "window/paper/PaperBounds.hpp"
#include "window/paper/PaperCrumple.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"
#include "window/paper/PaperRenderMesh.hpp"
#include "window/paper/PaperRenderMeshMath.hpp"

namespace {
using namespace hyprimate;
using namespace paper_render_mesh_math;
// Native High bound: 520 nodes (capacity), triangulated disk F = 2V - 2 - B
// with min boundary B = 2(8 + 8) from the Medium 8x8 open grid.
constexpr std::size_t MAX_FACES = 2 * 520 - 2 - 32;
constexpr std::size_t MAX_VERTICES = MAX_FACES * 12;
static_assert(sizeof(SPaperVertex) == 32);
struct Material { std::array<float, 24> words; };
static_assert(MAX_VERTICES * (sizeof(SPaperVertex) + sizeof(std::uint16_t)) + sizeof(Material) <= 512 * 1024);
// Match the host's publication slice; individual solver fixed steps can be
// shorter for strips or short transitions.
constexpr double PUBLICATION_SLICE = 1.0 / 240.0;
struct State {
    PaperCrumple solver, candidate;
    std::uint64_t drawn_serial = 0, candidate_serial = 0;
    std::array<PaperCrumple, 8> published{};
    std::array<std::uint64_t, 8> published_serial{};
    PaperSurface surface;
    CPaperRenderMesh mesh;
    PaperParams params;
    std::array<std::uint32_t, 15> words{};
    double width = 0, height = 0, backlog = 0;
    std::uint64_t serial = 0;
    std::uint32_t event = HYPRIMATE_OPEN;
};
alignas(State) std::byte storage[sizeof(State)];
State *state = nullptr;
alignas(4) std::array<std::uint16_t, MAX_VERTICES> indices{};
std::size_t initialized_indices = 0;
Material material{};
alignas(8) paper_interaction_handoff::V3Buffer handoff{};

Box box(const double (&v)[4]) { return {v[0], v[1], v[2], v[3]}; }
bool valid_box(Box b) {
    return is_usable(b) && std::abs(b.x) <= 1000000 && std::abs(b.y) <= 1000000 &&
        b.w >= 1 && b.h >= 1 && b.w <= paper_interaction_handoff::MaxLogicalExtent &&
        b.h <= paper_interaction_handoff::MaxLogicalExtent;
}
bool geometry(const HyprimateWindowObservationV1 &o) {
    return (o.event == HYPRIMATE_OPEN || o.event == HYPRIMATE_CLOSE) &&
        std::isfinite(o.scale) && o.scale > 0 && valid_box(box(o.capture)) && valid_box(box(o.body));
}
// Ascending manifest-name order. Native settings are stored as floats.
bool parameters(std::array<std::uint32_t, 15> &words, PaperParams &p) {
    for (std::uint32_t i = 0; i < words.size(); ++i) {
        HyprimateParameterV1 value{};
        const bool integer = i == 1 || i == 6 || i == 12;
        if (hyprimate_parameter(i, &value) != 0 || value.type != (integer ? HYPRIMATE_INT : HYPRIMATE_FLOAT)) return false;
        words[i] = value.words[0];
        if (integer) {
            const std::uint32_t lo = i == 12 ? 1 : 0;
            const std::uint32_t hi = i == 1 ? 6 : i == 6 ? 2 : 3;
            if (words[i] < lo || words[i] > hi) return false;
        } else {
            const float f = std::bit_cast<float>(words[i]);
            const float lo = i == 2 ? .1F : i == 4 ? 1.F : 0.F;
            const float hi = i == 2 ? .45F : i == 4 ? 60000.F : 1.F;
            if (!std::isfinite(f) || f < lo || f > hi) return false;
        }
    }
    const auto f = [&](unsigned i) { return std::bit_cast<float>(words[i]); };
    p.crease_persistence=f(0); p.crumple_origin=static_cast<PaperOrigin>(words[1]);
    p.crumple_size=f(2); p.crumpliness=f(3); p.duration=static_cast<double>(f(4))/1000;
    p.fold_density=f(5); p.force_direction=static_cast<PaperForce>(words[6]); p.inertia=f(7);
    p.paper_stiffness=f(8); p.rotation_intensity=f(9); p.settling=f(10); p.shading=f(11);
    p.simulation_quality=static_cast<PaperQuality>(words[12]); p.unfold_tension=f(13); p.variation=f(14);
    return true;
}
void flat(PaperSurface &s, double width, double height) {
    const double unit = std::sqrt(width * height), x = width / (2 * unit), y = height / (2 * unit);
    s.size = {width, height};
    s.points = {{{-x,-y,0},{0,0}}, {{x,-y,0},{1,0}}, {{x,y,0},{1,1}}, {{-x,y,0},{0,1}}};
    s.faces = {{{0,1,2},{}}, {{0,2,3},{}}};
    s.opacity = 0; s.shading = 0; s.shadow_strength = 0;
}
bool project(const HyprimateWindowObservationV1 &o) {
    const auto &s = state->surface;
    if (s.faces.empty() || s.faces.size() > (s.interaction_mesh ? 24 * 24 * 2 : MAX_FACES) ||
        s.points.empty()) return false;
    if (!state->mesh.build(s)) return false;
    const auto vertices = state->mesh.vertices();
    if (vertices.empty() || vertices.size() > MAX_VERTICES) return false;
    // The non-indexed reconstructed mesh always uses the same identity indices.
    while (initialized_indices < vertices.size()) {
        indices[initialized_indices] = static_cast<std::uint16_t>(initialized_indices);
        ++initialized_indices;
    }
    const Box capture = box(o.capture);
    const Vec3 light = normalized({-.32, -.42, 1});
    const Vec3 right = normalized({light.z, 0, -light.x});
    const Vec3 up = cross(light, right);
    const double shape = std::sqrt(capture.w / capture.h) / std::sqrt(s.size.x / s.size.y);
    Vec3 low{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
    Vec3 high{-low.x, -low.y, -low.z};
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const auto &vertex = vertices[i];
        const Vec3 point{vertex.x * shape, vertex.y / shape, vertex.z};
        const Vec3 projected{dot(right,point), dot(up,point), dot(light,point)};
        low.x=std::min(low.x,projected.x); low.y=std::min(low.y,projected.y); low.z=std::min(low.z,projected.z);
        high.x=std::max(high.x,projected.x); high.y=std::max(high.y,projected.y); high.z=std::max(high.z,projected.z);
    }
    const double pad = std::max(.01, static_cast<double>(s.thickness) * 4);
    material.words = {static_cast<float>(right.x),static_cast<float>(right.y),static_cast<float>(right.z),0,
        static_cast<float>(up.x),static_cast<float>(up.y),static_cast<float>(up.z),0,
        static_cast<float>(light.x),static_cast<float>(light.y),static_cast<float>(light.z),0,
        static_cast<float>((low.x+high.x)*.5),static_cast<float>((low.y+high.y)*.5),
        static_cast<float>((high.x-low.x)*.5+pad),static_cast<float>((high.y-low.y)*.5+pad),
        static_cast<float>(low.z-pad),static_cast<float>(high.z+pad),std::max(.0001F,s.thickness),
        static_cast<float>(std::clamp(s.shadow_strength,0.0,1.0))*.18F,
        std::clamp(s.shading,0.F,1.F),std::clamp(s.opacity,0.F,1.F),static_cast<float>(shape),static_cast<float>(1/shape)};
    const Box bounds = paper_bounds(s,capture);
    if (!is_usable(bounds)) return false;
    // The texture padding is total device pixels, shared equally on each side.
    // Geometry outside it is already clipped by the intermediate framebuffer.
    const double padding = 64 / o.scale;
    const double left = std::clamp(bounds.x, -padding, capture.w + padding - 1 / o.scale);
    const double top = std::clamp(bounds.y, -padding, capture.h + padding - 1 / o.scale);
    const double clipped_right = std::clamp(bounds.x + bounds.w, left + 1 / o.scale, capture.w + padding);
    const double bottom = std::clamp(bounds.y + bounds.h, top + 1 / o.scale, capture.h + padding);
    const bool clipped = left != bounds.x || top != bounds.y ||
        clipped_right != bounds.x + bounds.w || bottom != bounds.y + bounds.h;
    HyprimateWindowPoseResultV1 pose{};
    // Progress is the Open preparation readiness marker, not animation time.
    pose.progress = 1;
    pose.bounds[0]=left; pose.bounds[1]=top; pose.bounds[2]=clipped_right-left; pose.bounds[3]=bottom-top;
    if (clipped) {
        pose.flags = HYPRIMATE_WINDOW_CLIP_PRESENT;
        std::copy(std::begin(pose.bounds), std::end(pose.bounds), std::begin(pose.clip));
    }
    return hyprimate_window_stage_output(0,vertices.data(),vertices.size_bytes()) == 0 &&
        hyprimate_window_stage_output(1,&material,sizeof(material)) == 0 &&
        hyprimate_window_stage_output(2,indices.data(),vertices.size()*sizeof(std::uint16_t)) == 0 &&
        hyprimate_window_pose_result(&pose) == 0;
}
}

extern "C" HYPRIMATE_ENTRY("simulate") std::int32_t simulate() {
    HyprimateWindowWorkerJobV1 job{};
    if (hyprimate_worker_job(&job) != 0 || job.reserved || !std::isfinite(job.advance_s) ||
        job.advance_s < 0 || job.advance_s > .05 || job.observation.delta_s != 0 || !geometry(job.observation)) return -1;
    HyprimateWindowWorkerPublicationV3 publication{};
    if (hyprimate_worker_publication(&publication) != 0 || publication.reserved ||
        publication.publish_eligible > 1 || publication.open_to_close > 1) return -1;
    const auto &o = job.observation;
    std::array<std::uint32_t, 15> words{};
    PaperParams p;
    if (!parameters(words,p)) return -1;
    if (state && state->event == HYPRIMATE_OPEN && publication.last_drawn_serial &&
        publication.last_drawn_serial != state->drawn_serial) {
        if (publication.last_drawn_serial != state->candidate_serial) return -1;
        std::size_t slot = state->published_serial.size();
        for (std::size_t i = 0; i < state->published_serial.size(); ++i) {
            if (!state->published_serial[i]) { slot = i; break; }
            if (publication.retain_from_serial &&
                state->published_serial[i] < publication.retain_from_serial &&
                (slot == state->published_serial.size() ||
                 state->published_serial[i] < state->published_serial[slot])) slot = i;
        }
        if (slot == state->published_serial.size()) {
            slot = 0;
            for (std::size_t i = 1; i < state->published_serial.size(); ++i)
                if (state->published_serial[i] < state->published_serial[slot]) slot = i;
        }
        state->published[slot] = std::move(state->candidate);
        state->published_serial[slot] = state->candidate_serial;
        state->drawn_serial = std::exchange(state->candidate_serial, 0);
    }
    Vec2 cursor{.5,.5};
    if (o.flags & HYPRIMATE_WINDOW_POINTER_VALID) {
        if (!std::isfinite(o.pointer[0]) || !std::isfinite(o.pointer[1])) return -1;
        cursor={std::clamp((o.pointer[0]-o.capture[0])/o.capture[2],0.,1.),
                std::clamp((o.pointer[1]-o.capture[1])/o.capture[3],0.,1.)};
    }
    if (job.op == HYPRIMATE_WINDOW_WORKER_BEGIN) {
        if (state || job.advance_s != 0 || publication.open_to_close) return -1;
        state = new (storage) State{};
        state->words=words; state->params=p; state->width=o.capture[2]; state->height=o.capture[3]; state->serial=job.serial;
        state->event=o.event;
        if (o.event == HYPRIMATE_OPEN) {
            if (!state->solver.setup_open(p,o.event_seed,{state->width,state->height},cursor)) return -1;
            flat(state->surface,state->width,state->height);
        } else {
            const auto received = hyprimate_worker_read_handoff(handoff.data(), handoff.size());
            if (received < 0 || received > 1 || (received == 1 && publication.last_drawn_serial)) return -1;
            PaperSurface initial;
            std::optional<PaperInteraction::Snapshot> interaction;
            if (received == 0) {
                if (!publication.last_drawn_serial ||
                    !paper_interaction_handoff::decode(handoff, publication.last_drawn_serial, initial, interaction)) return -1;
            }
            state->solver.begin(Transition::Close,p,o.event_seed,{state->width,state->height},cursor,
                {}, received == 0 ? &initial : nullptr);
            if (!state->solver.active()) return -1;
            if (received == 0) state->surface = std::move(initial);
            else state->solver.frame(state->surface);
        }
    } else if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE && publication.open_to_close) {
        const auto close_serial = publication.rollback_serial;
        if (!state || state->event != HYPRIMATE_OPEN || o.event != HYPRIMATE_CLOSE ||
            job.serial <= state->serial || job.advance_s != 0 || !close_serial) return -1;
        std::size_t found = state->published_serial.size();
        for (std::size_t i = 0; i < state->published_serial.size(); ++i)
            if (state->published_serial[i] == close_serial) { found = i; break; }
        if (found == state->published_serial.size()) return -1;
        state->solver = std::move(state->published[found]);
        state->candidate = PaperCrumple{};
        state->drawn_serial = state->candidate_serial = 0;
        state->event = o.event; state->serial = job.serial; state->words = words; state->params = p;
        state->width = o.capture[2]; state->height = o.capture[3]; state->backlog = 0;
        state->solver.begin(Transition::Close,p,o.event_seed,{state->width,state->height},cursor);
        if (!state->solver.active()) return -1;
        state->solver.frame(state->surface);
    } else if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE) {
        if (!state || job.serial <= state->serial || words != state->words ||
            o.event != state->event || o.capture[2] != state->width || o.capture[3] != state->height) return -1;
        state->serial=job.serial;
        state->backlog=std::min(state->backlog+job.advance_s,.05);
        if (const auto pending=state->solver.pending_open_steps()) {
            if (*pending) state->solver.resume_open(1);
            else {
                if (!state->solver.finalize_open()) return -1;
                state->solver.frame(state->surface);
            }
        } else {
            const double dt=std::min(state->backlog,PUBLICATION_SLICE);
            state->backlog-=dt;
            if (!state->solver.advance(dt)) {
                const HyprimateWindowWorkerResultV1 done{HYPRIMATE_WINDOW_WORKER_COMPLETE,0};
                return hyprimate_worker_result(&done);
            }
            if (publication.publish_eligible) state->solver.frame(state->surface);
        }
    } else return -1;
    if (state->event == HYPRIMATE_OPEN && publication.publish_eligible) {
        state->candidate = state->solver;
        state->candidate_serial = job.serial;
    }
    // A job the host will not publish only advances the solver: its pose is discarded, so
    // skip building and staging the mesh (the host offers up to twelve slices per display
    // tick and publishes only the last). The next published job rebuilds from solver state.
    if (!publication.publish_eligible || state->surface.opacity == 0) {
        HyprimateWindowPoseResultV1 pose{};
        // Finalization can still be transparent: signal readiness independently
        // of whether this pose contains geometry.
        pose.progress = state->solver.pending_open_steps() ? 0 : 1;
        pose.bounds[2] = o.capture[2]; pose.bounds[3] = o.capture[3];
        const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_POSE,0};
        return hyprimate_window_stage_output(0,nullptr,0) == 0 &&
            hyprimate_window_stage_output(1,nullptr,0) == 0 &&
            hyprimate_window_stage_output(2,nullptr,0) == 0 &&
            hyprimate_window_pose_result(&pose) == 0 && hyprimate_worker_result(&result) == 0 ? 0 : -1;
    }
    if (!project(o)) return -1;
    const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_POSE,0};
    return hyprimate_worker_result(&result);
}
