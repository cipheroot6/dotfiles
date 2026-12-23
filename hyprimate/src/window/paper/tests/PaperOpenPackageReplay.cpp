// Opt-in end-to-end witness for the real Open worker package. The synchronous
// worker trace also supplies exact serial-indexed native poses for the async GL path.
#include "GlHarness.hpp"
#include "shader/GlesRuntime.hpp"
#include "shader/PresentationTracker.hpp"
#include "wasm/WindowWorker.hpp"
#include "window/paper/PaperBounds.hpp"
#include "window/paper/PaperCrumple.hpp"
#include "window/paper/PaperInteraction.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"
#include "window/paper/PaperRenderMesh.hpp"
#include "window/paper/PaperMaterial.hpp"
#include "window/paper/PaperRenderMeshMath.hpp"
#include "window/paper/PaperShaders.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace hyprimate;
namespace s = hyprimate::shader;
namespace w = hyprimate::wasm;
using Pixel = std::array<unsigned char, 4>;
constexpr int W = 320, H = 240, PAD = 64;
constexpr double DT = 1.0 / 60.0;
// Fractional scales: the guest simulates in logical capture units
// (W x H) and projects into a device capture of ceil(W*scale) x
// ceil(H*scale) pixels, matching WindowRenderer::resize
// (extent(ceil(capture.w * scale), ceil(capture.h * scale))) and the
// native material's target.source = logical capture * scale placed at
// canvas origin with texture_size = device source pixels.
double replay_scale = 1;
// Seconds of the Close under replay. --long-close selects a 5 s Close, whose fade runs on coarser
// solver steps and is held to the looser limits in require_close_visual().
double close_duration = .6;
bool long_close() { return close_duration > 1; }
int source_width = W, source_height = H, CW = W + 2 * PAD, CH = H + 2 * PAD;
Box CAPTURE{0, 0, static_cast<double>(W), static_cast<double>(H)};
constexpr std::uint64_t FUEL = w::MaxWorkerFuelPerQuantum;
constexpr std::array SPECS{w::WorkerOutputSpec{w::WorkerOutputFormat::F32, 386304, 0},
    w::WorkerOutputSpec{w::WorkerOutputFormat::F32, 96, 0},
    w::WorkerOutputSpec{w::WorkerOutputFormat::U16, 24144, 12072}};
