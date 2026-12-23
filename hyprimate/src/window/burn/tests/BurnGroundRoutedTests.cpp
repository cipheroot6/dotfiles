#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include "../../../../examples/shaders/wasm-burn/ground_model.hpp"
using namespace hyprimate;
using namespace hyprimate::animation;
namespace {
int failures=0;
void check(bool ok,const char *message) { if (!ok) { std::fprintf(stderr,"FAIL: %s\n",message); ++failures; } }
void put(float *v,Box b) { v[0]=b.x;v[1]=b.y;v[2]=b.w;v[3]=b.h; }
BurnGroundRecord motion(Box from,Box to,unsigned seed) {
    BurnGroundRecord r{}; r.event=HYPRIMATE_MOVE; r.seed_lo=seed;
    r.flags=HYPRIMATE_WINDOW_WORKSPACE_VISIBLE|HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
    r.motion_flags=HYPRIMATE_WINDOW_MOTION_SAMPLE|HYPRIMATE_WINDOW_TRANSLATED;
    put(r.capture,to); put(r.from_capture,from); put(r.to_capture,to);
    r.progress=1;r.sample_s=.016F;r.variation=.7F;r.front_width=.055F;
    r.fragment_density=2;r.smoke_density=2;r.ember_density=2;r.wind_strength=100;
    r.gravity_strength=300;r.scorch_lifetime=1.4F;r.healing_duration=1.8F;return r;
}
}
int main() {
    BurnGroundModel model;
    ScreenFacts screen{}; screen.monitor=1;screen.enabled=true;screen.screen={0,0,960,640};screen.workspace=1;
    model.tick(screen);
    auto r=motion({50,50,400,300},{150,100,400,300},7);
    check(model.apply(r,44,1,screen),"approved diagonal motion");
    const CBurnGround::Area *first=nullptr;
    for (const auto &area:model.ground.areas()) first=&area;
    check(first && first->particle_count,"native motion emitted debris");
    // Repeated acquisitions share the host's stable owner token, not the
    // event seed; release must detach every still-held flake for that owner.
    bool held=false;
    for (unsigned i=0;i<20 && !held;++i) {
        auto next=motion({double(100+i*5),100,400,300},{double(105+i*5),100,400,300},100+i);
        check(model.apply(next,44,1,screen),"ordered repeated motion");
        for (const auto &area:model.ground.areas())
            for (std::size_t j=0;j<area.particle_count;++j)
                held |= area.particles[j].owner==44 && area.particles[j].age<area.particles[j].held_until;
    }
    check(held,"motion produces held flakes");
    model.ground.release_routed(7,44);
    for (const auto &area:model.ground.areas())
        for (std::size_t j=0;j<area.particle_count;++j)
            if (area.particles[j].owner==44)
                check(area.particles[j].age>=area.particles[j].held_until,"owner release detaches flakes");
    if (first) check(std::ranges::any_of(first->cells,[](const auto &c){return c.movement_damage()>0;}),"native field burned");
    auto invalid=r; invalid.flags|=HYPRIMATE_WINDOW_WORKSPACE_BYPASS;
    check(!model.apply(invalid,44,1,screen),"workspace bypass rejected");
    invalid=r; invalid.motion_flags|=HYPRIMATE_WINDOW_WORKSPACE_SHIFTED;
    check(!model.apply(invalid,44,1,screen),"workspace displacement rejected");
    {
        BurnGroundModel output;
        auto other=screen; other.screen={960,0,960,640}; output.tick(other);
        auto across=motion({850,80,250,250},{1030,150,200,300},91);
        across.event=HYPRIMATE_RESIZE; across.motion_flags|=HYPRIMATE_WINDOW_RESIZED;
        check(output.apply(across,91,1,other),"cross-output diagonal resize");
        bool damaged=false;
        for (const auto &area:output.ground.areas())
            damaged |= std::ranges::any_of(area.cells,[](const auto &c){return c.movement_damage()>0;});
        check(damaged,"destination sweep produces damage");
    }
    {
        BurnGroundModel fronts; fronts.tick(screen);
        auto front=motion({100,100,300,300},{100,100,300,300},19);
        front.event=HYPRIMATE_OPEN; front.motion_flags=0; front.progress=.4F;
        check(fronts.apply(front,19,1,screen),"opening front accepted");
        bool rim=false;
        for (const auto &area:fronts.ground.areas()) rim |= area.opening_count==1;
        check(rim,"opening rim retained");
        front.event=HYPRIMATE_CLOSE; front.flags|=HYPRIMATE_WINDOW_DYING; front.progress=.45F;
        check(fronts.apply(front,19,1,screen),"interrupted closing front accepted");
        bool scorch=false;
        for (const auto &area:fronts.ground.areas()) {
            check(area.opening_count==0,"closing removes opening rim");
            scorch |= std::ranges::any_of(area.cells,[](const auto &c){return c.damage()>0;});
        }
        check(scorch,"closing interval produces scorch");
    }
    invalid=r; invalid.flags|=HYPRIMATE_WINDOW_STALLED;
    check(!model.apply(invalid,44,1,screen),"stalled observation rejected");
    for (unsigned scope=2;scope<=9;++scope) {
        auto next=motion({100,100,400,300},{110,100,400,300},scope);
        check(model.apply(next,100+scope,scope,screen),"bounded scope stamp");
    }
    check(std::ranges::distance(model.ground.areas())==8,"active area pool does not evict");
    screen.workspace=9;
    for (int i=0;i<200;++i) {
        screen.now+=std::chrono::milliseconds(25); model.tick(screen);
    }
    check(!model.ground.active(1),"hidden and visible areas age through terminal healing");
    return failures ? 1 : 0;
}
