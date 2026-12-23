#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

#include "hyprimate_window_v1.h"
#include "parameter_indices.hpp"
#include "window/smoke/SmokeDetail.hpp"
#include "window/smoke/Smoke.hpp"

using namespace hyprimate;
namespace {
constexpr auto CFG_COLOR=PARAM_CFG_COLOR, CFG_DENSITY=PARAM_CFG_DENSITY,
    CFG_DRAG=PARAM_CFG_DRAG_FOLLOW, CFG_MASS=PARAM_CFG_MASS, CFG_REFORM=PARAM_CFG_REFORM,
    CFG_ROUNDNESS=PARAM_CFG_ROUNDNESS, CFG_SETTLE_SPEED=PARAM_CFG_SETTLE_SPEED,
    CFG_STRENGTH=PARAM_CFG_STRENGTH, CFG_TRAIL=PARAM_CFG_TRAIL,
    CFG_TRAIL_LENGTH=PARAM_CFG_TRAIL_LENGTH, CFG_LIFETIME=PARAM_CFG_TRAIL_LIFETIME,
    CFG_THICKNESS=PARAM_CFG_TRAIL_THICKNESS, CFG_TRANSIT_TURBULENCE=PARAM_CFG_TRANSIT_TURBULENCE,
    CFG_TURBULENCE=PARAM_CFG_TURBULENCE, CFG_VARIATION=PARAM_CFG_VARIATION;
struct Config {
    SmokeParams movement{};
    double transit_turbulence = 0.65;
};
struct FluidHistory {
    SmokeFrame frame{};
    Vec2 domain{}, centre{}, resize_rate{};
    std::uint32_t width=0,height=0;
    bool primed=false;
};
enum class PendingKind : std::uint32_t { None, Prime, Step, Keep };
struct Pending { std::uint64_t tick=0; PendingKind kind=PendingKind::None; FluidHistory history{}; };
Smoke model;
Config cfg;
double opening_turbulence = 0.65;
FluidHistory acknowledged;
Pending pending;
bool begun=false;

Box box(const double (&v)[4]) { return {v[0],v[1],v[2],v[3]}; }
bool parameter(std::uint32_t i, std::uint32_t type, HyprimateParameterV1 &v) {
    return hyprimate_parameter(i,&v)==0 && v.type==type;
}
bool scalar(std::uint32_t i,double &v) {
    HyprimateParameterV1 p{}; if(!parameter(i,HYPRIMATE_FLOAT,p)) return false;
    v=std::bit_cast<float>(p.words[0]); return std::isfinite(v);
}
bool color(std::uint32_t i,std::uint32_t &v) {
    HyprimateParameterV1 p{}; if(!parameter(i,HYPRIMATE_VEC4,p)) return false;
    v=(static_cast<std::uint32_t>(std::clamp(std::lround(std::bit_cast<float>(p.words[3])*255),0L,255L))<<24) |
      (static_cast<std::uint32_t>(std::clamp(std::lround(std::bit_cast<float>(p.words[0])*255),0L,255L))<<16) |
      (static_cast<std::uint32_t>(std::clamp(std::lround(std::bit_cast<float>(p.words[1])*255),0L,255L))<<8) |
      static_cast<std::uint32_t>(std::clamp(std::lround(std::bit_cast<float>(p.words[2])*255),0L,255L));
    return true;
}
bool read_config() {
    if(!scalar(CFG_STRENGTH,cfg.movement.strength) || !scalar(CFG_TURBULENCE,cfg.movement.turbulence) ||
       !scalar(CFG_TRAIL,cfg.movement.trail) || !scalar(CFG_TRAIL_LENGTH,cfg.movement.trail_length) ||
       !scalar(CFG_LIFETIME,cfg.movement.trail_lifetime) || !scalar(CFG_THICKNESS,cfg.movement.trail_thickness) ||
       !scalar(CFG_REFORM,cfg.movement.reform) || !scalar(CFG_SETTLE_SPEED,cfg.movement.settle_speed) ||
       !scalar(CFG_MASS,cfg.movement.mass) || !scalar(CFG_ROUNDNESS,cfg.movement.roundness) ||
       !scalar(CFG_DENSITY,cfg.movement.density) || !scalar(CFG_VARIATION,cfg.movement.variation) ||
       !scalar(CFG_DRAG,cfg.movement.drag_follow) || !color(CFG_COLOR,cfg.movement.color) ||
       !scalar(CFG_TRANSIT_TURBULENCE,cfg.transit_turbulence)) return false;
    cfg.movement.trail_lifetime /= 1000.0;
    return true;
}
int put_bool(std::uint32_t i,bool v) {
    HyprimateParameterV1 p{HYPRIMATE_BOOL,0,{v?1u:0u,0,0,0}}; return hyprimate_set_parameter(i,&p);
}
int put_int(std::uint32_t i,std::uint32_t v) {
    HyprimateParameterV1 p{HYPRIMATE_INT,0,{v,0,0,0}}; return hyprimate_set_parameter(i,&p);
}
SmokeRoute edge_route(const HyprimateWindowObservationV1 &o) {
    if (!(o.edge_frame[0] > 0) || !std::isfinite(o.edge_frame[0])) return {};
    Vec2 direction{};
    switch (o.edge) {
        case HYPRIMATE_WINDOW_EDGE_LEFT: direction = {-1, 0}; break;
        case HYPRIMATE_WINDOW_EDGE_RIGHT: direction = {1, 0}; break;
        case HYPRIMATE_WINDOW_EDGE_TOP: direction = {0, -1}; break;
        case HYPRIMATE_WINDOW_EDGE_BOTTOM: direction = {0, 1}; break;
        default: return {};
    }
    return {.edge = true, .direction = direction, .reach = o.edge_frame[0]};
}
bool reconcile() {
    std::uint64_t ack = 0;
    if (hyprimate_window_last_promoted_tick(&ack) != 0) return false;
    if (pending.kind != PendingKind::None && pending.tick == ack) acknowledged = pending.history;
    pending = {};
    return true;
}
Vec2 domain(const SmokeFrame&f) { return smoke_domain(f.size,f.trail_length); }
int pack(const SmokeFrame &f, const FluidHistory &old, const FluidHistory &presented,
    double dt, Vec2 shift, Vec2 rate, Vec2 domain_now, std::uint32_t width,
    std::uint32_t height, bool advance) {
    const auto body = smoke_body(f);
    const auto composite_body = f.close_source_body.value_or(body);
    const Vec2 drag = old.primed
        ? Vec2{f.position.x - old.frame.position.x, f.position.y - old.frame.position.y}
        : Vec2{};
    const std::uint32_t tint = f.color;
    const std::array<std::array<float, 4>, 22> p{{
        {float(width), float(height), float(domain_now.x), float(domain_now.y)},
        {float(shift.x), float(shift.y), float(old.domain.x), float(old.domain.y)},
        {float(domain_now.x / std::max(old.domain.x, 1.0)),
            float(domain_now.y / std::max(old.domain.y, 1.0)), float(rate.x), float(rate.y)},
        {float(f.size.x * .5), float(f.size.y * .5), float(f.carry.x), float(f.carry.y)},
        {float(f.velocity.x), float(f.velocity.y), float(f.lag.x), float(f.lag.y)},
        {float(f.position.x), float(f.position.y), float(f.offset.x), float(f.offset.y)},
        {float(body.half.x), float(body.half.y), float(body.offset.x), float(body.offset.y)},
        {float(body.stretch.x), float(body.stretch.y), float(body.radius), float(f.mass)},
        {float(drag.x), float(drag.y), float(f.drag_follow), float(f.contraction)},
        {float(f.settle), float(f.transit), float(f.order), float(f.attract)},
        {float(f.head_velocity.x), float(f.head_velocity.y), float(f.origin_uv.x), float(f.origin_uv.y)},
        {float(f.edge_point.x), float(f.edge_point.y), float(f.edge_dir.x), float(f.edge_dir.y)},
        {float(dt), float(f.time), float(f.seed), float(f.smoke)},
        {float(old.frame.smoke), float(f.presence), float(f.cohesion), float(f.dispersal)},
        {float(f.turbulence), float(f.trail), float(f.trail_length), float(f.trail_thickness)},
        {float(std::max(f.life, .05)), float(f.gather), float(f.fade), float(f.wind)},
        {float(f.density), float(f.variation), 0, 0},
        {float((tint >> 16) & 255) / 255.f, float((tint >> 8) & 255) / 255.f,
            float(tint & 255) / 255.f, float((tint >> 24) & 255) / 255.f},
        {float(composite_body.half.x), float(composite_body.half.y),
            float(composite_body.offset.x), float(composite_body.offset.y)},
        {float(composite_body.stretch.x), float(composite_body.stretch.y),
            float(composite_body.radius), 0},
        {float(presented.centre.x - f.position.x), float(presented.centre.y - f.position.y),
            float(f.size.x), float(f.size.y)},
        {float(presented.domain.x), float(presented.domain.y),
            float(f.position.x - presented.frame.position.x),
            float(f.position.y - presented.frame.position.y)},
    }};
    if (put_bool(WRITE_PROJECT_ADVANCE_FLUID, advance) || put_int(WRITE_PROJECT_GRID_WIDTH, width) ||
        put_int(WRITE_PROJECT_GRID_HEIGHT, height)) return -1;
    std::array<HyprimateParameterV1, 22> values{};
    for (std::size_t i = 0; i < p.size(); ++i) {
        values[i].type = HYPRIMATE_VEC4;
        for (unsigned j = 0; j < 4; ++j)
            values[i].words[j] = std::bit_cast<std::uint32_t>(p[i][j]);
    }
    if (hyprimate_set_parameters(WRITE_PROJECT_P00, values.data(), values.size())) return -1;
    return 0;
}
void store(FluidHistory &h, const SmokeFrame &f, Vec2 d, Vec2 rate,
    std::uint32_t width, std::uint32_t height) {
    h.frame = f;
    h.domain = d;
    h.centre = {f.position.x + f.offset.x, f.position.y + f.offset.y};
    h.resize_rate = rate;
    h.width = width;
    h.height = height;
    h.primed = true;
}
#ifdef HYPRIMATE_CAPTURE_STATE
#include "capture_state.hpp"
#endif
} // namespace