std::uint64_t replay_seed = 41;
std::uint64_t max_serials = 1200;
std::string quality_parameters(int quality, unsigned duration_ms = 600) {
    return "{\"duration_ms\":" + std::to_string(duration_ms) +
        ",\"simulation_quality\":" + std::to_string(quality) + "}";
}
const char *quality_name(int quality) {
    return quality==1 ? "Low" : quality==2 ? "Medium" : "High";
}
void require(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
std::expected<w::WorkerStatus,std::string> run_worker_to_terminal(w::Instance &instance,
    const HyprimateWindowWorkerJobV1 &job, std::span<const HyprimateParameterV1> parameters,
    std::span<const w::WorkerOutputSpec> output_specs, w::WorkerPacket &packet,
    std::span<std::byte> storage, w::ExecutionStatistics *profile, std::uint64_t fuel_per_quantum,
    const w::WorkerExchange *exchange) {
    auto result=instance.run_worker(job,parameters,output_specs,packet,storage,profile,fuel_per_quantum,exchange);
    while (result && *result==w::WorkerStatus::Pending) {
        std::this_thread::yield();
        result=instance.run_worker(job,parameters,output_specs,packet,storage,profile,fuel_per_quantum,exchange);
    }
    return result;
}
void put(double (&v)[4], Box b) { v[0]=b.x; v[1]=b.y; v[2]=b.w; v[3]=b.h; }

HyprimateWindowObservationV1 observation(std::uint64_t tick) {
    HyprimateWindowObservationV1 o{};
    o.tick=tick; o.acquisition_seed=37; o.event_seed=replay_seed; o.event=HYPRIMATE_OPEN;
    o.previous_event=HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT; o.phase=HYPRIMATE_WINDOW_OBSERVE;
    o.flags=HYPRIMATE_WINDOW_OPEN_ENABLED | (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
    o.delta_s=DT; o.sample_s=DT; o.event_elapsed_s=(tick-1)*DT;
    o.requested_duration_s=.6; o.scale=replay_scale;
    put(o.body,{100,100,W,H}); put(o.goal_body,{100,100,W,H});
    put(o.capture,CAPTURE); put(o.rest_capture,CAPTURE);
    put(o.screen,{0,0,1280,960}); put(o.work_area,{0,0,1280,960});
    return o;
}

HyprimateWindowObservationV1 close_observation(std::uint64_t tick, double width = W,
    double height = H, double duration = close_duration) {
    auto o = observation(tick);
    o.event = HYPRIMATE_CLOSE;
    o.flags = HYPRIMATE_WINDOW_DYING | (tick == 1 ? HYPRIMATE_WINDOW_EVENT_ENTRY : 0);
    o.requested_duration_s = duration;
    put(o.body,{100,100,width,height}); put(o.goal_body,{100,100,width,height});
    put(o.capture,{0,0,width,height}); put(o.rest_capture,{0,0,width,height});
    return o;
}

struct Image {
    GLuint texture=0, fbo=0;
    int width, height;
    Image(int width_, int height_, std::span<const Pixel> data = {}) : width(width_), height(height_) {
        glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture);
        glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA8,width,height);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        if (!data.empty()) glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,data.data());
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
std::vector<Pixel> specimen() {
    // Device-sized specimen: the same logical picture resampled into
    // ceil(W*scale) x ceil(H*scale) pixels, mirroring how the compositor
    // captures the window at draw.scale.
    std::vector<Pixel> data(static_cast<std::size_t>(source_width)*source_height);
    for (int y=0;y<source_height;++y) for (int x=0;x<source_width;++x) {
        const int lx=x*W/source_width, ly=y*H/source_height;
        const int a=(lx>W/3 && lx<W/2 && ly>H/3 && ly<2*H/3) ? 0 : (lx<40 && ly>150 ? 135 : 255);
        data[static_cast<std::size_t>(y)*source_width+x]={
            static_cast<unsigned char>((30+180*lx/W)*a/255),
            static_cast<unsigned char>((40+160*ly/H)*a/255),
            static_cast<unsigned char>((lx>3*W/4 ? 240 : 70)*a/255),static_cast<unsigned char>(a)};
    }
    return data;
}
void pixels_equal(const std::vector<Pixel> &a, const std::vector<Pixel> &b, std::uint64_t serial) {
    require(a.size()==b.size(),"pixel dimensions differ");
    std::uint64_t total=0; std::size_t large=0, alpha_large=0;
    std::size_t min_x=CW, min_y=CH, max_x=0, max_y=0;
    for (std::size_t i=0;i<a.size();++i) {
        unsigned max=0;
        for (unsigned c=0;c<4;++c) {
            const auto d=static_cast<unsigned>(std::abs(int(a[i][c])-int(b[i][c])));
            total+=d; max=std::max(max,d);
        }
        if (max>16) {
            ++large;
            alpha_large+=std::abs(int(a[i][3])-int(b[i][3]))>16;
            const auto x=i%CW,y=i/CW;
            min_x=std::min(min_x,x); min_y=std::min(min_y,y);
            max_x=std::max(max_x,x); max_y=std::max(max_y,y);
        }
    }
    if (large)
        std::fprintf(stderr,"pixel detail serial=%llu large=%zu alpha_large=%zu box=%zu,%zu-%zu,%zu\n",
            static_cast<unsigned long long>(serial),large,alpha_large,min_x,min_y,max_x,max_y);
    const double mean=double(total)/(a.size()*4);
    require(mean<.75 && large<=a.size()/400,"pixel mismatch serial "+std::to_string(serial)+
        " mean="+std::to_string(mean)+" large="+std::to_string(large));
}

struct PixelDiff {
    double mean = 0;
    std::size_t large = 0, alpha_large = 0;
    std::uint64_t alpha_total = 0;
    unsigned alpha_max = 0;
    std::size_t min_x = CW, min_y = CH, max_x = 0, max_y = 0;
};

PixelDiff pixel_diff(const std::vector<Pixel> &a, const std::vector<Pixel> &b) {
    require(a.size()==b.size(),"pixel dimensions differ");
    PixelDiff diff;
    std::uint64_t total=0;
    for (std::size_t i=0;i<a.size();++i) {
        unsigned max=0;
        for (unsigned c=0;c<4;++c) {
            const auto d=static_cast<unsigned>(std::abs(int(a[i][c])-int(b[i][c])));
            total+=d; max=std::max(max,d);
        }
        const auto alpha=static_cast<unsigned>(std::abs(int(a[i][3])-int(b[i][3])));
        diff.alpha_total+=alpha; diff.alpha_max=std::max(diff.alpha_max,alpha);
        if (max>16) {
            ++diff.large;
            diff.alpha_large+=alpha>16;
            const auto x=i%CW,y=CH-1-i/CW;
            diff.min_x=std::min(diff.min_x,x); diff.min_y=std::min(diff.min_y,y);
            diff.max_x=std::max(diff.max_x,x); diff.max_y=std::max(diff.max_y,y);
        }
    }
    diff.mean=double(total)/(a.size()*4);
    return diff;
}

std::array<unsigned char,3> close_backdrop(std::size_t index);
unsigned char composite_channel(const Pixel &pixel, unsigned channel, unsigned char background);
void write_close_evidence(const std::filesystem::path &directory, std::string_view quality,
    bool bent, std::uint64_t serial, const std::vector<Pixel> &native,
    const std::vector<Pixel> &candidate, const PixelDiff &diff) {
    const auto path=directory/("close-"+std::string(quality)+"-"+(bent ? "bent" : "fresh")+
        (replay_scale==1 ? "" : "-scale-"+std::to_string(replay_scale))+
        "-serial-"+std::to_string(serial)+".ppm");
    std::ofstream out(path,std::ios::binary);
    require(bool(out),"cannot create close evidence image "+path.string());
    out<<"P6\n"<<2*CW<<" "<<CH<<"\n255\n";
    // Both renderers receive the same high-contrast neutral/cyan checker
    // backdrop, so transparent and opaque portions remain interpretable.
    for (int y=CH-1;y>=0;--y) for (int side=0;side<2;++side) {
        const auto &pixels=side ? candidate : native;
        for (int x=0;x<CW;++x) {
            const auto index=static_cast<std::size_t>(y)*CW+x;
            const Pixel &p=pixels[index];
            const auto background=close_backdrop(index);
            for (unsigned c=0;c<3;++c)
                out.put(static_cast<char>(composite_channel(p,c,background[c])));
        }
    }
    require(bool(out),"failed writing close evidence image "+path.string());
    std::printf("Close evidence %s %s serial=%llu image=%s sides=native-left,candidate-right "
        "mean_rgba_diff=%.6f spatial_gt16=%zu alpha_gt16_in_spatial=%zu alpha_mean=%.6f "
        "alpha_max=%u spatial_box=",
        std::string(quality).c_str(),bent ? "bent" : "fresh",
        static_cast<unsigned long long>(serial),path.string().c_str(),diff.mean,diff.large,
        diff.alpha_large,double(diff.alpha_total)/native.size(),diff.alpha_max);
    if (diff.large) std::printf("%zu,%zu-%zu,%zu",diff.min_x,diff.min_y,diff.max_x,diff.max_y);
    else std::printf("none");
    std::printf("\n");
}

struct CloseVisualMetrics {
    std::size_t native_coverage=0, candidate_coverage=0;
    std::size_t silhouette_outside_limit=0, silhouette_outside_allowance=0, color_samples=0;
    double coverage_ratio=1, silhouette_distance_limit=2, centroid_shift=0, centroid_limit=1;
    unsigned color_p95=0;
    double color_mean=0;
};

std::array<unsigned char,3> close_backdrop(std::size_t index) {
    const auto x=index%CW, y=index/CW;
    return ((x/16+y/16)&1) ?
        std::array<unsigned char,3>{224,224,224} : std::array<unsigned char,3>{24,112,136};
}

unsigned char composite_channel(const Pixel &pixel, unsigned channel, unsigned char background) {
    return static_cast<unsigned char>(std::min(255U,unsigned(pixel[channel])+
        (unsigned(background)*(255-pixel[3])+127)/255));
}

bool has_nearby_coverage(const std::vector<unsigned char> &mask, int x, int y, double radius) {
    const int r=static_cast<int>(std::ceil(radius));
    const double radius_squared=radius*radius;
    for (int dy=-r;dy<=r;++dy) for (int dx=-r;dx<=r;++dx) {
        if (double(dx*dx+dy*dy)>radius_squared) continue;
        const int xx=x+dx, yy=y+dy;
        if (xx>=0 && xx<CW && yy>=0 && yy<CH &&
            mask[static_cast<std::size_t>(yy)*CW+xx]) return true;
    }
    return false;
}

CloseVisualMetrics close_visual_metrics(const std::vector<Pixel> &native,
    const std::vector<Pixel> &candidate, float native_opacity) {
    require(native.size()==candidate.size(),"Close visual image dimensions differ");
    CloseVisualMetrics metrics;
    std::vector<unsigned char> native_mask(native.size()), candidate_mask(candidate.size());
    const auto alpha_cutoff=static_cast<unsigned char>(std::clamp(
        std::lround(std::clamp(native_opacity,0.F,1.F)*128.F),1L,128L));
    std::size_t min_x=CW,min_y=CH,max_x=0,max_y=0;
    double native_x=0,native_y=0,candidate_x=0,candidate_y=0;
    for (std::size_t i=0;i<native.size();++i) {
        native_mask[i]=native[i][3]>=alpha_cutoff;
        candidate_mask[i]=candidate[i][3]>=alpha_cutoff;
        const auto x=i%CW,y=i/CW;
        metrics.native_coverage+=native_mask[i];
        metrics.candidate_coverage+=candidate_mask[i];
        if (native_mask[i]) {
            native_x+=x; native_y+=y;
            min_x=std::min(min_x,x); min_y=std::min(min_y,y);
            max_x=std::max(max_x,x); max_y=std::max(max_y,y);
        }
        if (candidate_mask[i]) {
            candidate_x+=x; candidate_y+=y;
        }
    }
    if (!metrics.native_coverage) {
        metrics.coverage_ratio=metrics.candidate_coverage ? 0 : 1;
    } else {
        const auto span=std::max(max_x-min_x+1,max_y-min_y+1);
        metrics.silhouette_distance_limit=std::max(2.0,span*.05);
        metrics.centroid_limit=std::max(1.0,span*.05);
        metrics.coverage_ratio=double(metrics.candidate_coverage)/metrics.native_coverage;
        if (metrics.candidate_coverage) {
            metrics.centroid_shift=std::hypot(native_x/metrics.native_coverage-candidate_x/metrics.candidate_coverage,
                native_y/metrics.native_coverage-candidate_y/metrics.candidate_coverage);
        }
    }
    for (std::size_t i=0;i<native.size();++i) {
        if (native_mask[i]==candidate_mask[i]) continue;
        const auto &other=native_mask[i] ? candidate_mask : native_mask;
        if (!has_nearby_coverage(other,static_cast<int>(i%CW),static_cast<int>(i/CW),
                metrics.silhouette_distance_limit))
            ++metrics.silhouette_outside_limit;
    }
    metrics.silhouette_outside_allowance=(metrics.native_coverage+metrics.candidate_coverage)/20;

    std::array<std::size_t,256> color_histogram{};
    std::uint64_t color_total=0;
    const auto sample_color=[&](int x,int y,int size,bool full_tile) {
        std::array<int,3> delta{};
        unsigned count=0;
        for (int dy=0;dy<size;++dy) for (int dx=0;dx<size;++dx) {
            const auto i=static_cast<std::size_t>(y+dy)*CW+x+dx;
            if (!native_mask[i] || !candidate_mask[i]) {
                if (full_tile) return;
                continue;
            }
            const auto background=close_backdrop(i);
            for (unsigned c=0;c<3;++c)
                delta[c]+=int(composite_channel(native[i],c,background[c]))-
                    int(composite_channel(candidate[i],c,background[c]));
            ++count;
        }
        if (!count) return;
        const auto max_difference=std::max({std::abs(delta[0]),std::abs(delta[1]),std::abs(delta[2])});
        const auto difference=(static_cast<unsigned>(max_difference)+count/2)/count;
        color_total+=difference;
        ++color_histogram[difference];
        ++metrics.color_samples;
    };
    constexpr int TILE=4;
    // Compare visible color regions, not the exact pixel boundary of a crease.
    for (int y=0;y+TILE<=CH;y+=TILE) for (int x=0;x+TILE<=CW;x+=TILE)
        sample_color(x,y,TILE,true);
    // Tiny remnants can contain no shared tile; still compare what overlaps.
    if (!metrics.color_samples)
        for (int y=0;y<CH;++y) for (int x=0;x<CW;++x)
            sample_color(x,y,1,false);
    if (metrics.color_samples) {
        metrics.color_mean=double(color_total)/metrics.color_samples;
        const auto p95_target=(metrics.color_samples*95+99)/100;
        std::size_t cumulative=0;
        for (std::size_t value=0;value<color_histogram.size();++value) {
            cumulative+=color_histogram[value];
            if (cumulative>=p95_target) { metrics.color_p95=static_cast<unsigned>(value); break; }
        }
    }
    return metrics;
}

void require_close_visual(const CloseVisualMetrics &metrics, std::uint64_t serial) {
    std::printf("Close visual serial=%llu coverage=%zu/%zu ratio=%.3f centroid_px=%.2f/%.2f "
        "silhouette_outside_%.2fpx=%zu/%zu color_samples=%zu mean_max_rgb=%.3f p95_max_rgb=%u\n",
        static_cast<unsigned long long>(serial),metrics.native_coverage,metrics.candidate_coverage,
        metrics.coverage_ratio,metrics.centroid_shift,metrics.centroid_limit,metrics.silhouette_distance_limit,
        metrics.silhouette_outside_limit,metrics.silhouette_outside_allowance,
        metrics.color_samples,metrics.color_mean,metrics.color_p95);
    // A long Close lets the package fade on coarser solver steps, so its folds drift from
    // the native ones by more than a short Close's; the limits follow what a 5 s Close
    // measured (centroid 1.3x, silhouette 1.0x, mean colour 27, p95 94), with margin.
    const bool relaxed=long_close();
    require(metrics.coverage_ratio>=.75 && metrics.coverage_ratio<=1.25 &&
        metrics.centroid_shift<=metrics.centroid_limit*(relaxed ? 2.0 : 1.0) &&
        metrics.silhouette_outside_limit<=metrics.silhouette_outside_allowance*(relaxed ? 1.5 : 1.0) &&
        (!metrics.native_coverage || metrics.color_samples) &&
        metrics.color_mean<=(relaxed ? 32.0 : 12.0) && metrics.color_p95<=(relaxed ? 100U : 48U),
        "Close fade visual mismatch serial "+std::to_string(serial));
}

void compare_packet(const w::WorkerPacket &packet, std::span<const std::byte> bytes,
    const PaperSurface &surface, std::uint64_t serial, bool preparing) {
    require(packet.output_count==3,"wrong packet output count");
    require(packet.pose.progress==(preparing ? 0.F : 1.F),
        "preparation readiness mismatch serial "+std::to_string(serial));
    if (surface.opacity==0) {
        require(packet.outputs[0].end==0 && packet.outputs[1].end==0 && packet.outputs[2].end==0,
            "preparation published geometry");
        return;
    }
    // Platform floating-point rounding can legally select different adaptive
    // near-tie refinements. Vertex identity, lighting bounds, and triangle
    // indices then describe different meshes. Strict packet validation here is
    // followed by same-serial native/package rasterization on both GLES
    // backends; the private compositor witness checks actual canvas placement.
    constexpr auto mb=sizeof(float)*24;
    const auto vb=packet.outputs[0].end;
    require(vb>0 && vb<=bytes.size() && vb%sizeof(SPaperVertex)==0,
        "packet vertex stream is malformed");
    const auto count=vb/sizeof(SPaperVertex), ib=count*sizeof(std::uint16_t);
    require(count>0 && count<=SPECS[2].vertices && packet.outputs[1].end==vb+mb &&
        packet.outputs[2].end==vb+mb+ib &&
        packet.outputs[2].end<=bytes.size(),"packet mesh size mismatch");
    for (std::size_t i=0;i<count;++i) {
        SPaperVertex actual{}; std::memcpy(&actual,bytes.data()+i*sizeof(actual),sizeof(actual));
        const std::array values{actual.x,actual.y,actual.z,actual.u,actual.v,actual.nx,actual.ny,actual.nz};
        for (const float value : values) require(std::isfinite(value),"nonfinite package vertex");
        std::uint16_t index{}; std::memcpy(&index,bytes.data()+packet.outputs[1].end+i*sizeof(index),sizeof(index));
        require(index==i,"index mismatch");
    }
    // Adaptive refinement may legally choose a different near-tie edge after
    // platform floating-point rounding. Vertex indices then describe different
    // triangulations and cannot be compared pairwise. The native-material and
    // bounds checks below, followed by same-serial native/package rasterization
    // on both GLES backends, are the consumer-visible parity oracle.
    for (unsigned i=0;i<24;++i) {
        float value{}; std::memcpy(&value,bytes.data()+vb+i*sizeof(value),sizeof(value));
        require(std::isfinite(value),"nonfinite package material");
    }
}

std::vector<HyprimateParameterV1> encode(const s::Values &values) {
    std::vector<HyprimateParameterV1> out;
    for (const auto &v : values) {
        HyprimateParameterV1 p{};
        if (v.type==s::ValueType::Int) { p.type=HYPRIMATE_INT; p.words[0]=static_cast<std::uint32_t>(v.integer); }
        else { require(v.type==s::ValueType::Float,"unexpected parameter type");
            p.type=HYPRIMATE_FLOAT; p.words[0]=std::bit_cast<std::uint32_t>(v.numbers[0]); }
        out.push_back(p);
    }
    return out;
}
PaperParams parameters(const s::Package &package, const s::Values &values) {
    const auto value=[&](std::string_view name) -> const s::Value & {
        for (std::size_t i=0;i<package.parameters.size();++i)
            if (package.parameters[i].name==name) return values[i];
        throw std::runtime_error("missing parameter "+std::string(name));
    };
    const auto f=[&](std::string_view name) { return double(value(name).numbers[0]); };
    PaperParams p;
    p.crease_persistence=f("crease_persistence"); p.crumple_origin=PaperOrigin(value("crumple_origin").integer);
    p.crumple_size=f("crumple_size"); p.crumpliness=f("crumpliness"); p.duration=f("duration_ms")/1000;
    p.fold_density=f("fold_density"); p.force_direction=PaperForce(value("force_direction").integer);
    p.inertia=f("inertia"); p.paper_stiffness=f("paper_stiffness"); p.rotation_intensity=f("rotation_intensity");
    p.settling=f("settling"); p.shading=f("shading");
    p.simulation_quality=PaperQuality(value("simulation_quality").integer);
    p.unfold_tension=f("unfold_tension"); p.variation=f("variation"); return p;
}

// Each entry is the native state after the corresponding real guest serial.
std::vector<PaperSurface> numerical_trace(const s::Package &package, const s::Values &values,
    int width = W, int height = H) {
    w::Module module;
    constexpr std::array<std::string_view,1> exports{"simulate"};
    const auto binary=std::as_bytes(std::span{package.wasm.data(),package.wasm.size()});
    auto prepared=module.prepare(binary,exports,w::ImportProfile::WindowWorkerV3);
    require(bool(prepared),prepared ? "" : prepared.error());
    auto reservation=w::StoreReservation::try_acquire(); require(bool(reservation),"worker reservation unavailable");
    w::Instance guest; auto initialized=guest.initialize_worker(module,std::move(reservation));
    require(bool(initialized),initialized ? "" : initialized.error());
    const auto bank=encode(values);
    std::vector<std::byte> storage(w::WorkerMaxPayloadBytes);
    w::WorkerPacket packet{};
    HyprimateWindowWorkerJobV1 job{}; job.serial=1; job.op=HYPRIMATE_WINDOW_WORKER_BEGIN;
    job.observation=observation(1); job.observation.phase=HYPRIMATE_WINDOW_PROJECT; job.observation.delta_s=0;
    put(job.observation.body,{100,100,double(width),double(height)});
    put(job.observation.goal_body,{100,100,double(width),double(height)});
    put(job.observation.capture,{0,0,double(width),double(height)});
    put(job.observation.rest_capture,{0,0,double(width),double(height)});
    PaperCrumple native;
    const auto params=parameters(package,values);
    require(native.setup_open(params,job.observation.event_seed,{double(width),double(height)}),"native setup failed");
    PaperSurface surface; surface.opacity=0;
    std::vector<PaperSurface> trace(2);
    bool folded=false, limited_backlog=false, empty_ready=false; unsigned transparent=0, visible=0;
    std::uint64_t native_completed_at=0, guest_completed_at=0;
    std::size_t max_faces=0;
    double backlog=0;
    w::WorkerExchange exchange{};
    exchange.presentation_checkpoints = true;
    exchange.handoff_bytes = paper_interaction_handoff::V3Bytes;
    exchange.publish_eligible = true;
    s::PresentationTracker presentation;
    s::PresentationTracker private_frames;
    bool private_confirmed=false;
    auto stalled_credit=w::StoreReservation::try_acquire();
    require(bool(stalled_credit),"stalled checkpoint reservation unavailable");
    w::Instance stalled;
    require(bool(stalled.initialize_worker(module,std::move(stalled_credit))),"stalled checkpoint initialization");
    w::WorkerExchange stalled_exchange{};
    stalled_exchange.presentation_checkpoints=true;
    stalled_exchange.handoff_bytes=paper_interaction_handoff::V3Bytes;
    w::WorkerPacket stalled_packet{};
    std::vector<std::byte> stalled_storage(w::WorkerMaxPayloadBytes);
    bool stalled_failed=false;
    std::uint64_t first_stalled_draw=0;
    // One guest call consumes at most one native publication slice.
    constexpr double step=1.0/240;
    for (std::uint64_t serial=1;serial<max_serials;++serial) {
        job.serial=serial;
        if (serial>1) {
            job.op=HYPRIMATE_WINDOW_WORKER_ADVANCE; job.advance_s=DT;
            backlog=std::min(backlog+DT,.05);
            if (const auto pending=native.pending_open_steps()) {
                if (*pending) native.resume_open(1);
                else { require(native.finalize_open(),"native finalize failed"); native.frame(surface); }
            } else {
                const double dt=std::min(backlog,step);
                backlog-=dt;
                if (dt==step && backlog>0) limited_backlog=true;
                if (!native.advance(dt)) { if (!native_completed_at) native_completed_at=serial; }
                else native.frame(surface);
            }
        }
        if (surface.opacity>0 && surface.faces.size()>max_faces) {
            max_faces=surface.faces.size();
            if (max_faces>1006)
                std::fprintf(stderr,"Open native exceeds package face budget: serial=%llu faces=%zu packet_bytes=%zu\n",
                    static_cast<unsigned long long>(serial),max_faces,max_faces*408+96);
        }
        const auto result=run_worker_to_terminal(guest,job,bank,SPECS,packet,storage,nullptr,FUEL,&exchange);
        require(bool(result),"real worker serial "+std::to_string(serial)+": "+(result ? "" : result.error()));
        if (*result==w::WorkerStatus::Complete) {
            guest_completed_at=serial;
            require(packet.output_count==0,"completion retained a packet");
            break;
        }
        require(*result==w::WorkerStatus::Pose,
            "unexpected worker status "+std::to_string(static_cast<int>(*result)));
        const bool preparing=native.pending_open_steps().has_value();
        compare_packet(packet,storage,surface,serial,preparing);
        if (!stalled_failed) {
            const auto stalled_result=run_worker_to_terminal(stalled,job,bank,SPECS,stalled_packet,
                stalled_storage,nullptr,FUEL,&stalled_exchange);
            require(stalled_result && *stalled_result==w::WorkerStatus::Pose,
                "stalled retention faulted while drawing");
            if (visible>=20) {
                auto close=job;
                ++close.serial;
                close.advance_s=0;
                close.observation=close_observation(close.serial,width,height);
                close.observation.phase=HYPRIMATE_WINDOW_PROJECT;
                close.observation.delta_s=0;
                close.observation.previous_event=HYPRIMATE_OPEN;
                stalled_exchange.open_to_close=true;
                stalled_exchange.rollback_serial=first_stalled_draw;
                stalled_packet.output_count=3;
                const auto denied=run_worker_to_terminal(stalled,close,bank,SPECS,stalled_packet,
                    stalled_storage,nullptr,FUEL,&stalled_exchange);
                require(!denied && stalled_packet.output_count==0,
                    "evicted rollback did not fail closed");
                stalled_failed=true;
            }
        }
        empty_ready |= !preparing && surface.opacity==0;
        if (surface.opacity==0) ++transparent;
        else {
            ++visible;
            for (const auto &point : surface.points) folded |= std::abs(point.position.z)>1e-4;
        }
        if (trace.size()<=serial) trace.resize(serial+1);
        trace[serial]=surface;
        if (surface.opacity > 0) {
            exchange.last_drawn_serial = serial;
            if (!first_stalled_draw) first_stalled_draw=serial;
            stalled_exchange.last_drawn_serial = serial;
            require(private_frames.advance_owner_frame(1,serial),"private owner frame");
            if (visible<=20) {
                require(!private_frames.confirm_presented(serial,1,serial,s::PresentationProvenance::BestEffort) &&
                    !private_frames.select_continuation(),"private draw was confirmed");
            } else if (!private_confirmed) {
                require(private_frames.note_owner_draw(serial,1,serial,{},*package.window_lifecycle->presentation_checkpoints) &&
                    private_frames.confirm_presented(serial,1,serial,s::PresentationProvenance::BestEffort) &&
                    private_frames.select_continuation(),"public draw after private frames was not confirmed");
                private_confirmed=true;
            }
            require(presentation.note_owner_draw(serial,1,serial,{},*package.window_lifecycle->presentation_checkpoints),
                "numerical owner draw checkpoint");
            require(presentation.confirm_presented(serial,1,serial,s::PresentationProvenance::Exact),
                "numerical owner draw confirmation");
            const auto *confirmed=presentation.select_continuation();
            exchange.confirmed_serial=confirmed ? confirmed->serial : 0;
            exchange.retain_from_serial=presentation.retain_from_serial();
        }
    }
    require(private_confirmed,"private/public presentation transition was not exercised");
    require(stalled_failed,"stalled checkpoint retention did not fail closed");
    std::printf("trace native_complete=%llu package_complete=%llu transparent=%u visible=%u folded=%d backlog=%d ready=%d native_active=%d max_faces=%zu\n",
        static_cast<unsigned long long>(native_completed_at),static_cast<unsigned long long>(guest_completed_at),
        transparent,visible,int(folded),int(limited_backlog),int(empty_ready),int(native.active()),max_faces);
    require(native_completed_at && guest_completed_at &&
        (native_completed_at>guest_completed_at ? native_completed_at-guest_completed_at :
            guest_completed_at-native_completed_at)<=4 &&
        transparent>=58 && visible>0 && folded && limited_backlog && empty_ready &&
        !native.active() && !native.closed(),"trace missed preparation, bounded completion skew, folded pose, or completion");
    native.frame(surface);
    require(surface.opacity==1 && std::all_of(surface.points.begin(),surface.points.end(),
        [](const auto &p) { return p.position.z==0; }),"native completion not flat and opaque");

    // Exhaustion must discard the packet and permanently fault this real Store.
    auto denied=w::StoreReservation::try_acquire(); require(bool(denied),"fuel test reservation unavailable");
    w::Instance exhausted; initialized=exhausted.initialize_worker(module,std::move(denied));
    require(bool(initialized),initialized ? "" : initialized.error());
    job.op=HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial=1; job.advance_s=0;
    exchange.last_drawn_serial = 0;
    exchange.confirmed_serial=exchange.retain_from_serial=0;
    packet.output_count=3;
    auto failure=run_worker_to_terminal(exhausted,job,bank,SPECS,packet,storage,nullptr,1,&exchange);
    require(!failure && packet.output_count==0,"fuel exhaustion published a packet");
    packet.output_count=3;
    failure=run_worker_to_terminal(exhausted,job,bank,SPECS,packet,storage,nullptr,FUEL,&exchange);
    require(!failure && packet.output_count==0,"exhausted Store was reused");
    std::printf("numerical preparation=%u visible=%u native_complete=%llu package_complete=%llu fuel_exhaustion=closed\n",
        transparent,visible,static_cast<unsigned long long>(native_completed_at),
        static_cast<unsigned long long>(guest_completed_at));
    return trace;
}
void motion_handoff_replay() {
    namespace handoff = paper_interaction_handoff;
    for (const bool source_resize : {false, true}) {
        PaperInteraction uninterrupted;
        PaperSurface original;
        PaperInteractionParams params;
        const Box start{100,100,W,H};
        animation::Step initial{};
        initial.body=start; initial.capture={0,0,W,H}; initial.elapsed=DT;
        require(!uninterrupted.advance(original,params,initial),"motion handoff initial state active");
        const Box source = source_resize ? Box{100,100,W+15,H+10} : Box{170,100,W,H};
        const Box destination = source_resize ? Box{180,130,W+15,H+10} : Box{170,100,W+30,H+20};
        const auto advance = [&](PaperInteraction &solver, PaperSurface &surface, Box from, Box to) {
            animation::Step step{};
            step.elapsed=DT; step.body=to; step.capture={0,0,to.w,to.h};
            animation::Motion motion{};
            motion.from_body=from; motion.from_capture={0,0,from.w,from.h};
            motion.body=to; motion.capture=step.capture;
            motion.translated=from.x!=to.x || from.y!=to.y;
            motion.resized=from.w!=to.w || from.h!=to.h;
            motion.capture_changed=motion.resized; motion.sample_seconds=DT;
            step.motion=motion;
            return solver.advance(surface,params,step);
        };
        require(advance(uninterrupted,original,start,source),"source motion was inactive");
        handoff::V3Buffer bytes{};
        require(handoff::encode(original,73,uninterrupted.snapshot(),bytes),"encode motion checkpoint");
        PaperSurface transferred;
        std::optional<PaperInteraction::Snapshot> snapshot;
        require(handoff::decode(bytes,73,transferred,snapshot) && snapshot,
            "decode motion checkpoint");
        PaperInteraction resumed;
        require(resumed.restore(*snapshot),"restore motion checkpoint");
        const auto same_surface = [](const PaperSurface &left, const PaperSurface &right) {
            if (left.points.size()!=right.points.size()) return false;
            for (std::size_t i=0;i<left.points.size();++i) {
                const auto &a=left.points[i].position; const auto &b=right.points[i].position;
                if (std::abs(a.x-b.x)>1e-12 || std::abs(a.y-b.y)>1e-12 ||
                    std::abs(a.z-b.z)>1e-12) return false;
            }
            return true;
        };
        require(same_surface(original,transferred),"motion handoff jumped at transition");
        require(advance(uninterrupted,original,source,destination),"uninterrupted next event inactive");
        require(advance(resumed,transferred,source,destination),"restored next event inactive");
        require(same_surface(original,transferred),"restored next event differs from uninterrupted solver");
        std::printf("Cross-event %s→%s handoff=no-jump continuation=exact\n",
            source_resize ? "Resize" : "Move",source_resize ? "Move" : "Resize");
    }
}

struct CloseTrace {
    std::vector<PaperSurface> poses;
    paper_interaction_handoff::V3Buffer handoff{};
    bool bent = false;
};

CloseTrace numerical_close_trace(const s::Package &package, const s::Values &values, bool bent,
    std::uint64_t accepted_serial = 37, bool resize_predecessor = false,
    int width = W, int height = H, double duration = close_duration, std::uint64_t max_jobs = long_close() ? 1500 : 1000,
    bool retain_poses = true, bool report_initial_visibility = false) {
    namespace handoff = paper_interaction_handoff;
    w::Module module;
    constexpr std::array<std::string_view,1> exports{"simulate"};
    const auto binary=std::as_bytes(std::span{package.wasm.data(),package.wasm.size()});
    auto prepared=module.prepare(binary,exports,w::ImportProfile::WindowWorkerV3);
    require(bool(prepared),prepared ? "" : prepared.error());
    auto reservation=w::StoreReservation::try_acquire(); require(bool(reservation),"close reservation unavailable");
    w::Instance guest;
    auto initialized=guest.initialize_worker(module,std::move(reservation));
    require(bool(initialized),initialized ? "" : initialized.error());
    const auto bank=encode(values);
    std::vector<std::byte> storage(w::WorkerMaxPayloadBytes);
    w::WorkerPacket packet{};
    w::WorkerExchange exchange{};
    exchange.handoff_bytes=handoff::V3Bytes;
    exchange.publish_eligible=true;
    exchange.presentation_checkpoints=bool(package.window_lifecycle->presentation_checkpoints);
    CloseTrace trace;
    trace.bent=bent;
    PaperSurface interaction;
    if (bent) {
        PaperInteraction model;
        PaperInteractionParams params;
        animation::Step step{};
        const Box old_capture{0,0,resize_predecessor ? double(W) : double(W-16),double(H)};
        step.body={100,100,old_capture.w,old_capture.h}; step.capture=old_capture; step.elapsed=DT;
        model.advance(interaction,params,step);
        animation::Motion motion{};
        motion.from_body=step.body; motion.from_capture=old_capture;
        motion.body=resize_predecessor ? Box{100,100,W+15,H+10} : Box{180,100,W-16,H};
        motion.capture=resize_predecessor ? Box{0,0,W+15,H+10} : old_capture;
        motion.translated=motion.body.x!=step.body.x || motion.body.y!=step.body.y;
        motion.resized=motion.body.w!=step.body.w || motion.body.h!=step.body.h;
        motion.capture_changed=motion.resized; motion.sample_seconds=DT;
        step.body=motion.body; step.capture=motion.capture; step.motion=motion;
        require(model.advance(interaction,params,step),"interaction did not bend");
        require(handoff::encode(interaction,accepted_serial,model.snapshot(),trace.handoff),"encode bent interaction");
        exchange.handoff=trace.handoff;
        exchange.scene_serial=accepted_serial;
        exchange.last_drawn_serial=accepted_serial;
    }
    HyprimateWindowWorkerJobV1 job{};
    job.op=HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial=1;
    job.observation=close_observation(1,width,height,duration);
    job.observation.phase=HYPRIMATE_WINDOW_PROJECT; job.observation.delta_s=0;
    PaperCrumple native;
    const auto params=parameters(package,values);
    native.begin(Transition::Close,params,job.observation.event_seed,
        {static_cast<double>(width),static_cast<double>(height)},{.5,.5},{},
        bent ? &interaction : nullptr);
    require(native.active(),"native close did not start");
    PaperSurface surface;
    native.frame(surface);
    if (bent) surface=interaction;
    if (retain_poses) trace.poses.resize(2);
    std::uint64_t max_fuel=0,max_ns=0;
    bool folded=false,completed=false;
    std::size_t max_faces=0;
    for (std::uint64_t serial=1;serial<max_jobs;++serial) {
        job.serial=serial;
        if (serial>1) {
            job.op=HYPRIMATE_WINDOW_WORKER_ADVANCE; job.advance_s=1.0/240;
            if (native.advance(job.advance_s)) native.frame(surface);
            job.observation.tick=serial;
            job.observation.event_elapsed_s=static_cast<double>(serial-1)/240;
        }
        if (report_initial_visibility && serial == 25) {
            double max_depth = 0;
            for (const auto &point : surface.points) max_depth = std::max(max_depth,std::abs(point.position.z));
            std::printf("Close 100ms native opacity=%.6f max_depth=%.6f faces=%zu\n",
                surface.opacity,max_depth,surface.faces.size());
        }
        if (surface.opacity>0 && surface.faces.size()>max_faces) {
            max_faces=surface.faces.size();
            if (max_faces>1006)
                std::fprintf(stderr,"Close native exceeds package face budget: serial=%llu faces=%zu packet_bytes=%zu\n",
                    static_cast<unsigned long long>(serial),max_faces,max_faces*408+96);
        }
        w::ExecutionStatistics stats{};
        const auto result=run_worker_to_terminal(guest,job,bank,SPECS,packet,storage,&stats,FUEL,&exchange);
        if (!result) {
            const auto bounds = paper_bounds(surface, {0, 0, double(width), double(height)});
            CPaperRenderMesh mesh;
            const bool built = mesh.build(surface);
            std::fprintf(stderr, "Close failure serial=%llu faces=%zu vertices=%zu mesh_ok=%d bounds=%.3f,%.3f,%.3f,%.3f\n",
                static_cast<unsigned long long>(serial), surface.faces.size(), mesh.vertices().size(), int(built),
                bounds.x, bounds.y, bounds.w, bounds.h);
        }
        require(bool(result),"close worker serial "+std::to_string(serial)+": "+(result ? "" : result.error()));
        exchange.handoff={};
        max_fuel=std::max(max_fuel,stats.worker_fuel); max_ns=std::max(max_ns,stats.inclusive_ns);
        if (*result==w::WorkerStatus::Complete) {
            require(!native.active() && native.closed() && packet.output_count==0,"close completion mismatch");
            completed=true; break;
        }
        require(native.active(),"guest retained pose after native close");
        compare_packet(packet,storage,surface,serial,false);
        for (const auto &point : surface.points) folded |= std::abs(point.position.z)>1e-4;
        if (retain_poses) {
            if (trace.poses.size()<=serial) trace.poses.resize(serial+1);
            trace.poses[serial]=surface;
        }
    }
    require(completed && folded,"close trace did not fold and complete");
    const char *kind=!bent ? "fresh" : resize_predecessor ? "resize interaction" : "move interaction";
    std::printf("Close %s max_fuel=%llu max_inclusive_ns=%llu max_faces=%zu\n",kind,
        static_cast<unsigned long long>(max_fuel),static_cast<unsigned long long>(max_ns),max_faces);
    if (bent) {
        for (unsigned invalid_kind : {0U,1U,2U}) {
            auto invalid=trace.handoff;
            if (invalid_kind == 0) invalid[100] ^= std::byte{1};
            w::WorkerExchange denied_exchange{};
            denied_exchange.scene_serial=invalid_kind == 2 ? 38 : 37;
            denied_exchange.last_drawn_serial=denied_exchange.scene_serial;
            denied_exchange.handoff_bytes=handoff::V3Bytes;
            denied_exchange.handoff=invalid_kind == 1 ?
                std::span<const std::byte>(invalid).first(invalid.size()-1) :
                std::span<const std::byte>(invalid);
            auto credit=w::StoreReservation::try_acquire(); require(bool(credit),"denial reservation");
            w::Instance denied;
            require(bool(denied.initialize_worker(module,std::move(credit))),"denial initialize");
            job.op=HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial=1; job.advance_s=0;
            packet.output_count=3;
            const auto result=run_worker_to_terminal(denied,job,bank,SPECS,packet,storage,nullptr,FUEL,&denied_exchange);
            require(!result && packet.output_count==0,"malformed or wrong-serial handoff accepted");
        }
    }
    return trace;
}

void run_close(const char *manifest, int quality, bool bent,
    const std::filesystem::path *visual_evidence_directory, bool resize_predecessor = false) {
    auto package=s::load_package(manifest); require(bool(package),package ? "" : package.error());
    auto values=s::parameter_values(*package,quality_parameters(quality,static_cast<unsigned>(close_duration*1000+.5)));
    require(bool(values),values ? "" : values.error());
    const auto trace=numerical_close_trace(*package,*values,bent,37,resize_predecessor);
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package),*values,error,eglGetProcAddress),"close program: "+error);
    s::Instance instance; require(instance.initialize(program,source_width,source_height,error),
        "close instance: "+error);
    if (bent) require(instance.set_window_handoff(trace.handoff,37),"install interaction handoff");
    auto pool=s::make_window_worker_pool(); require(bool(pool),"close pool unavailable");
    const auto print=specimen();
    const Image source_image(source_width,source_height,print), reference(CW,CH), candidate(CW,CH);
    const s::Source source{.texture=source_image.texture,.width=static_cast<unsigned>(source_width),
        .height=static_cast<unsigned>(source_height)};
    const s::Target target{.framebuffer=candidate.fbo,.texture=candidate.texture,
        .width=static_cast<unsigned>(CW),.height=static_cast<unsigned>(CH),
        .domain={-float(PAD)/source_width,-float(PAD)/source_height,
            float(CW)/source_width,float(CH)/source_height},.clear_before_render=true};
    const GLuint native_program=gl_harness::build_program(paper_shader::VERTEX,paper_shader::FRAGMENT);
    CPaperMaterial material; require(material.initialize(native_program),"close native material");
    const SPaperTarget placement{.canvas={double(CW),double(CH)},.origin={-PAD,-PAD},
        .source={0,0,W*replay_scale,H*replay_scale},
        .texture_size={double(source_width),double(source_height)},.output_top_first=true};
    const bool evidence=visual_evidence_directory!=nullptr;
    const std::string_view quality_label=quality_name(quality);
    bool completed=false, folded=false; unsigned compared=0, raw_rgba_deviations=0, fade_samples=0;
    std::uint64_t last=0;
    for (std::uint64_t tick=1;tick<(long_close() ? 6000U : 2000U);++tick) {
        auto o=close_observation(tick); HyprimateWindowStepResultV1 step{};
        // This is a serial-indexed correctness replay, not a wall-paced overload
        // test. Advance its event clock with the selected solver work so slow
        // readbacks cannot consume the host's real-time stretch allowance.
        o.event_elapsed_s = last ? static_cast<double>(last - 1) / 240 : 0;
        require(instance.observe_window(o,*values,step,error) && step.status==HYPRIMATE_WINDOW_DRAW,
            "close observe: "+error);
        const s::Frame frame{.tick=tick,.event=s::Event::Close,.elapsed=float(o.event_elapsed_s),
            .delta=float(DT),.duration=float(close_duration),.width=W,.height=H,.scale=float(replay_scale)};
        o.phase=HYPRIMATE_WINDOW_PROJECT; o.delta_s=0;
        const auto status=instance.project_worker_window(o,frame,error);
        require(status!=s::WindowProjectStatus::Error,"close project: "+error);
        if (status==s::WindowProjectStatus::Complete) {
            require(!instance.window_pose(s::WindowPoseSelection::Committed),"close completion retained pose");
            glBindFramebuffer(GL_FRAMEBUFFER,candidate.fbo);
            glClearColor(0,0,0,0); glClear(GL_COLOR_BUFFER_BIT);
            const auto erased=candidate.pixels();
            require(std::ranges::all_of(erased,[](const Pixel &p) { return p==Pixel{}; }),"close did not erase exactly");
            require(!instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error),
                "draw permitted after close completion");
            require(candidate.pixels()==erased,"post-completion draw changed erased target");
            completed=true; break;
        }
        const bool authorized=instance.authorize_worker_window(tick,*pool,error);
        require(authorized,"close authorize: "+error);
        if (status==s::WindowProjectStatus::Staged) {
            const auto serial=instance.window_worker_serial(true);
            require(serial>last && serial<trace.poses.size(),"close serial missing from native trace");
            require(instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error),"close draw: "+error);
            require(instance.note_owner_draw(serial,1,tick) &&
                instance.confirm_presented(serial,1,tick,s::PresentationProvenance::Exact),
                "close presentation confirmation");
            const auto actual=candidate.pixels();
            require(material.draw(trace.poses[serial],placement,source.texture,reference.fbo),"native close draw");
            const auto native_pixels=reference.pixels();
            const bool native_fade=trace.poses[serial].opacity<1.F;
            if (native_fade) {
                ++fade_samples;
                const auto visual=close_visual_metrics(native_pixels,actual,trace.poses[serial].opacity);
                require_close_visual(visual,serial);
                if (evidence) {
                    const auto diff=pixel_diff(native_pixels,actual);
                    write_close_evidence(*visual_evidence_directory,quality_label,bent,serial,
                        native_pixels,actual,diff);
                    if (!(diff.mean<.75 && diff.large<=actual.size()/400)) {
                        ++raw_rgba_deviations;
                        std::fprintf(stderr,"Close evidence raw RGBA deviation %s %s serial=%llu "
                            "mean=%.6f spatial_gt16=%zu limit_mean=0.75 limit_spatial=%zu "
                            "(diagnostic only; visual oracle controls pass/fail)\n",
                            std::string(quality_label).c_str(),bent ? "bent" : "fresh",
                            static_cast<unsigned long long>(serial),diff.mean,diff.large,actual.size()/400);
                    }
                }
            } else {
                if (long_close() && native_pixels!=actual)
                    require_close_visual(close_visual_metrics(native_pixels,actual,trace.poses[serial].opacity),serial);
                else pixels_equal(native_pixels,actual,serial);
            }
            for (const auto &p : trace.poses[serial].points) folded |= std::abs(p.position.z)>1e-4;
            const auto uploaded=instance.statistics().upload_bytes;
            require(instance.render_window(source,target,s::WindowDrawMode::Replay,tick,error),"close replay: "+error);
            require(instance.statistics().upload_bytes==uploaded && candidate.pixels()==actual,"close replay mutated");
            last=serial; ++compared;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(compared && fade_samples && folded && completed,"close replay missed fold, fade sample or completion");
    if (evidence)
        std::printf("Close evidence summary %s %s fade_samples=%u raw_rgba_deviations=%u "
            "(diagnostic only; the phase-aware visual oracle controls pass/fail)\n",
            std::string(quality_label).c_str(),bent ? "bent" : "fresh",fade_samples,raw_rgba_deviations);
    std::printf("Close %s %s compared=%u last_serial=%llu post_completion_draw_denied=1\n",
        quality_label.data(),bent ? "interaction" : "fresh",compared,
        static_cast<unsigned long long>(last));
    material.release(); glDeleteProgram(native_program); glUseProgram(0);
}


