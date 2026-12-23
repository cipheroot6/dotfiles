// Private measurement only, not a production worker or a lifecycle package.
// The worker's legal advance_s remains <=50ms; sample_s requests an explicitly
// measured amount of Bubble work (including the .25s synchronous catch-up).
#include <cstdint>
#include <new>
#include "hyprimate_window_worker_v1.h"
#include "hyprimate_wasm_v1.h"
#include "window/bubble/Bubble.hpp"

namespace {
alignas(hyprimate::Bubble) unsigned char storage[sizeof(hyprimate::Bubble)];
hyprimate::Bubble *bubble = nullptr;
}
extern "C" HYPRIMATE_ENTRY("probe") std::int32_t probe() {
    HyprimateWindowWorkerJobV1 job{};
    if (hyprimate_worker_job(&job)) return -1;
    const auto &o=job.observation;
    HyprimateParameterV1 count{}, iterations{}, extreme{};
    if (hyprimate_parameter(0,&count) || count.type!=HYPRIMATE_INT || count.words[0]>160 ||
        hyprimate_parameter(1,&iterations) || iterations.type!=HYPRIMATE_INT || iterations.words[0]>5 ||
        hyprimate_parameter(2,&extreme) || extreme.type!=HYPRIMATE_INT || extreme.words[0]>1 ||
        !(o.sample_s>=0 && o.sample_s<=.25)) return -1;
    if (job.op==HYPRIMATE_WINDOW_WORKER_BEGIN) {
        hyprimate::BubbleFormationParams formation{};formation.count=static_cast<int>(count.words[0]);
        if (extreme.words[0]) {
            formation.birthRate=2; formation.buoyancy=2; formation.damping=2; formation.growthVariation=1;
            formation.interaction=2; formation.linger=1; formation.sizeVariation=1;
        }
        auto *created=new(storage) hyprimate::Bubble;
        created->seed_motion(o.acquisition_seed);
        created->begin(hyprimate::Transition::Open,{o.requested_duration_s},o.event_seed,
            {o.capture[2],o.capture[3]},formation);
        bubble=created;
    } else if (job.op!=HYPRIMATE_WINDOW_WORKER_ADVANCE || !bubble) return -1;
    const hyprimate::Box body{o.body[0]-o.capture[0]-o.capture[2]*.5,
        o.body[1]-o.capture[1]-o.capture[3]*.5,o.body[2],o.body[3]};
    const hyprimate::BubbleMotionParams movement{.strength=extreme.words[0] ? 1.5 : double(.65F),
        .microbubbles=extreme.words[0] ? 1.0 : .5,.trail=extreme.words[0] ? 1.0 : .5,
        .roundness=1,.shape=extreme.words[0] ? hyprimate::BubbleShape::Circle : hyprimate::BubbleShape::Pillow,
        .shape_speed=extreme.words[0] ? 100.0 : 1200.0,.transparency=extreme.words[0] ? 1.0 : double(.88F)};
    for (std::uint32_t i=0;i<iterations.words[0];++i) {
        bubble->advance(o.sample_s,{o.capture[2],o.capture[3]},body,movement);
        bubble->clear_emissions();
    }
    HyprimateWindowPoseResultV1 pose{};
    pose.bounds[0]=reinterpret_cast<std::uintptr_t>(bubble);
    pose.bounds[2]=o.capture[2];pose.bounds[3]=o.capture[3];pose.progress=1;
    const HyprimateWindowWorkerResultV1 result{HYPRIMATE_WINDOW_WORKER_POSE,0};
    return hyprimate_window_pose_result(&pose) || hyprimate_worker_result(&result);
}