extern "C" HYPRIMATE_ENTRY("begin") std::int32_t begin() {
    HyprimateWindowObservationV1 o{};
    if (hyprimate_window_observation(&o) != 0 || !read_config()) return -1;
    model.seed(o.acquisition_seed); begun=true; return 0;
}
extern "C" HYPRIMATE_ENTRY("observe") std::int32_t observe() {
    HyprimateWindowObservationV1 o{};
    if (!begun || hyprimate_window_observation(&o) != 0 || !reconcile()) return -1;
    const Vec2 size{o.capture[2], o.capture[3]};
    if (o.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) {
        if (!read_config()) return -1;
        if (o.event == HYPRIMATE_OPEN) {
            if (!(o.requested_duration_s > 0)) return -1;
            opening_turbulence = cfg.transit_turbulence;
            model.begin(Transition::Open, o.requested_duration_s,
                {o.rest_capture[2], o.rest_capture[3]}, edge_route(o));
        } else if (o.event == HYPRIMATE_CLOSE) {
            if (!(o.requested_duration_s > 0)) return -1;
            model.begin(Transition::Close, o.requested_duration_s, size, edge_route(o));
        }
    }
    const bool dying = o.flags & HYPRIMATE_WINDOW_DYING;
    const bool movement = o.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
    const bool pointer_drag = !dying && movement && (o.flags & HYPRIMATE_WINDOW_MOVE_HELD);
    if (!dying && !(o.flags & HYPRIMATE_WINDOW_OPEN_ENABLED) && model.opening()) model.reset();
    if (!dying && !movement) model.stop_motion();
    if (!dying && movement && cfg.movement.strength > 0 &&
        (o.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) &&
        (o.motion_flags & (HYPRIMATE_WINDOW_TRANSLATED | HYPRIMATE_WINDOW_RESIZED))) {
        const auto a = box(o.motion_from_capture), b = box(o.motion_capture);
        model.drive({b.x + b.w * .5 - a.x - a.w * .5, b.y + b.h * .5 - a.y - a.h * .5},
            (o.motion_flags & HYPRIMATE_WINDOW_LAYOUT_ANIMATED) &&
                !(o.flags & HYPRIMATE_WINDOW_WORKSPACE_MOVING) &&
                !(pointer_drag && cfg.movement.drag_follow == 1.0),
            {b.w - a.w, b.h - a.h});
    }
    auto params = cfg.movement;
    if (dying) {
        params.turbulence = cfg.transit_turbulence;
        params.settle_speed = SmokeParams{}.settle_speed;
    } else if (model.opening()) {
        params.turbulence = opening_turbulence;
    }
    if (!dying && !movement) params.strength = 0;
    model.advance(std::min(o.delta_s, STALL_SECONDS), size, params, pointer_drag);
    HyprimateWindowStepResultV1 result{};
    result.status=model.active()?HYPRIMATE_WINDOW_DRAW:HYPRIMATE_WINDOW_COMPLETE;
    if (result.status == HYPRIMATE_WINDOW_DRAW &&
        (o.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) && o.event == HYPRIMATE_OPEN) {
        result.action=HYPRIMATE_WINDOW_DRIVE;
        std::copy(std::begin(o.goal_body),std::end(o.goal_body),result.body);
    }
#ifdef HYPRIMATE_CAPTURE_STATE
    if (publish_model(model.frame(size))) return -1;
#endif
    return hyprimate_window_step_result(&result);
}
namespace {
int project_frame(const HyprimateWindowObservationV1 &o, const SmokeFrame &f,
                  FluidHistory &history, bool capture) {
    const auto &acknowledged = history;
    const auto d=domain(f);
    const bool first=!acknowledged.primed;
    const bool positive=!first && f.time>acknowledged.frame.time;
    const auto kind=first?PendingKind::Prime:(positive?PendingKind::Step:PendingKind::Keep);
    const double dt=positive?std::min(f.time-acknowledged.frame.time,.05):0;
    Vec2 shift{},rate=acknowledged.resize_rate;
    if(acknowledged.primed) {
        const Vec2 centre{f.position.x+f.offset.x,f.position.y+f.offset.y};
        shift={(centre.x-acknowledged.centre.x)/acknowledged.domain.x,
               (centre.y-acknowledged.centre.y)/acknowledged.domain.y};
        const double elapsed=f.time-acknowledged.frame.time;
        if(positive && elapsed>0) {
            const double blend=1-std::exp(-dt/.09);
            const auto update=[&](double now,double before,double old) {
                const double target=std::clamp((now-before)/(before*elapsed),-6.0,6.0);
                return old+(target-old)*blend;
            };
            rate={update(f.size.x,acknowledged.frame.size.x,rate.x),
                  update(f.size.y,acknowledged.frame.size.y,rate.y)};
        }
    }
    std::uint32_t width, height;
    if (acknowledged.primed) {
        width = acknowledged.width;
        height = acknowledged.height;
    } else {
        const bool wide = d.x >= d.y;
        const double ratio = wide ? d.y / d.x : d.x / d.y;
        const auto short_side = static_cast<std::uint32_t>(std::max(16.0, std::round(320 * ratio)));
        width = wide ? 320u : short_side;
        height = wide ? short_side : 320u;
    }
    FluidHistory staged = acknowledged;
    if (kind == PendingKind::Prime || kind == PendingKind::Step)
        store(staged, f, d, rate, width, height);
    if (pack(f, acknowledged, staged, dt, shift, rate, d, width, height,
            kind == PendingKind::Step)) return -1;
    HyprimateWindowPoseResultV1 pose{};
    const Box bounds{(f.size.x - d.x) * .5 + f.offset.x,
                     (f.size.y - d.y) * .5 + f.offset.y, d.x, d.y};
    pose.bounds[0] = bounds.x - 2;
    pose.bounds[1] = bounds.y - 2;
    pose.bounds[2] = bounds.w + 4;
    pose.bounds[3] = bounds.h + 4;
    if (capture) {
#ifdef HYPRIMATE_CAPTURE_STATE
        if (publish_history(staged)) return -1;
#endif
    } else {
        pending={o.tick,kind,staged};
    }
    return hyprimate_window_pose_result(&pose);
}
} // namespace

extern "C" HYPRIMATE_ENTRY("project") std::int32_t project() {
    HyprimateWindowObservationV1 o{};
    if (!begun || hyprimate_window_observation(&o) != 0) return -1;
    return project_frame(o, model.frame({o.capture[2], o.capture[3]}), acknowledged, false);
}

#ifdef HYPRIMATE_CAPTURE_STATE
extern "C" HYPRIMATE_ENTRY("capture_project") std::int32_t capture_project() {
    HyprimateWindowObservationV1 o{};
    SmokeFrame f{};
    FluidHistory history{};
    if (hyprimate_window_observation(&o) != 0 || !read_model(f) || !read_history(history))
        return -1;
    f.size = smoke_detail::safe_size({o.capture[2], o.capture[3]});
    return project_frame(o, f, history, true);
}
#endif
