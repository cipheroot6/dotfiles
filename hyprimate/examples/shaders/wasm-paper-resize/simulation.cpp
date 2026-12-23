#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>

#include "hyprimate_window_worker_v1.h"
#include "hyprimate_window_worker_v3.h"
#include "hyprimate_wasm_v1.h"
#include "window/paper/PaperBounds.hpp"
#include "window/paper/PaperInteraction.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"
#include "window/paper/PaperRenderMeshMath.hpp"

namespace {
using namespace hyprimate;
constexpr std::size_t SIDE = 25;
constexpr std::size_t POINTS = SIDE * SIDE;
constexpr std::size_t FACES = 24 * 24 * 2;
struct Vertex { float x, y, z, nx, ny, nz; };
static_assert(sizeof(Vertex) * POINTS == 15000);
struct Material { std::array<float, 24> words{}; };
static_assert(sizeof(Material) == 96);

struct Checkpoint {
    std::uint64_t serial = 0;
    PaperInteraction::Snapshot interaction{};
    paper_interaction_handoff::V3Buffer handoff{};
};
struct State {
    PaperInteraction interaction;
    PaperSurface surface;
    PaperInteractionParams params;
    std::array<std::uint32_t, 17> parameter_words{};
    std::uint64_t serial = 0;
    std::array<Checkpoint, 8> checkpoints{};
};
alignas(State) std::byte storage[sizeof(State)];
State *state = nullptr;
std::array<Vertex, POINTS> vertices{};
std::array<Vec3, FACES> face_normals{};
std::array<std::array<std::size_t, 6>, POINTS> adjacent{};
std::array<std::size_t, POINTS> adjacent_count{};
Material material{};
alignas(8) paper_interaction_handoff::V3Buffer handoff{};

Box box(const double (&values)[4]) { return {values[0], values[1], values[2], values[3]}; }

// Parameters are sorted by name in the host bank; defaults mirror native floats.
bool configure(State &value, std::array<std::uint32_t, 17> &words) {
    for (std::uint32_t i = 0; i < words.size(); ++i) {
        HyprimateParameterV1 parameter{};
        const auto expected = i == 10 ? HYPRIMATE_INT : HYPRIMATE_FLOAT;
        if (hyprimate_parameter(i, &parameter) != 0 || parameter.type != expected) return false;
        words[i] = parameter.words[0];
        if (i == 10) {
            if (words[i] > 1) return false;
        } else {
            const float number = std::bit_cast<float>(words[i]);
            const float lo = i == 1 ? .1F : 0.F;
            const float hi = i == 1 ? 4.F : 1.F;
            if (!std::isfinite(number) || number < lo || number > hi) return false;
        }
    }
    const auto p = [&](unsigned i) { return std::bit_cast<float>(words[i]); };
    value.parameter_words = words;
    value.params.resize = {.fold_intensity=p(13), .curl_intensity=p(12), .crease_density=p(11)};
    value.params.flutter = {.air_resistance=p(0), .intensity=p(2), .frequency=p(1),
        .lift=p(3), .torsion=p(4)};
    value.params.glide = {.friction=p(7), .corner_lift=p(5), .edge_curl=p(6),
        .shadow_separation=p(8)};
    value.params.inertia=p(9); value.params.settle_damping=p(14);
    value.params.stiffness=p(16); value.surface.shading=p(15);
    value.params.style = words[10] ? PaperMoveStyle::Glide : PaperMoveStyle::Flutter;
    return true;
}
bool valid_box(Box b) {
    return is_usable(b) && std::abs(b.x) <= 1000000 && std::abs(b.y) <= 1000000 &&
        b.w >= 1 && b.h >= 1 && b.w <= paper_interaction_handoff::MaxLogicalExtent &&
        b.h <= paper_interaction_handoff::MaxLogicalExtent;
}
bool geometry(const HyprimateWindowObservationV1 &o) {
    if (o.event != HYPRIMATE_RESIZE || !std::isfinite(o.scale) || o.scale <= 0 ||
        !valid_box(box(o.body)) || !valid_box(box(o.capture))) return false;
    if (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE)
        return valid_box(box(o.motion_from_body)) && valid_box(box(o.motion_from_capture)) &&
            valid_box(box(o.motion_body)) && valid_box(box(o.motion_capture)) &&
            std::isfinite(o.sample_s) && o.sample_s >= 0;
    return true;
}

bool project(const HyprimateWindowObservationV1 &observation) {
    const Box capture = box(observation.capture);
    if (!geometry(observation) || state->surface.points.size() != POINTS ||
        state->surface.faces.size() != FACES) {
        return false;
    }
    for (auto &count : adjacent_count) count = 0;
    for (std::size_t face = 0; face < FACES; ++face)
        face_normals[face] = paper_render_mesh_math::face_normal(state->surface, face);
    for (std::size_t face = FACES; face-- > 0;)
        for (std::size_t corner = 3; corner-- > 0;) {
            const auto vertex = state->surface.faces[face].vertex[corner];
            if (vertex >= POINTS || adjacent_count[vertex] == adjacent[vertex].size())
                return false;
            adjacent[vertex][adjacent_count[vertex]++] = face * 3 + corner;
        }
    const Vec3 light = paper_render_mesh_math::normalized({-.32, -.42, 1});
    const Vec3 right = paper_render_mesh_math::normalized({light.z, 0, -light.x});
    const Vec3 up = paper_render_mesh_math::cross(light, right);
    const double shape = std::sqrt(capture.w / capture.h) /
        std::sqrt(state->surface.size.x / state->surface.size.y);
    Vec3 low{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::infinity()};
    Vec3 high{-low.x, -low.y, -low.z};
    for (std::size_t i = 0; i < POINTS; ++i) {
        const auto position = state->surface.points[i].position;
        const Vec3 point{static_cast<float>(position.x), static_cast<float>(position.y),
            static_cast<float>(position.z)};
        const Vec3 projected{paper_render_mesh_math::dot(right, {point.x * shape, point.y / shape, point.z}),
            paper_render_mesh_math::dot(up, {point.x * shape, point.y / shape, point.z}),
            paper_render_mesh_math::dot(light, {point.x * shape, point.y / shape, point.z})};
        low.x = std::min(low.x, projected.x); low.y = std::min(low.y, projected.y);
        low.z = std::min(low.z, projected.z); high.x = std::max(high.x, projected.x);
        high.y = std::max(high.y, projected.y); high.z = std::max(high.z, projected.z);
        const auto normal = paper_render_mesh_math::area_weighted_normal(
            std::span<const std::size_t>(adjacent[i].data(), adjacent_count[i]), face_normals);
        vertices[i] = {static_cast<float>(position.x), static_cast<float>(position.y),
            static_cast<float>(position.z), static_cast<float>(normal.x),
            static_cast<float>(normal.y), static_cast<float>(normal.z)};
    }
    const double pad = std::max(.01, static_cast<double>(state->surface.thickness) * 4);
    const std::array<float, 24> block{
        static_cast<float>(right.x), static_cast<float>(right.y), static_cast<float>(right.z), 0,
        static_cast<float>(up.x), static_cast<float>(up.y), static_cast<float>(up.z), 0,
        static_cast<float>(light.x), static_cast<float>(light.y), static_cast<float>(light.z), 0,
        static_cast<float>((low.x + high.x) * .5), static_cast<float>((low.y + high.y) * .5),
        static_cast<float>((high.x - low.x) * .5 + pad), static_cast<float>((high.y - low.y) * .5 + pad),
        static_cast<float>(low.z - pad), static_cast<float>(high.z + pad),
        std::max(.0001F, state->surface.thickness),
        static_cast<float>(std::clamp(state->surface.shadow_strength, 0.0, 1.0)) * .18F,
        std::clamp(state->surface.shading, 0.F, 1.F),
        std::clamp(state->surface.opacity, 0.F, 1.F),
        static_cast<float>(shape), static_cast<float>(1 / shape)};
    material.words = block;
    const Box bounds = paper_bounds(state->surface, capture);
    if (!is_usable(bounds)) return false;
    // The intermediate textures have 32 device pixels of padding per side.
    const double padding = 32 / observation.scale;
    const double pixel = 1 / observation.scale;
    const double left = std::clamp(bounds.x, -padding, capture.w + padding - pixel);
    const double top = std::clamp(bounds.y, -padding, capture.h + padding - pixel);
    const double edge = std::clamp(bounds.x + bounds.w, left + pixel, capture.w + padding);
    const double bottom = std::clamp(bounds.y + bounds.h, top + pixel, capture.h + padding);
    HyprimateWindowPoseResultV1 pose{};
    pose.bounds[0] = left; pose.bounds[1] = top;
    pose.bounds[2] = edge - left; pose.bounds[3] = bottom - top;
    if (left != bounds.x || top != bounds.y || edge != bounds.x + bounds.w || bottom != bounds.y + bounds.h) {
        pose.flags = HYPRIMATE_WINDOW_CLIP_PRESENT;
        std::copy(std::begin(pose.bounds), std::end(pose.bounds), std::begin(pose.clip));
    }
    return hyprimate_window_stage_output(0, vertices.data(), sizeof(vertices)) == 0 &&
           hyprimate_window_stage_output(1, &material, sizeof(material)) == 0 &&
           hyprimate_window_pose_result(&pose) == 0 &&
           paper_interaction_handoff::encode(state->surface, state->serial, state->interaction.snapshot(), handoff) &&
           hyprimate_worker_stage_handoff(handoff.data(), handoff.size()) == 0;
}

animation::Step step(const HyprimateWindowObservationV1 &observation, double seconds) {
    animation::Step result{};
    result.elapsed = seconds;
    result.stalled = (observation.flags & HYPRIMATE_WINDOW_STALLED) != 0;
    result.body = box(observation.body);
    result.capture = box(observation.capture);
    if (observation.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) {
        animation::Motion motion{};
        motion.from_body = box(observation.motion_from_body);
        motion.from_capture = box(observation.motion_from_capture);
        motion.body = box(observation.motion_body);
        motion.capture = box(observation.motion_capture);
        motion.translated = (observation.motion_flags & HYPRIMATE_WINDOW_TRANSLATED) != 0;
        motion.resized = (observation.motion_flags & HYPRIMATE_WINDOW_RESIZED) != 0;
        motion.capture_changed =
            (observation.motion_flags & HYPRIMATE_WINDOW_CAPTURE_CHANGED) != 0;
        motion.sample_seconds = observation.sample_s;
        result.motion = motion;
    }
    return result;
}
} // namespace

