#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <new>

#include "hyprimate_window_v1.h"
#include "hyprimate_screen_layer_v1.hpp"
#include "window/bubble/BubblePackage.hpp"
#include "window/bubble/BubbleScreen.hpp"

namespace {
using namespace hyprimate;
using bubble_package::Packet;
alignas(Bubble) unsigned char model_storage[sizeof(Bubble)];
Bubble *model = nullptr;
Packet packet{};
BubbleFormationParams formation;
BubbleMotionParams movement;
using bubble_screen::Record;
static_assert(2 * K_BUBBLE_EMISSIONS + 2 * K_BUBBLE_MAX_IMPACTS <= bubble_screen::MAX_RECORDS);
screen::Emitter<Record, bubble_screen::MAX_RECORDS> emitter;
std::uint64_t observed_tick = 0;
bool shell_impacts = false, window_impacts = false;
float blur_weight = 1.0f;

std::array<float, 2> pair(Vec2 p) {
    return {static_cast<float>(p.x), static_cast<float>(p.y)};
}
bool stage_emissions(const HyprimateWindowObservationV1 &o) {
    if (!emitter.poll()) return false;
    if (emitter.staged(o.tick)) return true;
    const auto &motion = model->motion();
    const auto &frame = model->frame({o.capture[2], o.capture[3]});
    const auto opened = [](const BubbleSurface &surface) {
        return std::any_of(surface.holes.begin(),
            surface.holes.begin() + std::min(surface.hole_count, surface.holes.size()),
            [](const BubbleHole &hole) { return hole.radius > 0; });
    };
    std::array<BubbleImpact, K_BUBBLE_MAX_IMPACTS> shell_found{}, window_found{};
    const bool shell_ready = !shell_impacts && opened(frame.shell);
    const bool window_ready = !window_impacts && opened(frame.window);
    const auto shell_count = shell_ready ? bubble_impacts(frame.shell, shell_found) : 0;
    const auto window_count = window_ready ? bubble_impacts(frame.window, window_found) : 0;
    const bool has_emissions = !motion.trail().empty() || !motion.releases().empty() ||
        shell_count || window_count;
    if (!has_emissions) {
        shell_impacts |= shell_ready;
        window_impacts |= window_ready;
        return true;
    }
    // Wakes are optional decoration of the body animation. When the host cannot
    // accept a sample for this tick (no route, receipts outstanding, a workspace
    // in motion) the emissions of this tick are dropped, never queued for a later
    // tick or published under another owner, and the body keeps rendering.
    const bool blocked = (o.flags & (HYPRIMATE_WINDOW_STALLED | HYPRIMATE_WINDOW_WORKSPACE_BYPASS |
            HYPRIMATE_WINDOW_WORKSPACE_MOVING)) || !(o.flags & HYPRIMATE_WINDOW_WORKSPACE_VISIBLE) ||
        (o.motion_flags & HYPRIMATE_WINDOW_WORKSPACE_SHIFTED);
    if (!emitter.ready(blocked)) {
        shell_impacts |= shell_ready;
        window_impacts |= window_ready;
        model->clear_emissions();
        return true;
    }
    // A different tick than the observed one is a protocol error, not backpressure.
    if (o.tick != observed_tick) return false;
    double centre_x = 0, centre_y = 0;
    if (!emitter.capture_centre(centre_x, centre_y) ||
        !std::isfinite(o.requested_duration_s) || o.requested_duration_s <= 0) return false;
    const Vec2 origin{centre_x, centre_y};
    const float duration = static_cast<float>(o.requested_duration_s);
    if (!std::isfinite(duration) || duration <= 0) return false;
    const auto make = [&](bubble_screen::Kind kind) -> Record & {
        auto &r = *emitter.add(); // capacity is statically sufficient (see the assertion above)
        r.kind = static_cast<unsigned>(kind);
        r.origin = pair(origin);
        r.duration = duration;
        return r;
    };
    for (const auto &p : motion.trail()) {
        auto &r = make(bubble_screen::Kind::Trail);
        r.position = pair(p.position); r.velocity = pair(p.velocity);
        r.width = static_cast<float>(p.half_width); r.thickness = static_cast<float>(p.thickness);
        r.strand = p.strand;
        r.flags = (p.provisional ? bubble_screen::Provisional : 0) |
            (p.last ? bubble_screen::Last : 0);
    }
    for (const auto &p : motion.releases()) {
        auto &r = make(bubble_screen::Kind::Release);
        r.position = pair(p.micro.centre); r.anchor = pair(p.micro.anchor);
        r.velocity = pair(p.velocity); r.squash = pair(p.micro.squash);
        r.squash_rate = pair(p.squash_rate);
        r.radius = static_cast<float>(p.micro.radius); r.thickness = static_cast<float>(p.micro.thickness);
        r.seed = static_cast<float>(p.micro.seed); r.flow = static_cast<float>(p.micro.flow);
        r.attach = static_cast<float>(p.micro.attach); r.life = static_cast<float>(p.life);
    }
    const auto impacts = [&](const auto &found, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            auto &r = make(bubble_screen::Kind::Impact);
            r.position = pair(found[i].position); r.velocity = pair(found[i].drift);
            r.radius = static_cast<float>(found[i].radius); r.delay = static_cast<float>(found[i].delay);
        }
    };
    impacts(shell_found, shell_count);
    impacts(window_found, window_count);
    if (!emitter.count()) return true;
    if (!emitter.flush(o.tick)) return false;
    shell_impacts |= shell_ready;
    window_impacts |= window_ready;
    model->clear_emissions();
    return true;
}
// Manifest parameter indices are lexicographic.
enum Parameter : unsigned { CurlCount, FormationCount, MicroCount, MovementMicrobubbles,
    MovementRoundness, MovementShape, MovementShapeSpeed, MovementStrength, MovementTrail,
    MovementTransparency, OpenBirthRate, OpenBuoyancy, OpenCount, OpenDamping,
    OpenGrowthVariation, OpenInteraction, OpenLinger, OpenSizeVariation, ParticleCount };