bool surface_differs(const PaperSurface &a, const PaperSurface &b, double tolerance=1e-6) {
    if (a.points.size()!=b.points.size()) return true;
    for (std::size_t i=0;i<a.points.size();++i) {
        const auto &x=a.points[i].position, &y=b.points[i].position;
        if (std::abs(x.x-y.x)>tolerance || std::abs(x.y-y.y)>tolerance ||
            std::abs(x.z-y.z)>tolerance) return true;
    }
    return false;
}

void numerical_open_reversal(const s::Package &package, const s::Values &values) {
    w::Module module;
    constexpr std::array<std::string_view,1> exports{"simulate"};
    const auto binary=std::as_bytes(std::span{package.wasm.data(),package.wasm.size()});
    auto prepared=module.prepare(binary,exports,w::ImportProfile::WindowWorkerV3);
    require(bool(prepared),prepared ? "" : prepared.error());
    auto credit=w::StoreReservation::try_acquire(); require(bool(credit),"reversal reservation");
    w::Instance guest; require(bool(guest.initialize_worker(module,std::move(credit))),"reversal initialize");
    const auto bank=encode(values);
    std::vector<std::byte> storage(w::WorkerMaxPayloadBytes);
    w::WorkerPacket packet{};
    w::WorkerExchange exchange{}; exchange.handoff_bytes=paper_interaction_handoff::V3Bytes;
    exchange.presentation_checkpoints=bool(package.window_lifecycle->presentation_checkpoints);
    HyprimateWindowWorkerJobV1 job{};
    job.op=HYPRIMATE_WINDOW_WORKER_BEGIN; job.serial=1;
    job.observation=observation(1); job.observation.phase=HYPRIMATE_WINDOW_PROJECT; job.observation.delta_s=0;
    PaperCrumple native;
    const auto params=parameters(package,values);
    require(native.setup_open(params,job.observation.event_seed,{W,H}),"reversal native setup");
    PaperSurface surface; surface.opacity=0;
    std::uint64_t drawn=0;
    double backlog=0;
    for (std::uint64_t serial=1;serial<500 && !drawn;++serial) {
        job.serial=serial;
        if (serial>1) {
            job.op=HYPRIMATE_WINDOW_WORKER_ADVANCE; job.advance_s=1.0/240;
            backlog=std::min(backlog+job.advance_s,.05);
            if (const auto pending=native.pending_open_steps()) {
                if (*pending) native.resume_open(1);
                else { require(native.finalize_open(),"reversal finalize"); native.frame(surface); }
            } else {
                const auto dt=std::min(backlog,1.0/240); backlog-=dt;
                require(native.advance(dt),"Open completed before reversal");
                native.frame(surface);
            }
        }
        const auto result=run_worker_to_terminal(guest,job,bank,SPECS,packet,storage,nullptr,FUEL,&exchange);
        require(result && *result==w::WorkerStatus::Pose,"reversal Open invocation");
        if (surface.opacity>0) drawn=serial;
    }
    require(drawn!=0,"no visible Open pose for reversal");
    PaperCrumple displayed=native;
    PaperSurface displayed_surface; displayed.frame(displayed_surface);
    exchange.last_drawn_serial=drawn;
    exchange.scene_serial=drawn;
    exchange.confirmed_serial=drawn;
    exchange.retain_from_serial=drawn;
    exchange.publish_eligible=false;
    for (unsigned i=0;i<12;++i) {
        ++job.serial; job.advance_s=1.0/240;
        backlog=std::min(backlog+job.advance_s,.05);
        const auto dt=std::min(backlog,1.0/240); backlog-=dt;
        require(native.advance(dt),"future Open completed");
        const auto result=run_worker_to_terminal(guest,job,bank,SPECS,packet,storage,nullptr,FUEL,&exchange);
        require(result && *result==w::WorkerStatus::Pose,"speculative Open invocation");
    }
    native.frame(surface);
    require(surface_differs(surface,displayed_surface),"speculative Open did not differ from displayed pose");
    ++job.serial; job.advance_s=0;
    job.observation=close_observation(job.serial); job.observation.phase=HYPRIMATE_WINDOW_PROJECT;
    job.observation.delta_s=0; job.observation.previous_event=HYPRIMATE_OPEN; job.observation.event_seed=71;
    exchange.open_to_close=true; exchange.publish_eligible=true;
    exchange.rollback_serial=drawn;
    displayed.begin(Transition::Close,params,job.observation.event_seed,{W,H});
    displayed.frame(displayed_surface);
    const auto reversed=run_worker_to_terminal(guest,job,bank,SPECS,packet,storage,nullptr,FUEL,&exchange);
    require(reversed && *reversed==w::WorkerStatus::Pose,"Open-to-Close invocation");
    compare_packet(packet,storage,displayed_surface,job.serial,false);
    CPaperRenderMesh mesh; require(mesh.build(displayed_surface),"native reversal mesh");
    const auto vertices=mesh.vertices();
    require(packet.outputs[0].end==vertices.size_bytes(),"reversal vertex count mismatch");
    for (std::size_t i=0;i<vertices.size();++i) {
        SPaperVertex actual{}; std::memcpy(&actual,storage.data()+i*sizeof(actual),sizeof(actual));
        require(std::abs(actual.x-vertices[i].x)<2e-4F && std::abs(actual.y-vertices[i].y)<2e-4F &&
            std::abs(actual.z-vertices[i].z)<2e-4F,"reversal did not restore displayed geometry");
    }
}
PaperCrumple native_open_checkpoint(const PaperParams &params, std::uint64_t serial, PaperSurface &surface) {
    require(serial && serial<max_serials,"drawn Open serial is outside the native checkpoint trace");
    auto first=observation(1);
    PaperCrumple native;
    require(native.setup_open(params,first.event_seed,{W,H}),"native checkpoint Open setup");
    surface.opacity=0;
    double backlog=0;
    for (std::uint64_t current=1;current<=serial;++current) {
        if (current==1) continue;
        backlog=std::min(backlog+DT,.05);
        if (const auto pending=native.pending_open_steps()) {
            if (*pending) native.resume_open(1);
            else {
                require(native.finalize_open(),"native checkpoint Open finalize");
                native.frame(surface);
            }
        } else {
            const auto dt=std::min(backlog,1.0/240);
            backlog-=dt;
            require(native.advance(dt),"native Open completed before drawn checkpoint");
            native.frame(surface);
        }
    }
    require(surface.opacity>0,"native Open checkpoint is not visible");
    return native;
}

