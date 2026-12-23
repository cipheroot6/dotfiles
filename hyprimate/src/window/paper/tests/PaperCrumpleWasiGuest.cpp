#include <cstddef>
#include <cstdint>
#include <new>

#include "hyprimate_wasm_v1.h"
#include "hyprimate_math_v1.h"
#include "window/paper/PaperCrumple.hpp"
#include "window/paper/tests/PaperCrumpleWasiFixture.hpp"

namespace {
using namespace hyprimate;
using namespace paper_wasi_fixture;
struct Model { PaperCrumple solver; PaperSurface surface; };
alignas(Model) std::byte storage[sizeof(Model)];
Model *model = nullptr;
Header header{};
Point points[MaxPoints]{};
Face faces[MaxFaces]{};

int publish(bool pose) {
    if (!model) return -1;
    model->solver.frame(model->surface);
    const auto &s = model->surface;
    const auto pending = model->solver.pending_open_steps();
    if (!pose && (!pending || !s.points.empty() || !s.faces.empty() || s.opacity != 0)) return -1;
    if (pose && (pending || s.points.size() > MaxPoints || s.faces.size() > MaxFaces)) return -1;
    header = {};
    header.state = pending ? Pending : model->solver.active() ? Pose : Complete;
    header.remaining = pending.value_or(0);
    header.size[0] = s.size.x; header.size[1] = s.size.y;
    header.shadow_strength = s.shadow_strength;
    header.thickness = s.thickness; header.opacity = s.opacity; header.shading = s.shading;
    header.interaction_mesh = s.interaction_mesh;
    if (pose) {
        header.points = static_cast<std::uint32_t>(s.points.size());
        header.faces = static_cast<std::uint32_t>(s.faces.size());
        for (std::uint32_t i = 0; i < header.points; ++i) {
            const auto &p = s.points[i];
            points[i] = {p.position.x, p.position.y, p.position.z, p.uv.x, p.uv.y, p.contact, 0};
        }
        for (std::uint32_t i = 0; i < header.faces; ++i) {
            const auto &f = s.faces[i];
            faces[i] = {{f.vertex[0], f.vertex[1], f.vertex[2]},
                        {f.crease[0], f.crease[1], f.crease[2]}};
        }
    }
    if (hyprimate_window_stage_output(Metadata, &header, sizeof(header)) != 0) return -1;
    if (!pose) return 0;
    if (hyprimate_window_stage_output(Points, header.points ? points : nullptr,
            header.points * sizeof(Point)) != 0) return -1;
    return hyprimate_window_stage_output(Faces, header.faces ? faces : nullptr,
        header.faces * sizeof(Face));
}
}

extern "C" HYPRIMATE_ENTRY("setup") std::int32_t setup() {
    HyprimateWindowObservationV1 o{};
    if (hyprimate_window_observation(&o) != 0 || o.capture[2] <= 0 || o.capture[3] <= 0) return -1;
    if (model) model->~Model();
    model = new (storage) Model{};
    if (!model->solver.setup_open(params(o), o.event_seed, {o.capture[2], o.capture[3]}, cursor(o))) return -1;
    return publish(false);
}
extern "C" HYPRIMATE_ENTRY("prepare_quantum") std::int32_t prepare_quantum() {
    if (!model || !model->solver.pending_open_steps() || *model->solver.pending_open_steps() == 0) return -1;
    model->solver.resume_open(PrepStepsPerCall);
    return publish(false);
}
extern "C" HYPRIMATE_ENTRY("finalize") std::int32_t finalize() {
    if (!model || !model->solver.finalize_open()) return -1;
    return publish(true);
}
extern "C" HYPRIMATE_ENTRY("advance") std::int32_t advance() {
    HyprimateWindowObservationV1 o{};
    if (!model || !model->solver.active() || hyprimate_window_observation(&o) != 0) return -1;
    model->solver.advance(o.delta_s);
    return publish(true);
}

// Exercise reachable no-exception topology failures independently of the model.
extern "C" HYPRIMATE_ENTRY("topology_trap") std::int32_t topology_trap() {
    HyprimateWindowObservationV1 o{};
    if (hyprimate_window_observation(&o) != 0) return -1;
    paper::Topology topology;
    if (o.edge == 0) {
        topology.nodes.resize(1);
        topology.faces.push_back({{0, 0, 0}});
    } else if (o.edge == 1) {
        topology.nodes.resize(2); // Duplicate default identities.
    } else if (o.edge == 2) {
        topology.nodes.resize(4);
        for (std::uint32_t i = 0; i < 4; ++i) topology.nodes[i].id = i;
        topology.faces.push_back({{0, 1, 2}});
        topology.faces.push_back({{0, 1, 3}}); // Same directed edge twice.
    } else {
        topology.nodes.resize(1);
        topology.adapt({}, 0); // Public edits require rebuild.
        return 0;
    }
    topology.rebuild();
    return 0;
}

// Private adversarial probes: stage first, then yield; or exceed the per-call
// callback budget. Neither changes the numerical solver or its exports.
extern "C" HYPRIMATE_ENTRY("stage_then_spin") std::int32_t stage_then_spin() {
    header = {};
    if (hyprimate_window_stage_output(Metadata, &header, sizeof(header)) != 0) return -1;
    volatile std::uint32_t value = 0;
    for (std::uint32_t i = 0; i < 1'000'000; ++i) value = value + i;
    return value == 0 ? -1 : 0;
}

extern "C" HYPRIMATE_ENTRY("callback_budget") std::int32_t callback_budget() {
    HyprimateWindowObservationV1 o{};
    for (unsigned i = 0; i < 65; ++i)
        if (hyprimate_window_observation(&o) != 0) return -1;
    return 0;
}

extern "C" HYPRIMATE_ENTRY("math_budget") std::int32_t math_budget() {
    volatile double result = 0;
    for (unsigned i = 0; i <= 524'288; ++i)
        result = hyprimate_math_sin(static_cast<double>(i));
    return result == 0 ? 0 : -1;
}
