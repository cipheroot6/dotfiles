#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>
#include <limits>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "GlHarness.hpp"
#include "bubble_shaders_generated.hpp"
#include "shader/GlesRuntime.hpp"
#include "window/bubble/BubblePackage.hpp"
#include "window/ContinuationBroker.hpp"
#include "window/bubble/BubbleMaterial.hpp"

namespace s=hyprimate::shader;
using namespace hyprimate;
namespace a=hyprimate::animation;
namespace {
constexpr unsigned W=160,H=120,CW=480,CH=360;
constexpr std::uint64_t ACQUIRE=0x123456789abcdef0ULL, OPEN_SEED=0x8537491abcULL, CLOSE_SEED=0x912582bcdULL;
void require(bool value,const std::string &message) { if(!value) throw std::runtime_error(message); }
void checked(bool value,std::string_view operation,const std::string &error) {
    if(!value) throw std::runtime_error(std::string(operation)+": "+error);
}
void put(double (&v)[4],Box b) {v[0]=b.x;v[1]=b.y;v[2]=b.w;v[3]=b.h;}
// Private offscreen fixture; these receipts do not claim native compositor submission.
struct ContinuationFixture final : s::ContinuationHost {
    a::ContinuationBroker broker;
    a::ScopeKey scope{a::ScopeKind::Regular, 2};
    a::ProducerKey producer{1, 11, 0, 1};
    a::ScopedContinuation aggregate{{11, 0, {1, 1}}, scope};
    a::ContinuationLimits limits;
    std::vector<a::RecordLane> lanes;
    a::SubmissionWitness witness{};
    bool scope_reserved = false;
    explicit ContinuationFixture(const s::ContinuationDeclaration &decl) : limits(decl.limits), lanes(decl.lanes) {
        require(broker.reserve_producer(producer, 0, a::PublicationKind::AcceptedOwnerDraw, limits, lanes), "reserve producer");
    }
    void acquire(std::uint64_t tick) {
        witness = {};
        witness.output = aggregate.key.output; witness.serial = witness.model_frame = tick;
        witness.exclusion_epoch = 3; witness.physical_output = 4; witness.swapchain = 5;
        witness.buffer = 6 + tick; witness.renderbuffer = 7 + tick; witness.regular_workspace = 2;
        witness.scene_resources = 8; witness.context = 9; witness.backend = 10; witness.egl_owner = 11;
        witness.primary_pass = 12; witness.main_fb = 13; witness.main_color = 14; witness.out_fb = 15;
        witness.logical_width = 1280; witness.logical_height = 960; witness.scale = 1;
        witness.width = 1280; witness.height = 960; witness.time = a::Clock::now();
        require(broker.acquire_submission(witness, {true, false, true}), "acquire synthetic submission");
        if (!scope_reserved) {
            require(broker.reserve_scope(aggregate, limits), "reserve continuation scope");
            scope_reserved = true;
        }
        if (broker.scope_needs_tick(aggregate, witness)) {
            auto t = broker.begin_output_tick(aggregate, witness, witness.time, true);
            require(t && broker.stage_screen(*t, {0, {}, false}) && broker.accept_screen_draw(*t, witness), "consume prior continuation packets");
        }
    }
    void finish(std::span<const a::StagedContinuation> staged, float progress, std::uint64_t seed, bool close) {
        for (const auto &item : staged)
            require(broker.accept_owner({item, witness, scope, close ? a::OwnerDrawProof::FinalRetainedComposite :
                a::OwnerDrawProof::FinalMappedBody, progress, seed, true}), "accept synthetic owner receipt");
        require(broker.seal_collection(witness) && broker.composed({witness, witness.serial + 100, {}}) &&
            broker.commit_result({witness, witness.serial + 100, true}), "commit synthetic submission");
    }
    std::optional<s::ContinuationReservation> prepare_advance(a::Handle, const std::shared_ptr<s::WindowProgram>&,
        a::PublicationKind, std::uint64_t) noexcept override { return {}; }
    bool reserve_producer(a::Handle, a::ProducerKey, std::uint8_t) noexcept override { return false; }
    bool reserve_scope(const a::ScopedContinuation &s) noexcept override { return broker.reserve_scope(s, limits); }
    std::optional<a::StagedContinuation> stage_records(a::Handle, a::ProducerKey p, std::uint8_t d,
        a::OwnerRevision r, a::ProducerSample sample, std::uint16_t n, std::span<const std::byte> bytes,
        a::WindowId, float) noexcept override { return broker.stage_records(p, d, r, sample, n, bytes); }
    std::optional<a::StagedContinuation> adopt_staged(a::Handle, a::ProducerKey, std::uint8_t, a::OwnerRevision,
        a::ProducerSample, std::uint16_t, a::ReservedBlock &&, a::ReservedBlock &, a::WindowId, float,
        std::uint64_t) noexcept override { return {}; }
    bool discard_staged(const a::StagedContinuation &s) noexcept override { return broker.discard_staged(s); }
    bool bind_publication_receipt(const a::StagedContinuation &s, std::shared_ptr<a::PublicationReceipt> r,
        std::uint64_t id) noexcept override { return broker.bind_publication_receipt(s, std::move(r), id); }
    bool publish_notice(const a::ProducerNotice &n) noexcept override { return broker.publish_notice(n); }
    bool seal_collection(const a::SubmissionWitness &w) noexcept override { return broker.seal_collection(w); }
    std::optional<a::ScreenTick> begin_output_tick(const a::ScopedContinuation &s, const a::SubmissionWitness &w,
        a::Clock::time_point t, bool v) noexcept override { return broker.begin_output_tick(s, w, t, v); }
    std::optional<std::uint64_t> resolve_producer_token(const a::ScopedContinuation &, a::ProducerKey) const noexcept override { return {}; }
    std::optional<std::size_t> resolve_body_tokens(const a::SubmissionWitness &, a::WindowId, std::span<std::uint64_t>) const noexcept override { return {}; }
    std::optional<s::ContinuationOutputFacts> output_facts(const a::ScopedContinuation &, const a::SubmissionWitness &) const noexcept override { return {}; }
    std::optional<a::ContinuationPacket> packet(const a::ScreenTick &t, std::size_t i) const noexcept override { return broker.packet(t, i); }
    bool with_packet_bytes(const a::ScreenTick &t, a::ContinuationPacketReader r, void *p) const noexcept override { return broker.with_packet_bytes(t, r, p); }
    std::optional<a::ProducerNotice> notice(const a::ScreenTick &t, std::size_t i) const noexcept override { return broker.notice(t, i); }
    bool stage_screen(const a::ScreenTick &t, const a::ScreenMaterial &m) noexcept override { return broker.stage_screen(t, m); }
    bool account_placement(const a::ScreenTick &t, const a::SubmissionWitness &w, std::uint64_t p,
        a::PlacementResult r) noexcept override { return broker.account_placement(t, w, p, r); }
    bool accept_screen_draw(const a::ScreenTick &t, const a::SubmissionWitness &w) noexcept override { return broker.accept_screen_draw(t, w); }
    bool reject_screen(const a::ScreenTick &t, const a::SubmissionWitness &w) noexcept override { return broker.reject_screen(t, w); }
    std::optional<a::CommittedScreen> replay(const a::ScopedContinuation &s, const a::SubmissionWitness &w) const noexcept override { return broker.replay(s, w); }
    void retire_scope(const a::ScopedContinuation &s) noexcept override { broker.retire_scope(s); }
    bool with_post_wallpaper(const a::SubmissionWitness &, const s::PostWallpaperRequest &, s::PostWallpaperRender, void *) noexcept override { return false; }
    bool queue(const a::SubmissionWitness &, s::ContinuationPlanStage, std::uint64_t) noexcept override { return false; }
    std::optional<s::ContinuationLayer> acquire_layer(const a::SubmissionWitness &, const a::ScopedContinuation &,
        a::ScreenRevision, std::uint64_t, std::uint32_t, std::uint32_t, const s::ContinuationGeometry &) noexcept override { return {}; }
    bool with_layer_target(const a::SubmissionWitness &, const s::ContinuationLayer &, s::ContinuationRender, void *) noexcept override { return false; }
    bool promote_layer(const a::SubmissionWitness &, const s::ContinuationLayer &) noexcept override { return false; }
    void release_layer(const s::ContinuationLayer &) noexcept override {}
    bool begin_paint(const a::SubmissionWitness &, std::uint64_t, const s::ContinuationLayer &) noexcept override { return false; }
    bool accept_body(const a::SubmissionWitness &, a::WindowId) noexcept override { return false; }
};
GLuint texture(unsigned w,unsigned h,const void *data=nullptr) {
    GLuint t=0; glGenTextures(1,&t); glBindTexture(GL_TEXTURE_2D,t);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,data); return t;
}
struct Target {
    GLuint tex=texture(CW,CH), fbo=0;
    Target() { glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo); glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0); require(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE,"framebuffer"); }
    ~Target() {glDeleteFramebuffers(1,&fbo);glDeleteTextures(1,&tex);}
    void bind() const {glBindFramebuffer(GL_FRAMEBUFFER,fbo);glViewport(0,0,CW,CH);}
    void clear() const {bind();glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);}
    std::vector<unsigned char> pixels() const {std::vector<unsigned char> p(CW*CH*4);bind();glReadPixels(0,0,CW,CH,GL_RGBA,GL_UNSIGNED_BYTE,p.data());return p;}
};
struct Native {
    CBubbleMaterial mat;
    SBubblePrograms programs{};
    Native() {
        programs={.membrane=gl_harness::build_program(bubble_shader::VERTEX.data(),bubble_shader::FRAGMENT.data()),
            .curl=gl_harness::build_program(bubble_shader::CURL_VERTEX.data(),bubble_shader::CURL_FRAGMENT.data()),
            .particles=gl_harness::build_program(bubble_shader::PARTICLE_VERTEX.data(),bubble_shader::PARTICLE_FRAGMENT.data()),
            .film=gl_harness::build_program(bubble_shader::FILM_VERTEX.data(),bubble_shader::FILM_FRAGMENT.data()),
            .micro=gl_harness::build_program(bubble_shader::MICROBUBBLE_VERTEX.data(),bubble_shader::MICROBUBBLE_FRAGMENT.data())};
        require(programs.membrane && programs.curl && programs.particles && programs.film && programs.micro && mat.initialize(programs),"native programs");
    }
    ~Native() {mat.release();for(auto p:{programs.membrane,programs.curl,programs.particles,programs.film,programs.micro}) glDeleteProgram(p);}
    void draw(const Target &target,GLuint image,const BubbleFrame &frame,unsigned source_width,unsigned source_height) {
        target.clear();glDisable(GL_BLEND);
        const double left=(CW-source_width)*.5, top=(CH-source_height)*.5;
        SBubbleTarget placement{.canvas={CW,CH},.origin={0,0},.source_pos={left,top},
            .source_size={double(source_width),double(source_height)}};
        SBubbleImages images{};images.window=image;images.texture_origin={left,top};
        images.texture_size={double(source_width),double(source_height)};
        mat.draw_membranes(frame,placement,images);
        glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        std::array<BubbleParticle,2*K_BUBBLE_MAX_PARTICLES> particles{};
        const auto shell=bubble_particles(frame.shell,std::span{particles}.first(K_BUBBLE_MAX_PARTICLES));
        const auto window=bubble_particles(frame.window,std::span{particles}.subspan(shell,K_BUBBLE_MAX_PARTICLES));
        mat.draw_particles(std::span{particles}.first(shell+window),frame.size,placement,false);
        mat.draw_microbubbles(std::span{frame.micro}.first(frame.micro_count),frame.size,placement);
        glDisable(GL_BLEND);
    }
};
void compare(const std::vector<unsigned char>&a,const std::vector<unsigned char>&b,const std::string &label) {
    std::size_t differing=0,covered=0;int worst=0;
    for(std::size_t i=0;i<a.size();i+=4) {
        covered+=a[i+3]!=0 || b[i+3]!=0;bool bad=false;
        for(unsigned c=0;c<4;++c) {const int d=std::abs(int(a[i+c])-int(b[i+c]));worst=std::max(worst,d);bad|=d>6;}
        differing+=bad;
    }
    if (differing>std::max<std::size_t>(4,covered/250)) {
        unsigned shown=0;
        for(std::size_t i=0;i<a.size() && shown<8;i+=4) {
            int delta=0;
            for(unsigned c=0;c<4;++c) delta=std::max(delta,std::abs(int(a[i+c])-int(b[i+c])));
            if(delta<=6) continue;
            std::fprintf(stderr,"  pixel %zu,%zu package=%u,%u,%u,%u native=%u,%u,%u,%u\n",
                (i/4)%CW,(i/4)/CW,a[i],a[i+1],a[i+2],a[i+3],b[i],b[i+1],b[i+2],b[i+3]);
            ++shown;
        }
    }
    require(differing<=std::max<std::size_t>(4,covered/250),label+" RGBA mismatches="+std::to_string(differing)+" worst="+std::to_string(worst));
}
void replay(s::Package package,Native &native,GLuint image,int count,int scenario,float scale=1,GLuint shape_texture=0) {
    const int shape=count==0?0:count==140?1:2;
    const int extreme=count==0?0:count==160?1:-1;
    auto config=std::string("{\"open_count\":")+std::to_string(count)+
        ",\"movement_shape\":"+std::to_string(shape);
    if(extreme==0) config+=R"(,"movement_strength":0.5,"movement_microbubbles":0,"movement_trail":0,"movement_roundness":0,"movement_shape_speed":6000,"movement_transparency":0,"open_birth_rate":0.25,"open_buoyancy":0,"open_damping":0.5,"open_growth_variation":0,"open_interaction":0.25,"open_linger":0,"open_size_variation":0)";
    if(extreme==1) config+=R"(,"movement_strength":1.5,"movement_microbubbles":1,"movement_trail":1,"movement_roundness":1,"movement_shape_speed":100,"movement_transparency":1,"open_birth_rate":2,"open_buoyancy":2,"open_damping":2,"open_growth_variation":1,"open_interaction":2,"open_linger":1,"open_size_variation":1)";
    config+="}";
    auto values=s::parameter_values(package,config); require(bool(values),values ? "":values.error());
    require(package.continuations.size() == 1, "Bubble continuation missing");
    ContinuationFixture continuation(package.continuations[0]);
    s::Program program;std::string error;
    checked(program.initialize_window(std::move(package),*values,error,eglGetProcAddress),"initialize",error);
    const unsigned source_width=static_cast<unsigned>(W*scale),source_height=static_cast<unsigned>(H*scale);
    const double left=(CW-source_width)*.5,top=(CH-source_height)*.5;
    s::Instance instance;checked(instance.initialize(program,source_width,source_height,error),"instance",error);instance.profile_wasm(true);
    Target actual,reference;
    const s::Source source{image,source_width,source_height};
    s::Target target{actual.fbo,actual.tex,CW,CH};
    target.domain={float(-left/source_width),float(-top/source_height),float(CW)/source_width,float(CH)/source_height};
    target.clear_before_render=true;
    target.window_scratch=s::WindowScratch{CW,CH,CW*CH*4};
    std::optional<Target> matte;
    if(shape_texture) matte.emplace();
    const s::Source shape_source{shape_texture,source_width,source_height};
    unsigned peak_matte=0,last_matte=0,close_matte_frames=0;
    Bubble bubble;bubble.seed_motion(ACQUIRE);
    BubbleFormationParams formation{};formation.count=count;
    BubbleMotionParams movement{.strength=.65,.microbubbles=.5,.trail=.5,.roundness=1,
        .shape=static_cast<BubbleShape>(shape),.shape_speed=1200,.transparency=.88};
    // Scenario 4 hands a landed opening to motion before interrupting it with Close.
    if(extreme==0) {
        formation.birthRate=.25;formation.buoyancy=0;formation.damping=.5;formation.growthVariation=0;
        formation.interaction=.25;formation.linger=0;formation.sizeVariation=0;
        movement.strength=.5;movement.microbubbles=0;movement.trail=0;movement.roundness=0;
        movement.shape_speed=6000;movement.transparency=0;
    } else if(extreme==1) {
        formation.birthRate=2;formation.buoyancy=2;formation.damping=2;formation.growthVariation=1;
        formation.interaction=2;formation.linger=1;formation.sizeVariation=1;
        movement.strength=1.5;movement.microbubbles=1;movement.trail=1;movement.roundness=1;
        movement.shape_speed=100;movement.transparency=1;
    }
    unsigned event=(scenario==1 || scenario==6) ? HYPRIMATE_CLOSE : scenario==3 ? HYPRIMATE_MOVE : HYPRIMATE_OPEN;
    const auto close_seed=scenario==6 ? std::uint64_t{19} : CLOSE_SEED;
    const double close_duration=scenario==6 ? 2.0 : .42;
    double x=200,y=160;unsigned previous=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
    unsigned frames=0,move_start=0;bool first=true,visible=false,curl=false,sheet_tail=false,particles=false;
    for(unsigned tick=1;tick<=140;++tick) {
        const auto label="count="+std::to_string(count)+" scenario="+std::to_string(scenario)+" tick="+std::to_string(tick);
        if(scenario==4 && event==HYPRIMATE_OPEN && bubble.landed()) {
            previous=event;event=HYPRIMATE_MOVE;first=true;move_start=tick;
        }
        if ((scenario==2 && tick==18) || (scenario==3 && tick==25) ||
            (scenario==4 && move_start && tick==move_start+24)) {
            previous=event;event=HYPRIMATE_CLOSE;first=true;
        }
        HyprimateWindowObservationV1 o{};o.tick=tick;o.acquisition_seed=ACQUIRE;o.event_seed=event==HYPRIMATE_CLOSE?close_seed:OPEN_SEED;
        o.event=event;o.previous_event=previous;o.phase=HYPRIMATE_WINDOW_OBSERVE;
        o.flags=HYPRIMATE_WINDOW_OPEN_ENABLED|HYPRIMATE_WINDOW_MOVEMENT_ENABLED|HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        if(event==HYPRIMATE_CLOSE)o.flags|=HYPRIMATE_WINDOW_DYING;
        if(first)o.flags|=HYPRIMATE_WINDOW_EVENT_ENTRY|(previous!=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT?HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY:0);
        o.delta_s=first && event!=HYPRIMATE_MOVE?0:scenario==5 && (tick==2 || tick==20)?.25:1./60;
        o.event_elapsed_s=tick/60.;o.requested_duration_s=event==HYPRIMATE_CLOSE?close_duration:1.;o.scale=scale;
        Box old{x,y,W,H};
        if(event==HYPRIMATE_MOVE) {
            const bool forward=scenario==4 ? tick<move_start+12 : tick<13;
            x += forward?4:-3; y += forward?1:-.7;
            o.motion_flags=HYPRIMATE_WINDOW_MOTION_SAMPLE|HYPRIMATE_WINDOW_TRANSLATED|
                (count==0?0:HYPRIMATE_WINDOW_LAYOUT_ANIMATED);
            put(o.motion_from_body,old);put(o.motion_from_capture,old);
            put(o.motion_body,{x,y,W,H});put(o.motion_capture,{x,y,W,H});
            o.sample_s=1./60;
        }
        const Box current{x,y,W,H};put(o.body,current);put(o.capture,current);put(o.goal_body,current);put(o.rest_capture,current);
        put(o.screen,{0,0,1280,960});put(o.work_area,{0,0,1280,960});
        if(first && event==HYPRIMATE_OPEN) bubble.begin(Transition::Open,{1},OPEN_SEED,{W,H},formation);
        if(first && event==HYPRIMATE_CLOSE) bubble.begin(Transition::Close,{close_duration},close_seed,{W,H});
        if(event==HYPRIMATE_CLOSE) bubble.advance(o.delta_s);
        else {
            if(event==HYPRIMATE_MOVE && (!bubble.active() || bubble.landed()))
                bubble.drive({x-old.x,y-old.y},count!=0);
            bubble.advance(o.delta_s,{W,H},{-W*.5,-H*.5,W,H},movement);bubble.clear_emissions();
        }
        HyprimateWindowStepResultV1 step{};checked(instance.observe_window(o,*values,step,error),"observe "+label,error);
        const bool running=bubble.active() || (event!=HYPRIMATE_CLOSE && bubble.stirred());
        require(step.status==(running?HYPRIMATE_WINDOW_DRAW:HYPRIMATE_WINDOW_COMPLETE),"completion differs "+label);
        if(!running)break;
        o.phase=HYPRIMATE_WINDOW_PROJECT;o.delta_s=0;
        const s::Frame frame{.tick=tick,.seed=o.event_seed,.event=static_cast<s::Event>(event),.width=W,.height=H,.scale=scale};
        continuation.acquire(tick);
        std::array<a::StagedContinuation, 1> staged{};
        HyprimateContinuationObserveGeometryV1 geometry{};
        std::copy(std::begin(o.capture), std::end(o.capture), geometry.capture);
        std::copy(std::begin(o.body), std::end(o.body), geometry.body);
        const float progress = std::min(1.f, float(tick) / 140.f);
        s::ContinuationIngress ingress{continuation, {}, continuation.producer, {tick}, {tick}, 1,
            progress, staged, 0, o.event_seed, true, 1, geometry};
        checked(instance.project_window_with_continuations(o,frame,ingress,error),"project "+label,error);
        bubble_package::Packet expected{};bubble_package::project(bubble,{W,H},scale,expected);
        curl |= expected.curl_vertices>0;
        particles |= expected.particle_count>0;
        for(unsigned run=0;run<static_cast<unsigned>(expected.curls.meta[0]);++run)
            sheet_tail |= expected.curls.runs[run*5+1][0]>0 && expected.curls.runs[run*5+1][3]==0;
        const auto *pose=instance.window_pose(s::WindowPoseSelection::Staged);require(pose,"missing pose");
        const std::array<double,4> bounds{expected.bounds.x,expected.bounds.y,expected.bounds.w,expected.bounds.h};
        for(unsigned j=0;j<4;++j)require(std::abs(pose->pose.bounds[j]-bounds[j])<.01,
            "pose mismatch "+label+" lane="+std::to_string(j)+" guest="+std::to_string(pose->pose.bounds[j])+" native="+std::to_string(bounds[j]));
        if(matte && event==HYPRIMATE_CLOSE) {
            const s::WindowMatteTarget pair{matte->fbo,matte->tex,&shape_source};
            checked(instance.render_window_pair(source,target,s::WindowDrawMode::Owner,tick,&pair,error),
                "render pair "+label,error);
            const auto mask=matte->pixels();
            last_matte=0;
            for(std::size_t i=0;i<mask.size();i+=4) last_matte+=mask[i];
            peak_matte=std::max(peak_matte,last_matte);
            ++close_matte_frames;
        } else checked(instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error),"render "+label,error);
        continuation.finish(std::span(staged).first(ingress.count), progress, o.event_seed, event == HYPRIMATE_CLOSE);
        native.draw(reference,image,bubble.frame({W,H}),source_width,source_height);
        const auto output=actual.pixels(), native_pixels=reference.pixels();
        for(std::size_t i=3;i<native_pixels.size();i+=4) visible |= native_pixels[i]!=0;
        compare(output,native_pixels,label);
        for(unsigned y=0;y<CH;++y)for(unsigned x=0;x<CW;++x) {
            if (!native_pixels[(y*CW+x)*4+3]) continue;
            const double px=(double(x)+.5-left)/scale,py=(double(y)+.5-top)/scale;
            if (!(px>=bounds[0]-1 && py>=bounds[1]-1 &&
                px<=bounds[0]+bounds[2]+1 && py<=bounds[1]+bounds[3]+1)) {
                auto frame_without_micro=bubble.frame({W,H});
                frame_without_micro.micro_count=0;
                native.draw(reference,image,frame_without_micro,source_width,source_height);
                const auto without_micro=reference.pixels();
                const auto &motion=frame_without_micro.window.motion;
                throw std::runtime_error("native raster escaped bounds "+label+" pixel="+std::to_string(px)+","+
                    std::to_string(py)+" box="+std::to_string(bounds[0])+","+std::to_string(bounds[1])+","+
                    std::to_string(bounds[2])+","+std::to_string(bounds[3])+" without_micro="+
                    std::to_string(without_micro[(y*CW+x)*4+3])+" round="+std::to_string(motion.round)+
                    " carry="+std::to_string(motion.carry.x)+","+std::to_string(motion.carry.y));
            }
        }
        const auto uploads=instance.statistics().upload_bytes,calls=instance.wasm_statistics().host_calls;
        checked(instance.render_window(source,target,s::WindowDrawMode::Replay,tick,error),"replay "+label,error);
        require(instance.statistics().upload_bytes==uploads && instance.wasm_statistics().host_calls==calls,"replay changed state");
        compare(output,actual.pixels(),"replay");
        ++frames;first=false;
    }
    require(frames>10 && visible && (scenario!=4 || move_start),"insufficient lifecycle coverage");
    if(matte) {
        require(close_matte_frames>2,"insufficient Close matte samples");
        if(scenario==1) require(peak_matte==0,"from-rest Close added a blur matte");
        else require(peak_matte>0 && last_matte<peak_matte/2,"interrupted Close did not add and fade blur coverage");
    }
    if(scenario==1) require(curl && particles,"fresh Close did not exercise curl and particles");
    if(scenario==6) require(sheet_tail,"long Close did not exercise a late detached sheet");
    std::fprintf(stderr,"passed count=%d scenario=%d scale=%.2f frames=%u\n",count,scenario,scale,frames);
}
void malformed(s::Package package) {
    auto values=s::parameter_values(package);require(bool(values),"default values");
    s::Program program;std::string error;
    checked(program.initialize_window(std::move(package),*values,error,eglGetProcAddress),"malformed fixture program",error);
    for(unsigned bad=0;bad<3;++bad) {
        s::Instance instance;require(instance.initialize(program,W,H,error),"malformed fixture instance");
        HyprimateWindowObservationV1 input{};input.tick=1;input.event=HYPRIMATE_OPEN;
        input.previous_event=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;input.phase=HYPRIMATE_WINDOW_OBSERVE;
        input.flags=HYPRIMATE_WINDOW_EVENT_ENTRY|HYPRIMATE_WINDOW_OPEN_ENABLED|HYPRIMATE_WINDOW_WORKSPACE_VISIBLE;
        input.scale=1;input.requested_duration_s=1;
        put(input.body,{200,160,W,H});put(input.capture,{200,160,W,H});
        put(input.goal_body,{200,160,W,H});put(input.rest_capture,{200,160,W,H});
        put(input.screen,{0,0,1280,960});put(input.work_area,{0,0,1280,960});
        if(bad==0)input.delta_s=std::numeric_limits<double>::quiet_NaN();
        if(bad==1)input.flags|=1u<<31;
        if(bad==2)input.scale=std::numeric_limits<double>::infinity();
        HyprimateWindowStepResultV1 result{};
        require(!instance.observe_window(input,*values,result,error),"malformed observation accepted");
    }
}
}
int main(int argc,char **argv) try {
    const bool es30=argc==3 && std::string_view(argv[2])=="--require-es30";
    const bool nvidia=argc==3 && std::string_view(argv[2])=="--require-nvidia";
    if(argc!=2 && !es30 && !nvidia)return 2;
    gl_harness::CContext context(CW,CH);require(context.valid(),"EGL unavailable");
    GLint major=0,minor=0;glGetIntegerv(GL_MAJOR_VERSION,&major);glGetIntegerv(GL_MINOR_VERSION,&minor);
    std::printf("GL_VERSION=%s GL_RENDERER=%s\n",glGetString(GL_VERSION),glGetString(GL_RENDERER));
    require(!es30 || (major==3 && minor==0),"actual GLES 3.0 required");
    if(nvidia) {
        const auto *renderer=reinterpret_cast<const char *>(glGetString(GL_RENDERER));
        require(renderer && std::string_view(renderer).find("NVIDIA")!=std::string_view::npos &&
            (major>3 || (major==3 && minor>=2)),"actual NVIDIA GLES 3.2 required");
    }
    auto package=s::load_package(argv[1]);require(bool(package),package ? "":package.error());
    Native native;malformed(*package);
    GLuint base_image=0;
    for(float scale:{1.f,1.25f,.75f}) {
        const unsigned width=static_cast<unsigned>(W*scale),height=static_cast<unsigned>(H*scale);
        std::vector<unsigned char> data(width*height*4);
        for(unsigned y=0;y<height;++y)for(unsigned x=0;x<width;++x) {
            const auto i=(y*width+x)*4;data[i]=x%256;data[i+1]=y%256;data[i+2]=(x+y)%256;data[i+3]=255;
        }
        GLuint image=texture(width,height,data.data());
        if(scale==1) {
            base_image=image;
            const GLuint shape_texture=texture(width,height,data.data());
            for(int count:{0,140,160})for(int scenario=0;scenario<5;++scenario)
                replay(*package,native,image,count,scenario,scale,
                    count==0 && scenario>0 ? shape_texture : 0);
            glDeleteTextures(1,&shape_texture);
            replay(*package,native,image,140,6,scale);
        } else replay(*package,native,image,140,3,scale);
        if(scale!=1) glDeleteTextures(1,&image);
    }
    // Exercise bounded catch-up last so all independent raster cases report before a fuel trap.
    for(int count:{0,140,160}) replay(*package,native,base_image,count,5);
    glDeleteTextures(1,&base_image);
    std::puts("Bubble lifecycle native/package replay passed");return 0;
} catch(const std::exception &e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