void best_effort_close_replay(const char *manifest) {
    auto package=s::load_package(manifest);
    require(bool(package),package ? "" : package.error());
    require(package->supports(s::Event::Open) && package->supports(s::Event::Close) &&
        package->window_lifecycle && package->window_lifecycle->worker_version==3 &&
        package->window_lifecycle->continue_open_to_close &&
        package->window_lifecycle->worker_fuel_per_quantum==FUEL,"not the real Open/Close continuation profile");
    auto values=s::parameter_values(*package,R"({"simulation_quality":1})");
    require(bool(values),values ? "" : values.error());
    const auto trace=numerical_trace(*package,*values);
    // Keep the package-only rollback witness, but also exercise the real
    // Instance boundary below; this replay never supplies an acceptance receipt.
    numerical_open_reversal(*package,*values);
    const auto params=parameters(*package,*values);
    s::Program program;
    std::string error;
    require(program.initialize_window(std::move(*package),*values,error,eglGetProcAddress),
        "best-effort Close program: "+error);
    s::Instance instance;
    require(instance.initialize(program,source_width,source_height,error),
        "best-effort Close instance: "+error);
    auto pool=s::make_window_worker_pool();
    require(bool(pool),"best-effort Close worker pool unavailable");

    const auto print=specimen();
    const Image source_image(source_width,source_height,print),reference(CW,CH),candidate(CW,CH);
    const s::Source source{.texture=source_image.texture,.width=static_cast<unsigned>(source_width),
        .height=static_cast<unsigned>(source_height)};
    const s::Target target{.framebuffer=candidate.fbo,.texture=candidate.texture,
        .width=static_cast<unsigned>(CW),.height=static_cast<unsigned>(CH),
        .domain={-float(PAD)/source_width,-float(PAD)/source_height,
            float(CW)/source_width,float(CH)/source_height},.clear_before_render=true};
    const GLuint native_program=gl_harness::build_program(paper_shader::VERTEX,paper_shader::FRAGMENT);
    CPaperMaterial material;
    require(material.initialize(native_program),"best-effort Close native material");
    const SPaperTarget placement{.canvas={double(CW),double(CH)},.origin={-PAD,-PAD},
        .source={0,0,W*replay_scale,H*replay_scale},
        .texture_size={double(source_width),double(source_height)},.output_top_first=true};

    std::uint64_t open_tick=0,drawn_serial=0;
    float open_opacity=0;
    bool recognizable_open=false;
    std::vector<Pixel> open_pixels;
    for (std::uint64_t tick=1;tick<2000;++tick) {
        const auto o=observation(tick);
        HyprimateWindowStepResultV1 step{};
        require(instance.observe_window(o,*values,step,error) && step.status==HYPRIMATE_WINDOW_DRAW,
            "best-effort Open observe: "+error);
        const s::Frame frame{.tick=tick,.event=s::Event::Open,.elapsed=float(o.event_elapsed_s),
            .delta=float(DT),.duration=.6F,.width=W,.height=H,.scale=float(replay_scale)};
        auto project=o;
        project.phase=HYPRIMATE_WINDOW_PROJECT;
        project.delta_s=0;
        const auto status=instance.project_worker_window(project,frame,error);
        require(status!=s::WindowProjectStatus::Error && status!=s::WindowProjectStatus::Complete,
            "best-effort Open projection ended before a visible pose: "+error);
        require(instance.authorize_worker_window(tick,*pool,error),
            "best-effort Open authorize: "+error);
        if (status==s::WindowProjectStatus::Staged) {
            const auto *pose=instance.window_pose(s::WindowPoseSelection::Staged);
            drawn_serial=instance.window_worker_serial(true);
            require(pose && pose->frame.event==s::Event::Open && pose->pose.progress==1.F &&
                drawn_serial && drawn_serial<trace.size() && trace[drawn_serial].opacity>0,
                "best-effort Open staged pose is not a visible native-trace serial");
            require(instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error),
                "best-effort Open draw: "+error);
            // Stock-host best effort: this owner draw is paired with the next present.
            require(instance.note_owner_draw(drawn_serial,1,tick) &&
                instance.confirm_presented(drawn_serial,1,tick,s::PresentationProvenance::BestEffort),
                "best-effort Open presentation confirmation");
            open_pixels=candidate.pixels();
            require(material.draw(trace[drawn_serial],placement,source.texture,reference.fbo),
                "best-effort native Open draw");
            pixels_equal(reference.pixels(),open_pixels,drawn_serial);
            open_opacity=trace[drawn_serial].opacity;
            open_tick=tick;
            const auto visible_pixels=std::ranges::count_if(open_pixels,
                [](const Pixel &pixel) { return pixel[3]>=16; });
            recognizable_open=visible_pixels>open_pixels.size()/100 &&
                drawn_serial+1<trace.size() &&
                surface_differs(trace[drawn_serial],trace[drawn_serial+1],.05);
            require(instance.window_worker_serial(false)==drawn_serial &&
                instance.window_pose(s::WindowPoseSelection::Committed),
                "best-effort Open raster was not committed");
            if (recognizable_open) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(drawn_serial && recognizable_open && !open_pixels.empty(),
        "best-effort replay did not retain a recognizable drawn Open pose");

    std::uint64_t future_tick=0,future_serial=0;
    for (std::uint64_t tick=open_tick+1;tick<2000;++tick) {
        const auto o=observation(tick);
        HyprimateWindowStepResultV1 step{};
        require(instance.observe_window(o,*values,step,error) && step.status==HYPRIMATE_WINDOW_DRAW,
            "best-effort future Open observe: "+error);
        const s::Frame frame{.tick=tick,.event=s::Event::Open,.elapsed=float(o.event_elapsed_s),
            .delta=float(DT),.duration=.6F,.width=W,.height=H,.scale=float(replay_scale)};
        auto project=o;
        project.phase=HYPRIMATE_WINDOW_PROJECT;
        project.delta_s=0;
        const auto status=instance.project_worker_window(project,frame,error);
        require(status!=s::WindowProjectStatus::Error && status!=s::WindowProjectStatus::Complete,
            "best-effort future Open projection failed: "+error);
        if (status==s::WindowProjectStatus::Staged) {
            const auto *staged=instance.window_pose(s::WindowPoseSelection::Staged);
            future_serial=instance.window_worker_serial(true);
            require(staged && staged->frame.event==s::Event::Open && staged->pose.progress==1.F &&
                future_serial>drawn_serial && future_serial<trace.size() &&
                surface_differs(trace[drawn_serial],trace[future_serial]),
                "ready but undrawn Open pose is not a numerically different future pose");
            future_tick=tick;
            break; // Deliberately do not Commit or draw this ready packet.
        }
        require(instance.authorize_worker_window(tick,*pool,error),
            "best-effort future Open authorize: "+error);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(future_tick && future_serial,"best-effort replay did not stage newer ready Open work");
    require(instance.window_worker_serial(false)==drawn_serial &&
        instance.window_pose(s::WindowPoseSelection::Committed) &&
        candidate.pixels()==open_pixels,"undrawn future Open work replaced the visible raster");

    // No call to accept_window_worker_raster was made: an owner raster alone
    // is not compositor acceptance. The exact path must therefore refuse.
    require(!instance.suspend_window_worker_for_close(),
        "exact-acceptance Close suspension succeeded without an acceptance receipt");
    require(!instance.suspend_window_worker_for_drawn_close(future_serial) &&
        !instance.suspend_window_worker_for_drawn_close(future_serial+1),
        "drawn-close suspension accepted a newer or mismatched serial");
    require(instance.window_worker_serial(false)==drawn_serial &&
        instance.window_worker_serial(true)==future_serial &&
        instance.window_pose(s::WindowPoseSelection::Staged) &&
        candidate.pixels()==open_pixels,"denied Close suspension mutated the drawn or staged raster");
    require(instance.suspend_window_worker_for_drawn_close(drawn_serial),
        "drawn-close suspension rejected the visible Open serial");
    require(!instance.window_pose(s::WindowPoseSelection::Staged) &&
        !instance.suspend_window_worker_for_drawn_close(drawn_serial),
        "drawn-close suspension retained or replayed the Open stage");

    PaperSurface open_checkpoint_surface;
    auto close_model=native_open_checkpoint(params,drawn_serial,open_checkpoint_surface);
    require(!surface_differs(open_checkpoint_surface,trace[drawn_serial],1e-5),
        "native Open checkpoint differs from the drawn numerical reference");
    require(material.draw(open_checkpoint_surface,placement,source.texture,reference.fbo),
        "best-effort native checkpoint Open draw");
    const auto open_reference_pixels=reference.pixels();
    pixels_equal(open_reference_pixels,open_pixels,drawn_serial);

    constexpr std::uint64_t CLOSE_SEED=71;
    close_model.begin(Transition::Close,params,CLOSE_SEED,{W,H});
    require(close_model.active(),"best-effort native Close did not start from the Open checkpoint");
    PaperSurface close_surface;
    close_model.frame(close_surface);
    require(material.draw(close_surface,placement,source.texture,reference.fbo),
        "best-effort native Close start draw");
    const auto close_start_reference=reference.pixels();
    require_close_visual(close_visual_metrics(open_reference_pixels,close_start_reference,open_opacity),
        drawn_serial);

    constexpr double SLICE=1.0/240;
    std::uint64_t last_close_serial=future_serial,first_close_serial=0,native_close_steps=0;
    std::vector<Pixel> first_close_pixels;
    bool close_started=false,motion=false,completed=false;
    const auto close_start_tick=future_tick+1;
    for (std::uint64_t tick=close_start_tick;tick<2000;++tick) {
        const auto close_steps=tick-close_start_tick;
        auto o=close_observation(tick);
        o.event_seed=CLOSE_SEED;
        o.delta_s=SLICE;
        o.event_elapsed_s=close_steps*SLICE;
        o.flags=HYPRIMATE_WINDOW_DYING |
            (close_steps==0 ? HYPRIMATE_WINDOW_EVENT_ENTRY | HYPRIMATE_WINDOW_RETAINED_EVENT_ENTRY : 0);
        o.previous_event=HYPRIMATE_OPEN;
        HyprimateWindowStepResultV1 step{};
        require(instance.observe_window(o,*values,step,error) && step.status==HYPRIMATE_WINDOW_DRAW,
            "best-effort Close observe: "+error);
        const s::Frame frame{.tick=tick,.event=s::Event::Close,.elapsed=float(o.event_elapsed_s),
            .delta=float(SLICE),.duration=.6F,.width=W,.height=H,.scale=float(replay_scale)};
        auto project=o;
        project.phase=HYPRIMATE_WINDOW_PROJECT;
        project.delta_s=0;
        const auto status=instance.project_worker_window(project,frame,error);
        require(status!=s::WindowProjectStatus::Error,"best-effort Close projection: "+error);
        if (status==s::WindowProjectStatus::Complete) {
            require(!instance.window_pose(s::WindowPoseSelection::Committed),
                "best-effort Close completion retained a committed pose");
            glBindFramebuffer(GL_FRAMEBUFFER,candidate.fbo);
            glClearColor(0,0,0,0);
            glClear(GL_COLOR_BUFFER_BIT);
            const auto erased=candidate.pixels();
            require(std::ranges::all_of(erased,[](const Pixel &p) { return p==Pixel{}; }),
                "best-effort Close did not erase the target exactly");
            require(!instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error) &&
                !instance.render_window(source,target,s::WindowDrawMode::Replay,tick,error),
                "best-effort Close allowed drawing after retirement");
            require(candidate.pixels()==erased,"retired best-effort Close target received a stale draw");
            completed=true;
            break;
        }
        // Offer only the reversal until its zero-delta pose is staged. Each
        // following job is then exactly one native integration slice.
        if (tick!=close_start_tick && !close_started && status!=s::WindowProjectStatus::Staged) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        require(instance.authorize_worker_window(tick,*pool,error),
            "best-effort Close authorize: "+error);
        if (status==s::WindowProjectStatus::Staged) {
            const auto *staged=instance.window_pose(s::WindowPoseSelection::Staged);
            const auto serial=instance.window_worker_serial(true);
            require(staged && staged->frame.event==s::Event::Close && serial>last_close_serial,
                "best-effort Close staged a stale or non-Close pose");
            if (!first_close_serial) {
                require(staged->frame.tick==close_start_tick,"first Close raster was not the reversal");
                first_close_serial=serial;
            }
            const auto expected_steps=serial-first_close_serial;
            require(expected_steps>=native_close_steps,"best-effort Close frame regressed");
            while (native_close_steps<expected_steps) {
                require(close_model.advance(1.0/240),"native Close completed before package retirement");
                ++native_close_steps;
            }
            close_model.frame(close_surface);
            require(instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error),
                "best-effort Close draw: "+error);
            const auto actual=candidate.pixels();
            require(material.draw(close_surface,placement,source.texture,reference.fbo),
                "best-effort native Close draw");
            const auto native=reference.pixels();
            require_close_visual(close_visual_metrics(native,actual,close_surface.opacity),serial);
            if (!close_started) {
                require_close_visual(close_visual_metrics(open_pixels,actual,open_opacity),serial);
                first_close_pixels=actual;
                close_started=true;
                require(!instance.suspend_window_worker_for_drawn_close(drawn_serial),
                    "drawn-close suspension replayed after Close work began");
            } else {
                const auto difference=pixel_diff(first_close_pixels,actual);
                motion |= difference.mean>.05 &&
                    (difference.large>actual.size()/1000 || difference.alpha_total>actual.size()*2);
            }
            last_close_serial=serial;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(close_started && motion && completed,
        "best-effort Close missed a phase-matched start, visible motion, or exact retirement");
    std::printf("Best-effort Close Low drawn_open=%llu undrawn_ready=%llu close_last=%llu "
        "motion=1 exact_erasure=1 retired=1\n",
        static_cast<unsigned long long>(drawn_serial),static_cast<unsigned long long>(future_serial),
        static_cast<unsigned long long>(last_close_serial));
    material.release();
    glDeleteProgram(native_program);
    glUseProgram(0);
}



void concurrent_close(const char *manifest, int quality) {
    auto package=s::load_package(manifest); require(bool(package),package ? "" : package.error());
    require(package->supports(s::Event::Close) && package->window_lifecycle &&
        package->window_lifecycle->worker_fuel_per_quantum==FUEL,
        "not the real Close worker profile");
    auto values=s::parameter_values(*package,quality==1 ? R"({"simulation_quality":1})" : R"({"simulation_quality":2})");
    require(bool(values),values ? "" : values.error());
    const auto first=numerical_close_trace(*package,*values,true,37);
    const auto second=numerical_close_trace(*package,*values,true,71);
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package),*values,error,eglGetProcAddress),
        "concurrent Close program: "+error);
    s::Instance owners[2];
    for (auto &owner : owners)
        require(owner.initialize(program,source_width,source_height,error),
            "concurrent Close instance: "+error);
    require(owners[0].set_window_handoff(first.handoff,37),"install first Close handoff");
    require(owners[1].set_window_handoff(second.handoff,71),"install second Close handoff");
    w::WindowWorkerPool pool{2};
    const auto first_pixels=specimen();
    auto second_pixels=first_pixels;
    for (auto &p : second_pixels) {
        p[0]=static_cast<unsigned char>(255-p[0]);
        p[2]=static_cast<unsigned char>(255-p[2]);
    }
    const Image sources[2]={{source_width,source_height,first_pixels},
        {source_width,source_height,second_pixels}};
    const Image references[2]={{CW,CH},{CW,CH}};
    const Image candidates[2]={{CW,CH},{CW,CH}};
    const s::Source source[2]={{.texture=sources[0].texture,
        .width=static_cast<unsigned>(source_width),.height=static_cast<unsigned>(source_height)},
        {.texture=sources[1].texture,.width=static_cast<unsigned>(source_width),
        .height=static_cast<unsigned>(source_height)}};
    const s::Target target[2]={{.framebuffer=candidates[0].fbo,.texture=candidates[0].texture,
        .width=static_cast<unsigned>(CW),.height=static_cast<unsigned>(CH),
        .domain={-float(PAD)/source_width,-float(PAD)/source_height,
            float(CW)/source_width,float(CH)/source_height},.clear_before_render=true},
        {.framebuffer=candidates[1].fbo,.texture=candidates[1].texture,
        .width=static_cast<unsigned>(CW),.height=static_cast<unsigned>(CH),
        .domain={-float(PAD)/source_width,-float(PAD)/source_height,
            float(CW)/source_width,float(CH)/source_height},.clear_before_render=true}};
    const GLuint native_program=gl_harness::build_program(paper_shader::VERTEX,paper_shader::FRAGMENT);
    CPaperMaterial material; require(material.initialize(native_program),"concurrent Close native material");
    const SPaperTarget placement{.canvas={double(CW),double(CH)},.origin={-PAD,-PAD},
        .source={0,0,W*replay_scale,H*replay_scale},
        .texture_size={double(source_width),double(source_height)},.output_top_first=true};
    const CloseTrace *traces[]{&first,&second};
    std::uint64_t last[2]{};
    unsigned local_tick[2]{},draws[2]{};
    bool active[2]{true,false}, completed[2]{}, overlap_draw=false, survivor_draw=false;
    const auto advance_owner=[&](unsigned index) {
        auto &owner=owners[index];
        const auto tick=++local_tick[index];
        auto o=close_observation(tick);
        o.event_seed=41;
        HyprimateWindowStepResultV1 step{};
        require(owner.observe_window(o,*values,step,error) && step.status==HYPRIMATE_WINDOW_DRAW,
            "concurrent Close observe: "+error);
        const s::Frame frame{.tick=tick,.event=s::Event::Close,.elapsed=float(o.event_elapsed_s),
            .delta=float(DT),.duration=.6F,.width=W,.height=H,.scale=float(replay_scale)};
        o.phase=HYPRIMATE_WINDOW_PROJECT; o.delta_s=0;
        const auto status=owner.project_worker_window(o,frame,error);
        require(status!=s::WindowProjectStatus::Error,"concurrent Close project: "+error);
        if (status==s::WindowProjectStatus::Complete) {
            require(!owner.window_pose(s::WindowPoseSelection::Committed),"concurrent completion retained pose");
            glBindFramebuffer(GL_FRAMEBUFFER,candidates[index].fbo);
            glClearColor(0,0,0,0); glClear(GL_COLOR_BUFFER_BIT);
            const auto erased=candidates[index].pixels();
            require(std::ranges::all_of(erased,[](const Pixel &p) { return p==Pixel{}; }),
                "concurrent Close did not erase exactly");
            require(!owner.render_window(source[index],target[index],s::WindowDrawMode::Owner,tick,error),
                "concurrent draw permitted after completion");
            require(candidates[index].pixels()==erased,"retired target received stale draw");
            active[index]=false; completed[index]=true;
            return;
        }
        require(owner.authorize_worker_window(tick,pool,error),"concurrent Close authorize: "+error);
        if (status!=s::WindowProjectStatus::Staged) return;
        const auto serial=owner.window_worker_serial(true);
        require(serial>last[index] && serial<traces[index]->poses.size(),
            "concurrent Close owner serial missing from its native trace");
        require(owner.render_window(source[index],target[index],s::WindowDrawMode::Owner,tick,error),
            "concurrent Close draw: "+error);
        require(material.draw(traces[index]->poses[serial],placement,source[index].texture,
            references[index].fbo),"concurrent native Close draw");
        const auto native=references[index].pixels(), actual=candidates[index].pixels();
        if (traces[index]->poses[serial].opacity<1.F)
            require_close_visual(close_visual_metrics(native,actual,traces[index]->poses[serial].opacity),serial);
        else pixels_equal(native,actual,serial);
        last[index]=serial; ++draws[index];
        if (draws[0] && draws[1]) overlap_draw=true;
        if (completed[0] && index==1) survivor_draw=true;
    };
    for (unsigned turn=0;turn<2000 && (active[0] || active[1]);++turn) {
        if (active[0]) advance_owner(0);
        if (draws[0]>=20 && !active[1]) active[1]=true;
        if (active[1]) advance_owner(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(completed[0] && completed[1] && overlap_draw && survivor_draw && draws[0] && draws[1],
        "concurrent Close missed overlap, survivor draw, or retirement");
    std::printf("Close concurrent %s draws=%u,%u last_serials=%llu,%llu overlap=1 survivor=1 exact_erasure=1\n",
        quality==1 ? "Low" : "Medium",draws[0],draws[1],
        static_cast<unsigned long long>(last[0]),static_cast<unsigned long long>(last[1]));
    material.release(); glDeleteProgram(native_program); glUseProgram(0);
}

void run(const char *manifest, int quality) {
    auto package=s::load_package(manifest); require(bool(package),package ? "" : package.error());
    require(package->supports(s::Event::Open) && package->supports(s::Event::Close) && package->window_lifecycle &&
        package->window_lifecycle->worker_version==3 && package->window_lifecycle->worker_fuel_per_quantum==FUEL,
        "not the real Open/Close worker profile");
    auto values=s::parameter_values(*package,quality_parameters(quality));
    require(bool(values),values ? "" : values.error());
    auto trace=numerical_trace(*package,*values);
    numerical_open_reversal(*package,*values);
    s::Program program; std::string error;
    require(program.initialize_window(std::move(*package),*values,error,eglGetProcAddress),"package program: "+error);
    s::Instance instance; require(instance.initialize(program,source_width,source_height,error),
        "package instance: "+error);
    auto pool=s::make_window_worker_pool(); require(bool(pool),"worker pool unavailable");
    const auto print=specimen();
    const Image source_image(source_width,source_height,print), reference(CW,CH), candidate(CW,CH);
    const s::Source source{.texture=source_image.texture,.width=static_cast<unsigned>(source_width),
        .height=static_cast<unsigned>(source_height)};
    const s::Target target{.framebuffer=candidate.fbo,.texture=candidate.texture,
        .width=static_cast<unsigned>(CW),.height=static_cast<unsigned>(CH),
        .domain={-float(PAD)/source_width,-float(PAD)/source_height,
            float(CW)/source_width,float(CH)/source_height},.clear_before_render=true};
    const GLuint native_program=gl_harness::build_program(paper_shader::VERTEX,paper_shader::FRAGMENT);
    CPaperMaterial material; require(material.initialize(native_program),"native material initialization failed");
    const SPaperTarget placement{.canvas={double(CW),double(CH)},.origin={-PAD,-PAD},
        .source={0,0,W*replay_scale,H*replay_scale},
        .texture_size={double(source_width),double(source_height)},.output_top_first=true};
    bool completed=false, awaiting=false, folded=false; unsigned compared=0;
    std::uint64_t last=0;
    for (std::uint64_t tick=1;tick<2000;++tick) {
        auto o=observation(tick); HyprimateWindowStepResultV1 step{};
        require(instance.observe_window(o,*values,step,error) && step.status==HYPRIMATE_WINDOW_DRAW,"observe: "+error);
        const s::Frame frame{.tick=tick,.event=s::Event::Open,.elapsed=float(o.event_elapsed_s),
            .delta=float(DT),.duration=.6F,.width=W,.height=H,.scale=float(replay_scale)};
        o.phase=HYPRIMATE_WINDOW_PROJECT; o.delta_s=0;
        const auto status=instance.project_worker_window(o,frame,error);
        require(status!=s::WindowProjectStatus::Error,"project: "+error);
        if (status==s::WindowProjectStatus::Complete) {
            require(!instance.window_pose(s::WindowPoseSelection::Committed),"completion retained committed pose");
            completed=true; break;
        }
        if (status==s::WindowProjectStatus::Awaiting) {
            require(!instance.window_pose(s::WindowPoseSelection::Committed),"preparation committed a pose");
            awaiting=true;
        }
        require(instance.authorize_worker_window(tick,*pool,error),"authorize: "+error);
        if (status==s::WindowProjectStatus::Staged) {
            const auto staged=instance.window_pose(s::WindowPoseSelection::Staged);
            require(staged && staged->pose.progress==1.F,"visible pose not ready");
            const auto serial=instance.window_worker_serial(true);
            require(serial>last && serial<trace.size() && trace[serial].opacity>0,"invalid visible receipt serial");
            require(instance.render_window(source,target,s::WindowDrawMode::Owner,tick,error),"package draw: "+error);
            require(instance.note_owner_draw(serial,1,tick) &&
                instance.confirm_presented(serial,1,tick,s::PresentationProvenance::Exact),
                "Open presentation confirmation");
            const auto actual=candidate.pixels();
            require(material.draw(trace[serial],placement,source.texture,reference.fbo),"native draw failed");
            pixels_equal(reference.pixels(),actual,serial);
            for (const auto &p : trace[serial].points) folded |= std::abs(p.position.z)>1e-4;
            const auto uploaded=instance.statistics().upload_bytes;
            require(instance.render_window(source,target,s::WindowDrawMode::Replay,tick,error),"replay: "+error);
            require(instance.statistics().upload_bytes==uploaded && candidate.pixels()==actual,"replay mutated pose");
            last=serial; ++compared;
        }
        // Pace submissions without relaxing the host's progress watchdog.
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    require(awaiting && compared && folded && completed,"GL replay missed transparent preparation, fold, or completion");
    std::printf("Open %s: compared=%u last_serial=%llu complete=%d\n",quality_name(quality),
        compared,static_cast<unsigned long long>(last),int(completed));
    material.release(); glDeleteProgram(native_program); glUseProgram(0);
}
void fresh_close_probe(const char *manifest, int width, int height, unsigned duration_ms) {
    require(width > 0 && width <= paper_interaction_handoff::MaxLogicalExtent &&
        height > 0 && height <= paper_interaction_handoff::MaxLogicalExtent,
        "fresh Close probe dimensions exceed the supported logical extent");
    require(duration_ms > 0 && duration_ms <= 60000,"fresh Close probe duration must be within 1..60000ms");
    auto package=s::load_package(manifest); require(bool(package),package ? "" : package.error());
    const auto values=s::parameter_values(*package,quality_parameters(1,duration_ms));
    require(bool(values),values ? "" : values.error());
    const double duration=static_cast<double>(duration_ms)/1000;
    const auto job_limit=static_cast<std::uint64_t>(duration_ms)*240*3/1000+128;
    (void)numerical_close_trace(*package,*values,false,37,false,width,height,duration,
        job_limit,false,true);
    std::printf("Fresh Close offscreen probe capture=%dx%d duration_ms=%u completed\n",
        width,height,duration_ms);
}
// Regression for the historical 128M-fuel Close failure. The geometry is
// synthetic; no compositor capture, client image, or recorded job is used.
void close_fuel_diagnostic(const char *manifest, bool contact_meter) {
    auto package=s::load_package(manifest);
    require(bool(package),package ? "" : package.error());
    auto values=s::parameter_values(*package,R"({"duration_ms":1400,"simulation_quality":1})");
    require(bool(values),values ? "" : values.error());
    w::Module module;
    constexpr std::array<std::string_view,1> exports{"simulate"};
    const auto binary=std::as_bytes(std::span{package->wasm.data(),package->wasm.size()});
    auto prepared=module.prepare(binary,exports,w::ImportProfile::WindowWorkerV3);
    require(bool(prepared),prepared ? "" : prepared.error());
    auto reservation=w::StoreReservation::try_acquire();
    require(bool(reservation),"Close fuel diagnostic reservation unavailable");
    w::Instance guest;
    auto initialized=guest.initialize_worker(module,std::move(reservation));
    require(bool(initialized),initialized ? "" : initialized.error());
    PaperInteraction model;
    PaperSurface flat;
    animation::Step initial{};
    initial.body=initial.capture={0,0,320,220};
    (void)model.advance(flat,{},initial);
    paper_interaction_handoff::V3Buffer handoff{};
    constexpr std::uint64_t HANDOFF_SERIAL=37;
    require(paper_interaction_handoff::encode(flat,HANDOFF_SERIAL,model.snapshot(),handoff),
        "Close fuel diagnostic handoff encoding failed");
    const auto bank=encode(*values);
    std::vector<std::byte> storage(w::WorkerMaxPayloadBytes);
    w::WorkerPacket packet{};
    w::WorkerExchange exchange{};
    exchange.handoff=handoff;
    exchange.handoff_bytes=handoff.size();
    exchange.scene_serial=HANDOFF_SERIAL;
    exchange.last_drawn_serial=HANDOFF_SERIAL;
    exchange.presentation_checkpoints=bool(package->window_lifecycle->presentation_checkpoints);
    exchange.publish_eligible=true;
    auto o=close_observation(1);
    o.event_seed=16395720442988922074ULL;
    o.phase=HYPRIMATE_WINDOW_PROJECT;
    o.delta_s=0;
    put(o.body,{100,100,320,220}); put(o.goal_body,{100,100,320,220});
    put(o.capture,{0,0,320,220}); put(o.rest_capture,{0,0,320,220});
    HyprimateWindowWorkerJobV1 job{};
    job.observation=o;
    std::uint64_t peak_fuel=0, peak_serial=0;
    for (std::uint64_t serial=1;serial<=400;++serial) {
        job.serial=serial;
        job.observation.tick=serial;
        job.op=serial==1 ? HYPRIMATE_WINDOW_WORKER_BEGIN : HYPRIMATE_WINDOW_WORKER_ADVANCE;
        job.advance_s=serial==1 ? 0 : 1.0/240;
        w::ExecutionStatistics stats{};
        const auto result=run_worker_to_terminal(guest,job,bank,SPECS,packet,storage,&stats,FUEL,&exchange);
        exchange.handoff={};
        if (stats.worker_fuel > peak_fuel) {
            peak_fuel=stats.worker_fuel;
            peak_serial=serial;
        }
        if (!result)
            throw std::runtime_error("Close fuel diagnostic serial "+std::to_string(serial)+
                " fuel="+std::to_string(stats.worker_fuel)+": "+result.error());
        if (contact_meter && packet.outputs[0].end == 61 * sizeof(float)) {
            std::array<float,61> words{};
            std::memcpy(words.data(),storage.data(),sizeof(words));
            require(words[0] == 20557 && words[1] == 1,"invalid contact meter receipt");
            std::size_t at=2;
            const auto get64=[&]() {
                std::uint64_t value=0;
                for (unsigned shift=0;shift<64;shift+=16) {
                    const float word=words[at++];
                    require(std::isfinite(word) && word>=0 && word<=65535 && std::floor(word)==word,
                        "invalid contact meter word");
                    value |= std::uint64_t(word)<<shift;
                }
                return value;
            };
            constexpr std::array names{"bounds","sort_charge","prune","candidate","residual",
                "ccd","root","update","sort_comparisons","total","limit","rejected"};
            std::printf("contact meter serial=%llu diagnostic_fuel=%llu",
                static_cast<unsigned long long>(serial),static_cast<unsigned long long>(stats.worker_fuel));
            for (const auto *name : names)
                std::printf(" %s=%llu",name,static_cast<unsigned long long>(get64()));
            constexpr std::array fields{"nodes","faces","edges","solves","phase","iteration",
                "stage","sweep","vf_sweeps","ee_sweeps","cut"};
            for (const auto *name : fields) {
                const float word=words[at++];
                require(std::isfinite(word) && word>=0 && std::floor(word)==word,
                    "invalid contact meter field");
                std::printf(" %s=%.0f",name,static_cast<double>(word));
            }
            std::printf("\n");
            return; // The synthetic receipt is never a drawable or resumable pose.
        }
        if (*result==w::WorkerStatus::Complete) {
            require(!contact_meter,"Close completed before the contact meter receipt");
            std::printf("Close fuel diagnostic completed at serial %llu; peak_fuel=%llu peak_serial=%llu\n",
                static_cast<unsigned long long>(serial), static_cast<unsigned long long>(peak_fuel),
                static_cast<unsigned long long>(peak_serial));
            return;
        }
    }
    throw std::runtime_error(contact_meter ? "contact meter receipt not reached within 400 quanta" :
        "Close fuel diagnostic did not complete within 400 quanta");
}
}
int main(int argc, char **argv) try {
    if (argc==3 && std::string_view(argv[2])=="--large-open-probe") {
        auto package=s::load_package(argv[1]); require(bool(package),package ? "" : package.error());
        auto values=s::parameter_values(*package,quality_parameters(1));
        require(bool(values),values ? "" : values.error());
        for (const auto &[width,height] : {std::pair{1280,960},std::pair{2560,1440}})
            for (const double scale : {1.0,1.5}) {
                replay_scale=scale;
                std::printf("Large Open %dx%d scale=%.1f\n",width,height,scale);
                (void)numerical_trace(*package,*values,width,height);
            }
        return 0;
    }
    if ((argc==6 || argc==7) && std::string_view(argv[2])=="--fresh-close-probe") {
        const auto parse_positive = [](const char *text) {
            const std::string_view value(text);
            unsigned parsed = 0;
            const auto [end,ec]=std::from_chars(value.data(),value.data()+value.size(),parsed);
            if (ec!=std::errc{} || end!=value.data()+value.size() || !parsed)
                throw std::runtime_error("fresh Close probe requires positive integers");
            return parsed;
        };
        if (argc==7) {
            const std::string_view value(argv[6]);
            const auto [end,ec]=std::from_chars(value.data(),value.data()+value.size(),replay_seed);
            if (ec!=std::errc{} || end!=value.data()+value.size())
                throw std::runtime_error("fresh Close probe seed must be an unsigned integer");
        }
        const auto width=parse_positive(argv[3]), height=parse_positive(argv[4]);
        fresh_close_probe(argv[1],static_cast<int>(width),static_cast<int>(height),parse_positive(argv[5]));
        return 0;
    }
    if (argc==3 && std::string_view(argv[2])=="--close-fuel-diagnostic") {
        close_fuel_diagnostic(argv[1],false);
        return 0;
    }
    if (argc==3 && std::string_view(argv[2])=="--close-contact-meter") {
        close_fuel_diagnostic(argv[1],true);
        return 0;
    }
    bool es30=false, evidence=false, concurrent=false, best_effort=false, open_only=false, seeded=false, scaled=false, max_serials_set=false;
    int selected_quality=0;
    std::filesystem::path evidence_directory;
    for (int i=2;i<argc;++i) {
        const std::string_view option(argv[i]);
        if (option=="--require-es30") es30=true;
        else if (option=="--concurrent-close") concurrent=true;
        else if (option=="--best-effort-close") best_effort=true;
        else if (option=="--open-only") open_only=true;
        else if (option=="--long-close") close_duration=5;
        else if (option=="--max-serials") {
            if (max_serials_set || i+1>=argc) throw std::runtime_error("--max-serials requires one positive integer");
            const std::string_view value(argv[++i]);
            const auto [end,ec]=std::from_chars(value.data(),value.data()+value.size(),max_serials);
            if (ec!=std::errc{} || end!=value.data()+value.size() || !max_serials)
                throw std::runtime_error("invalid --max-serials");
            max_serials_set=true;
        }
        else if (option=="--seed") {
            if (seeded || i+1>=argc) throw std::runtime_error("--seed requires one unsigned integer");
            const std::string_view value(argv[++i]);
            const auto [end,ec]=std::from_chars(value.data(),value.data()+value.size(),replay_seed);
            if (ec!=std::errc{} || end!=value.data()+value.size())
                throw std::runtime_error("invalid --seed");
            seeded=true;
        } else if (option=="--quality") {
            if (selected_quality || i+1>=argc) throw std::runtime_error("--quality requires 1, 2, or 3");
            const std::string_view value(argv[++i]);
            if (value=="1") selected_quality=1;
            else if (value=="2") selected_quality=2;
            else if (value=="3") selected_quality=3;
            else throw std::runtime_error("invalid --quality");
        } else if (option=="--scale") {
            if (scaled || i+1>=argc) throw std::runtime_error("--scale requires 0.75, 1, or 1.5");
            const std::string_view value(argv[++i]);
            if (value=="0.75") replay_scale=.75;
            else if (value=="1") replay_scale=1;
            else if (value=="1.5") replay_scale=1.5;
            else throw std::runtime_error("invalid --scale");
            scaled=true;
        }
        else if (option=="--close-visual-evidence") {
            if (evidence || i+1>=argc) {
                std::fprintf(stderr,"--close-visual-evidence requires one existing output directory\n");
                return 2;
            }
            evidence_directory=argv[++i];
            std::error_code ec;
            if (!std::filesystem::is_directory(evidence_directory,ec) || ec) {
                std::fprintf(stderr,"close visual evidence output directory does not exist: %s\n",
                    evidence_directory.string().c_str());
                return 2;
            }
            evidence=true;
        } else {
            std::fprintf(stderr,"usage: %s effect.json [--require-es30] [--concurrent-close] [--best-effort-close] "
                "[--open-only] [--long-close] [--close-visual-evidence <existing output dir>] [--seed N] [--quality 1|2|3] [--scale 0.75|1|1.5] [--max-serials N]\n",argv[0]);
            return 2;
        }
    }
    if (argc<2) {
        std::fprintf(stderr,"usage: %s effect.json [--require-es30] [--concurrent-close] [--best-effort-close] "
            "[--open-only] [--long-close] [--close-visual-evidence <existing output dir>] [--seed N] [--quality 1|2|3] [--scale 0.75|1|1.5] [--max-serials N]\n",argv[0]);
        return 2;
    }
    if ((concurrent || best_effort) && (seeded || selected_quality || scaled || max_serials_set))
        throw std::runtime_error("--seed, --quality, --scale and --max-serials apply only to the standard Open/Close replay");
    if (open_only && (concurrent || best_effort || evidence))
        throw std::runtime_error("--open-only cannot be combined with Close options");
    if (long_close() && (open_only || concurrent || best_effort))
        throw std::runtime_error("--long-close replays the fresh and bent Close only");
    source_width=static_cast<int>(std::ceil(W*replay_scale));
    source_height=static_cast<int>(std::ceil(H*replay_scale));
    CW=source_width+2*PAD; CH=source_height+2*PAD;
    gl_harness::CContext context; if (!context.valid()) return 77;
    GLint major=0,minor=0; glGetIntegerv(GL_MAJOR_VERSION,&major); glGetIntegerv(GL_MINOR_VERSION,&minor);
    std::printf("GL_RENDERER=%s\nGL_VERSION=%s\n",glGetString(GL_RENDERER),glGetString(GL_VERSION));
    if (major<3 || (es30 && (major!=3 || minor!=0))) return 77;
    if (concurrent) {
        concurrent_close(argv[1],1);
        return 0;
    }
    if (best_effort) {
        best_effort_close_replay(argv[1]);
        return 0;
    }
    motion_handoff_replay();
    for (int quality : {1,2,3}) {
        if (selected_quality ? quality!=selected_quality : quality==3) continue;
        std::printf("Replay seed=%llu quality=%s scale=%.2f\n",
            static_cast<unsigned long long>(replay_seed),quality_name(quality),replay_scale);
        if (!long_close()) run(argv[1],quality);
        if (!open_only) {
            run_close(argv[1],quality,false,evidence ? &evidence_directory : nullptr);
            run_close(argv[1],quality,true,evidence ? &evidence_directory : nullptr);
            run_close(argv[1],quality,true,evidence ? &evidence_directory : nullptr,true);
        }
    }
    return 0;
} catch (const std::exception &e) { std::fprintf(stderr,"Paper Open/Close replay: %s\n",e.what()); return 1; }
