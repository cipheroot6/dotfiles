#include <bit>
#include <cstring>
#include <stdexcept>
#include <vector>
#include "hyprimate_window_v1.h"
#include "hyprimate_continuation_v1.h"

#define HYPRIMATE_ENTRY(name)
extern "C" {
int32_t hyprimate_parameter(uint32_t, HyprimateParameterV1 *);
int32_t hyprimate_set_parameter(uint32_t, const HyprimateParameterV1 *);
int32_t hyprimate_window_observation(HyprimateWindowObservationV1 *);
int32_t hyprimate_window_step_result(const HyprimateWindowStepResultV1 *);
int32_t hyprimate_window_pose_result(const HyprimateWindowPoseResultV1 *);
int32_t hyprimate_window_stage_output(uint32_t, const void *, uint32_t);
int32_t hyprimate_continuation_can_stage(uint32_t);
int32_t hyprimate_continuation_observe_geometry(HyprimateContinuationObserveGeometryV1 *);
int32_t hyprimate_continuation_publication_result_v4(uint32_t, HyprimateContinuationPublicationV2 *);
int32_t hyprimate_continuation_acknowledge_v4(uint32_t, const uint64_t *);
int32_t hyprimate_continuation_stage_records_v4(uint32_t, const HyprimateContinuationBatchV3 *, uint32_t);
}
#define HYPRIMATE_SCREEN_LAYER_IMPORTS_DECLARED 1
#include "../../../../examples/shaders/wasm-bubble/simulation.cpp"

namespace {
HyprimateWindowObservationV1 observation{};
HyprimateContinuationPublicationV2 publication{};
std::vector<Record> staged;
uint64_t staged_id = 0;
std::vector<uint64_t> acknowledged;
bool available = true;
void require(bool condition) { if (!condition) throw std::runtime_error("Bubble producer receipt test failed"); }
}
extern "C" {
int32_t hyprimate_parameter(uint32_t slot, HyprimateParameterV1 *v) {
    const bool integer = slot == MovementShape || slot == OpenCount;
    *v = {static_cast<uint32_t>(integer ? HYPRIMATE_INT : HYPRIMATE_FLOAT), 0, {0,0,0,0}};
    if (integer) v->words[0] = slot == OpenCount ? 140 : 0;
    else v->words[0] = std::bit_cast<uint32_t>(slot == MovementShapeSpeed ? 1200.f : 1.f);
    return 0;
}
int32_t hyprimate_set_parameter(uint32_t, const HyprimateParameterV1 *) { return 0; }
int32_t hyprimate_window_observation(HyprimateWindowObservationV1 *o) { *o = observation; return 0; }
int32_t hyprimate_window_step_result(const HyprimateWindowStepResultV1 *) { return 0; }
int32_t hyprimate_window_pose_result(const HyprimateWindowPoseResultV1 *) { return 0; }
int32_t hyprimate_window_stage_output(uint32_t, const void *, uint32_t) { return 0; }
int32_t hyprimate_continuation_can_stage(uint32_t) { return available; }
int32_t hyprimate_continuation_observe_geometry(HyprimateContinuationObserveGeometryV1 *g) {
    *g = {}; g->capture[0] = observation.capture[0] + 37; g->capture[1] = observation.capture[1] - 19;
    g->capture[2] = observation.capture[2]; g->capture[3] = observation.capture[3]; return 0;
}
int32_t hyprimate_continuation_publication_result_v4(uint32_t, HyprimateContinuationPublicationV2 *r) { *r = publication; return 0; }
int32_t hyprimate_continuation_acknowledge_v4(uint32_t, const uint64_t *id) {
    if (*id != publication.id || !*id) return 1;
    acknowledged.push_back(*id); publication = {}; return 0;
}
int32_t hyprimate_continuation_stage_records_v4(uint32_t, const HyprimateContinuationBatchV3 *b, uint32_t n) {
    require(n && n <= bubble_screen::MAX_RECORDS && b->id > staged_id && b->source_token == 0);
    staged_id = b->id;
    const auto *records = reinterpret_cast<const Record *>(b + 1);
    staged.assign(records, records + n); return 0;
}
}
int main() {
    observation.acquisition_seed = 17; observation.event_seed = 19; observation.event = HYPRIMATE_MOVE;
    observation.flags = HYPRIMATE_WINDOW_MOVEMENT_ENABLED | HYPRIMATE_WINDOW_WORKSPACE_VISIBLE | HYPRIMATE_WINDOW_EVENT_ENTRY;
    observation.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE | HYPRIMATE_WINDOW_TRANSLATED;
    observation.capture[2] = observation.body[2] = observation.motion_body[2] = observation.motion_from_body[2] = 160;
    observation.capture[3] = observation.body[3] = observation.motion_body[3] = observation.motion_from_body[3] = 120;
    observation.requested_duration_s = 1; observation.delta_s = 1./60; observation.scale = 1;
    require(begin() == 0);
    for (unsigned i = 1; i <= 200 && !staged_id; ++i) {
        observation.tick = i; observation.motion_from_body[0] = observation.motion_body[0];
        observation.motion_body[0] += 8; observation.body[0] = observation.capture[0] = observation.motion_body[0];
        require(observe() == 0); observation.flags &= ~HYPRIMATE_WINDOW_EVENT_ENTRY;
        require(project() == 0);
    }
    require(staged_id && !staged.empty());
    for (const auto &r : staged) {
        require(r.origin[0] == float(observation.capture[0] + 117));
        require(r.origin[1] == 41.f);
    }
    const auto first = staged_id;
    require(project() == 0 && staged_id == first);
    // A full receipt FIFO drops this tick's wake samples; the projection still succeeds.
    bool dropped = false;
    for (unsigned i = 0; i < 400 && !dropped; ++i) {
        ++observation.tick; observation.motion_from_body[0] = observation.motion_body[0];
        observation.motion_body[0] += 8;
        observation.body[0] = observation.capture[0] = observation.motion_body[0];
        require(observe() == 0);
        const auto before = staged_id;
        require(project() == 0);
        dropped = staged_id == before && staged_id == first + 7;
    }
    require(dropped && staged_id == first + 7);
    publication = {first, HYPRIMATE_CONTINUATION_PUBLICATION_REJECTED, 0};
    for (unsigned i = 0; i < 400 && staged_id < first + 8; ++i) {
        ++observation.tick; observation.motion_from_body[0] = observation.motion_body[0];
        observation.motion_body[0] += 8;
        observation.body[0] = observation.capture[0] = observation.motion_body[0];
        require(observe() == 0 && project() == 0);
    }
    require(staged_id == first + 8);
    require(acknowledged.size() == 1 && acknowledged[0] == first);
    publication = {first + 1, HYPRIMATE_CONTINUATION_PUBLICATION_ACCEPTED, 0};
    require(project() == 0 && acknowledged.size() == 2 && acknowledged[1] == first + 1);
}
