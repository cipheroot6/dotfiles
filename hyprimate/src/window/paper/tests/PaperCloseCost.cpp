// Compare identical fresh Close slices in the native model and worker guest.
#include "shader/Package.hpp"
#include "wasm/WasmRuntime.hpp"
#include "window/paper/PaperCrumple.hpp"
#include "window/paper/PaperRenderMesh.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace s = hyprimate::shader;
namespace w = hyprimate::wasm;
using namespace hyprimate;
namespace {
void require(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
void box(double (&v)[4], double x, double y, double width, double height) {
    v[0]=x; v[1]=y; v[2]=width; v[3]=height;
}
}
int main(int argc, char **argv) try {
    if (argc != 2 && argc != 4 && argc != 5) return 2;
    const std::uint64_t first = argc >= 4 ? std::stoull(argv[2]) : 2;
    const std::uint64_t last = argc >= 4 ? std::stoull(argv[3]) : 1500;
    // Slices per publication; the host offers up to 12 per tick and publishes the last.
    const std::uint64_t batch = argc == 5 ? std::stoull(argv[4]) : 1;
    require(first >= 2 && first <= last && last <= 1500, "invalid serial range");
    require(batch >= 1 && batch <= 12, "invalid batch size");
    auto package=s::load_package(argv[1]); require(bool(package),package ? "" : package.error());
    auto values=s::parameter_values(*package,R"({"duration_ms":5000,"simulation_quality":1})");
    require(bool(values),values ? "" : values.error());
    const auto value=[&](std::string_view name) -> const s::Value & {
        for (std::size_t i=0;i<package->parameters.size();++i)
            if (package->parameters[i].name==name) return (*values)[i];
        throw std::runtime_error("missing parameter "+std::string(name));
    };
    const auto f=[&](std::string_view name) { return double(value(name).numbers[0]); };
    PaperParams p;
    p.crease_persistence=f("crease_persistence"); p.crumple_origin=PaperOrigin(value("crumple_origin").integer);
    p.crumple_size=f("crumple_size"); p.crumpliness=f("crumpliness"); p.duration=f("duration_ms")/1000;
    p.fold_density=f("fold_density"); p.force_direction=PaperForce(value("force_direction").integer);
    p.inertia=f("inertia"); p.paper_stiffness=f("paper_stiffness"); p.rotation_intensity=f("rotation_intensity");
    p.settling=f("settling"); p.shading=f("shading"); p.simulation_quality=PaperQuality(value("simulation_quality").integer);
    p.unfold_tension=f("unfold_tension"); p.variation=f("variation");
    std::vector<HyprimateParameterV1> bank;
    for (const auto &v : *values) {
        HyprimateParameterV1 wire{};
        if (v.type==s::ValueType::Int) { wire.type=HYPRIMATE_INT; wire.words[0]=static_cast<std::uint32_t>(v.integer); }
        else { require(v.type==s::ValueType::Float,"unexpected parameter type");
            wire.type=HYPRIMATE_FLOAT; wire.words[0]=std::bit_cast<std::uint32_t>(v.numbers[0]); }
        bank.push_back(wire);
    }
    w::Module module;
    constexpr std::array<std::string_view,1> exports{"simulate"};
    auto prepared=module.prepare(std::as_bytes(std::span{package->wasm.data(),package->wasm.size()}),
        exports,w::ImportProfile::WindowWorkerV3);
    require(bool(prepared),prepared ? "" : prepared.error());
    auto reservation=w::StoreReservation::try_acquire(); require(bool(reservation),"reservation");
    w::Instance guest;
    auto initialized=guest.initialize_worker(module,std::move(reservation));
    require(bool(initialized),initialized ? "" : initialized.error());
    std::vector<w::WorkerOutputSpec> specs;
    for (const auto ref : package->passes[package->window_lifecycle->project_pass()].outputs) {
        if (ref.kind==s::ResourceKind::MeshIndices) {
            const auto &mesh=package->meshes[ref.index];
            const auto &stream=*mesh.index_stream;
            specs.push_back({stream.format==s::IndexFormat::U16 ? w::WorkerOutputFormat::U16 : w::WorkerOutputFormat::U32,
                static_cast<std::uint32_t>(stream.bytes()),mesh.count});
        } else specs.push_back({w::WorkerOutputFormat::F32,static_cast<std::uint32_t>(package->buffers[ref.index].bytes),0});
    }
    std::vector<std::byte> storage(w::WorkerMaxPayloadBytes);
    w::WorkerPacket packet{};
    w::WorkerExchange exchange{};
    exchange.handoff_bytes=package->window_lifecycle->handoff_bytes.value_or(0);
    exchange.publish_eligible=true;
    HyprimateWindowWorkerJobV1 job{};
    job.op=HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial=1;
    auto &o=job.observation;
    o.tick=1; o.acquisition_seed=37; o.event_seed=41; o.event=HYPRIMATE_CLOSE;
    o.previous_event=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT; o.phase=HYPRIMATE_WINDOW_PROJECT;
    o.flags=HYPRIMATE_WINDOW_DYING | HYPRIMATE_WINDOW_EVENT_ENTRY;
    o.sample_s=1.0/60; o.requested_duration_s=5; o.scale=1;
    box(o.body,100,100,320,240); box(o.goal_body,100,100,320,240);
    box(o.capture,0,0,320,240); box(o.rest_capture,0,0,320,240);
    box(o.screen,0,0,1280,960); box(o.work_area,0,0,1280,960);
    PaperCrumple native;
    native.begin(Transition::Close,p,41,{320,240});
    PaperSurface surface;
    CPaperRenderMesh mesh;
    using Clock=std::chrono::steady_clock;
    double native_ms=0, wasm_ms=0, solver_ms=0, frame_ms=0, mesh_ms=0;
    std::vector<double> native_samples, wasm_samples;
    std::uint64_t math_calls=0, fuel=0;
    for (std::uint64_t serial=1;serial<=last;++serial) {
        job.serial=serial; o.tick=serial; o.event_elapsed_s=(serial-1)/240.0;
        if (serial>1) { job.op=HYPRIMATE_WINDOW_WORKER_ADVANCE; job.advance_s=1.0/240; }
        auto start=Clock::now();
        if (serial>1) native.advance(job.advance_s);
        const auto solver_end=Clock::now();
        // Only the last slice of a batch is published; the others advance the solver alone.
        const bool publish = serial == 1 || serial % batch == 0;
        exchange.publish_eligible = publish;
        if (publish) native.frame(surface);
        const auto frame_end=Clock::now();
        if (publish && !surface.faces.empty()) require(mesh.build(surface),"native mesh");
        const auto mid=Clock::now();
        w::ExecutionStatistics stats{};
        auto result=guest.run_worker(job,bank,specs,packet,storage,&stats,w::MaxWorkerFuelPerQuantum,&exchange);
        while (result && *result==w::WorkerStatus::Pending)
            result=guest.run_worker(job,bank,specs,packet,storage,&stats,w::MaxWorkerFuelPerQuantum,&exchange);
        auto end=Clock::now();
        require(bool(result), result ? "" : result.error());
        if (serial >= first) {
            const auto ms=[](auto a, auto b) {
                return std::chrono::duration<double,std::milli>(b-a).count();
            };
            const double native_slice=ms(start,mid), wasm_slice=ms(mid,end);
            native_ms+=native_slice; wasm_ms+=wasm_slice;
            solver_ms+=ms(start,solver_end); frame_ms+=ms(solver_end,frame_end);
            mesh_ms+=ms(frame_end,mid);
            native_samples.push_back(native_slice); wasm_samples.push_back(wasm_slice);
            math_calls += stats.math_calls; fuel += stats.worker_fuel;
        }
        if (serial == last || *result==w::WorkerStatus::Complete) {
            if (argc == 2 && *result != w::WorkerStatus::Complete)
                require(serial != last, "Close did not complete");
            require(!native_samples.empty(), "Close completed before measured range");
            const auto percentile=[](std::vector<double> &samples, double fraction) {
                std::sort(samples.begin(),samples.end());
                return samples[static_cast<std::size_t>(fraction*(samples.size()-1))];
            };
            const double count=static_cast<double>(native_samples.size());
            std::printf("serials=%llu-%llu slices=%.0f native_avg_ms=%.6f solver_avg_ms=%.6f frame_avg_ms=%.6f mesh_avg_ms=%.6f native_p95_ms=%.6f wasm_avg_ms=%.6f wasm_p95_ms=%.6f ratio=%.3f math_calls=%llu fuel=%llu\n",
                static_cast<unsigned long long>(first),static_cast<unsigned long long>(serial),count,
                native_ms/count,solver_ms/count,frame_ms/count,mesh_ms/count,
                percentile(native_samples,.95),wasm_ms/count,percentile(wasm_samples,.95),
                native_ms ? wasm_ms/native_ms : 0,static_cast<unsigned long long>(math_calls),
                static_cast<unsigned long long>(fuel));
            return 0;
        }
    }
    throw std::runtime_error("Close did not complete");
} catch (const std::exception &e) { std::fprintf(stderr,"Paper Close cost: %s\n",e.what()); return 1; }
