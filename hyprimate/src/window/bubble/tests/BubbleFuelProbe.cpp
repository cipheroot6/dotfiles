// Private worker fuel measurement; it does not authorize worker presentation.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>
#include "wasm/WasmRuntime.hpp"

namespace w=hyprimate::wasm;
namespace {
void require(bool value,const std::string &message) {if(!value) throw std::runtime_error(message);}
void put(double (&v)[4],double x,double y,double width,double height) {
    v[0]=x;v[1]=y;v[2]=width;v[3]=height;
}
void measure(const w::Module &module,unsigned count,double sample,unsigned steps,bool extreme=false,unsigned calls=1) {
    auto reservation=w::StoreReservation::try_acquire();w::Instance guest;
    auto initialized=guest.initialize_worker(module,std::move(reservation));
    require(bool(initialized),initialized ? "" : initialized.error());
    HyprimateWindowWorkerJobV1 job{};job.op=HYPRIMATE_WINDOW_WORKER_BEGIN;job.serial=1;
    auto &o=job.observation;o.tick=1;o.acquisition_seed=0x123456789abcdef0ULL;o.event_seed=0x8537491abcULL;
    o.event=HYPRIMATE_OPEN;o.previous_event=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;o.phase=HYPRIMATE_WINDOW_PROJECT;
    o.flags=HYPRIMATE_WINDOW_OPEN_ENABLED|HYPRIMATE_WINDOW_MOVEMENT_ENABLED|HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
    o.requested_duration_s=1;o.scale=1;o.sample_s=sample;
    put(o.body,200,160,160,120);put(o.capture,200,160,160,120);
    put(o.goal_body,200,160,160,120);put(o.rest_capture,200,160,160,120);
    put(o.screen,0,0,1280,960);put(o.work_area,0,0,1280,960);
    const std::array params{HyprimateParameterV1{HYPRIMATE_INT,0,{count,0,0,0}},
        HyprimateParameterV1{HYPRIMATE_INT,0,{steps,0,0,0}},
        HyprimateParameterV1{HYPRIMATE_INT,0,{extreme ? 1U : 0U,0,0,0}}};
    w::WorkerPacket packet{};w::ExecutionStatistics stats{};
    for(unsigned call=0; call<calls; ++call) {
        if(call) {job.op=HYPRIMATE_WINDOW_WORKER_ADVANCE;job.serial++;o.tick++;job.advance_s=.05;}
        const auto previous=stats.worker_fuel;
        const auto result=guest.run_worker(job,params,{},packet,{},&stats,w::MaxWorkerFuelPerQuantum);
        std::printf("count=%u extreme=%u requested_work=%.3f iterations=%u call=%u total_fuel=%llu call_fuel=%llu",
            count,extreme,sample,steps,call+1,static_cast<unsigned long long>(stats.worker_fuel),
            static_cast<unsigned long long>(stats.worker_fuel-previous));
        if(!result) std::printf(" TRAPPED: %s",result.error().c_str());
        std::putchar('\n');
        if(!result) break;
    }
}
}
int main(int argc,char **argv) try {
    if(argc!=2)return 2;
    std::ifstream file(argv[1],std::ios::binary);require(bool(file),"open worker probe");
    const std::vector<char> data{std::istreambuf_iterator<char>(file),{}};
    w::Module module;const std::array<std::string_view,1> exports{"probe"};
    auto prepared=module.prepare(std::as_bytes(std::span(data)),exports,w::ImportProfile::WindowWorkerV1);
    require(bool(prepared),prepared ? "" : prepared.error());
    std::puts("Private diagnostic: sample_s selects measured work; production worker advance_s remains capped at .05s.");
    for(unsigned count:{0U,140U,160U}) {
        measure(module,count,.05,0);
        measure(module,count,.25,1);
        for(unsigned steps=1;steps<=5;++steps) measure(module,count,.05,steps);
    }
    measure(module,160,.25,1,true);
    measure(module,160,.05,1,true,5);
    return 0;
} catch(const std::exception &error) {std::fprintf(stderr,"%s\n",error.what());return 1;}