extern "C" HYPRIMATE_ENTRY("simulate") std::int32_t simulate() {
    HyprimateWindowWorkerJobV1 job{};
    if (hyprimate_worker_job(&job) != 0 || job.reserved ||
        !std::isfinite(job.advance_s) || job.advance_s < 0 || job.advance_s > .05 ||
        job.observation.delta_s != 0 || !geometry(job.observation)) return -1;
    HyprimateWindowWorkerPublicationV3 publication{};
    if (hyprimate_worker_publication(&publication) != 0 || publication.reserved ||
        publication.open_to_close || publication.publish_eligible > 1) return -1;
    const auto &observation = job.observation;
    std::array<std::uint32_t, 17> words{};
    if (job.op == HYPRIMATE_WINDOW_WORKER_BEGIN) {
        if (state || job.advance_s != 0) return -1;
        state = new (storage) State{};
        if (!configure(*state, words)) return -1;
        state->serial = job.serial;
        const auto received = hyprimate_worker_read_handoff(handoff.data(), handoff.size());
        std::uint64_t serial = 0;
        if (hyprimate_worker_scene_serial(&serial) != 0 || received < 0 || received > 1 ||
            (received == 1 && serial)) return -1;
        if (received == 0) {
            std::optional<PaperInteraction::Snapshot> snapshot;
            if (!serial || !paper_interaction_handoff::decode(handoff, serial, state->surface, snapshot) ||
                !snapshot || !state->interaction.restore(*snapshot)) return -1;
        } else {
            auto initial = step(observation, 0);
            initial.motion.reset();
            state->interaction.advance(state->surface, state->params, initial);
        }
    } else if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE) {
        const auto old_words = state ? state->parameter_words : std::array<std::uint32_t, 17>{};
        if (!state || job.serial <= state->serial || !configure(*state, words) ||
            words != old_words) return -1;
        if (publication.rollback_serial) {
            Checkpoint *checkpoint = nullptr;
            for (auto &entry : state->checkpoints)
                if (entry.serial == publication.rollback_serial) { checkpoint = &entry; break; }
            if (!checkpoint) return -1;
            PaperSurface restored;
            std::optional<PaperInteraction::Snapshot> decoded;
            if (!paper_interaction_handoff::decode(checkpoint->handoff, checkpoint->serial,
                    restored, decoded) || !decoded ||
                !state->interaction.restore(checkpoint->interaction)) return -1;
            state->surface = std::move(restored);
            handoff = checkpoint->handoff;
            state->serial = checkpoint->serial;
        }
        for (auto &entry : state->checkpoints)
            if (entry.serial && publication.retain_from_serial &&
                entry.serial < publication.retain_from_serial) entry.serial = 0;
        state->serial = job.serial;
        if (!state->interaction.advance(state->surface, state->params,
                step(observation, job.advance_s))) {
            const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_COMPLETE, 0};
            return hyprimate_worker_result(&result);
        }
    } else return -1;
    if (!project(observation)) return -1;
    if (publication.publish_eligible) {
        for (auto &entry : state->checkpoints)
            if (entry.serial == job.serial) {
                entry.interaction = state->interaction.snapshot();
                entry.handoff = handoff;
                break;
            } else if (!entry.serial) {
                entry.serial = job.serial;
                entry.interaction = state->interaction.snapshot();
                entry.handoff = handoff;
                break;
            }
    }
    const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_POSE, 0};
    return hyprimate_worker_result(&result);
}