bool number(unsigned index, double &out) {
    HyprimateParameterV1 value{};
    if (hyprimate_parameter(index,&value) || value.type != HYPRIMATE_FLOAT) return false;
    out=std::bit_cast<float>(value.words[0]);
    return std::isfinite(out);
}
bool integer(unsigned index, int &out) {
    HyprimateParameterV1 value{};
    if (hyprimate_parameter(index,&value) || value.type != HYPRIMATE_INT) return false;
    out=static_cast<int>(value.words[0]);
    return true;
}
bool tunings() {
    int shape=0;
    if (!number(MovementMicrobubbles,movement.microbubbles) ||
        !number(MovementRoundness,movement.roundness) || !integer(MovementShape,shape) ||
        shape<0 || shape>2 || !number(MovementShapeSpeed,movement.shape_speed) ||
        !number(MovementStrength,movement.strength) || !number(MovementTrail,movement.trail) ||
        !number(MovementTransparency,movement.transparency) ||
        !number(OpenBirthRate,formation.birthRate) || !number(OpenBuoyancy,formation.buoyancy) ||
        !integer(OpenCount,formation.count) || !number(OpenDamping,formation.damping) ||
        !number(OpenGrowthVariation,formation.growthVariation) ||
        !number(OpenInteraction,formation.interaction) || !number(OpenLinger,formation.linger) ||
        !number(OpenSizeVariation,formation.sizeVariation)) return false;
    movement.shape=static_cast<BubbleShape>(shape);
    return true;
}
int count(unsigned slot, unsigned amount) {
    const HyprimateParameterV1 value{HYPRIMATE_INT,0,{amount,0,0,0}};
    return hyprimate_set_parameter(slot,&value);
}
}
extern "C" HYPRIMATE_ENTRY("begin") std::int32_t begin() {
    HyprimateWindowObservationV1 o{};
    if (hyprimate_window_observation(&o)) return -1;
    model = new (model_storage) Bubble;
    model->seed_motion(o.acquisition_seed);
    return 0;
}
extern "C" HYPRIMATE_ENTRY("observe") std::int32_t observe() {
    HyprimateWindowObservationV1 o{};
    if (!model || hyprimate_window_observation(&o) || !tunings()) return -1;
    HyprimateWindowStepResultV1 result{};
    if (!model->motion().trail().empty() || !model->motion().releases().empty()) return -1;
    observed_tick = o.tick;
    if (o.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) {
        blur_weight = o.event == HYPRIMATE_CLOSE
            ? ((o.flags & HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY) &&
               (o.previous_event == HYPRIMATE_OPEN || o.previous_event == HYPRIMATE_MOVE) ? .25f : 0.0f)
            : 1.0f;
        if (o.event == HYPRIMATE_OPEN || o.event == HYPRIMATE_CLOSE) {
            shell_impacts = window_impacts = false;
            const auto &r = o.event == HYPRIMATE_OPEN ? o.rest_capture : o.capture;
            model->begin(o.event == HYPRIMATE_OPEN ? Transition::Open : Transition::Close,
                BubbleDuration{o.requested_duration_s},o.event_seed,{r[2],r[3]},formation);
            if (!model->active()) return hyprimate_window_step_result(&result);
            if (o.event == HYPRIMATE_OPEN) {
                result.action = HYPRIMATE_WINDOW_DRIVE;
                for (int i=0;i<4;++i) result.body[i]=o.goal_body[i];
            }
        } else if (movement.strength <= 0) return hyprimate_window_step_result(&result);
    }
    if (o.flags & HYPRIMATE_WINDOW_DYING) model->advance(o.delta_s);
    else {
        if (!(o.flags & HYPRIMATE_WINDOW_OPEN_ENABLED) && model->opening()) model->reset();
        if (!(o.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED) && model->stirred()) model->stop_motion();
        if ((o.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED) && movement.strength>0 &&
            (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) &&
            (o.motion_flags & HYPRIMATE_WINDOW_TRANSLATED) && (!model->active() || model->landed())) {
            model->drive({o.motion_body[0]+o.motion_body[2]*.5-o.motion_from_body[0]-o.motion_from_body[2]*.5,
                          o.motion_body[1]+o.motion_body[3]*.5-o.motion_from_body[1]-o.motion_from_body[3]*.5},
                (o.motion_flags & HYPRIMATE_WINDOW_LAYOUT_ANIMATED) &&
                !(o.flags & HYPRIMATE_WINDOW_WORKSPACE_MOVING));
        }
        const Box body{o.body[0]-o.capture[0]-o.capture[2]*.5,
            o.body[1]-o.capture[1]-o.capture[3]*.5,o.body[2],o.body[3]};
        model->advance(o.delta_s,{o.capture[2],o.capture[3]},body,
            (o.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED) ? movement : BubbleMotionParams{});
    }
    result.status = model->active() || (!(o.flags & HYPRIMATE_WINDOW_DYING) && model->stirred())
        ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE;
    if (result.status != HYPRIMATE_WINDOW_DRAW) result.action = HYPRIMATE_WINDOW_ACTION_NONE;
    return hyprimate_window_step_result(&result);
}
extern "C" HYPRIMATE_ENTRY("project") std::int32_t project() {
    HyprimateWindowObservationV1 o{};
    if (!model || hyprimate_window_observation(&o) || !(o.capture[2]>0 && o.capture[3]>0) ||
        !std::isfinite(o.scale) || o.scale<=0) return -1;
    bubble_package::project(*model,{o.capture[2],o.capture[3]},o.scale,packet);
    if (!is_usable(packet.bounds)) return -1;
    HyprimateWindowPoseResultV1 pose{};
    const HyprimateParameterV1 blur{HYPRIMATE_FLOAT,0,{std::bit_cast<std::uint32_t>(blur_weight),0,0,0}};
    pose.bounds[0]=packet.bounds.x; pose.bounds[1]=packet.bounds.y;
    pose.bounds[2]=packet.bounds.w; pose.bounds[3]=packet.bounds.h;
    if (hyprimate_window_stage_output(0,&packet.surfaces,sizeof(packet.surfaces)) ||
        hyprimate_window_stage_output(1,packet.curl_vertices ? &packet.curls : nullptr,
            packet.curl_vertices ? sizeof(packet.curls) : 0) ||
        hyprimate_window_stage_output(2,packet.formation_count ? packet.formation.data() : nullptr,
            packet.formation_count*sizeof(packet.formation[0])) ||
        hyprimate_window_stage_output(3,packet.micro_count ? packet.micro.data() : nullptr,
            packet.micro_count*sizeof(packet.micro[0])) ||
        hyprimate_window_stage_output(4,packet.particle_count ? packet.particles.data() : nullptr,
            packet.particle_count*sizeof(packet.particles[0])) ||
        count(0,packet.curl_vertices) || count(1,packet.formation_count) ||
        count(2,packet.micro_count) || count(3,packet.particle_count) ||
        hyprimate_set_parameter(4,&blur) ||
        hyprimate_window_pose_result(&pose)) return -1;
    return stage_emissions(o) ? 0 : -1;
}
