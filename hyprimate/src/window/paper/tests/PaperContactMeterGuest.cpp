// Synthetic Close-only diagnostic guest. It uses the production model and
// parameter/geometry helpers but never reconstructs or publishes drawable
// geometry. The selected quantum emits a receipt and must not be resumed.
#include "hyprimate_window_worker_v3.h"
#include "window/paper/tests/PaperContactMeter.hpp"
#include <array>
#include <cstdint>

#ifndef PAPER_METER_SERIAL
#define PAPER_METER_SERIAL 319ULL
#endif
#ifndef PAPER_METER_LIMIT
#define PAPER_METER_LIMIT 1000000ULL
#endif

namespace {
using namespace hyprimate::paper::contact_meter;
constexpr std::size_t ReceiptWords = 61;
alignas(4) std::array<float, ReceiptWords> output{};

std::int32_t meter_job(HyprimateWindowWorkerJobV1 *job) {
    const auto result = hyprimate_worker_job(job);
    if (result == 0) {
        receipt = {};
        receipt.enabled = job->serial == PAPER_METER_SERIAL;
        receipt.limit = PAPER_METER_LIMIT;
    }
    return result;
}
std::int32_t meter_output(std::uint32_t slot, const void *data, std::uint32_t bytes) {
    if (slot == 0 && receipt.enabled) {
        std::size_t at = 0;
        output[at++] = 20557; // Private receipt magic, not geometry.
        output[at++] = 1;
        const auto put64 = [&](std::uint64_t value) {
            for (unsigned shift = 0; shift < 64; shift += 16)
                output[at++] = static_cast<float>((value >> shift) & 0xffffU);
        };
        for (const auto value : receipt.units) put64(value);
        put64(receipt.comparisons);
        put64(receipt.total);
        put64(receipt.limit);
        put64(receipt.rejected);
        output[at++] = static_cast<float>(receipt.nodes);
        output[at++] = static_cast<float>(receipt.faces);
        output[at++] = static_cast<float>(receipt.edges);
        output[at++] = static_cast<float>(receipt.solves);
        output[at++] = static_cast<float>(receipt.phase);
        output[at++] = static_cast<float>(receipt.iteration);
        output[at++] = static_cast<float>(receipt.stage);
        output[at++] = static_cast<float>(receipt.sweep);
        output[at++] = static_cast<float>(receipt.vf_sweeps);
        output[at++] = static_cast<float>(receipt.ee_sweeps);
        output[at++] = receipt.cut ? 1.F : 0.F;
        return hyprimate_window_stage_output(slot, output.data(), static_cast<std::uint32_t>(at * sizeof(float)));
    }
    return hyprimate_window_stage_output(slot, data, bytes);
}
}

// Reuse the production State, validation and parameter decoding in this
// translation unit. The included entry point is not the exported entry below.
#undef HYPRIMATE_ENTRY
#define HYPRIMATE_ENTRY(name)
#define hyprimate_worker_job meter_job
#define hyprimate_window_stage_output meter_output
#define simulate paper_meter_model_simulate
#include "../../../../examples/shaders/wasm-paper-crumple/simulation.cpp"
#undef simulate
#undef hyprimate_window_stage_output
#undef hyprimate_worker_job

extern "C" __attribute__((export_name("simulate"))) std::int32_t simulate() {
    using namespace hyprimate;
    HyprimateWindowWorkerJobV1 job{};
    if (meter_job(&job) != 0 || job.reserved || !std::isfinite(job.advance_s) ||
        job.advance_s < 0 || job.advance_s > .05 || job.observation.delta_s != 0 ||
        !geometry(job.observation) || job.observation.event != HYPRIMATE_CLOSE) return -1;
    HyprimateWindowWorkerPublicationV3 publication{};
    if (hyprimate_worker_publication(&publication) != 0 || publication.reserved ||
        publication.publish_eligible > 1 || publication.open_to_close > 1 ||
        publication.open_to_close) return -1;
    const auto &o = job.observation;
    std::array<std::uint32_t, 15> words{};
    PaperParams p;
    if (!parameters(words, p)) return -1;
    Vec2 cursor{.5, .5};
    if (o.flags & HYPRIMATE_WINDOW_POINTER_VALID) {
        if (!std::isfinite(o.pointer[0]) || !std::isfinite(o.pointer[1])) return -1;
        cursor = {std::clamp((o.pointer[0] - o.capture[0]) / o.capture[2], 0., 1.),
            std::clamp((o.pointer[1] - o.capture[1]) / o.capture[3], 0., 1.)};
    }
    if (job.op == HYPRIMATE_WINDOW_WORKER_BEGIN) {
        if (state || job.advance_s != 0) return -1;
        state = new (storage) State{};
        state->words = words; state->params = p; state->width = o.capture[2];
        state->height = o.capture[3]; state->serial = job.serial; state->event = o.event;
        const auto received = hyprimate_worker_read_handoff(handoff.data(), handoff.size());
        if (received < 0 || received > 1 || (received == 1 && publication.last_drawn_serial)) return -1;
        PaperSurface initial;
        if (received == 0 &&
            !paper_interaction_handoff::decode(handoff, publication.last_drawn_serial, initial)) return -1;
        state->solver.begin(Transition::Close, p, o.event_seed, {state->width, state->height},
            cursor, {}, received == 0 ? &initial : nullptr);
        if (!state->solver.active()) return -1;
        if (received == 0) state->surface = std::move(initial);
    } else if (job.op == HYPRIMATE_WINDOW_WORKER_ADVANCE) {
        if (!state || job.serial <= state->serial || words != state->words ||
            o.event != state->event || o.capture[2] != state->width ||
            o.capture[3] != state->height) return -1;
        state->serial = job.serial;
        state->backlog = std::min(state->backlog + job.advance_s, .05);
        // A fresh Close cannot be in Open preparation. Do not silently switch
        // to a different model path if that invariant ever changes.
        if (state->solver.pending_open_steps()) return -1;
        const double dt = std::min(state->backlog, PUBLICATION_SLICE);
        state->backlog -= dt;
        if (!state->solver.advance(dt)) {
            const HyprimateWindowWorkerResultV1 done{HYPRIMATE_WINDOW_WORKER_COMPLETE, 0};
            return hyprimate_worker_result(&done);
        }
    } else return -1;

    // The Close model never reads State::surface, mesh, material or indices
    // after begin. frame() is const and its only mutation is crease scratch
    // used by frame() itself. Emit directly after physics, without frame() or
    // project(); these empty poses are not displayable.
    HyprimateWindowPoseResultV1 pose{};
    pose.progress = 1;
    pose.bounds[2] = o.capture[2]; pose.bounds[3] = o.capture[3];
    const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_POSE, 0};
    return meter_output(0, nullptr, 0) == 0 &&
        hyprimate_window_stage_output(1, nullptr, 0) == 0 &&
        hyprimate_window_stage_output(2, nullptr, 0) == 0 &&
        hyprimate_window_pose_result(&pose) == 0 && hyprimate_worker_result(&result) == 0 ? 0 : -1;
}
