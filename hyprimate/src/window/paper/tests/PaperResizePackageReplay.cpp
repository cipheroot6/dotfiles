#include <bit>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <chrono>
#include <thread>
#include <span>

#include "GlHarness.hpp"
#include "shader/GlesRuntime.hpp"
#include "wasm/WindowWorker.hpp"
#include "window/paper/PaperBounds.hpp"
#include "window/paper/PaperInteraction.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"
#include "window/paper/PaperMaterial.hpp"
#include "window/paper/PaperShaders.hpp"

namespace {
using namespace hyprimate;
namespace s = hyprimate::shader;
namespace w = hyprimate::wasm;
constexpr int PAD = 32;
constexpr double DT = 1.0 / 60.0;
using Pixel = std::array<unsigned char, 4>;
void require(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
void put(double (&v)[4], Box b) { v[0]=b.x; v[1]=b.y; v[2]=b.w; v[3]=b.h; }
struct Image {
    GLuint texture=0, fbo=0;
    int width, height;
    Image(int w, int h, const std::vector<Pixel> &data = {}) : width(w), height(h) {
        glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,
            data.empty() ? nullptr : data.data());
        glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"incomplete framebuffer");
    }
    ~Image() { glDeleteFramebuffers(1,&fbo); glDeleteTextures(1,&texture); }
    Image(const Image &) = delete;
    std::vector<Pixel> pixels() const {
        std::vector<Pixel> out(static_cast<std::size_t>(width)*height);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,out.data());
        require(glGetError()==GL_NO_ERROR,"readback failed"); return out;
    }
};
std::vector<Pixel> specimen(int w, int h) {
    std::vector<Pixel> data(static_cast<std::size_t>(w)*h);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        const int a=(x>w/3 && x<w/2 && y>h/3 && y<2*h/3) ? 0 : 255;
        data[static_cast<std::size_t>(y)*w+x]={static_cast<unsigned char>((30+180*x/w)*a/255),
            static_cast<unsigned char>((40+160*y/h)*a/255),
            static_cast<unsigned char>((x>w*3/4 ? 240 : 70)*a/255),static_cast<unsigned char>(a)};
    }
    return data;
}
void compare(const std::vector<Pixel> &a, const std::vector<Pixel> &b, unsigned tick,
    std::uint64_t serial, double scale, bool custom) {
    require(a.size()==b.size(),"image sizes differ");
    std::uint64_t total=0; std::size_t large=0;
    for (std::size_t i=0;i<a.size();++i) {
        unsigned maximum=0;
        for (unsigned c=0;c<4;++c) {
            const auto d=static_cast<unsigned>(std::abs(int(a[i][c])-int(b[i][c])));
            total+=d; maximum=std::max(maximum,d);
        }
        large+=maximum>16;
    }
    const double mean=double(total)/(a.size()*4);
    require(mean<.75 && large<=a.size()/400,
        "pixel mismatch tick=" + std::to_string(tick) + " serial=" + std::to_string(serial) +
        " scale=" + std::to_string(scale) + " custom=" + std::to_string(custom) +
        " mean=" + std::to_string(mean) + " large=" + std::to_string(large));
}
void run(const char *manifest, bool custom, double scale) {
    auto package=s::load_package(manifest); require(bool(package),package ? "" : package.error());
    require(package->supports(s::Event::Resize) && !package->supports(s::Event::Move) &&
        package->window_lifecycle && package->window_lifecycle->worker_version==3,
        "wrong package profile");
    auto values=s::parameter_values(*package, custom ?
        R"({"move_style":1,"glide_friction":0.35,"resize_fold_intensity":0.8,"resize_curl_intensity":0.7,"resize_crease_density":0.3,"stiffness":0.4,"inertia":0.6,"settle_damping":0.7,"shading":0.55})" : "{}");
    require(bool(values),values ? "" : values.error());
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package),*values,error,eglGetProcAddress),error);
    s::Instance instance; require(instance.initialize(program,320,240,error),error);
    instance.profile_wasm(true);
    wasm::WindowWorkerPool pool{2};
    const GLuint native_program=gl_harness::build_program(paper_shader::VERTEX,paper_shader::FRAGMENT);
    CPaperMaterial material; require(material.initialize(native_program),"native material initialization");
    PaperInteraction solver; PaperSurface surface; PaperInteractionParams params{};
    params.stiffness=.75F; params.inertia=.45F; params.settle_damping=.8F;
    params.flutter={.air_resistance=.65F,.intensity=.5F,.frequency=1.2F,.lift=.3F,.torsion=.4F};
    params.glide={.friction=.6F,.corner_lift=.25F,.edge_curl=.3F,.shadow_separation=.2F};
    params.resize={.fold_intensity=.6F,.curl_intensity=.45F,.crease_density=.5F};
    if (custom) {
        params.style=PaperMoveStyle::Glide; params.glide.friction=.35F;
        params.resize={.fold_intensity=.8F,.curl_intensity=.7F,.crease_density=.3F};
        params.stiffness=.4F; params.inertia=.6F; params.settle_damping=.7F;
    }
    constexpr std::array<Box,8> trace{{{100,100,320,240},{100,100,335,250},
        {90,100,354,260},{90,95,328,244},{100,105,310,228},{100,105,342,249},
        {100,105,360,260},{100,105,350,255}}};
    std::vector<PaperSurface> references(301);
    std::vector<Box> captures(301);
    PaperSurface begin_surface;
    bool first_advance_compared=false;
    unsigned held=0,released=0,draws=0; bool complete=false;
    std::uint64_t native_completion_tick=0,worker_completion_tick=0;
    for (std::uint64_t tick=1;tick<=300;++tick) {
        auto previous=trace[std::min<std::size_t>(tick-1,trace.size()-1)];
        auto body=trace[std::min<std::size_t>(tick,trace.size()-1)];
        if (scale != 1) {
            previous.x += .25; previous.y += .5; previous.w += .25; previous.h += .5;
            body.x += .25; body.y += .5; body.w += .25; body.h += .5;
        }
        const Box capture{0,0,body.w,body.h}, old_capture{0,0,previous.w,previous.h};
        const bool moving=tick<trace.size();
        animation::Step step{}; step.elapsed=DT; step.body=body; step.capture=capture;
        if (moving) step.motion=animation::Motion{.from_body=previous,.from_capture=old_capture,
            .body=body,.capture=capture,.translated=previous.x!=body.x || previous.y!=body.y,
            .resized=true,.capture_changed=true,.sample_seconds=DT};
        // BEGIN initializes the worker before its first sampled ADVANCE on this tick.
        if (tick==1) {
            auto initial=step;
            initial.elapsed=0; initial.motion.reset();
            solver.advance(surface,params,initial);
            surface.shading=custom ? .55F : .7F;
            begin_surface=surface;
        }
        const bool native_active=solver.advance(surface,params,step);
        const bool active=tick==1 || native_active;
        if (!active && !native_completion_tick) native_completion_tick=tick;
        surface.shading=custom ? .55F : .7F;
        references[tick]=surface; captures[tick]=capture;
        HyprimateWindowObservationV1 o{};
        o.tick=tick; o.acquisition_seed=37; o.event_seed=41; o.event=HYPRIMATE_RESIZE;
        o.previous_event=tick==1 ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT : std::uint32_t{HYPRIMATE_RESIZE};
        o.phase=HYPRIMATE_WINDOW_OBSERVE; o.flags=HYPRIMATE_WINDOW_MOVEMENT_ENABLED |
            (moving ? HYPRIMATE_WINDOW_RESIZE_HELD : 0) | (tick==1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
        o.delta_s=DT; o.event_elapsed_s=tick*DT; o.requested_duration_s=1; o.scale=scale;
        put(o.body,body); put(o.capture,capture); put(o.goal_body,body); put(o.rest_capture,capture);
        put(o.screen,{0,0,1280,960}); put(o.work_area,{0,0,1280,960});
        if (moving) {
            o.motion_flags=HYPRIMATE_WINDOW_MOTION_SAMPLE|HYPRIMATE_WINDOW_RESIZED|HYPRIMATE_WINDOW_CAPTURE_CHANGED;
            if (step.motion->translated) o.motion_flags|=HYPRIMATE_WINDOW_TRANSLATED;
            o.sample_s=DT; put(o.motion_from_body,previous); put(o.motion_from_capture,old_capture);
            put(o.motion_body,body); put(o.motion_capture,capture);
        }
        HyprimateWindowStepResultV1 result{};
        require(instance.observe_window(o,*values,result,error),"observe: "+error);
        require(result.status==HYPRIMATE_WINDOW_DRAW || result.status==HYPRIMATE_WINDOW_COMPLETE,
            "invalid worker observation status at tick "+std::to_string(tick));
        o.phase=HYPRIMATE_WINDOW_PROJECT; o.delta_s=0;
        const s::Frame frame{.tick=tick,.event=s::Event::Resize,.elapsed=float(tick*DT),.delta=float(DT),
            .duration=1,.width=float(body.w),.height=float(body.h),.scale=float(scale)};
        const auto status=instance.project_worker_window(o,frame,error);
        require(status!=s::WindowProjectStatus::Error,
            "project tick "+std::to_string(tick)+": "+error);
        if (status==s::WindowProjectStatus::Complete) {
            complete=true; worker_completion_tick=tick;
            require(!instance.window_pose(s::WindowPoseSelection::Committed),
                "completion retained committed pose"); break;
        }
        require(instance.authorize_worker_window(tick,pool,error),"authorize: "+error);
        if (status==s::WindowProjectStatus::Staged) {
            const auto *pose=instance.window_pose(s::WindowPoseSelection::Staged);
            require(pose && pose->frame.tick>0 && pose->frame.tick<references.size(),
                "missing staged pose provenance");
            const auto selected_tick=pose->frame.tick;
            const auto selected_capture=captures[selected_tick];
            const auto staged_serial=instance.window_worker_serial(true);
            require(staged_serial!=0 && (staged_serial!=1 || selected_tick==1),"invalid staged serial provenance");
            const auto &native_surface=staged_serial==1 ? begin_surface : references[selected_tick];
            const auto native_bounds=paper_bounds(native_surface,selected_capture);
            const std::array expected{native_bounds.x,native_bounds.y,native_bounds.w,native_bounds.h};
            // Rasterization uses the current capture, independently of the
            // selected worker pose's earlier capture and frame provenance.
            const int w=int(std::ceil(capture.w*scale)),h=int(std::ceil(capture.h*scale));
            const int cw=w+2*PAD,ch=h+2*PAD;
            const Image source_image(w,h,specimen(w,h)), reference(cw,ch), candidate(cw,ch);
            const s::Source source{.texture=source_image.texture,.width=unsigned(w),.height=unsigned(h)};
            const s::Target target{.framebuffer=candidate.fbo,.texture=candidate.texture,.width=unsigned(cw),
                .height=unsigned(ch),.domain={-float(PAD/(capture.w*scale)),
                    -float(PAD/(capture.h*scale)),float(cw/(capture.w*scale)),
                    float(ch/(capture.h*scale))},
                .clear_before_render=true};
            require(instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error),"owner: "+error);
            const auto pixels=candidate.pixels();
            const SPaperTarget placement{.canvas={double(cw),double(ch)},.origin={-PAD,-PAD},
                .source={0,0,capture.w*scale,capture.h*scale},
                .texture_size={double(w),double(h)},.output_top_first=true};
            require(material.draw(native_surface,placement,source.texture,reference.fbo),"native render");
            const auto serial=instance.window_worker_serial(false);
            require(serial && instance.accept_window_worker_raster(serial),"scene receipt rejected");
            require(serial==staged_serial,"render committed an unexpected worker serial");
            const auto native_pixels=reference.pixels();
            compare(native_pixels,pixels,static_cast<unsigned>(selected_tick),serial,scale,custom);
            if (serial==2) first_advance_compared=true;
            for (unsigned i=0;i<4;++i)
                require(std::abs(expected[i]-pose->pose.bounds[i])<.002,
                    "bounds mismatch tick="+std::to_string(selected_tick)+" component="+std::to_string(i)+
                    " native="+std::to_string(expected[i])+" worker="+std::to_string(pose->pose.bounds[i]));
            const auto before=instance.statistics().upload_bytes, calls=instance.wasm_statistics().host_calls;
            require(instance.render_window(source,target,s::WindowDrawMode::Replay,tick,error),"replay: "+error);
            require(instance.statistics().upload_bytes==before && instance.wasm_statistics().host_calls==calls,
                "replay advanced guest or uploaded state");
            require(pixels==candidate.pixels(),"replay changed committed image");
            ++draws;
        }
        if (moving) ++held; else ++released;
        // Let both initial jobs publish before the next cutoff; fail below if the
        // first ADVANCE still was not selected and compared.
        std::this_thread::sleep_for(std::chrono::milliseconds(tick==1 ? 50 : 5));
    }
    const auto completion_skew=native_completion_tick>worker_completion_tick ?
        native_completion_tick-worker_completion_tick : worker_completion_tick-native_completion_tick;
    require(held==7 && released>=10 && complete && draws>0 && first_advance_compared && native_completion_tick &&
        worker_completion_tick && completion_skew<=1,
        "missing resize phases, first ADVANCE parity, or completion outside one queued tick");
    material.release(); glDeleteProgram(native_program); glUseProgram(0);
    w::Module module;
    constexpr std::array<std::string_view,1> exports{"simulate"};
    const auto binary=std::as_bytes(std::span{program.package().wasm.data(),program.package().wasm.size()});
    const auto prepared=module.prepare(binary,exports,w::ImportProfile::WindowWorkerV3);
    require(bool(prepared),prepared ? "" : prepared.error());
    const auto worker_rejects=[&](HyprimateWindowObservationV1 observation) {
        std::vector<HyprimateParameterV1> bank;
        for (const auto &value : *values) {
            HyprimateParameterV1 parameter{};
            if (value.type==s::ValueType::Int) {
                parameter.type=HYPRIMATE_INT;
                parameter.words[0]=static_cast<std::uint32_t>(value.integer);
            } else {
                parameter.type=HYPRIMATE_FLOAT;
                parameter.words[0]=std::bit_cast<std::uint32_t>(value.numbers[0]);
            }
            bank.push_back(parameter);
        }
        auto reservation=w::StoreReservation::try_acquire();
        require(bool(reservation),"invalid Resize worker reservation unavailable");
        w::Instance guest;
        require(bool(guest.initialize_worker(module,std::move(reservation))),
            "invalid Resize worker initialization failed");
        constexpr std::array specs{w::WorkerOutputSpec{w::WorkerOutputFormat::F32,15000,0},
            w::WorkerOutputSpec{w::WorkerOutputFormat::F32,96,0}};
        std::vector<std::byte> storage(w::WorkerMaxPayloadBytes);
        w::WorkerPacket packet{};
        w::WorkerExchange exchange{};
        exchange.handoff_bytes=paper_interaction_handoff::V3Bytes;
        exchange.publish_eligible=true;
        HyprimateWindowWorkerJobV1 job{};
        job.op=HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial=1;
        observation.phase=HYPRIMATE_WINDOW_PROJECT; observation.delta_s=0;
        job.observation=observation;
        auto result=guest.run_worker(job,bank,specs,packet,storage,nullptr,
            w::MaxWorkerFuelPerQuantum,&exchange);
        while (result && *result==w::WorkerStatus::Pending) {
            std::this_thread::yield();
            result=guest.run_worker(job,bank,specs,packet,storage,nullptr,
                w::MaxWorkerFuelPerQuantum,&exchange);
        }
        return !result && packet.output_count==0;
    };
    HyprimateWindowObservationV1 o{}; o.tick=1; o.event=HYPRIMATE_RESIZE;
    o.previous_event=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT; o.phase=HYPRIMATE_WINDOW_PROJECT;
    o.flags=HYPRIMATE_WINDOW_EVENT_ENTRY|HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
    o.delta_s=0; o.requested_duration_s=1; o.scale=1;
    put(o.body,trace[0]); put(o.capture,{0,0,320,240}); put(o.goal_body,trace[0]);
    put(o.rest_capture,{0,0,320,240}); put(o.screen,{0,0,1280,960}); put(o.work_area,{0,0,1280,960});
    auto invalid=o; invalid.scale=0;
    require(worker_rejects(invalid),"Resize guest accepted zero scale");
    invalid=o; put(invalid.capture,{0,0,961,240});
    require(worker_rejects(invalid),"Resize guest accepted oversized capture");
    HyprimateWindowStepResultV1 rejected{};
    s::Instance bad_project; require(bad_project.initialize(program,320,240,error),error);
    put(o.capture,{0,0,335,250}); put(o.body,trace[1]);
    o.motion_flags=HYPRIMATE_WINDOW_MOTION_SAMPLE|HYPRIMATE_WINDOW_RESIZED|
        HYPRIMATE_WINDOW_CAPTURE_CHANGED;
    o.sample_s=DT; put(o.motion_from_body,trace[0]); put(o.motion_from_capture,{0,0,320,240});
    put(o.motion_body,trace[1]); put(o.motion_capture,{0,0,335,250});
    o.phase=HYPRIMATE_WINDOW_OBSERVE; o.delta_s=DT;
    require(bad_project.observe_window(o,*values,rejected,error) && rejected.status==HYPRIMATE_WINDOW_DRAW,
        "valid resize observation rejected: "+error);
    o.phase=HYPRIMATE_WINDOW_PROJECT; o.delta_s=0; put(o.capture,{0,0,961,250});
    const s::Frame bad_frame{.tick=1,.event=s::Event::Resize,.duration=1,.width=961,.height=250,.scale=1};
    require(!bad_project.project_window(o,bad_frame,error) &&
        !bad_project.window_pose(s::WindowPoseSelection::Staged),"unsupported Project published a pose");
    std::printf("Paper Resize %s scale=%.2f: held=%u release=%u complete=%d\n",
        custom?"custom":"default",scale,held,released,int(complete));
}
void bridge(const char *move_path, const char *resize_path, bool from_resize, double scale) {
    namespace handoff = paper_interaction_handoff;
    const Box start_body{100.25,100.5,320.25,240.5}, start_capture{.25,.5,320.25,240.5};
    const Box end_body=from_resize ? Box{90.25,100.5,335.25,250.5} : Box{125.25,112.5,320.25,240.5};
    const Box end_capture=from_resize ? Box{.25,.5,335.25,250.5} : start_capture;
    struct Receipt { std::vector<std::byte> handoff, output; HyprimateWindowPoseResultV1 pose; };
    const auto run_guest = [&](const char *path, std::uint32_t event,
                               std::span<const std::byte> input, bool advance) {
        auto package=s::load_package(path); require(bool(package),package ? "" : package.error());
        auto values=s::parameter_values(*package,"{}"); require(bool(values),values ? "" : values.error());
        std::vector<HyprimateParameterV1> bank;
        for (const auto &value : *values) {
            HyprimateParameterV1 parameter{};
            parameter.type=value.type==s::ValueType::Int ? HYPRIMATE_INT : HYPRIMATE_FLOAT;
            parameter.words[0]=value.type==s::ValueType::Int ?
                static_cast<std::uint32_t>(value.integer) : std::bit_cast<std::uint32_t>(value.numbers[0]);
            bank.push_back(parameter);
        }
        w::Module module;
        constexpr std::array<std::string_view,1> exports{"simulate"};
        auto prepared=module.prepare(std::as_bytes(std::span{package->wasm.data(),package->wasm.size()}),
            exports,w::ImportProfile::WindowWorkerV3);
        require(bool(prepared),prepared ? "" : prepared.error());
        auto reservation=w::StoreReservation::try_acquire(); require(bool(reservation),"bridge reservation");
        w::Instance guest;
        require(bool(guest.initialize_worker(module,std::move(reservation))),"bridge initialization");
        constexpr std::array specs{w::WorkerOutputSpec{w::WorkerOutputFormat::F32,15000,0},
            w::WorkerOutputSpec{w::WorkerOutputFormat::F32,96,0}};
        std::vector<std::byte> storage(w::WorkerMaxPayloadBytes);
        w::WorkerPacket packet{}; w::WorkerExchange exchange{};
        exchange.handoff_bytes=handoff::V3Bytes; exchange.handoff=input;
        exchange.scene_serial=input.empty() ? 0 : 2; exchange.publish_eligible=true;
        exchange.presentation_checkpoints=true;
        HyprimateWindowWorkerJobV1 job{}; job.op=HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial=1;
        auto &o=job.observation; o.tick=input.empty() ? 1 : 3;
        o.acquisition_seed=37; o.event_seed=41; o.event=event; o.phase=HYPRIMATE_WINDOW_PROJECT; o.scale=scale;
        o.flags=HYPRIMATE_WINDOW_EVENT_ENTRY|HYPRIMATE_WINDOW_MOVEMENT_ENABLED;
        if (event==HYPRIMATE_RESIZE) o.flags|=HYPRIMATE_WINDOW_RESIZE_HELD;
        o.previous_event=input.empty() ? HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT :
            (from_resize ? HYPRIMATE_RESIZE : HYPRIMATE_MOVE);
        const Box body=input.empty() ? start_body : end_body;
        const Box capture=input.empty() ? start_capture : end_capture;
        put(o.body,body); put(o.goal_body,body); put(o.capture,capture); put(o.rest_capture,capture);
        put(o.screen,{0,0,1280,960}); put(o.work_area,{0,0,1280,960});
        o.requested_duration_s=1;
        const auto execute=[&](const char *stage) {
            const std::string label=std::string(from_resize ? "Resize->Move" : "Move->Resize")+
                " scale="+std::to_string(scale)+" "+stage;
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
            auto result=guest.run_worker(job,bank,specs,packet,storage,nullptr,w::MaxWorkerFuelPerQuantum,&exchange);
            while (result && *result==w::WorkerStatus::Pending) {
                require(std::chrono::steady_clock::now()<deadline,label+": worker remained Pending");
                std::this_thread::yield();
                result=guest.run_worker(job,bank,specs,packet,storage,nullptr,w::MaxWorkerFuelPerQuantum,&exchange);
            }
            require(bool(result),label+": worker rejected or faulted: "+(result ? "" : result.error()));
            require(*result==w::WorkerStatus::Pose,label+": expected POSE, got status "+
                std::to_string(static_cast<int>(*result)));
        };
        execute(input.empty() ? "producer BEGIN" : "transfer BEGIN");
        if (advance) {
            exchange.handoff={}; exchange.scene_serial=0;
            job.op=HYPRIMATE_WINDOW_WORKER_ADVANCE; job.serial=2; job.advance_s=DT;
            o.tick=2; o.event_elapsed_s=DT; o.flags&=~HYPRIMATE_WINDOW_EVENT_ENTRY;
            o.previous_event=event;
            o.motion_flags=HYPRIMATE_WINDOW_MOTION_SAMPLE|HYPRIMATE_WINDOW_TRANSLATED;
            if (from_resize) o.motion_flags|=HYPRIMATE_WINDOW_RESIZED|HYPRIMATE_WINDOW_CAPTURE_CHANGED;
            put(o.motion_from_body,start_body); put(o.motion_from_capture,start_capture);
            put(o.body,end_body); put(o.goal_body,end_body); put(o.capture,end_capture);
            put(o.rest_capture,end_capture); put(o.motion_body,end_body); put(o.motion_capture,end_capture);
            o.sample_s=DT;
            execute("producer ADVANCE");
        }
        require(packet.output_count==specs.size(),"bridge staged output count mismatch");
        const auto start=packet.outputs[packet.output_count-1].end;
        require(packet.handoff_end>=start && packet.handoff_end-start==handoff::V3Bytes,
            "bridge staged handoff size mismatch");
        return Receipt{std::vector<std::byte>(storage.begin()+start,storage.begin()+packet.handoff_end),
            std::vector<std::byte>(storage.begin(),storage.begin()+start),packet.pose};
    };
    const auto produced=run_guest(from_resize ? resize_path : move_path,
        from_resize ? HYPRIMATE_RESIZE : HYPRIMATE_MOVE,{},true);
    const auto received=run_guest(from_resize ? move_path : resize_path,
        from_resize ? HYPRIMATE_MOVE : HYPRIMATE_RESIZE,produced.handoff,false);
    PaperSurface before,after; std::optional<PaperInteraction::Snapshot> a,b;
    require(handoff::decode(produced.handoff,2,before,a) && handoff::decode(received.handoff,1,after,b) && a && b,
        "bridge handoff decode failed");
    require(before.points.size()==after.points.size(),"bridge changed point count");
    for (std::size_t i=0;i<before.points.size();++i) {
        const auto &x=before.points[i].position; const auto &y=after.points[i].position;
        require(x.x==y.x && x.y==y.y && x.z==y.z,"bridge changed displayed geometry");
    }
    require(produced.output==received.output,"bridge changed staged geometry or material");
    require(std::equal(produced.handoff.begin(),produced.handoff.begin()+16,received.handoff.begin()) &&
        std::equal(produced.handoff.begin()+24,produced.handoff.end()-8,received.handoff.begin()+24),
        "bridge changed surface or interaction checkpoint");
    for (unsigned i=0;i<4;++i)
        require(produced.pose.bounds[i]==received.pose.bounds[i] && produced.pose.clip[i]==received.pose.clip[i],
            "bridge changed staged placement");
    require(produced.pose.flags==received.pose.flags,"bridge changed clipping flags");
}
}
int main(int argc,char **argv) try {
    const bool es30=argc==3 && std::string_view(argv[2])=="--require-es30";
    if (argc==4 && std::string_view(argv[2])=="--bridge") {
        for (const double scale : {.75,1.5})
            for (const bool from_resize : {false,true}) bridge(argv[3],argv[1],from_resize,scale);
        return 0;
    }
    if (argc!=2 && !es30) {
        std::fprintf(stderr,"usage: %s effect.json [--require-es30 | --bridge move-effect.json]\n",argv[0]);
        return 2;
    }
    gl_harness::CContext context; if (!context.valid()) return 77;
    GLint major=0,minor=0; glGetIntegerv(GL_MAJOR_VERSION,&major); glGetIntegerv(GL_MINOR_VERSION,&minor);
    if (es30 && (major!=3 || minor!=0)) return 77;
    run(argv[1],false,1); run(argv[1],true,1);
    run(argv[1],false,.75); run(argv[1],true,1.5); return 0;
} catch (const std::exception &e) { std::fprintf(stderr,"Paper Resize replay: %s\n",e.what()); return 1; }
