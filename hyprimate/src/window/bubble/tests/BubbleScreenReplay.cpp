#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "hyprimate_continuation_v1.h"
#include "wasm/WasmRuntime.hpp"
#include "window/bubble/BubbleScreen.hpp"
#include "../../../../examples/shaders/wasm-bubble/screen_draw.hpp"

using namespace hyprimate;
using namespace hyprimate::bubble_screen;
namespace w=hyprimate::wasm;
namespace {
void require(bool ok,const char *message) {if(!ok)throw std::runtime_error(message);}
struct Host {
    HyprimateContinuationScreenV1 frame{};
    HyprimateContinuationOutputV1 output{.logical={0,0,800,600},.scale=1,.regular_scope=1,.stream_seed=17};
    std::array<Record, MAX_RECORDS> records{};
    std::array<HyprimateContinuationRecordInfoV1, MAX_RECORDS> metadata{};
    std::array<HyprimateContinuationNoticeV1, MAX_RECORDS> notices{};
    std::size_t count=0, notice_count=0;
    View view{};
    bool uploaded=false, result=false, complete=false;
    static std::int32_t call(void *opaque,w::Operation op,std::uint32_t slot,std::uint32_t,
                             std::span<std::byte> bytes) {
        auto &self=*static_cast<Host*>(opaque);
        if(op==w::Operation::ContinuationScreen && bytes.size()==sizeof(self.frame))
            std::memcpy(bytes.data(),&self.frame,bytes.size());
        else if(op==w::Operation::ContinuationOutput && bytes.size()==sizeof(self.output))
            std::memcpy(bytes.data(),&self.output,bytes.size());
        else if(op==w::Operation::ContinuationRecordCount) return static_cast<int>(self.count);
        else if(op==w::Operation::ContinuationNoticeCount) return static_cast<int>(self.notice_count);
        else if(op==w::Operation::ContinuationReadRecords && slot==0 && bytes.size()==self.count*sizeof(Record))
            std::memcpy(bytes.data(),self.records.data(),bytes.size());
        else if(op==w::Operation::ContinuationRecordInfo && slot==0 &&
                bytes.size()==self.count*sizeof(self.metadata[0]))
            std::memcpy(bytes.data(),self.metadata.data(),bytes.size());
        else if(op==w::Operation::ContinuationReadNotices && slot==0 &&
                bytes.size()==self.notice_count*sizeof(self.notices[0]))
            std::memcpy(bytes.data(),self.notices.data(),bytes.size());
        else if(op==w::Operation::Upload && slot==0 && bytes.size()==sizeof(self.view) && !self.uploaded) {
            std::memcpy(&self.view,bytes.data(),bytes.size());self.uploaded=true;
        } else if(op==w::Operation::ContinuationFrameResult && bytes.size()==sizeof(HyprimateContinuationFrameResultV1)) {
            HyprimateContinuationFrameResultV1 frame{};
            std::memcpy(&frame,bytes.data(),bytes.size());
            if(frame.version!=1 || frame.draw_count || frame.status>HYPRIMATE_CONTINUATION_COMPLETE) return -1;
            self.complete=frame.status==HYPRIMATE_CONTINUATION_COMPLETE; self.result=true;
        } else return -1;
        return 0;
    }
    void set(const Record &r, float progress) {
        count=r.kind?1:0;
        records[0]=r;
        metadata[0]={.producer_token=7,.progress=progress,.scope_tag=1};
        notices[0]={.producer_token=7,.revision=frame.tick,.event_seed=9,.scope_tag=1,
            .kind=HYPRIMATE_CONTINUATION_PROGRESS,.progress=progress};
        notice_count=1;
    }
};
struct DrawableHost : Host {
    std::vector<bubble_draw::Vertex> vertices;
    std::array<HyprimateContinuationDrawV1,8> draws{};
    HyprimateContinuationFrameResultV1 screen_result{};
    static std::int32_t call(void *opaque,w::Operation op,std::uint32_t slot,std::uint32_t extra,
                             std::span<std::byte> bytes) {
        auto &self=*static_cast<DrawableHost*>(opaque);
        if(op==w::Operation::Upload && slot==0) {
            if(bytes.size()%sizeof(bubble_draw::Vertex)) return -1;
            self.vertices.resize(bytes.size()/sizeof(bubble_draw::Vertex));
            if(!bytes.empty()) std::memcpy(self.vertices.data(),bytes.data(),bytes.size());
            return 0;
        }
        if(op==w::Operation::ContinuationFrameResult) {
            if(bytes.size()<sizeof(self.screen_result)) return -1;
            std::memcpy(&self.screen_result,bytes.data(),sizeof(self.screen_result));
            const auto count=self.screen_result.draw_count;
            if(count>self.draws.size() || bytes.size()!=sizeof(self.screen_result)+count*sizeof(self.draws[0])) return -1;
            std::memcpy(self.draws.data(),bytes.data()+sizeof(self.screen_result),count*sizeof(self.draws[0]));
            self.result=true; return 0;
        }
        return Host::call(static_cast<Host*>(&self),op,slot,extra,bytes);
    }
};
void compare(const View &a,const View &b) {
    static_assert(sizeof(View)%sizeof(float)==0);
    std::array<float,sizeof(View)/sizeof(float)> left{},right{};
    std::memcpy(left.data(),&a,sizeof(a));std::memcpy(right.data(),&b,sizeof(b));
    for(std::size_t i=0;i<left.size();++i)
        if(!std::isfinite(left[i]) || !std::isfinite(right[i]) || std::abs(left[i]-right[i])>0.01f)
            throw std::runtime_error("wake guest/native lane mismatch at "+std::to_string(i));
}
void native_wake(const BubbleWake &wake,const View &actual) {
    BubbleWakeView expected{};wake.view(expected);
    require(actual.counts[0]==float(expected.node_count) && actual.counts[1]==float(expected.segment_count) &&
        actual.counts[2]==float(expected.bubble_count),"native wake counts differ");
    for(std::size_t i=0;i<expected.node_count;++i) {
        const auto &n=expected.nodes[i];
        require(std::abs(actual.nodes[i*2][0]-n.position.x)<.01 && std::abs(actual.nodes[i*2][1]-n.position.y)<.01 &&
            std::abs(actual.nodes[i*2+1][1]-n.arc)<.01,"native wake node differs");
    }
    for(std::size_t i=0;i<expected.segment_count;++i) {
        const auto &s=expected.segments[i];
        require(actual.segments[i][0]==float(s.first) && actual.segments[i][1]==float(s.count) &&
            std::abs(actual.segments[i][2]-s.from)<.01 && std::abs(actual.segments[i][3]-s.to)<.01,
            "native wake segment differs");
    }
}
}
int main(int argc,char **argv) try {
    if(argc!=2 && argc!=3)return 2;
    std::ifstream file(argv[1],std::ios::binary);require(bool(file),"open screen oracle wasm");
    const std::vector<char> raw{std::istreambuf_iterator<char>(file),{}};
    const auto bytes=std::as_bytes(std::span(raw));
    w::Module module;const std::array<std::string_view,2> exports{"begin","step"};
    auto prepared=module.prepare(bytes,exports,w::ImportProfile::WindowLifecycleV1,true);
    require(bool(prepared),prepared ? "":prepared.error().c_str());
    w::Instance instance;auto initialized=instance.initialize_continuation(module);
    require(bool(initialized),initialized ? "":initialized.error().c_str());
    constexpr std::uint16_t stride=sizeof(Record);
    const w::ContinuationInvocation invocation{w::ContinuationPhase::ConsumerUpdate,std::span(&stride,1),1};
    if(argc==3) {
        std::ifstream drawable_file(argv[2],std::ios::binary);
        require(bool(drawable_file),"open drawable Bubble wasm");
        const std::vector<char> drawable_raw{std::istreambuf_iterator<char>(drawable_file),{}};
        const std::array<std::string_view,2> drawable_exports{"screen_begin","screen_step"};
        w::Module drawable_module;
        auto ready=drawable_module.prepare(std::as_bytes(std::span(drawable_raw)),drawable_exports,
            w::ImportProfile::WindowLifecycleV1,true);
        require(bool(ready),ready ? "" : ready.error().c_str());
        w::Instance drawable; require(bool(drawable.initialize_continuation(drawable_module)),"drawable initialize");
        DrawableHost h; h.frame.tick=1; h.frame.width=800; h.frame.height=600;
        require(bool(drawable.begin_tick()) && bool(drawable.run_window(0,DrawableHost::call,&h)),"drawable begin");
        Record r{}; r.kind=unsigned(Kind::Impact); r.radius=3; r.origin={100,100};
        h.set(r,.1f); h.count=2; h.records[1]=r; h.records[1].origin={300,200};
        h.metadata[1]=h.metadata[0]; h.metadata[1].producer_token=8;
        h.notices[1]=h.notices[0]; h.notices[1].producer_token=8;
        h.notices[1].kind=HYPRIMATE_CONTINUATION_OWNER_DETACHED; h.notice_count=2;
        const w::ContinuationInvocation drawable_invocation{
            w::ContinuationPhase::ConsumerUpdate,std::span(&stride,1),8};
        require(bool(drawable.begin_tick()) &&
            bool(drawable.run_continuation(1,DrawableHost::call,&h,drawable_invocation)),"drawable update");
        require(h.result && h.screen_result.draw_count==2 && h.vertices.size()==6 &&
            h.draws[0].producer_token==7 && h.draws[0].placement==HYPRIMATE_CONTINUATION_UNDER_OWNER &&
            h.draws[0].first==0 && h.draws[0].count==3 &&
            h.draws[1].producer_token==0 && h.draws[1].placement==HYPRIMATE_CONTINUATION_POST_WINDOWS &&
            h.draws[1].first==3 && h.draws[1].count==3 &&
            h.vertices[0].data0[0]==100 && h.vertices[3].data0[0]==300,
            "drawable producer ranges, positions, or placement differ");
    }
    Host host;
    require(bool(instance.begin_tick()),"begin tick");require(bool(instance.run_window(0,Host::call,&host)),"begin guest");
    Store model(17 ^ 7);BubbleWake wake((17 ^ 7)*0x9E3779B97F4A7C15ULL);
    bool segments=false,bubbles=false,beads=false;
    for(unsigned tick=1;tick<=100;++tick) {
        Record r{};r.kind=0;r.origin={200,150};r.duration=2;
        if(tick<=5) {r.kind=unsigned(Kind::Trail);r.strand=1;r.position={float(tick*8),float(tick%2)};
            r.velocity={10,2};r.width=4;r.thickness=600;r.flags=tick==5?unsigned(Last):(tick==3?unsigned(Provisional):0U);}
        if(tick==7) {r.kind=unsigned(Kind::Release);r.position={35,4};r.anchor={30,4};r.velocity={6,1};
            r.radius=5;r.thickness=500;r.seed=.25f;r.attach=.6f;r.life=2;r.squash={.1f,0};}
        if(tick==9) {r.kind=unsigned(Kind::Impact);r.position={50,10};r.velocity={1,2};r.radius=3;r.delay=.1f;}
        host.frame.tick=tick;host.frame.delta_s=tick==1?0:1.f/60.f;
        const float progress=float(tick)/120.f;
        host.set(r,progress);host.uploaded=host.result=false;
        const Frame frame{.revision=tick,.delta=host.frame.delta_s,.producer_progress=double(progress)*2};
        const auto records=r.kind?std::span<const Record>(&r,1):std::span<const Record>{};
        require(model.advance(frame,records),"native record rejected");
        wake.advance(frame.delta);
        if(r.kind==unsigned(Kind::Trail)) {
            const BubbleTrailPoint p{.position={r.position[0],r.position[1]},.velocity={r.velocity[0],r.velocity[1]},
                .half_width=r.width,.thickness=r.thickness,.strand=r.strand,.provisional=bool(r.flags&Provisional),.last=bool(r.flags&Last)};
            require(wake.extend(p,{r.origin[0],r.origin[1]}),"native wake rejected trail");
        } else if(r.kind==unsigned(Kind::Release)) {
            BubbleRelease q{};q.micro.centre={r.position[0],r.position[1]};q.micro.anchor={r.anchor[0],r.anchor[1]};
            q.micro.radius=r.radius;q.micro.growth=1;q.micro.thickness=r.thickness;q.micro.seed=r.seed;q.micro.flow=r.flow;
            q.micro.attach=r.attach;q.micro.visibility=1;q.micro.squash={r.squash[0],r.squash[1]};
            q.velocity={r.velocity[0],r.velocity[1]};q.squash_rate={r.squash_rate[0],r.squash_rate[1]};q.life=r.life;
            require(wake.release(q,{r.origin[0],r.origin[1]}),"native wake rejected release");
        }
        require(bool(instance.begin_tick()),"guest begin tick");const auto result=instance.run_continuation(1,Host::call,&host,invocation);
        require(bool(result),result?"":result.error().c_str());require(host.uploaded && host.result,"guest did not publish");
        View expected{};model.view(expected);compare(host.view,expected);native_wake(wake,expected);
        segments|=expected.counts[1]>0;bubbles|=expected.counts[2]>0;beads|=expected.counts[3]>0;
    }
    require(segments&&bubbles&&beads,"wake, foam or landing coverage missing");
    View before{};model.view(before);
    Record invalid{};invalid.kind=unsigned(Kind::Trail);invalid.width=std::numeric_limits<float>::quiet_NaN();
    require(!model.advance({101,0,2,false,false},std::span<const Record>(&invalid,1)),"invalid record accepted");
    require(!model.advance({100,0,2,false,false},{}),"duplicate revision accepted");
    View after{};model.view(after);compare(before,after);
    // A malformed guest ingress faults without publishing a candidate view.
    w::Instance rejected;require(bool(rejected.initialize_continuation(module)),"rejection guest initialize");
    Host bad;bad.frame.tick=1;
    require(bool(rejected.begin_tick()) && bool(rejected.run_window(0,Host::call,&bad)),"rejection guest begin");
    invalid.thickness=500;bad.set(invalid,0);
    require(bool(rejected.begin_tick()),"rejection begin tick");
    require(!rejected.run_continuation(1,Host::call,&bad,invocation) && !bad.uploaded,"malformed guest record published");
    // Records and terminal notices can share a tick: first deposit, then
    // cancel only pending impacts or detach them from the producer clock.
    for (const auto kind : {HYPRIMATE_CONTINUATION_INTERRUPTED, HYPRIMATE_CONTINUATION_COMPLETED}) {
        w::Instance terminal;
        require(bool(terminal.initialize_continuation(module)), "terminal guest initialize");
        Host h; h.frame.tick=1;
        require(bool(terminal.begin_tick()) && bool(terminal.run_window(0,Host::call,&h)), "terminal guest begin");
        Record landed{}; landed.kind=unsigned(Kind::Impact); landed.radius=3; landed.duration=2;
        h.set(landed,.1f);
        h.count=2; h.records[1]=landed; h.records[1].delay=.2f; h.metadata[1]=h.metadata[0];
        h.notices[0].kind=kind;
        require(bool(terminal.begin_tick()) && bool(terminal.run_continuation(1,Host::call,&h,invocation)),
            "terminal notice rejected");
        require(h.view.counts[3]==1, "terminal notice lost landed bead");
        h.frame.tick=2;h.frame.delta_s=.25;h.count=h.notice_count=0;h.uploaded=h.result=false;
        require(bool(terminal.begin_tick()) && bool(terminal.run_continuation(1,Host::call,&h,invocation)),
            "post-terminal advance rejected");
        require(h.view.counts[3]==(kind==HYPRIMATE_CONTINUATION_COMPLETED ? 2.f : 1.f),
            "terminal notice mishandled pending bead");
        require(!h.complete, "settled while landed or pending beads remain");
        for (unsigned tick=3; tick<=30 && !h.complete; ++tick) {
            h.frame.tick=tick; h.frame.delta_s=.25; h.uploaded=h.result=false;
            require(bool(terminal.begin_tick()) && bool(terminal.run_continuation(1,Host::call,&h,invocation)),
                "post-terminal settlement failed");
        }
        require(h.complete, "settled screen did not retire");
    }
    {
        w::Instance detached;
        require(bool(detached.initialize_continuation(module)), "detached guest initialize");
        Host h; h.frame.tick=1;
        require(bool(detached.begin_tick()) && bool(detached.run_window(0,Host::call,&h)), "detached guest begin");
        Record r{}; r.kind=unsigned(Kind::Impact); r.radius=3; r.delay=.1f; r.duration=2;
        h.set(r,.1f); h.notices[1]=h.notices[0];
        h.notices[1].kind=HYPRIMATE_CONTINUATION_OWNER_DETACHED; h.notice_count=2;
        require(bool(detached.begin_tick()) && bool(detached.run_continuation(1,Host::call,&h,invocation)),
            "owner detachment rejected");
        require(!h.complete && h.view.counts[3]==0, "owner detachment discarded pending impact");
        h.frame.tick=2; h.frame.delta_s=.15; h.count=0; h.uploaded=h.result=false;
        h.notices[0].revision=2; h.notices[0].kind=HYPRIMATE_CONTINUATION_COMPLETED; h.notice_count=1;
        require(bool(detached.begin_tick()) && bool(detached.run_continuation(1,Host::call,&h,invocation)),
            "completion after detachment rejected");
        h.frame.tick=3; h.frame.delta_s=.15; h.notice_count=0; h.uploaded=h.result=false;
        require(bool(detached.begin_tick()) && bool(detached.run_continuation(1,Host::call,&h,invocation)),
            "detached pending impact advance rejected");
        require(h.view.counts[3]==1 && !h.complete, "detached pending impact failed to land");
    }
    {
        w::Instance mixed; require(bool(mixed.initialize_continuation(module)), "mixed guest initialize");
        Host h; h.frame.tick=1; h.output.special_scope=2; h.output.logical[0]=100; h.output.logical[1]=-50;
        require(bool(mixed.begin_tick()) && bool(mixed.run_window(0,Host::call,&h)), "mixed guest begin");
        Record r{}; r.kind=unsigned(Kind::Impact); r.radius=3; r.delay=.1f;
        r.origin={100,50}; r.position={4,5};
        h.set(r,.1f); h.count=2; h.records[1]=r; h.records[1].origin={300,200};
        h.metadata[1]=h.metadata[0]; h.metadata[1].producer_token=8; h.metadata[1].scope_tag=2;
        h.notices[0].kind=HYPRIMATE_CONTINUATION_INTERRUPTED;
        h.notices[1]=h.notices[0]; h.notices[1].producer_token=8; h.notices[1].scope_tag=2;
        h.notices[1].kind=HYPRIMATE_CONTINUATION_COMPLETED; h.notice_count=2;
        require(bool(mixed.begin_tick()) && bool(mixed.run_continuation(1,Host::call,&h,invocation)),
            "mixed producers rejected");
        require(h.view.counts[3]==0 && !h.complete,"pending contributions retired early");
        h.frame.tick=2; h.frame.delta_s=.15; h.count=h.notice_count=0; h.uploaded=h.result=false;
        require(bool(mixed.begin_tick()) && bool(mixed.run_continuation(1,Host::call,&h,invocation)),
            "mixed settlement rejected");
        require(h.view.counts[3]==1 && std::abs(h.view.beads[0][0][0]-204)<.01 &&
            std::abs(h.view.beads[0][0][1]-255)<.01,
            "independent cancellation or output-local positioning failed");
        h.output.logical[0]=150; h.output.logical[1]=-20;
        h.frame.tick=3; h.frame.delta_s=0; h.uploaded=h.result=false;
        require(bool(mixed.begin_tick()) && bool(mixed.run_continuation(1,Host::call,&h,invocation)),
            "output layout change rejected");
        require(h.view.counts[3]==1 && std::abs(h.view.beads[0][0][0]-154)<.01 &&
            std::abs(h.view.beads[0][0][1]-225)<.01,
            "output layout change moved a deposited bead");
    }
    {
        w::Instance bounded; require(bool(bounded.initialize_continuation(module)), "bounded guest initialize");
        Host h; h.frame.tick=1;
        require(bool(bounded.begin_tick()) && bool(bounded.run_window(0,Host::call,&h)), "bounded guest begin");
        Record r{}; r.kind=unsigned(Kind::Impact); r.radius=3; r.delay=.1f;
        h.set(r,.1f); h.count=9; h.notice_count=0;
        for (unsigned i=0; i<9; ++i) {
            h.records[i]=r; h.metadata[i]=h.metadata[0]; h.metadata[i].producer_token=i+1;
        }
        require(bool(bounded.begin_tick()) &&
            !bounded.run_continuation(1,Host::call,&h,invocation) && !h.uploaded,
            "producer capacity overflow published");
    }
    {
        w::Instance scoped; require(bool(scoped.initialize_continuation(module)), "scope guest initialize");
        Host h; h.frame.tick=1; h.output.special_scope=2;
        require(bool(scoped.begin_tick()) && bool(scoped.run_window(0,Host::call,&h)), "scope guest begin");
        Record r{}; r.kind=unsigned(Kind::Impact); r.radius=3;
        h.set(r,.1f); h.metadata[0].scope_tag=3;
        require(bool(scoped.begin_tick()) &&
            !scoped.run_continuation(1,Host::call,&h,invocation) && !h.uploaded,
            "foreign scope published");
    }
    {
        View first{};
        first.wake_bounds={100,200,40,20}; first.counts={2,1,0,1};
        first.material[0]=.25f;
        first.nodes[0]={-10,0,1,0}; first.nodes[1]={2,0,600,5};
        first.nodes[2]={10,0,1,0}; first.nodes[3]={2,20,600,5};
        first.segments[0]={0,2,0,20};
        first.beads[0]={Lane{130,210,130,210},Lane{3,0,0,0}};
        HyprimateContinuationOutputV1 output{.logical={100,200,400,300},.scale=2};
        HyprimateContinuationScreenV1 screen{.width=800,.height=600};
        bubble_draw::buffer.used=0;
        require(bubble_draw::pack(first,output,screen),"first screen geometry rejected");
        require(bubble_draw::buffer.used==9 && bubble_draw::buffer.data[0].position[2]==0 &&
            bubble_draw::buffer.data[0].data1[1]==.25f &&
            bubble_draw::buffer.data[6].position[2]==2 &&
            bubble_draw::buffer.data[6].data0[0]==60 &&
            bubble_draw::buffer.data[6].data0[1]==20,
            "screen geometry lost film seed, scale, or glass position");
        first.material[0]=.75f; first.wake_bounds[0]+=50;
        const auto second=bubble_draw::buffer.used;
        require(bubble_draw::pack(first,output,screen),"second screen geometry rejected");
        require(second==9 && bubble_draw::buffer.used==18 &&
            bubble_draw::buffer.data[second].data1[1]==.75f &&
            bubble_draw::buffer.data[second].position[0]-bubble_draw::buffer.data[0].position[0]==100,
            "producer geometry ranges or material seeds overlapped");
    }
    Record impact{};impact.kind=unsigned(Kind::Impact);impact.radius=3;
    Store cancellation(3);std::array<Record,2> pair{impact,impact};pair[1].delay=.2f;
    require(cancellation.done(),"empty screen initially active");
    require(cancellation.advance({1,0,0,false,false},pair),"deposit batch rejected");
    require(!cancellation.done(),"landed and pending impacts did not retain screen");
    require(cancellation.advance({2,.01,.01,false,true},{}),"cancel rejected");
    cancellation.view(after);require(after.counts[3]==1,"cancellation changed a landed bead or retained a pending bead");
    Store ended(4);impact.delay=.1f;
    require(ended.advance({1,0,0,false,false},std::span<const Record>(&impact,1)),"pending deposit rejected");
    require(!ended.done(),"pending impact did not retain screen");
    require(ended.advance({2,.02,.04,true,false},{}),"normal end rejected");
    require(ended.advance({3,.08,.04,false,false},{}),"post-end advance rejected");
    ended.view(after);require(after.counts[3]==1,"normal end lost a pending bead");
    require(!ended.done(),"landed impact did not retain screen");
    Store full(5);impact.delay=10;
    std::array<Record,8> batch{};batch.fill(impact);
    for(unsigned i=1;i<=8;++i)require(full.advance({i,0,0,false,false},batch),"bead capacity prematurely rejected");
    full.view(before);
    require(!full.advance({9,0,0,false,false},std::span<const Record>(&impact,1)),"bead overflow accepted");
    full.view(after);compare(before,after);
    std::puts("Bubble wake native/WASI typed replay passed");return 0;
} catch(const std::exception &e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
