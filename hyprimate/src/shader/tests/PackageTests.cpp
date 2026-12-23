#include "../Package.hpp"

#include <array>
#include <cstdlib>
#include <bit>
#include <limits>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unistd.h>

#include <nlohmann/json.hpp>
#include <png.h>

#include "../../wasm/WasmRuntime.hpp"
using namespace hyprimate::shader;
namespace compute = hyprimate::compute;
using Json = nlohmann::json;
namespace {
void check(bool condition, const char *message) { if (!condition) throw std::runtime_error(message); }
struct Fixture {
    std::filesystem::path directory;
    Fixture() {
        auto pattern=(std::filesystem::temp_directory_path()/"hyprimate-package-XXXXXX").string();
        char *result=mkdtemp(pattern.data());
        check(result,"mkdtemp");directory=result;
        file("simple.frag","layout(location=0) out vec4 color; void main() { color=hypr_sample_source(hypr_uv); }\n");
        file("custom.vert","out vec2 hypr_uv; out vec4 nextPosition; void main() { hypr_uv=vec2(0.0); nextPosition=vec4(0.0); gl_Position=vec4(0.0); }\n");
    }
    ~Fixture() { std::error_code error;std::filesystem::remove_all(directory,error); }
    void file(const char *name,const std::string &contents) {
        std::ofstream stream(directory/name,std::ios::binary);stream.write(contents.data(),contents.size());check(bool(stream),"write fixture");
    }
    std::expected<Package,std::string> load(const Json &json) { return raw(json.dump()); }
    std::expected<Package,std::string> raw(const std::string &json) {file("effect.json",json);return load_package((directory/"effect.json").string());}
    void png() {
        png_image image{};image.version=PNG_IMAGE_VERSION;image.width=2;image.height=1;image.format=PNG_FORMAT_RGBA;
        const std::array<unsigned char,8> pixels{255,64,0,128,0,255,0,255};
        png_alloc_size_t size=0;
        check(png_image_write_to_memory(&image,nullptr,&size,0,pixels.data(),0,nullptr),"size PNG");
        std::string data(size,'\0');
        check(png_image_write_to_memory(&image,data.data(),&size,0,pixels.data(),0,nullptr),"encode PNG");
        data.resize(size);file("art.png",data);png_image_free(&image);
    }
};
Json minimal() {return {{"version",1},{"fragment","simple.frag"}};}
Json raster(const char *name,const char *phase,const char *output) {
    return {{"name",name},{"phase",phase},{"fragment","simple.frag"},{"outputs",Json::array({output})}};
}
void shorthand_and_abi() {
    Fixture f;f.file("math.glsl","float user_helper(float x) { return x*x; }\n");
    auto j=minimal();j["helpers"]={"math.glsl"};j["bounds"]={0.1,0.2,0.3,0.4};
    auto p=f.load(j);check(bool(p),"minimal load");
    check(p->supports(Event::Open) && p->supports(Event::Close) && !p->supports(Event::Move),"default events");
    check(p->bounds == std::array<float,4>{0.1F,0.2F,0.3F,0.4F},
        "capture-relative expanded bounds retain each edge");
    j["events"]={"wallpaper","resize","move","workspace"};check(bool(f.load(j)),"declared future events supported");
}
void strict_schema() {
    Fixture f;
    for(auto j : {Json{{"fragment","simple.frag"}}, Json{{"version",3},{"fragment","simple.frag"}}, Json{{"version",1.0},{"fragment","simple.frag"}},Json{{"version",1},{"fragment","simple.frag"},{"unsupported",true}}})check(!f.load(j),"reject invalid root");
    check(!f.raw("{\"version\":1,\"version\":1,\"fragment\":\"simple.frag\"}"),"duplicate keys");
    check(!f.raw(std::string(65537,' ')),"manifest size bound");
    auto j=minimal();j["passes"]=Json::array();check(!f.load(j),"exclusive shorthand");
    j=minimal();j["fragment"]=".";check(!f.load(j),"shader input must be a regular file");
    j=minimal();j["events"]={"open","open"};check(!f.load(j),"duplicate events");
    j["events"]=Json::array();check(!f.load(j),"empty events");
    j=minimal();j["bounds"]={0,0,-0.1,0};check(!f.load(j),"negative bounds");
    j["bounds"]={0,0,2.1,0};check(!f.load(j),"large bounds");
    f.file("simple.frag","// legal comment\n#version 300 es\nvoid main() {}\n");check(!f.load(minimal()),"version forbidden in body");
    f.file("simple.frag","#extension GL_EXT_shader_framebuffer_fetch : require\nvoid main() {}\n");
    check(!f.load(minimal()),"extensions cannot expose undeclared host resources");
    f.file("simple.frag","#exten\\\nsion GL_EXT_shader_framebuffer_fetch : require\nvoid main() {}\n");
    check(!f.load(minimal()),"continued directives remain outside the GLES 3.0 interface");
    f.file("simple.frag",std::string(1024*1024+1,' '));check(!f.load(minimal()),"stage size bound");
    std::string nested="0";for(int i=0;i<33;++i)nested="["+nested+"]";
    check(!f.raw(nested),"nesting limit");
}
void event_capability_manifest() {
    Fixture f;
    auto manifest = minimal();
    auto plain = f.load(manifest);
    check(plain && !plain->requests_retained_close_recenter() && !plain->requires_retained_close_recenter(), "absent capability");
    check(plain && !plain->requests_live_lower_scene(Event::Open), "absent lower scene capability");
    check(plain && !plain->requires_posed_close_blur(), "absent posed close blur capability");
    manifest["event_capabilities"] = {{"version", 1}, {"close", {{"required", {"retained_close_recenter"}}, {"optional", Json::array()}}}};
    auto required = f.load(manifest);
    check(required && required->requests_retained_close_recenter() && required->requires_retained_close_recenter(), "required close capability");
    manifest["event_capabilities"]["close"]["required"] = Json::array();
    manifest["event_capabilities"]["close"]["optional"] = {"retained_close_recenter"};
    auto optional = f.load(manifest);
    check(optional && optional->requests_retained_close_recenter() && !optional->requires_retained_close_recenter(), "optional close capability");
    auto bad = manifest;
    bad["event_capabilities"]["version"] = 2;
    check(!f.load(bad), "unknown capability version");
    bad = manifest; bad["events"] = {"open"};
    check(!f.load(bad), "capability event absent");
    bad = manifest; bad["event_capabilities"]["open"] = bad["event_capabilities"]["close"];
    check(!f.load(bad), "capability on wrong event");
    bad = manifest; bad["event_capabilities"]["close"]["optional"] = {"unknown"};
    check(!f.load(bad), "unknown capability");
    bad = manifest; bad["event_capabilities"]["close"]["required"] = {"retained_close_recenter"};
    check(!f.load(bad), "capability duplicated across lists");
    bad = manifest; bad["event_capabilities"]["close"]["optional"] = {"retained_close_recenter", "retained_close_recenter"};
    check(!f.load(bad), "capability duplicated within list");
    bad = manifest; bad["event_capabilities"]["close"]["other"] = Json::array();
    check(!f.load(bad), "unknown capability field");
    if (optional) {
        auto invalid = *optional;
        invalid.event_capabilities->version = 2;
        check(!validate_package(invalid), "programmatic unknown version");
        invalid = *optional;
        invalid.event_capabilities->events.push_back(invalid.event_capabilities->events.front());
        check(!validate_package(invalid), "programmatic duplicate event declaration");
        invalid = *optional;
        invalid.window_lifecycle.emplace();
        invalid.window_lifecycle->close_placement = WindowClosePlacement::Recenter;
        check(!validate_package(invalid), "legacy recenter conflicts with capability");
    }
}
void depth_attachment_contract() {
    Fixture f;
    auto v2 = Json{{"version", 2}, {"textures", {{"scene", {{"lifetime", "transient"}}}}},
        {"passes", Json::array({
            {{"name", "opaque"}, {"phase", "render"}, {"fragment", "simple.frag"},
                {"outputs", Json::array({"scene"})}, {"depth_test", "less_equal"},
                {"depth_attachment", {{"name", "scene_depth"}}}},
            {{"name", "transparent"}, {"phase", "render"}, {"fragment", "simple.frag"},
                {"outputs", Json::array({"scene"})}, {"clear", false},
                {"depth_test", "less_equal"},
                {"depth_attachment", {{"name", "scene_depth"}, {"load", "load"},
                    {"write", false}}}},
            {{"name", "present"}, {"phase", "render"}, {"fragment", "simple.frag"},
                {"outputs", Json::array({"output"})}},
        })}};
    auto package = f.load(v2);
    check(bool(package), "same-phase shared depth load follows clear");
    check(package->passes[0].depth_attachment ==
        std::optional<DepthAttachmentOptions>{DepthAttachmentOptions{"scene_depth", true, true}},
        "depth attachment defaults clear and write");
    check(package->passes[1].depth_attachment ==
        std::optional<DepthAttachmentOptions>{DepthAttachmentOptions{"scene_depth", false, false}},
        "depth attachment loads without writing");

    auto bad = v2;
    bad["passes"][0]["depth_attachment"]["load"] = "load";
    check(!f.load(bad), "depth attachment cannot load before a clear");
    bad = v2;
    bad["passes"][0].erase("depth_test");
    check(!f.load(bad), "private raster depth requires explicit depth test");
    bad = v2;
    bad["passes"][0]["phase"] = "update";
    check(!f.load(bad), "depth load cannot cross phase boundary");
    bad = v2;
    bad["version"] = 1;
    check(!f.load(bad), "v1 rejects private depth attachment");
    bad = v2;
    bad["passes"][0]["depth_attachment"] = {{"name", "scene_depth"}, {"load", "clear"}};
    bad["passes"][0]["depth_attachment"]["unknown"] = true;
    check(!f.load(bad), "depth attachment options are strict");
    auto explicit_clear = v2;
    explicit_clear["passes"][0]["depth_attachment"]["load"] = "clear";
    package = f.load(explicit_clear);
    check(bool(package) && package->passes[0].depth_attachment->clear,
        "explicit depth clear load option");
    bad = v2;
    bad["passes"][0]["depth_attachment"]["load"] = "preserve";
    check(!f.load(bad), "depth load option is constrained");
    bad = v2;
    bad["passes"][0]["outputs"] = Json::array({"output"});
    check(!f.load(bad), "depth attachment cannot target borrowed compositor output");

    auto legacy = v2;
    legacy["passes"][0].erase("depth_attachment");
    legacy["passes"].erase(1); // Keep the private clear and the ordinary final presentation.
    package = f.load(legacy);
    check(bool(package) && !package->passes[0].depth_attachment,
        "legacy raster depth test remains without an attachment");
}
void parameters() {
    Fixture f;auto j=minimal();j["parameters"]={
        {"gain",{{"type","float"},{"default",1},{"min",0},{"max",2}}},
        {"count",{{"type","int"},{"default",3}}},
        {"enabled",{{"type","bool"},{"default",true}}},
        {"tint",{{"type","vec3"},{"default",{1,0.5,0}}}}};
    auto p=f.load(j);check(bool(p),"typed parameters");
    auto overrides=parameter_values(*p,"{\"gain\":1.5,\"count\":4,\"enabled\":false,\"tint\":[0,1,0]}");
    check(bool(overrides),"typed overrides");
    for (std::size_t i=0;i<p->parameters.size();++i) {
        const auto &name=p->parameters[i].name;
        const auto &resolved=(*overrides)[i];
        if(name=="gain") check(resolved.numbers[0]==1.5F,"resolved float");
        if(name=="count") check(resolved.integer==4,"resolved integer");
        if(name=="enabled") check(resolved.integer==0,"resolved bool");
        if(name=="tint") check(resolved.numbers==std::array<float,4>{0,1,0,0},"resolved vector");
    }
    for(const auto *bad:{"{\"gain\":3}","{\"count\":1.5}","{\"enabled\":1}","{\"tint\":[1,0]}","{\"other\":0}","{\"gain\":1,\"gain\":2}","[]"})check(!parameter_values(*p,bad),"reject invalid override");
    f.file("simple.frag","uniform float gain; void main() {}\n");check(!f.load(j),"reject parameter redeclaration");
    f.file("simple.frag","// uniform float gain;\nvoid main() {}\n");check(bool(f.load(j)),"ignore commented declaration");
    j["parameters"]["gl_bad"]={{"type","float"},{"default",0}};check(!f.load(j),"reject reserved name");
}
void precision_and_transient_initialization() {
    Fixture f;
    auto j=minimal();
    j["parameters"]={{"count",{{"type","int"},{"default",16777216},{"min",16777217}}}};
    check(!f.load(j),"integer minimum does not round down beyond float precision");
    j["parameters"]["count"]["default"]=16777217;
    auto p=f.load(j);
    check(bool(p),"exact large integer default");
    check(!parameter_values(*p,"{\"count\":16777216}"),"integer override below exact minimum");
    j["parameters"]={{"gain",{{"type","float"},{"default",0.3},{"max",0.3}}}};
    check(bool(f.load(j)),"float bounds share float parameter representation");

    j={{"version",1},{"textures",{{"scratch",{{"lifetime","transient"}}}}},
        {"passes",Json::array({raster("partial","render","scratch"),raster("present","render","output")})}};
    j["passes"][0]["clear"]=false;
    j["passes"][0]["blend"]="premultiplied";
    j["passes"][1]["inputs"]={{"scratchInput","scratch"}};
    check(!f.load(j),"first transient writer cannot preserve undefined pixels");
    j["passes"][0]["clear"]=true;
    check(bool(f.load(j)),"cleared transient output is safe to consume");
    auto preserve=raster("preserve","render","scratch");
    preserve["clear"]=false;
    preserve["blend"]="premultiplied";
    j["passes"].insert(j["passes"].begin()+1,preserve);
    check(bool(f.load(j)),"later pass can blend into initialized single storage");
    j["textures"]["scratch"]["ping_pong"]=true;
    j["passes"][0]["outputs"]={"scratch.write"};
    j["passes"][1]["outputs"]={"scratch.write"};
    j["passes"][2]["inputs"]["scratchInput"]="scratch.read";
    check(!f.load(j),"logical ping production does not initialize opposite storage");
}
void dependencies() {
    Fixture f;Json j={{"version",1},{"textures",{{"state",{{"ping_pong",true}}},{"scratch",{{"lifetime","transient"}}}}},
        {"passes",Json::array({raster("step","update","state.write"),raster("scratchpass","render","scratch"),raster("draw","render","output")})}};
    j["passes"][0]["inputs"]={{"previous","state.read"}};
    j["passes"][2]["inputs"]={{"previous","scratch"}};
    check(bool(f.load(j)), "ordered transient and persistent ping feedback");
    auto bad=j;bad["passes"][0]["outputs"]={"state.read"};check(!f.load(bad),"read side cannot be output");
    bad=j;bad["passes"][0]["outputs"]={"state.write","state.write"};check(!f.load(bad),"duplicate MRT output");
    bad=j;bad["passes"][1]["outputs"]={"state.write"};check(!f.load(bad),"render persistent writes forbidden");
    bad=j;bad["passes"][1]["inputs"]={{"previous","scratch"}};check(!f.load(bad),"transient self read");
    bad=j;bad["passes"][1]["phase"]="update";check(!f.load(bad),"transient not inherited across phases");
    bad=j;bad["passes"][0]["outputs"]={"output"};check(!f.load(bad),"output only render");
    bad=j;bad["passes"][2]["outputs"]={"output","scratch"};check(!f.load(bad),"output sole attachment");
    bad=j;bad["passes"][0]["iterations"]=33;check(!f.load(bad),"iteration limit");
    bad=j;bad["passes"][0]["phase"]="init";check(!f.load(bad),"exact initialize phase");
    bad=j;bad["textures"]["state"]["ping_pong"]=false;bad["passes"][0]["inputs"]["previous"]="state";bad["passes"][0]["outputs"]={"state"};check(!f.load(bad),"nonping feedback forbidden");
    bad=j;bad["textures"]["small"]={{"scale",0.5}};bad["passes"][0]["outputs"]={"state.write","small"};check(bool(f.load(bad)),"MRT dimensions are resolved against the actual capture");
    bad=j;bad["buffers"]={{"state",{{"bytes",16}}}};check(!f.load(bad),"resource namespace shared");
}
void mutable_texture_extents() {
    Fixture f;
    auto package = minimal();
    package["version"] = 2;
    package["textures"] = {{"large", {{"scale", {2.0, 1.0}}, {"padding", {2, 0}}}}};
    auto parsed = f.load(package);
    check(bool(parsed), "v2 accepts per-axis texture scale and padding");
    check(parsed->textures[0].size.scale == std::array<float, 2>{2, 1} &&
              parsed->textures[0].size.padding == std::array<unsigned, 2>{2, 0},
        "v2 mutable texture sizing is stored per axis");
    auto padded = package;
    padded["textures"]["large"] = {{"padding", {128, 0}}};
    auto padded_parsed = f.load(padded);
    check(padded_parsed && padded_parsed->textures[0].size.scale ==
                                std::array<float, 2>{1, 1} &&
              padded_parsed->textures[0].size.padding == std::array<unsigned, 2>{128, 0},
        "padding permits implicit unit scale and the inclusive maximum");
    for (const auto &invalid : {
             Json{{"scale", {2.01, 1.0}}},
             Json{{"scale", {0.0, 1.0}}},
             Json{{"scale", {1.0}}},
             Json{{"padding", {129, 0}}},
             Json{{"padding", {1.5, 0}}},
             Json{{"padding", {-1, 0}}},
             Json{{"width", 4}, {"height", 2}, {"padding", {1, 0}}}}) {
        auto bad = package;
        bad["textures"]["large"] = invalid;
        check(!f.load(bad), "reject invalid v2 mutable texture sizing");
    }
    auto bad = package;
    bad["version"] = 1;
    check(!f.load(bad), "v1 rejects two-axis texture sizing");
    bad["textures"]["large"] = {{"scale", 1.1}};
    check(!f.load(bad), "scalar texture scale remains at most one");
    bad["textures"]["large"] = {{"padding", {1, 0}}};
    check(!f.load(bad), "v1 rejects texture padding");
    bad = package;
    bad["textures"]["large"] = {{"scale", 1.5}};
    check(!f.load(bad), "scalar scale above one remains invalid in v2");
}
void blend_modes() {
    Fixture f;
    constexpr std::array custom{"additive", "maximum", "destination_in", "source_in", "destination_over"};
    auto v1 = Json{{"version", 1}, {"textures", {{"scratch", {{"lifetime", "transient"}}}}},
        {"passes", Json::array({raster("accumulate", "render", "scratch"),
            raster("present", "render", "output")})}};
    for (const auto *mode : custom) {
        auto bad = v1;
        bad["passes"][0]["blend"] = mode;
        check(!f.load(bad), "v1 rejects custom blend modes");
    }

    auto v2 = v1;
    v2["version"] = 2;
    v2["passes"][0]["blend"] = "additive";
    check(bool(f.load(v2)), "v2 accepts custom blending into owned mutable texture");
    auto narrow = v2;
    narrow["textures"]["scratch"]["format"] = "r8";
    narrow["passes"][0]["blend"] = "additive";
    check(bool(f.load(narrow)), "additive blending accepts a single-channel owned texture");
    narrow["passes"][0]["blend"] = "maximum";
    check(bool(f.load(narrow)), "maximum blending accepts single-channel owned coverage");
    for (const auto *mode : {"destination_in", "source_in", "destination_over"}) {
        narrow["passes"][0]["blend"] = mode;
        check(!f.load(narrow), "alpha-dependent blend modes require an RGBA attachment");
    }
    for (const auto *mode : custom) {
        auto bad = v2;
        bad["passes"][1]["blend"] = mode;
        check(!f.load(bad), "custom blend modes cannot target borrowed output");
    }

    auto cpu = Json{{"version", 2}, {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"buffers", {{"geometry", {{"bytes", 48}, {"ping_pong", true}}}}},
        {"parameters", {{"gain", {{"type", "float"}, {"default", 0.0}}}}},
        {"passes", Json::array({
            {{"name", "update"}, {"phase", "update"}, {"cpu", "step"},
                {"parameters", Json::array({"gain"})},
                {"outputs", Json::array({"geometry.write"})}},
            raster("present", "render", "output"),
        })}};
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    for (const auto *mode : custom) {
        auto bad = cpu;
        bad["passes"][0]["blend"] = mode;
        check(!f.load(bad), "custom blend modes are not available to CPU stages");
    }
}
void assets_and_buffers() {
    Fixture f;f.png();auto j=minimal();j["textures"]={{"art",{{"path","art.png"},{"filter","linear"},{"wrap","repeat"}}}};
    j["buffers"]={{"Constants",{{"bytes",16},{"data",{1,2}}}}};
    auto p=f.load(j);check(bool(p),"PNG and float buffer load");
    check(p->textures[0].image_width==2 && p->textures[0].image[0]==255 &&
        p->textures[0].image[1]==64 && p->textures[0].image[2]==0 &&
        p->textures[0].image[3]==128, "PNG preserves translucent RGBA channels");
    float first=0;std::memcpy(&first,p->buffers[0].initial.data(),sizeof(first));check(first==1 && p->buffers[0].initial.size()==8,"float buffer encoding and unfilled tail");
    f.file("raw.bin",std::string("\x01\x00\xff",3));j["buffers"]["Constants"].erase("data");j["buffers"]["Constants"]["path"]="raw.bin";
    p=f.load(j);check(bool(p) && p->buffers[0].initial.size()==3 && p->buffers[0].initial[2]==255,"raw byte buffer");
    auto bad=j;bad["buffers"]["Constants"]["data"]={1};check(!f.load(bad),"raw and float data exclusive");
    bad=j;bad["buffers"]["Constants"]["bytes"]=2;check(!f.load(bad),"raw data larger than buffer");
    bad=j;bad["textures"]["art"]["ping_pong"]=true;check(!f.load(bad),"PNG cannot ping pong");
    bad=j;bad.erase("fragment");bad["passes"]=Json::array({raster("overwrite","update","art"),raster("draw","render","output")});check(!f.load(bad),"PNG immutable");
    f.file("art.png","not png");check(!f.load(j),"malformed PNG");
    bad=minimal();bad["buffers"]={{"big",{{"bytes",32*1024*1024},{"ping_pong",true}}},{"bigger",{{"bytes",32*1024*1024},{"ping_pong",true}}},{"extra",{{"bytes",1}}}};check(!f.load(bad),"instance storage budget");
}
void volume_assets() {
    Fixture f;
    const std::string voxels{"\x00\x11\x22\x33\x44\x55\x66\x77", 8};
    f.file("noise.r8", voxels);
    auto j = minimal();
    j["version"] = 2;
    j["textures"] = {{"volume", {{"path", "noise.r8"},
        {"volume", {{"width", 2}, {"height", 2}, {"depth", 2}}},
        {"filter", "linear"}, {"wrap", "repeat"}}}};
    auto loaded = f.load(j);
    check(bool(loaded), "load R8 volume asset");
    const auto &texture = loaded->textures.front();
    check(texture.image_width == 2 && texture.image_height == 2 && texture.image_depth == 2 &&
              texture.format == Format::R8 && texture.image.size() == voxels.size() &&
              std::equal(texture.image.begin(), texture.image.end(), voxels.begin()) &&
              texture.linear && texture.repeat,
        "volume dimensions, bytes and sampler options");
    check(bool(validate_package(*loaded)), "validate loaded R8 volume package");

    auto bad = j;
    bad["version"] = 1;
    check(!f.load(bad), "volume requires version 2");
    for (const auto &volume : {Json{{"width", 0}, {"height", 2}, {"depth", 2}},
             Json{{"width", 257}, {"height", 2}, {"depth", 2}},
             Json{{"width", 2}, {"height", 2}},
             Json{{"width", 2}, {"height", 2}, {"depth", 2}, {"format", "r8"}}}) {
        bad = j;
        bad["textures"]["volume"]["volume"] = volume;
        check(!f.load(bad), "reject malformed volume declaration");
    }
    bad = j;
    bad["textures"]["volume"]["width"] = 2;
    bad["textures"]["volume"]["volume"]["width"] = 1;
    check(!f.load(bad), "volume cannot declare 2D storage dimensions");
    f.file("noise.r8", voxels + "x");
    check(!f.load(j), "reject volume trailing bytes");
    f.file("noise.r8", voxels.substr(0, voxels.size() - 1));
    check(!f.load(j), "reject truncated volume");
    f.file("noise.r8", voxels);

    bad = j;
    bad["textures"]["volume"]["path"] = "../outside.r8";
    check(!f.load(bad), "reject volume path traversal");
    std::error_code error;
    std::filesystem::create_symlink(f.directory / "noise.r8", f.directory / "linked.r8", error);
    if (!error) {
        bad = j;
        bad["textures"]["volume"]["path"] = "linked.r8";
        check(!f.load(bad), "reject volume symlink");
    }

    bad = j;
    bad.erase("fragment");
    bad["passes"] = Json::array({raster("write-volume", "update", "volume"),
        raster("draw", "render", "output")});
    check(!f.load(bad), "volume cannot be a raster attachment");
    auto invalid = *loaded;
    invalid.textures.front().image_depth = 257;
    check(!validate_package(invalid), "programmatic volume validation enforces dimension bounds");
    invalid = *loaded;
    invalid.textures.front().image.pop_back();
    check(!validate_package(invalid), "programmatic volume validation enforces exact byte count");
    invalid = *loaded;
    invalid.version = 1;
    check(!validate_package(invalid), "programmatic volume validation requires version 2");
}

void raw_half_texture_assets() {
    Fixture f;
    std::string lut(32, '\0');
    lut[0] = '\0';
    lut[1] = '\x3c'; // little-endian binary16 1.0
    f.file("table.rgba16fle", lut);
    auto j = minimal();
    j["version"] = 2;
    j["textures"] = {{"table", {{"path", "table.rgba16fle"},
        {"raw", {{"width", 2}, {"height", 2}, {"format", "rgba16f"}}},
        {"filter", "linear"}, {"wrap", "repeat"}}}};
    auto loaded = f.load(j);
    check(bool(loaded), "load raw RGBA16F texture");
    const auto &texture = loaded->textures.front();
    check(texture.image_width == 2 && texture.image_height == 2 && texture.image_depth == 0 &&
              texture.format == Format::RGBA16F && texture.image.size() == 32 &&
              texture.image[0] == 0 && texture.image[1] == 0x3c &&
              texture.linear && texture.repeat,
        "raw texture dimensions, exact bytes, format and sampler options");
    check(bool(validate_package(*loaded)), "validate raw RGBA16F texture");

    for (const auto &conflict : {
             Json{{"volume", {{"width", 2}, {"height", 2}, {"depth", 1}}},
                 {"path", "table.rgba16fle"}},
             Json{{"format", "rgba16f"}},
             Json{{"scale", 0.5}},
             Json{{"width", 2}, {"height", 2}},
             Json{{"ping_pong", true}},
             Json{{"lifetime", "transient"}},
             Json{{"extent", "first_owner"}}}) {
        auto bad = j;
        for (auto it = conflict.begin(); it != conflict.end(); ++it)
            bad["textures"]["table"][it.key()] = it.value();
        check(!f.load(bad), "reject conflicting raw texture storage property");
    }
    auto bad = j;
    bad["textures"]["table"]["raw"]["width"] = 0;
    check(!f.load(bad), "raw texture dimensions are bounded");
    bad = j;
    bad["textures"]["table"]["raw"].erase("format");
    check(!f.load(bad), "raw texture format is required");

    f.file("table.rgba16fle", lut.substr(0, lut.size() - 1));
    check(!f.load(j), "reject truncated raw texture");
    f.file("table.rgba16fle", lut + "x");
    check(!f.load(j), "reject raw texture trailing byte");
    lut[1] = '\x7c'; // positive infinity
    f.file("table.rgba16fle", lut);
    check(!f.load(j), "reject nonfinite raw texture component");
    lut[1] = '\x3c';
    f.file("table.rgba16fle", lut);

    bad = j;
    bad.erase("fragment");
    bad["passes"] = Json::array({raster("write-table", "update", "table"),
        raster("draw", "render", "output")});
    check(!f.load(bad), "raw texture cannot be a write target");

    auto invalid = *loaded;
    invalid.textures.front().image.pop_back();
    check(!validate_package(invalid), "programmatic raw validation enforces exact byte count");
    invalid = *loaded;
    invalid.textures.front().image[1] = 0x7c;
    check(!validate_package(invalid), "programmatic raw validation rejects nonfinite components");
    invalid = *loaded;
    invalid.textures.front().format = Format::RGBA8;
    check(!validate_package(invalid), "programmatic raw validation enforces format");
}
void meshes_and_feedback() {
    Fixture f;Json j={{"version",1},{"buffers",{{"particles",{{"bytes",64},{"ping_pong",true}}}}},
        {"meshes",{{"points",{{"primitive","points"},{"count",4},{"attributes",Json::array({{{"location",0},{"buffer","particles.read"},{"components",4}}})}}}}},
        {"passes",Json::array({{{"name","integrate"},{"phase","update"},{"vertex","custom.vert"},{"mesh","points"},{"feedback",{{"buffer","particles.write"},{"varyings",{"nextPosition"}}}}},raster("draw","render","output")})}};
    j["passes"][1]["vertex"]="custom.vert";j["passes"][1]["mesh"]="points";
    check(bool(f.load(j)),"feedback buffer feeds render mesh");
    auto missing_mesh=j;missing_mesh["passes"][0].erase("mesh");
    check(!f.load(missing_mesh),"feedback requires explicit geometry");
    auto bad=j;bad["meshes"]["points"]["count"]=5;check(!f.load(bad),"attribute fetch bounds");
    bad=j;bad["meshes"]["points"]["attributes"][0]["offset"]=2;check(!f.load(bad),"float alignment");
    bad=j;bad["meshes"]["points"]["indices"]={0,1,2};check(!f.load(bad),"feedback indexed meshes forbidden");
    bad=j;bad["meshes"]["points"]["primitive"]="triangle_strip";check(!f.load(bad),"feedback strip forbidden");
    bad=j;bad["passes"][0]["phase"]="render";check(!f.load(bad),"render feedback forbidden");
    bad=j;bad["meshes"]["points"]["instances"]=4194304;check(!f.load(bad),"invocation budget");
    j["passes"].erase(j["passes"].begin());j["meshes"]["points"]["indices"]={0,1,2};check(bool(f.load(j)),"indexed raster mesh accepted");
    j["meshes"]["points"]["indices"]={0,1,4};check(!f.load(j),"index out of range");
    j["meshes"]["points"].erase("indices");j["meshes"]["points"]["count"]=100;j["meshes"]["points"]["instances"]=4;j["meshes"]["points"]["attributes"][0]["divisor"]=1;check(bool(f.load(j)),"instanced fetch uses divisor rather than vertex count");
}

void mesh_index_assets() {
    Fixture f;
    const std::string valid{"\x02\0\0\0\x00\0\0\0\x01\0\0\0", 12};
    f.file("grid.u32le", valid);
    auto j = minimal();
    j["version"] = 2;
    j.erase("fragment");
    j["meshes"] = {{"grid", {{"count", 4}, {"indices", {{"path", "grid.u32le"}}}}}};
    j["passes"] = Json::array({raster("draw-topology", "render", "output")});
    j["passes"][0]["mesh"] = "grid";
    const auto loaded = f.load(j);
    check(loaded && loaded->meshes[0].indices == std::vector<std::uint32_t>{2, 0, 1},
        "asset indices decode to the original uint32 order");

    auto invalid = j;
    invalid["version"] = 1;
    check(!f.load(invalid), "index assets require manifest version 2");
    invalid = j;
    invalid["meshes"]["grid"]["indices"]["path"] = "../grid.u32le";
    check(!f.load(invalid), "index assets cannot escape package directory");
    invalid = j;
    invalid["meshes"]["grid"]["instances"] = 1'500'000;
    check(!f.load(invalid), "index asset invocation budget includes instancing");
    f.file("grid.u32le", valid.substr(0, 11));
    check(!f.load(j), "index assets require aligned byte count");
    auto out_of_range = valid;
    out_of_range[3] = '\x01';
    f.file("grid.u32le", out_of_range);
    check(!f.load(j), "index assets reject any vertex index outside the mesh");
}

void environment_contracts() {
    Fixture f;
    f.file("simple.frag", "layout(location=0) out vec4 color; void main(){color=vec4(0.0);}");
    Json wallpaper = {
        {"version", 1}, {"events", {"wallpaper"}},
        {"environment", {{"original", true}, {"interactions", true}, {"settle_ms", 600},
                         {"publish", true}, {"channel", "weather"}, {"state", "height.read"}}},
        {"textures", {{"height", {{"format", "rgba8"}, {"scale", .25}, {"ping_pong", true}}}}},
        {"passes", Json::array({raster("evolve", "update", "height.write"),
                                raster("compose", "render", "output")})}};
    check(bool(f.load(wallpaper)), "wallpaper may publish and export a persistent update result");
    auto bad = wallpaper; bad["environment"]["processed"] = true;
    check(!f.load(bad), "a wallpaper cannot sample its processed output");
    bad = wallpaper; bad["environment"]["state"] = "height.write";
    check(!f.load(bad), "only committed ping sides can be exported");
    bad = wallpaper; bad["passes"][0]["phase"] = "initialize";
    check(!f.load(bad), "only update-produced resources can be exported");
    bad = wallpaper; bad["events"].push_back("move");
    check(!f.load(bad), "one package must not share a wallpaper and window scope");

    Json window = {
        {"version", 1}, {"events", {"move"}},
        {"environment", {{"processed", true}, {"channel", "weather"}, {"sample_state", true},
                         {"emit", "signal"}}},
        {"textures", {{"signal", {{"format", "rgba8"}, {"width", 1}, {"height", 1}}}}},
        {"passes", Json::array({raster("emit_signal", "update", "signal"),
                                raster("compose", "render", "output")})}};
    check(bool(f.load(window)), "window can emit and read matching state in separate phases");
    bad = window; bad["textures"]["signal"]["width"] = 2;
    check(!f.load(bad), "an emitter may not export a larger texture");
    bad = window; bad["environment"].erase("channel");
    check(!f.load(bad), "coordination cannot use an implicit channel");
}
void compute_fields_and_kernels() {
    Fixture f;
    f.file("seed.glsl", "void kernel(ivec3 id, inout float value) { value = float(id.x); }\n");
    f.file("step.glsl", "void kernel(ivec3 id, inout float a, inout float b) { a = hc_read_heat(id); b = a; }\n");
    f.file("illegal.glsl", "void kernel(ivec3 id, inout float value) { value = texture(hc_tex, vec2(0.0)).x; }\n");
    f.file("host.glsl", "void kernel(ivec3 id, inout float value) { value = hypr_wallpaper_original.x; }\n");
    f.file("oversized.glsl", std::string(1024 * 1024 + 1, ' '));
    f.file("render.frag", "layout(location=0) out vec4 color; void main(){color=texture(hypr_wallpaper_original,vec2(0.0));}\n");
    Json j = Json::parse(R"json({
        "version": 1,
        "events": ["wallpaper"],
        "environment": {"original": true},
        "parameters": {"enabled": {"type": "bool", "default": true}},
        "fields": {
            "scratch": {"type": "float", "domain": [7, 5], "lifetime": "transient"},
            "heat": {"type": "float", "domain": [7, 5], "ping_pong": true},
            "velocity": {"type": "vec2", "scale": 0.5},
            "other": {"type": "float", "domain": [7, 5]}
        },
        "passes": [
            {"name": "seed", "phase": "initialize", "kernel": "seed.glsl", "outputs": ["scratch"]},
            {"name": "evolve", "phase": "initialize", "kernel": "step.glsl",
             "inputs": {"heat": "scratch"}, "outputs": ["heat.write", "other"]},
            {"name": "present", "phase": "render", "vertex": "display.vert", "fragment": "render.frag",
             "inputs": {"heat": "heat.read"}, "outputs": ["output"]}
        ]
    })json");
    f.file("display.vert", "out vec2 hypr_uv; void main(){hypr_uv=vec2(0.0);gl_Position=vec4(0.0);}\n");
    auto loaded = f.load(j);
    check(bool(loaded), "typed fields and ordered compute passes load");
    check(loaded->fields.size() == 4 && loaded->passes[0].compute &&
            loaded->passes[0].kernel.find("kernel") != std::string::npos,
        "compute fields and kernel source survive loading");
    auto descriptor = kernel_descriptor(*loaded, loaded->passes[1]);
    check(descriptor.inputs.size() == 1 && descriptor.inputs[0].name == "heat" &&
            descriptor.inputs[0].type == compute::Type{compute::Element::Float,1} &&
            descriptor.outputs.size() == 2 && descriptor.outputs[0].type == descriptor.inputs[0].type &&
            descriptor.outputs[1].type == descriptor.inputs[0].type,
        "kernel descriptor uses typed aliases and ordered outputs");
    check(descriptor.parameters.size() == 7 && descriptor.parameters[0].name == "enabled" &&
            descriptor.parameters[0].type == compute::Type{compute::Element::Int,1} &&
            descriptor.parameters[1].name == "hypr_delta" &&
            descriptor.parameters[6].name == "hypr_seed",
        "kernel descriptor orders typed package parameters before timing uniforms");
    auto helper = compute::sample_source("heat", descriptor.inputs[0].type);
    check(bool(helper), "typed rendering helper generation");
    const auto assembled = shader_source(*loaded, loaded->passes[2].fragment, false, *helper);
    check(assembled.find("uniform sampler2D hypr_wallpaper_original") != std::string::npos &&
            assembled.find(*helper) != std::string::npos &&
            assembled.find(*helper) < assembled.find("layout(location=0)"),
        "field consumers may combine typed field helpers with host original helpers");

    auto bad = j;
    bad["fields"]["other"]["domain"] = {8,5};
    check(!f.load(bad), "compute outputs must share one domain");
    bad = j;
    bad["textures"] = {{"other", {{"width",1},{"height",1}}}};
    check(!f.load(bad), "fields share the texture resource namespace");
    bad = j;
    bad["fields"]["scratch"]["scale"] = 0.5;
    check(!f.load(bad), "field cannot declare both fixed domain and scale");
    bad = j;
    bad["passes"][1]["inputs"]["heat"] = "missing";
    check(!f.load(bad), "kernel cannot import undeclared or host resources");
    bad = j;
    bad["passes"][1]["clear"] = true;
    check(!f.load(bad), "compute passes cannot request raster clear");
    bad = j;
    bad["passes"][1]["outputs"] = {"output"};
    check(!f.load(bad), "compute passes cannot write presentation output");
    bad = j;
    bad["passes"][1]["kernel"] = "illegal.glsl";
    check(!f.load(bad), "kernel cannot use raster texture imports");
    bad = j;
    bad["passes"][1]["kernel"] = "host.glsl";
    check(!f.load(bad), "kernel cannot import host rendering resources");
    bad = j;
    bad["passes"][1]["kernel"] = "oversized.glsl";
    check(!f.load(bad), "kernel source file budget");
    Package invalid = *loaded;
    invalid.passes[1].clear = true;
    check(!validate_package(invalid), "programmatic compute pass must disable clearing");
    invalid = *loaded;
    invalid.passes[1].inputs[0].resource = {ResourceKind::Source, 0, Side::Single};
    check(!validate_package(invalid), "programmatic kernels cannot import host resources");
    invalid = *loaded;
    invalid.passes[2].outputs = {{ResourceKind::Field, 0, Side::Single}};
    check(!validate_package(invalid), "raster passes cannot write fields");
    invalid = *loaded;
    invalid.environment.state = Ref{ResourceKind::Field, 0, Side::Read};
    check(!validate_package(invalid), "programmatic fields cannot use environment export ABI");
    Package changed = *loaded;
    changed.passes[0].kernel += " ";
    check(changed != *loaded, "kernel source participates in package identity");
    bad = j;
    bad["passes"][1]["phase"] = "update";
    check(!f.load(bad), "transient field producer is scoped to its phase");

    Package programmatic = *loaded;
    programmatic.fields[0].type = {compute::Element::Float, 5};
    check(!validate_package(programmatic), "programmatic field type validation");
}
void cpu_stages() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    auto simple = minimal();
    simple["version"] = 2;
    check(bool(f.load(simple)), "v2 retains GLSL-only shorthand");
    simple["wasm"] = {{"path", "simulation.wasm"}, {"abi", 1}};
    check(!f.load(simple), "module requires CPU consumer");
    auto manifest = simple;
    manifest.erase("fragment");
    manifest["buffers"]["geometry"] = {{"bytes", 48}, {"ping_pong", true}};
    manifest["parameters"]["gain"] = {{"type", "float"}, {"default", 0.0}};
    manifest["passes"] = Json::array({
        {{"name", "update"}, {"phase", "update"}, {"cpu", "step"},
            {"parameters", Json::array({"gain"})}, {"outputs", Json::array({"geometry.write"})}},
        raster("show", "render", "output"),
    });
    check(bool(f.load(manifest)), "ordered CPU producer with declared uploads");
    auto bad = manifest;
    bad["version"] = 1;
    check(!f.load(bad), "v1 rejects module stages");
    bad = manifest;
    bad["wasm"]["abi"] = 2;
    check(!f.load(bad), "unknown CPU ABI rejected");
    bad = manifest;
    bad["wasm"]["path"] = "../simulation.wasm";
    check(!f.load(bad), "WASM cannot escape package root");
    std::filesystem::create_symlink("simulation.wasm", f.directory / "link.wasm");
    bad["wasm"]["path"] = "link.wasm";
    check(!f.load(bad), "WASM paths may not contain symlinks");
    bad = manifest;
    bad["passes"][0]["phase"] = "render";
    check(!f.load(bad), "render stages cannot advance CPU state");
    bad = manifest;
    bad["passes"][0]["outputs"] = Json::array({"geometry.read"});
    check(!f.load(bad), "CPU cannot write ping-pong read side");
    bad = manifest;
    bad["passes"][0]["parameters"] = Json::array({"gain", "gain"});
    check(!f.load(bad), "CPU parameter grants may not be duplicated");
    bad = manifest;
    bad["passes"][0]["fragment"] = "simple.frag";
    check(!f.load(bad), "CPU cannot combine stage types inside a pass");
    bad = manifest;
    bad["buffers"]["geometry"]["bytes"] = 47;
    check(!f.load(bad), "CPU uploads require whole aligned buffers");
}
void screen_layer_manifest() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    f.file("owned.frag", "layout(location=0) out vec4 color; void main(){color=vec4(1.0);}");
    Json manifest{
        {"version", 2}, {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"window_lifecycle", {{"version", 1}}},
        {"passes", Json::array({
            {{"name", "first"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "observe"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "project"}, {"phase", "update"}, {"cpu", "project"}},
            {{"name", "draw"}, {"phase", "render"}, {"fragment", "simple.frag"}, {"outputs", {"output"}}},
            {{"name", "consumer_init"}, {"phase", "initialize"}, {"cpu", "consumer_init"}},
            {{"name", "consumer_update"}, {"phase", "update"}, {"cpu", "consumer_update"}},
            {{"name", "consumer_draw"}, {"phase", "render"}, {"fragment", "owned.frag"}, {"outputs", {"output"}}},
        })},
        {"screen_layers", Json::array({{
            {"id", "marks"}, {"begin", "consumer_init"},
            {"draw", {{"begin", "consumer_draw"}, {"end", "consumer_draw"}, {"max_draws", 4}}},
            {"record", {{"stride", 8}, {"per_tick", 2}, {"lanes", Json::array({
                {{"offset", 0}, {"type", "f32"}},
                {{"offset", 4}, {"type", "u32"}, {"min", 0}, {"max", 3}},
            })}}},
        }})},
    };
    const auto loaded = f.load(manifest);
    check(bool(loaded), "valid screen layer");
    if (!loaded) return;
    const auto &layer = loaded->continuations.at(0);
    check(loaded->continuations.size() == 1 && layer.id == "marks" && layer.limits.stride == 8 &&
              layer.limits.packet_records == 2 && layer.limits.packet_bytes == 16 &&
              layer.limits.tick_records == 2 && layer.limits.tick_bytes == 16 && layer.max_draws == 4,
        "screen layer derives packet and tick limits from the record");
    check(loaded->passes.size() == 8 && loaded->passes[7].name == "consumer_draw@post_windows",
        "the draw range is declared once and duplicated per placement");
    check(layer.slices.size() == 2 && layer.slices[0].placement == ContinuationPlacement::UnderOwner &&
              layer.slices[1].placement == ContinuationPlacement::PostWindows &&
              layer.slices[0].end == layer.slices[1].begin && layer.end == layer.slices[1].end,
        "placement slices are contiguous");
    auto one = manifest;
    one["screen_layers"][0]["placements"] = Json::array({"post_windows"});
    const auto single = f.load(one);
    check(single && single->passes.size() == 7 && single->continuations[0].slices.size() == 1,
        "a single placement adds no passes");
    auto bad = manifest;
    bad["continuations"] = Json::array();
    check(!f.load(bad), "screen_layers and continuations are mutually exclusive");
    bad = manifest; bad["screen_layers"][0]["draw"]["end"] = "missing";
    check(!f.load(bad), "unknown draw pass rejected");
    bad = manifest; bad["screen_layers"][0]["record"]["per_tick"] = 0;
    check(!f.load(bad), "empty tick rejected");
    bad = manifest; bad["screen_layers"][0]["reserved"] = 0;
    check(!f.load(bad), "unknown screen layer fields rejected");
}
void continuation_manifest() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    f.file("owned.frag", "layout(location=0) out vec4 color; void main(){color=vec4(1.0);}");
    Json manifest{
        {"version", 2}, {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"window_lifecycle", {{"version", 1}}},
        {"passes", Json::array({
            {{"name", "first"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "observe"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "project"}, {"phase", "update"}, {"cpu", "project"}},
            {{"name", "draw"}, {"phase", "render"}, {"fragment", "simple.frag"}, {"outputs", {"output"}}},
            {{"name", "consumer_init"}, {"phase", "initialize"}, {"cpu", "consumer_init"}},
            {{"name", "consumer_update"}, {"phase", "update"}, {"cpu", "consumer_update"}},
            {{"name", "consumer_draw"}, {"phase", "render"}, {"fragment", "owned.frag"}, {"outputs", {"output"}}},
        })},
        {"continuations", Json::array({{
            {"version", 1}, {"id", "marks"}, {"ingress", "accepted_owner_draw"},
            {"stride", 8}, {"lanes", Json::array({
                {{"offset", 0}, {"type", "f32"}},
                {{"offset", 4}, {"type", "u32"}, {"min", 0}, {"max", 3}},
            })},
            {"packet_records", 2}, {"packet_bytes", 16}, {"tick_records", 4}, {"tick_bytes", 32},
            {"begin", "consumer_init"}, {"end", "consumer_draw"}, {"max_draws", 4},
            {"slices", Json::array({{{"placement", "post_windows"},
                {"begin", "consumer_draw"}, {"end", "consumer_draw"}}})},
        }})},
    };
    auto loaded = f.load(manifest);
    check(bool(loaded), "valid continuation declaration");
    check(loaded->continuations.size() == 1 && loaded->continuations[0].limits.stride == 8,
        "continuation layout retained");
    auto diagnostic = manifest;
    diagnostic["continuations"][0]["diagnostic_only"] = true;
    const auto diagnostic_package = f.load(diagnostic);
    check(diagnostic_package && diagnostic_package->continuations[0].diagnostic_only,
        "diagnostic-only declaration parses");
    check(diagnostic_package && *diagnostic_package != *loaded,
        "diagnostic eligibility participates in generation equality");
    diagnostic["continuations"][0]["diagnostic_only"] = 1;
    check(!f.load(diagnostic), "diagnostic-only requires a boolean");
    check(!loaded->continuations[0].observation_scope, "observation scope is opt-in");
    auto scoped = manifest;
    scoped["continuations"][0]["ingress"] = "approved_prepaint_observation";
    scoped["continuations"][0]["observation_scope"] = "current_output";
    const auto scoped_package = f.load(scoped);
    check(scoped_package && scoped_package->continuations[0].observation_scope ==
              ContinuationObservationScope::CurrentOutput,
        "current-output observation parses");
    check(scoped_package && *scoped_package != *loaded, "observation scope participates in equality");
    auto invalid_scope = scoped;
    invalid_scope["continuations"][0]["observation_scope"] = "all_outputs";
    check(!f.load(invalid_scope), "unknown observation scope rejected");
    invalid_scope = scoped;
    invalid_scope["continuations"][0]["observation_scope"] = true;
    check(!f.load(invalid_scope), "observation scope requires a string");
    invalid_scope = scoped;
    invalid_scope["continuations"][0]["ingress"] = "accepted_owner_draw";
    check(!f.load(invalid_scope), "scoped observation requires prepaint ingress");
    invalid_scope = scoped;
    invalid_scope["continuations"][0]["slices"][0]["placement"] = "under_owner";
    check(!f.load(invalid_scope), "scoped observation requires post-windows placement");
    invalid_scope = scoped;
    invalid_scope["passes"][6]["fragment"] = "simple.frag";
    check(!f.load(invalid_scope), "scoped observation cannot borrow source pixels");
    auto unscoped_prepaint = manifest;
    unscoped_prepaint["continuations"][0]["ingress"] = "approved_prepaint_observation";
    unscoped_prepaint["continuations"][0]["diagnostic_only"] = true;
    check(bool(f.load(unscoped_prepaint)), "unscoped prepaint diagnostic remains valid");
    auto wallpaper = manifest;
    wallpaper["environment"] = {{"original", true}};
    wallpaper["continuations"][0]["ingress"] = "approved_prepaint_observation";
    wallpaper["continuations"][0]["observation_scope"] = "current_output";
    wallpaper["continuations"][0]["wallpaper"] = "original";
    wallpaper["continuations"][0]["slices"][0]["placement"] = "post_wallpaper";
    const auto wallpaper_package = f.load(wallpaper);
    check(wallpaper_package && wallpaper_package->continuations[0].wallpaper ==
            ContinuationWallpaper::Original, "original wallpaper continuation is admitted explicitly");
    check(!loaded->continuations[0].wallpaper, "legacy continuation has no wallpaper capability by default");
    check(wallpaper_package && *wallpaper_package != *loaded,
        "wallpaper capability participates in package generation equality");
    if (wallpaper_package) {
        auto invalid_capability = *wallpaper_package;
        invalid_capability.environment.original = false;
        check(!validate_package(invalid_capability), "programmatic wallpaper capability requires original environment");
        invalid_capability = *wallpaper_package;
        invalid_capability.continuations[0].observation_scope.reset();
        check(!validate_package(invalid_capability), "programmatic wallpaper capability requires output scope");
        invalid_capability = *wallpaper_package;
        invalid_capability.continuations[0].slices[0].placement = ContinuationPlacement::PostWindows;
        check(!validate_package(invalid_capability), "programmatic wallpaper capability requires PostWallpaper slice");
    }
    auto invalid_wallpaper = wallpaper;
    invalid_wallpaper["continuations"][0].erase("wallpaper");
    invalid_wallpaper.erase("environment");
    invalid_wallpaper["continuations"][0].erase("observation_scope");
    invalid_wallpaper["continuations"][0]["ingress"] = "accepted_owner_draw";
    check(bool(f.load(invalid_wallpaper)), "wallpaper-free continuation remains source-free");
    invalid_wallpaper = wallpaper; invalid_wallpaper["environment"]["original"] = false;
    check(!f.load(invalid_wallpaper), "wallpaper sampling requires original environment capability");
    invalid_wallpaper = wallpaper; invalid_wallpaper["continuations"][0].erase("observation_scope");
    check(!f.load(invalid_wallpaper), "wallpaper sampling requires current-output scope");
    invalid_wallpaper = wallpaper; invalid_wallpaper["continuations"][0]["observation_scope"] = "all_outputs";
    check(!f.load(invalid_wallpaper), "wallpaper sampling rejects cross-output scope");
    invalid_wallpaper = wallpaper; invalid_wallpaper["continuations"][0]["slices"][0]["placement"] = "post_windows";
    check(!f.load(invalid_wallpaper), "wallpaper sampling requires post-wallpaper rendering");
    invalid_wallpaper = wallpaper; invalid_wallpaper["continuations"][0]["wallpaper"] = "composed_desktop";
    check(!f.load(invalid_wallpaper), "unknown wallpaper capability rejected");
    invalid_wallpaper = wallpaper; invalid_wallpaper["continuations"][0]["wallpaper"] = true;
    check(!f.load(invalid_wallpaper), "wallpaper capability requires a string");
    if (scoped_package) {
        auto invalid = *scoped_package;
        invalid.continuations[0].observation_scope = static_cast<ContinuationObservationScope>(255);
        check(!validate_package(invalid), "invalid programmatic observation scope rejected");
        invalid = *scoped_package;
        invalid.continuations[0].ingress = hyprimate::animation::PublicationKind::AcceptedOwnerDraw;
        check(!validate_package(invalid), "programmatic scope requires prepaint ingress");
    }
    auto changed = *loaded;
    changed.continuations[0].max_draws++;
    check(changed != *loaded, "continuation declarations participate in equality");
    auto bad = manifest;
    bad["continuations"][0]["lanes"][1]["offset"] = 0;
    check(!f.load(bad), "overlapping lanes rejected");
    bad = manifest; bad["continuations"][0]["lanes"][0]["type"] = "f64";
    check(!f.load(bad), "unknown lane type rejected");
    bad = manifest; bad["continuations"][0]["lanes"][0]["min"] = 0;
    check(!f.load(bad), "partial bounds rejected");
    bad = manifest; bad["continuations"][0]["packet_bytes"] = 15;
    check(!f.load(bad), "packet capacity cannot hold declared record count");
    bad = manifest; bad["continuations"][0]["tick_records"] = 1025;
    check(!f.load(bad), "tick record ceiling enforced");
    bad = manifest; bad["continuations"][0]["stride"] = 65536;
    check(!f.load(bad), "stride overflow rejected");
    bad = manifest; bad["continuations"][0]["ingress"] = "native_fallback";
    check(!f.load(bad), "undeclared ingress rejected");
    bad = manifest; bad["continuations"][0]["slices"][0]["placement"] = "popup";
    check(!f.load(bad), "unsupported placement rejected");
    bad = manifest; bad["continuations"][0]["begin"] = "missing";
    check(!f.load(bad), "unknown pass rejected");
    bad = manifest; bad["passes"][6]["fragment"] = "simple.frag";
    check(!f.load(bad), "consumer cannot borrow a window source");
    bad = manifest; bad["continuations"][0]["reserved"] = 0;
    check(!f.load(bad), "unknown declaration fields rejected");
    changed = *loaded; changed.continuations[0].lanes[1].minimum = -1;
    check(!validate_package(changed), "programmatic unsigned bound rejected");
    changed = *loaded; changed.continuations[0].limits.placements = 0;
    std::array<std::uint32_t, 4> words{std::bit_cast<std::uint32_t>(1.0F), 2,
        std::bit_cast<std::uint32_t>(-1.0F), 3};
    const auto bytes = std::as_bytes(std::span(words));
    check(valid_continuation_records(loaded->continuations[0], 2, bytes), "typed records accepted");
    check(!valid_continuation_records(loaded->continuations[0], 3, bytes), "record count rejected");
    words[0] = std::bit_cast<std::uint32_t>(std::numeric_limits<float>::quiet_NaN());
    check(!valid_continuation_records(loaded->continuations[0], 2, bytes), "NaN record rejected");
    words[0] = std::bit_cast<std::uint32_t>(std::numeric_limits<float>::infinity());
    check(!valid_continuation_records(loaded->continuations[0], 2, bytes), "infinite record rejected");
    words[0] = std::bit_cast<std::uint32_t>(1.0F); words[1] = 4;
    check(!valid_continuation_records(loaded->continuations[0], 2, bytes), "enum outside range rejected");
    check(!validate_package(changed), "programmatic placement mask checked");
}
void window_capture_projection_manifest() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    Json manifest{
        {"version", 2}, {"events", {"open", "close"}},
        {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"parameters", {
            {"model", {{"type", "vec2"}, {"default", {0, 0}}}},
            {"history", {{"type", "int"}, {"default", 0}}},
            {"output_value", {{"type", "float"}, {"default", 0}}}}},
        {"window_lifecycle", {{"version", 1}, {"capture_projection", {
            {"project", "capture_project"}, {"model_parameters", {"model"}},
            {"history_parameters", {"history"}}}}}},
        {"passes", Json::array({
            {{"name", "first"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "second"}, {"phase", "update"}, {"cpu", "observe"}, {"parameters", {"model"}}},
            {{"name", "third"}, {"phase", "update"}, {"cpu", "project"}, {"parameters", {"output_value"}}},
            raster("draw", "render", "output"),
        })},
    };
    auto loaded = f.load(manifest);
    check(bool(loaded), "capture projection manifest accepted");
    const auto &capture = *loaded->window_lifecycle->capture_projection;
    check(capture.project == "capture_project" &&
              loaded->parameters[capture.model_parameters.at(0)].name == "model" &&
              loaded->parameters[capture.history_parameters.at(0)].name == "history",
        "capture parameter names resolve to typed indices");
    auto bad = manifest;
    bad["window_lifecycle"]["capture_projection"].erase("project");
    check(!f.load(bad), "capture project required");
    bad = manifest;
    bad["window_lifecycle"]["capture_projection"].erase("history_parameters");
    check(!f.load(bad), "capture history list required");
    bad = manifest;
    bad["window_lifecycle"]["capture_projection"]["model_parameters"] = {"missing"};
    check(!f.load(bad), "unknown capture parameter rejected");
    bad["window_lifecycle"]["capture_projection"]["model_parameters"] = {"model", "model"};
    check(!f.load(bad), "duplicate capture model rejected");
    bad = manifest;
    bad["window_lifecycle"]["capture_projection"]["history_parameters"] = {"model"};
    check(!f.load(bad), "overlapping model and history rejected");
    bad["window_lifecycle"]["capture_projection"]["history_parameters"] = {"output_value"};
    check(!f.load(bad), "overlapping history and project output rejected");
    bad = manifest;
    bad["passes"][2]["parameters"] = {"model"};
    check(!f.load(bad), "overlapping model and project output rejected");
    bad = manifest;
    bad["passes"][1].erase("parameters");
    check(!f.load(bad), "missing observe model write rejected");
    bad = manifest;
    bad["passes"][1]["parameters"] = {"model", "history"};
    check(!f.load(bad), "extra observe write rejected");
    bad = manifest;
    bad["window_lifecycle"]["worker"] = {{"version", 1}};
    check(!f.load(bad), "capture worker rejected");
    bad = manifest;
    bad["buffers"]["geometry"] = {{"bytes", 48}};
    bad["passes"][2]["outputs"] = {"geometry"};
    check(!f.load(bad), "capture CPU buffer output rejected");
    bad["passes"][2].erase("outputs");
    bad["passes"][0]["outputs"] = {"geometry"};
    check(!f.load(bad), "capture CPU initialize buffer output rejected");
    bad = manifest;
    bad["window_lifecycle"].erase("capture_projection");
    check(!f.load(bad), "legacy observe cannot write parameters");
    bad["passes"][1].erase("parameters");
    const auto legacy = f.load(bad);
    check(legacy && !legacy->window_lifecycle->capture_projection,
        "legacy lifecycle remains accepted without capture");
    auto invalid = *loaded;
    invalid.window_lifecycle->capture_projection->model_parameters.push_back(MAX_PARAMETERS);
    check(!validate_package(invalid), "programmatic invalid capture index rejected");
}

void window_lifecycle_manifest() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    f.file("lifecycle.frag",
        "layout(location=0) out vec4 color; void main() { color=hypr_sample_source(hypr_uv); }\n");
    auto manifest = Json{
        {"version", 2},
        {"events", {"open", "move", "resize", "close"}},
        {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"buffers", {{"geometry", {{"bytes", 48}}}}},
        {"window_lifecycle", {{"version", 1}}},
        {"passes", Json::array({
            {{"name", "first"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "second"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "third"}, {"phase", "update"}, {"cpu", "project"},
                {"outputs", Json::array({"geometry"})}},
            {{"name", "draw"}, {"phase", "render"}, {"fragment", "lifecycle.frag"},
                {"outputs", Json::array({"output"})}},
        })},
    };
    auto loaded = f.load(manifest);
    auto posed = manifest;
    posed["blur_mask"] = true;
    posed["event_capabilities"] = {{"version", 1}, {"close", {{"required", {"posed_close_blur"}}}}};
    auto posed_required = f.load(posed);
    check(posed_required && posed_required->requires_posed_close_blur(), "required posed close blur");
    posed["event_capabilities"]["close"] = {{"optional", {"posed_close_blur"}}};
    auto posed_optional = f.load(posed);
    check(posed_optional && !posed_optional->requires_posed_close_blur(), "optional posed close blur");
    auto bad_posed = posed;
    bad_posed["window_lifecycle"]["close_placement"] = "fixed";
    bad_posed["window_lifecycle"]["close_blur"] = "posed";
    check(bool(f.load(bad_posed)), "explicit fixed posed close blur");
    bad_posed = posed; bad_posed["event_capabilities"]["open"] = bad_posed["event_capabilities"]["close"];
    bad_posed["event_capabilities"].erase("close");
    check(!f.load(bad_posed), "posed close blur rejects wrong event");
    bad_posed = posed; bad_posed.erase("blur_mask");
    check(!f.load(bad_posed), "posed close blur requires mask");
    bad_posed = posed; bad_posed["window_lifecycle"]["close_blur"] = "native_unwarped";
    check(!f.load(bad_posed), "posed close blur rejects unwarped blur");
    bad_posed = posed; bad_posed["window_lifecycle"]["close_placement"] = "recenter";
    check(!f.load(bad_posed), "posed close blur rejects legacy recenter");
    bad_posed = posed; bad_posed["window_lifecycle"]["worker"] = {{"version", 3}};
    check(!f.load(bad_posed), "posed close blur rejects worker");
    bad_posed = posed; bad_posed.erase("window_lifecycle");
    check(!f.load(bad_posed), "posed close blur requires lifecycle");
    for (const char *list : {"required", "optional"}) {
        bad_posed = posed;
        bad_posed["event_capabilities"]["close"][list].push_back("retained_close_recenter");
        check(!f.load(bad_posed), "posed close blur conflicts with retained recenter");
    }
    bad_posed = posed; bad_posed["event_capabilities"]["close"]["required"] = {"posed_close_blur"};
    check(!f.load(bad_posed), "posed close blur duplicate across lists");
    bad_posed = posed; bad_posed["event_capabilities"]["close"]["optional"] = {"posed_close_blur", "posed_close_blur"};
    check(!f.load(bad_posed), "posed close blur duplicate within list");
    if (posed_required) {
        auto invalid = *posed_required;
        invalid.version = 1;
        check(!validate_package(invalid), "posed close blur requires v2");
        invalid = *posed_required; invalid.window_lifecycle->worker_version = 3;
        check(!validate_package(invalid), "programmatic posed close blur rejects worker");
    }
    auto lower_scene = manifest;
    lower_scene["event_capabilities"] = {{"version", 1},
        {"open", {{"optional", {"live_lower_scene"}}}},
        {"move", {{"optional", {"live_lower_scene"}}}}};
    auto lower_package = f.load(lower_scene);
    check(lower_package && lower_package->requests_live_lower_scene(Event::Open) &&
        lower_package->requests_live_lower_scene(Event::Move) &&
        !lower_package->requests_live_lower_scene(Event::Close) &&
        !lower_package->requests_live_lower_scene(Event::Resize), "optional lower scene per event");
    auto invalid_lower = lower_scene;
    invalid_lower["event_capabilities"]["open"]["required"] = {"live_lower_scene"};
    check(!f.load(invalid_lower), "required lower scene is unsupported");
    invalid_lower = lower_scene;
    invalid_lower["event_capabilities"]["close"] = {{"optional", {"live_lower_scene"}}};
    check(!f.load(invalid_lower), "close lower scene is unsupported");
    invalid_lower = lower_scene;
    invalid_lower["event_capabilities"]["resize"] = {{"optional", {"live_lower_scene"}}};
    check(!f.load(invalid_lower), "resize lower scene is unsupported");
    invalid_lower = lower_scene;
    invalid_lower["event_capabilities"]["open"]["optional"] = {"live_lower_scene", "live_lower_scene"};
    check(!f.load(invalid_lower), "duplicate lower scene capability");
    invalid_lower = lower_scene; invalid_lower.erase("window_lifecycle");
    check(!f.load(invalid_lower), "lower scene requires a lifecycle");
    if (lower_package) {
        auto invalid = *lower_package;
        invalid.window_lifecycle->worker_version = 3;
        check(!validate_package(invalid), "lower scene rejects worker lifecycle");
        invalid = *lower_package; invalid.version = 1;
        check(!validate_package(invalid), "lower scene requires v2 package");
    }
    check(loaded && !loaded->window_lifecycle->fuel_per_quantum, "lifecycle fuel defaults to runtime limit");
    auto conflicting = manifest;
    conflicting["event_capabilities"] = {{"version", 1}, {"close", {{"optional", {"retained_close_recenter"}}}}};
    check(bool(f.load(conflicting)), "capability accepted with fixed lifecycle placement");
    conflicting["window_lifecycle"]["close_placement"] = "recenter";
    check(!f.load(conflicting), "legacy recenter conflicts with capability in manifest");
    auto layout_manifest = manifest;
    layout_manifest["window_lifecycle"]["output_layout"] = true;
    const auto layout_package = f.load(layout_manifest);
    check(layout_package && layout_package->window_lifecycle->output_layout,
        "synchronous motion output layout parses");
    layout_manifest["window_lifecycle"]["output_layout"] = "true";
    check(!f.load(layout_manifest), "output layout requires a boolean");
    layout_manifest["window_lifecycle"]["output_layout"] = true;
    layout_manifest["events"] = {"open", "close"};
    check(!f.load(layout_manifest), "output layout requires motion event");
    if (layout_package) {
        auto invalid = *layout_package;
        invalid.window_lifecycle->worker_version = 3;
        check(!validate_package(invalid), "worker output layout rejected");
    }
    auto partial_manifest = manifest;
    partial_manifest["window_lifecycle"]["partial_close_source"] = true;
    const auto partial_package = f.load(partial_manifest);
    check(loaded && !loaded->window_lifecycle->partial_close_source && partial_package &&
        partial_package->window_lifecycle->partial_close_source && *partial_package != *loaded,
        "partial close source is an explicit lifecycle opt-in");
    partial_manifest["window_lifecycle"]["partial_close_source"] = "true";
    check(!f.load(partial_manifest), "partial close source requires a boolean");
    auto fuel_manifest = manifest;
    fuel_manifest["window_lifecycle"]["fuel_per_quantum"] = 128'000'000;
    const auto fuel_package = f.load(fuel_manifest);
    check(fuel_package && fuel_package->window_lifecycle->fuel_per_quantum == 128'000'000,
        "lifecycle fuel quantum parses at the ceiling");
    check(fuel_package && loaded && *fuel_package != *loaded, "fuel quantum participates in generation equality");
    for (const Json &value : {Json(0), Json(128'000'001), Json(-1), Json(1.5), Json("32000000")}) {
        fuel_manifest["window_lifecycle"]["fuel_per_quantum"] = value;
        check(!f.load(fuel_manifest), "invalid lifecycle fuel quantum rejected");
    }
    if (fuel_package) {
        auto invalid_fuel = *fuel_package;
        invalid_fuel.window_lifecycle->fuel_per_quantum = 0;
        check(!validate_package(invalid_fuel), "programmatic zero lifecycle fuel rejected");
        invalid_fuel.window_lifecycle->fuel_per_quantum = 128'000'001;
        check(!validate_package(invalid_fuel), "programmatic excessive lifecycle fuel rejected");
    }
    auto output_depth = manifest;
    output_depth["passes"][3]["depth_test"] = "less_equal";
    auto depth_package = f.load(output_depth);
    check(depth_package && depth_package->passes.back().depth_test == DepthTest::LessEqual &&
              validate_package(*depth_package),
        "window lifecycle accepts depth-tested private output");
    output_depth["passes"][3]["depth_attachment"] = {{"name", "not_shared"}};
    check(!f.load(output_depth), "lifecycle output cannot name or load shared depth");
    auto non_lifecycle_depth = minimal();
    non_lifecycle_depth["version"] = 2;
    non_lifecycle_depth.erase("fragment");
    non_lifecycle_depth["passes"] = Json::array({
        {{"name", "draw"}, {"phase", "render"}, {"fragment", "simple.frag"},
         {"outputs", {"output"}}, {"depth_test", "less_equal"}}});
    check(!f.load(non_lifecycle_depth), "ordinary borrowed output cannot opt into depth");
    check(bool(loaded), "minimal window lifecycle manifest");
    auto named_source = manifest;
    f.file("lifecycle-lowp.frag", "uniform lowp sampler2D u_window; layout(location=0) out vec4 color; void main(){color=hypr_sample_source(u_window,hypr_uv);}");
    named_source["passes"][3]["fragment"] = "lifecycle-lowp.frag";
    named_source["passes"][3]["inputs"] = {{"u_window", "source"}};
    const auto named_source_package = f.load(named_source);
    check(named_source_package && named_source_package->passes[3].inputs.size() == 1 &&
              named_source_package->passes[3].inputs[0].resource.kind == ResourceKind::Source,
        "lifecycle render accepts named lowp source input");
    auto unbound_source = named_source;
    unbound_source["passes"][3]["inputs"]["u_window"] = "missing";
    check(!f.load(unbound_source), "named lifecycle source rejects an unbound resource");
    auto forbidden_source = named_source;
    forbidden_source["passes"][1]["inputs"] = {{"u_window", "source"}};
    check(!f.load(forbidden_source), "lifecycle CPU pass rejects named source input");
    check(loaded->window_lifecycle.has_value(), "window lifecycle parsed");
    check(loaded->window_lifecycle->version == 1 &&
              !loaded->window_lifecycle->drive_body &&
              !loaded->window_lifecycle->settle_open_fade &&
              !loaded->window_lifecycle->mapped_blur.has_value() &&
              loaded->window_lifecycle->motion_trigger == WindowMotionTrigger::Selected &&
              loaded->window_lifecycle->close_placement == WindowClosePlacement::Fixed &&
              !loaded->window_lifecycle->open_edge && !loaded->window_lifecycle->close_edge,
        "window lifecycle defaults");

    manifest["window_lifecycle"] = {
        {"version", 1}, {"drive_body", true}, {"motion_trigger", "translation"},
        {"settle_open_fade", true},
        {"close_placement", "recenter"},
        {"edge_frame", {
            {"open", {{"bounds", "work_area"}, {"fallback", "left"}}},
            {"close", {{"bounds", "screen"}, {"fallback", "bottom"}, {"side", "origin"}}},
        }},
    };
    loaded = f.load(manifest);
    check(bool(loaded), "window lifecycle options parsed");
    check(loaded->window_lifecycle->drive_body &&
              loaded->window_lifecycle->settle_open_fade &&
              loaded->window_lifecycle->motion_trigger == WindowMotionTrigger::Translation &&
              loaded->window_lifecycle->close_placement == WindowClosePlacement::Recenter &&
              loaded->window_lifecycle->open_edge->bounds == WindowEdgeBounds::WorkArea &&
              loaded->window_lifecycle->open_edge->fallback == WindowEdge::Left &&
              loaded->window_lifecycle->close_edge->side == WindowCloseSide::Origin,
        "window lifecycle options retained");
    manifest["window_lifecycle"]["edge_frame"]["close"].erase("side");
    loaded = f.load(manifest);
    check(loaded && loaded->window_lifecycle->close_edge->side == WindowCloseSide::Auto,
        "close edge side defaults to auto");
    auto legacy_manifest = manifest;
    manifest["parameters"] = {
        {"edge_choice", {{"type", "int"}, {"default", -1}, {"min", -1}, {"max", 4}}}};
    manifest["window_lifecycle"]["edge_frame"] = {
        {"open", {{"bounds", "screen"}, {"preferred_parameter", "edge_choice"}}},
        {"close", {{"bounds", "work_area"}, {"fallback", "left"},
            {"preferred_parameter", "edge_choice"}}}};
    loaded = f.load(manifest);
    check(loaded && loaded->window_lifecycle->open_edge->preferred_parameter == 0 &&
              !loaded->window_lifecycle->open_edge->fallback &&
              loaded->window_lifecycle->close_edge->preferred_parameter == 0 &&
              loaded->window_lifecycle->close_edge->fallback == WindowEdge::Left &&
              loaded->parameters[0].initial.integer == -1,
        "bounded event edge preferences parse with fallback-or-inside default");
    auto invalid_preference = manifest;
    invalid_preference["window_lifecycle"]["edge_frame"]["open"]["preferred_parameter"] = "missing";
    check(!f.load(invalid_preference), "unknown edge preference parameter rejected");
    invalid_preference = manifest;
    invalid_preference["parameters"]["edge_choice"]["type"] = "float";
    invalid_preference["parameters"]["edge_choice"]["default"] = 0.0;
    check(!f.load(invalid_preference), "non-integer edge preference rejected");
    invalid_preference = manifest;
    invalid_preference["parameters"]["edge_choice"].erase("min");
    check(!f.load(invalid_preference), "unbounded edge preference rejected");
    invalid_preference = manifest;
    invalid_preference["parameters"]["edge_choice"].erase("max");
    check(!f.load(invalid_preference), "edge preference requires explicit maximum");
    invalid_preference = manifest;
    invalid_preference["parameters"]["edge_choice"]["min"] = -2;
    check(!f.load(invalid_preference), "edge preference lower bound outside code range rejected");
    invalid_preference = manifest;
    invalid_preference["parameters"]["edge_choice"]["max"] = 5;
    check(!f.load(invalid_preference), "edge preference upper bound outside code range rejected");
    invalid_preference = manifest;
    invalid_preference["window_lifecycle"]["edge_frame"]["close"]["side"] = "auto";
    check(!f.load(invalid_preference), "preferred edge policy rejects explicitly authored side");

    auto legacy_edge = manifest;
    legacy_edge["parameters"].erase("edge_choice");
    legacy_edge["window_lifecycle"]["edge_frame"] = {
        {"open", {{"bounds", "screen"}, {"fallback", "bottom"}}}};
    loaded = f.load(legacy_edge);
    check(loaded && loaded->window_lifecycle->open_edge->fallback == WindowEdge::Bottom &&
              !loaded->window_lifecycle->open_edge->preferred_parameter,
        "legacy edge frame retains its explicit fallback");
    legacy_edge["window_lifecycle"]["edge_frame"]["open"].erase("fallback");
    check(!f.load(legacy_edge), "legacy edge frame requires fallback");

    manifest = std::move(legacy_manifest);
    manifest["window_lifecycle"]["edge_frame"]["close"]["side"] = "origin";

    loaded = f.load(manifest);
    check(loaded && !loaded->window_lifecycle->edge_sides, "edge summary requires explicit opt-in");
    auto edge_summary = manifest;
    edge_summary["window_lifecycle"]["edge_sides"] = true;
    loaded = f.load(edge_summary);
    check(loaded && loaded->window_lifecycle->edge_sides, "edge summary profile opts in");
    edge_summary["window_lifecycle"]["edge_sides"] = 1;
    check(!f.load(edge_summary), "edge summary opt-in requires a boolean");

    for (auto bad : {
             Json::object(),
             Json{{"version", 2}},
             Json{{"version", 1}, {"extra", true}},
             Json{{"version", 1}, {"motion_trigger", "raw"}},
             Json{{"version", 1}, {"close_placement", "center"}},
             Json{{"version", 1}, {"edge_frame", {{"open", {{"bounds", "desktop"}, {"fallback", "left"}}}}}},
             Json{{"version", 1}, {"edge_frame", {{"close", {{"bounds", "screen"}, {"fallback", "diagonal"}}}}}},
         }) {
        auto invalid = manifest;
        invalid["window_lifecycle"] = std::move(bad);
        check(!f.load(invalid), "invalid window lifecycle schema rejected");
    }
    auto invalid = manifest;
    invalid["version"] = 1;
    check(!f.load(invalid), "window lifecycle requires manifest version two");
    invalid = manifest;
    invalid.erase("wasm");
    check(!f.load(invalid), "window lifecycle requires a WASM module");
    invalid = manifest;
    invalid["blur_mask"] = false;
    check(bool(f.load(invalid)), "false blur mask remains permitted");
    invalid = manifest;
    invalid["window_lifecycle"]["drive_body"] = true;
    invalid["events"] = {"close"};
    check(!f.load(invalid), "body driving requires open");
    invalid = manifest;
    invalid["window_lifecycle"] = {{"version", 1}, {"settle_open_fade", true}};
    invalid["events"] = {"close"};
    check(!f.load(invalid), "settled fade is an opening-only capability");
    invalid = manifest;
    invalid["window_lifecycle"]["settle_open_fade"] = 1;
    check(!f.load(invalid), "settled fade requires a boolean");
    invalid = manifest;
    invalid["window_lifecycle"]["close_placement"] = "recenter";
    invalid["events"] = {"open"};
    check(!f.load(invalid), "close placement requires close");
    invalid = manifest;
    invalid["window_lifecycle"]["edge_frame"] = {
        {"close", {{"bounds", "screen"}, {"fallback", "right"}, {"side", "origin"}}}};
    invalid["events"] = {"open"};
    check(!f.load(invalid), "close edge frame requires close");
    invalid = manifest;
    invalid["blur_mask"] = true;
    auto matte = f.load(invalid);
    check(matte && !matte->window_lifecycle->blur_source, "lifecycle blur defaults to shape");
    check(matte->window_lifecycle->maps_blur() && !matte->window_lifecycle->mapped_blur,
        "declared blur mask maps mapped blur by default");
    invalid["window_lifecycle"]["mapped_blur"] = false;
    auto opted_out = f.load(invalid);
    check(opted_out && !opted_out->window_lifecycle->maps_blur(),
        "explicit mapped_blur false opts out");
    invalid["window_lifecycle"]["mapped_blur"] = true;
    auto mapped = f.load(invalid);
    check(mapped && mapped->window_lifecycle->mapped_blur.value_or(false), "mapped blur admission opt-in parses");
    invalid["window_lifecycle"]["mapped_blur"] = "true";
    check(!f.load(invalid), "mapped blur admission requires a boolean");
    invalid["window_lifecycle"]["mapped_blur"] = true;
    invalid["blur_mask"] = false;
    auto unmasked = f.load(invalid);
    check(unmasked && unmasked->window_lifecycle->maps_blur() && !unmasked->blur_mask,
        "mapped blur pairs alpha-derived coverage without a declared blur mask");
    invalid["blur_mask"] = true;
    invalid["window_lifecycle"]["blur_source"] = "window_alpha";
    check(!f.load(invalid), "explicit mapped blur requires the native shape source");
    invalid = manifest;
    invalid["blur_mask"] = true;
    invalid["window_lifecycle"]["blur_source"] = "window_alpha";
    matte = f.load(invalid);
    check(matte && matte->window_lifecycle->blur_source == WindowBlurSource::WindowAlpha,
        "lifecycle window alpha blur source parsed");
    invalid["window_lifecycle"]["blur_source"] = "shape";
    matte = f.load(invalid);
    check(matte && matte->window_lifecycle->blur_source == WindowBlurSource::Shape,
        "lifecycle shape blur source parsed");
    if (matte) {
        auto bad_matte = *matte;
        bad_matte.blur_mask = false;
        check(!validate_package(bad_matte), "programmatic lifecycle blur source requires a mask");
        bad_matte = *matte;
        bad_matte.window_lifecycle->blur_source = static_cast<WindowBlurSource>(99);
        check(!validate_package(bad_matte), "programmatic unknown lifecycle blur source rejected");
    }
    invalid["window_lifecycle"]["blur_source"] = "backdrop";
    check(!f.load(invalid), "unrecognized lifecycle blur source rejected");
    invalid["window_lifecycle"]["blur_source"] = "window_alpha";
    invalid["blur_mask"] = false;
    check(!f.load(invalid), "lifecycle blur source requires blur mask");
    invalid = manifest;
    invalid["blur_mask"] = true;
    matte = f.load(invalid);
    check(matte && !matte->window_lifecycle->close_blur, "lifecycle close blur defaults to posed");
    invalid["window_lifecycle"]["close_blur"] = "native_unwarped";
    matte = f.load(invalid);
    check(matte && matte->window_lifecycle->close_blur == WindowCloseBlur::NativeUnwarped,
        "native unwarped close blur parsed");
    invalid["window_lifecycle"]["close_blur"] = "posed";
    matte = f.load(invalid);
    check(matte && matte->window_lifecycle->close_blur == WindowCloseBlur::Posed,
        "posed close blur parsed");
    if (matte) {
        auto bad_matte = *matte;
        bad_matte.window_lifecycle->close_blur = static_cast<WindowCloseBlur>(99);
        check(!validate_package(bad_matte), "programmatic unknown close blur policy rejected");
    }
    invalid["window_lifecycle"]["close_blur"] = "native_unwarped";
    invalid["blur_mask"] = false;
    check(!f.load(invalid), "close blur policy requires a blur mask");
    invalid["blur_mask"] = true;
    invalid["window_lifecycle"] = {{"version", 1}, {"close_blur", "native_unwarped"}};
    invalid["events"] = {"open"};
    check(!f.load(invalid), "close blur policy requires a close event");
    invalid["window_lifecycle"]["close_blur"] = "unrecognized";
    check(!f.load(invalid), "unrecognized close blur policy rejected");
    invalid = manifest;
    invalid["bounds"] = {0, 0, 0, 0};
    check(!f.load(invalid), "profile rejects explicit bounds");
    invalid = manifest;
    invalid["environment"] = Json::object();
    check(!f.load(invalid), "profile rejects explicit empty environment");
    invalid["environment"] = {{"original", true}};
    check(!f.load(invalid), "original environment requires an opted-in continuation");
    invalid["environment"] = {{"processed", true}};
    check(!f.load(invalid), "lifecycle rejects processed environment access");

    manifest["textures"]["state"] = {{"ping_pong", true}};
    manifest["passes"].insert(manifest["passes"].begin() + 3, Json{
        {"name", "state_step"}, {"phase", "update"}, {"fragment", "lifecycle.frag"},
        {"inputs", {{"previousState", "state.read"}}}, {"outputs", {"state.write"}},
        {"iterations", 22}, {"clear", false}});
    manifest["passes"][4]["inputs"] = {{"simulationState", "state.read"}};
    loaded = f.load(manifest);
    check(loaded && loaded->passes[3].phase == Phase::Update && loaded->passes[3].iterations == 22,
        "window lifecycle admits bounded raster feedback after Project");
    invalid = manifest;
    invalid["passes"][3]["outputs"] = {"output"};
    check(!f.load(invalid), "post-project update cannot write the presentation target");
    invalid = manifest;
    std::swap(invalid["passes"][3], invalid["passes"][4]);
    check(!f.load(invalid), "post-project updates cannot run after presentation");
    invalid = manifest;
    invalid["passes"][4]["clear"] = false;
    check(!f.load(invalid), "first presentation must clear even after a raster update");
    Json intermediates{
        {"version", 2},
        {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"window_lifecycle", {{"version", 1}}},
        {"textures", {
            {"depth_scene", {{"lifetime", "transient"}}},
            {"swarm_mask", {{"lifetime", "transient"}}},
        }},
        {"passes", Json::array({
            {{"name", "first"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "second"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "third"}, {"phase", "update"}, {"cpu", "project"}},
            {{"name", "paper_depth"}, {"phase", "render"}, {"fragment", "lifecycle.frag"},
                {"outputs", {"depth_scene"}}, {"depth_test", "less_equal"},
                {"depth_attachment", {{"name", "paper_depth"}}}},
            {{"name", "swarm_mask"}, {"phase", "render"}, {"fragment", "lifecycle.frag"},
                {"inputs", {{"paper", "depth_scene"}}}, {"outputs", {"swarm_mask"}}},
            {{"name", "present"}, {"phase", "render"}, {"fragment", "lifecycle.frag"},
                {"inputs", {{"mask", "swarm_mask"}}}, {"outputs", {"output"}}},
        })},
    };
    loaded = f.load(intermediates);
    check(loaded && loaded->passes[3].depth_attachment &&
              loaded->passes[3].outputs[0].kind == ResourceKind::Texture,
        "lifecycle admits ordered private depth and mask intermediates");
    auto bad_intermediate = intermediates;
    bad_intermediate["passes"][3]["clear"] = false;
    check(!f.load(bad_intermediate), "first partial transient render writer must clear");
    bad_intermediate = intermediates;
    bad_intermediate["passes"][3]["inputs"] = {{"uninitialized", "swarm_mask"}};
    check(!f.load(bad_intermediate), "render transient read needs an earlier same-render producer");
    auto late_writer = intermediates["passes"][4];
    late_writer["name"] = "late_private_writer";
    late_writer["inputs"] = Json::object();
    late_writer["clear"] = true;
    auto after_output = intermediates;
    after_output["passes"].push_back(late_writer);
    check(!f.load(after_output), "private render writer after retained final output rejected");
    bad_intermediate = intermediates;
    bad_intermediate["textures"]["swarm_mask"]["lifetime"] = "persistent";
    check(!f.load(bad_intermediate), "lifecycle render persistent intermediate rejected");
    bad_intermediate = intermediates;
    bad_intermediate["textures"]["swarm_mask"]["ping_pong"] = true;
    bad_intermediate["passes"][4]["outputs"] = {"swarm_mask.write"};
    bad_intermediate["passes"][5]["inputs"] = {{"mask", "swarm_mask.read"}};
    check(!f.load(bad_intermediate), "lifecycle render ping-pong intermediate rejected");
    bad_intermediate = intermediates;
    bad_intermediate["passes"][5]["depth_test"] = "less";
    bad_intermediate["passes"][5]["depth_attachment"] = {{"name", "final_depth"}};
    check(!f.load(bad_intermediate), "lifecycle final output cannot use named depth");
    bad_intermediate = intermediates;
    bad_intermediate["passes"][3]["outputs"] = {"output"};
    check(!f.load(bad_intermediate), "private depth pass cannot become final output");
    auto preserve_intermediate = intermediates;
    auto preserving_write = preserve_intermediate["passes"][3];
    preserving_write["name"] = "paper_depth_preserve";
    preserving_write["clear"] = false;
    preserving_write["blend"] = "premultiplied";
    preserve_intermediate["passes"].insert(
        preserve_intermediate["passes"].begin() + 4, preserving_write);
    check(bool(f.load(preserve_intermediate)),
        "subsequent private transient writer may preserve initialized pixels");
    auto update_depth = intermediates;
    update_depth["passes"][3]["phase"] = "update";
    check(!f.load(update_depth), "lifecycle Update depth contract remains unchanged");

    auto programmatic = f.load(intermediates);
    check(bool(programmatic), "intermediate programmatic source loads");
    check(programmatic && validate_package(*programmatic),
        "programmatic ordered private intermediate package accepted");
    if (programmatic && validate_package(*programmatic)) {
        auto package = *programmatic;
        package.passes[3].clear = false;
        check(!validate_package(package), "programmatic first transient writer must clear");
        package = *programmatic;
        package.passes[4].inputs[0].resource = {ResourceKind::Texture, 1, Side::Single};
        check(!validate_package(package), "programmatic transient read before producer rejected");
        package = *programmatic;
        Pass late_programmatic = package.passes[4];
        late_programmatic.name = "late_private_writer";
        late_programmatic.inputs.clear();
        package.passes.push_back(std::move(late_programmatic));
        check(!validate_package(package),
            "programmatic private writer after retained final output rejected");
        package = *programmatic;
        package.textures[1].ping_pong = true;
        package.passes[4].outputs[0].side = Side::Write;
        package.passes[5].inputs[0].resource.side = Side::Read;
        check(!validate_package(package), "programmatic ping-pong render intermediate rejected");
        package = *programmatic;
        package.passes[5].depth_test = DepthTest::Less;
        package.passes[5].depth_attachment = DepthAttachmentOptions{"final_depth", true, true};
        check(!validate_package(package), "programmatic lifecycle final named depth rejected");
        package = *programmatic;
        package.passes[3].phase = Phase::Update;
        check(!validate_package(package), "programmatic lifecycle Update depth remains forbidden");
    }
}
void window_worker_contract() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    Json worker{
        {"version", 2}, {"events", {"move"}},
        {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"window_lifecycle", {{"version", 1}, {"motion_trigger", "translation"},
            {"worker", {{"version", 1}}}}},
        {"buffers", {{"positions", {{"bytes", 7500}}}}},
        {"passes", Json::array({
            {{"name", "simulate"}, {"phase", "update"}, {"cpu", "simulate"},
                {"outputs", {"positions"}}},
            raster("present", "render", "output"),
        })},
    };
    auto loaded = f.load(worker);
    check(bool(loaded) && loaded->window_lifecycle->worker_version == 1 &&
              !loaded->window_lifecycle->worker_fuel_per_quantum &&
              loaded->window_lifecycle->project_pass() == 0 &&
              loaded->window_lifecycle->raster_begin() == 1,
        "Paper-shaped worker package and pass helpers accepted with default fuel");
    auto mapped_worker = worker;
    mapped_worker["blur_mask"] = true;
    mapped_worker["window_lifecycle"]["mapped_blur"] = true;
    check(bool(f.load(mapped_worker)), "mapped blur admits a worker with native shape coverage");
    mapped_worker["window_lifecycle"]["blur_source"] = "window_alpha";
    check(!f.load(mapped_worker), "mapped blur rejects a non-native coverage source");
    auto open_worker = worker;
    open_worker["events"] = {"open"};
    open_worker["window_lifecycle"]["motion_trigger"] = "selected";
    open_worker["window_lifecycle"]["drive_body"] = true;
    open_worker["window_lifecycle"]["settle_open_fade"] = true;
    const auto open_loaded = f.load(open_worker);
    check(bool(open_loaded), "Open-only v1 worker accepts host drive and open fade");
    if (open_loaded) {
        check(bool(validate_package(*open_loaded)), "programmatic Open-only v1 worker accepted");
        for (const auto event : {Event::Move, Event::Resize, Event::Close}) {
            auto package = *open_loaded;
            package.events = {event};
            check(!validate_package(package), "programmatic Open worker options reject non-Open event");
            package.events = {Event::Open, event};
            check(!validate_package(package), "programmatic Open worker rejects mixed events");
        }
    }
    for (const char *event : {"move", "resize", "close"}) {
        auto non_open = open_worker;
        non_open["events"] = {event};
        check(!f.load(non_open), "Open worker options reject non-Open event");
        non_open["events"] = {"open", event};
        check(!f.load(non_open), "Open worker rejects mixed events");
    }
    auto invalid_open = open_worker;
    invalid_open["window_lifecycle"]["motion_trigger"] = "translation";
    check(!f.load(invalid_open), "Open worker requires selected motion trigger");
    invalid_open = open_worker;
    invalid_open["window_lifecycle"]["worker"]["version"] = 2;
    check(!f.load(invalid_open), "Open worker rejects v2");
    auto declared = worker;
    declared["window_lifecycle"]["worker"]["fuel_per_quantum"] = 64'000'000;
    loaded = f.load(declared);
    check(bool(loaded) && loaded->window_lifecycle->worker_fuel_per_quantum == 64'000'000,
        "worker fuel quantum parses");
    for (const Json value : {Json(0), Json(128'000'001), Json("64000000"), Json(1.5)}) {
        auto invalid_fuel = worker;
        invalid_fuel["window_lifecycle"]["worker"]["fuel_per_quantum"] = value;
        check(!f.load(invalid_fuel), "invalid worker fuel quantum rejected");
    }
    auto invalid = worker;
    invalid["window_lifecycle"]["worker"] = {{"version", 2}};
    check(!f.load(invalid), "unsupported worker version rejected");
    invalid = worker;
    invalid["window_lifecycle"]["worker"] = Json::object();
    check(!f.load(invalid), "worker version is required");
    invalid = worker;
    invalid["window_lifecycle"]["worker"]["version"] = "1";
    check(!f.load(invalid), "worker version requires an integer");
    invalid = worker;
    invalid["window_lifecycle"]["worker"]["extra"] = true;
    check(!f.load(invalid), "worker schema is strict");
    invalid = worker;
    invalid["events"] = {"move", "close"};
    check(!f.load(invalid), "worker requires exactly move event");
    invalid = worker;
    invalid["window_lifecycle"]["drive_body"] = true;
    check(!f.load(invalid), "worker rejects drive body");
    invalid = worker;
    invalid["window_lifecycle"]["settle_open_fade"] = true;
    check(!f.load(invalid), "worker rejects open fade");
    invalid = worker;
    invalid["window_lifecycle"]["close_placement"] = "recenter";
    check(!f.load(invalid), "worker rejects close lifecycle");
    invalid = worker;
    invalid["window_lifecycle"]["edge_sides"] = true;
    check(!f.load(invalid), "worker rejects edge-side features");
    invalid = worker;
    invalid["window_lifecycle"]["gpu_update"] = {{"run_parameter", "missing"}};
    check(!f.load(invalid), "worker rejects gpu update");
    invalid = worker;
    invalid["passes"][0]["parameters"] = {"unused"};
    check(!f.load(invalid), "worker rejects CPU parameter grants");
    invalid = worker;
    invalid["buffers"]["positions"]["bytes"] = 7502;
    check(!f.load(invalid), "worker output capacity requires F32 alignment");
    invalid = worker;
    invalid["buffers"]["positions"]["bytes"] = hyprimate::wasm::WorkerMaxPayloadBytes + 4;
    check(!f.load(invalid), "worker output payload capacity is bounded");
    auto handoff_worker = worker;
    handoff_worker["window_lifecycle"]["worker"]["version"] = 3;
    handoff_worker["window_lifecycle"]["handoff_bytes"] = 16'384;
    handoff_worker["buffers"]["positions"]["bytes"] = hyprimate::wasm::WorkerMaxPayloadBytes - 16'384 + 4;
    for (const char *event : {"move", "resize"}) {
        handoff_worker["events"] = {event};
        check(!f.load(handoff_worker), "v3 producer output and handoff must fit packet");
        handoff_worker["buffers"]["positions"]["bytes"] =
            hyprimate::wasm::WorkerMaxPayloadBytes - 16'384;
        const auto exact = f.load(handoff_worker);
        check(bool(exact), "v3 producer accepts exact output and handoff packet capacity");
        if (exact) {
            auto package = *exact;
            package.buffers[0].bytes = hyprimate::wasm::WorkerMaxPayloadBytes - 16'384 + 4;
            check(!validate_package(package), "programmatic v3 producer rejects excess handoff capacity");
        }
        handoff_worker["buffers"]["positions"]["bytes"] = hyprimate::wasm::WorkerMaxPayloadBytes - 16'384 + 4;
    }
    handoff_worker["events"] = {"close"};
    const auto close_consumer = f.load(handoff_worker);
    check(bool(close_consumer) && bool(validate_package(*close_consumer)),
        "v3 Close consumer does not reserve outgoing handoff capacity");
    handoff_worker["events"] = {"open", "close"};
    handoff_worker["window_lifecycle"]["motion_trigger"] = "selected";
    handoff_worker["window_lifecycle"]["worker"]["continue_open_to_close"] = true;
    const auto continuation_consumer = f.load(handoff_worker);
    check(bool(continuation_consumer) && bool(validate_package(*continuation_consumer)),
        "v3 Open-to-Close consumer does not reserve outgoing handoff capacity");
    auto checkpoints = handoff_worker;
    checkpoints["buffers"]["positions"]["bytes"] = 4;
    checkpoints["window_lifecycle"]["presentation_checkpoints"] = 8;
    const auto checkpoint_package = f.load(checkpoints);
    check(checkpoint_package && checkpoint_package->window_lifecycle->presentation_checkpoints == 8,
        "v3 presentation checkpoint capacity parses");
    for (const Json &value : {Json(0), Json(1), Json(2), Json(9), Json(-1), Json(1.5), Json("8")}) {
        checkpoints["window_lifecycle"]["presentation_checkpoints"] = value;
        check(!f.load(checkpoints), "invalid presentation checkpoint capacity rejected");
    }
    checkpoints["window_lifecycle"]["presentation_checkpoints"] = 3;
    checkpoints["window_lifecycle"]["worker"]["version"] = 1;
    check(!f.load(checkpoints), "presentation checkpoints require v3");
    if (checkpoint_package) {
        auto invalid_checkpoint = *checkpoint_package;
        invalid_checkpoint.window_lifecycle->presentation_checkpoints = 9;
        check(!validate_package(invalid_checkpoint), "programmatic invalid checkpoint capacity rejected");
    }
    auto indexed_worker = worker;
    indexed_worker["meshes"]["triangles"] = {
        {"primitive", "triangles"}, {"count", 3},
        {"index_stream", {{"format", "u16"}, {"capacity", 4}}}};
    indexed_worker["passes"][0]["outputs"] = {"positions", "mesh.triangles.indices"};
    indexed_worker["passes"][1]["mesh"] = "triangles";
    auto indexed_loaded = f.load(indexed_worker);
    check(bool(indexed_loaded), "worker accepts an ordered U16 mesh-index output");
    auto resize_worker = indexed_worker;
    resize_worker["events"] = {"resize"};
    resize_worker["window_lifecycle"]["worker"]["version"] = 2;
    check(bool(f.load(resize_worker)), "normalized resize worker contract accepted");
    const auto implicit_v2 = f.load(resize_worker);
    check(implicit_v2 && implicit_v2->window_lifecycle->normalized_worker(),
        "v2 remains implicitly normalized");
    auto mapped_resize_worker = resize_worker;
    mapped_resize_worker["blur_mask"] = true;
    mapped_resize_worker["window_lifecycle"]["mapped_blur"] = true;
    check(bool(f.load(mapped_resize_worker)), "mapped blur admits normalized v2 resize coverage");
    auto v3_motion = indexed_worker;
    v3_motion["window_lifecycle"]["worker"]["version"] = 3;
    auto legacy_v3 = f.load(v3_motion);
    check(legacy_v3 && !legacy_v3->window_lifecycle->normalized_worker(),
        "v3 defaults to the legacy fixed-extent renderer");
    v3_motion["window_lifecycle"]["worker"]["normalized"] = true;
    for (const char *event : {"move", "resize"}) {
        v3_motion["events"] = {event};
        const auto normalized_v3 = f.load(v3_motion);
        check(normalized_v3 && normalized_v3->window_lifecycle->normalized_worker(),
            "explicit v3 normalized motion is accepted");
        auto mapped_normalized = v3_motion;
        mapped_normalized["blur_mask"] = true;
        mapped_normalized["window_lifecycle"]["mapped_blur"] = true;
        check(bool(f.load(mapped_normalized)), "mapped blur admits normalized v3 motion coverage");
    }
    auto bad_normalized = v3_motion;
    bad_normalized["events"] = {"close"};
    check(!f.load(bad_normalized), "normalized v3 rejects Close");
    bad_normalized = v3_motion;
    bad_normalized["window_lifecycle"]["worker"]["version"] = 2;
    check(!f.load(bad_normalized), "explicit normalized option rejects v2");
    bad_normalized = v3_motion;
    bad_normalized["meshes"]["triangles"].erase("index_stream");
    check(!f.load(bad_normalized), "normalized v3 requires a streamed indexed mesh");
    auto obstacle_worker = v3_motion;
    obstacle_worker["window_lifecycle"]["worker"]["obstacles"] = true;
    check(bool(f.load(obstacle_worker)), "v3 worker admits declared geometry-only obstacles");
    obstacle_worker["window_lifecycle"]["worker"]["version"] = 1;
    obstacle_worker["window_lifecycle"]["worker"].erase("normalized");
    obstacle_worker["events"] = {"move"};
    check(!f.load(obstacle_worker), "v1 rejects declared worker obstacles");
    auto maximum_handoff = v3_motion;
    maximum_handoff["window_lifecycle"]["handoff_bytes"] = 80 * 1024;
    check(bool(f.load(maximum_handoff)), "v3 producer admits bounded 80 KiB handoff");
    maximum_handoff["window_lifecycle"]["handoff_bytes"] = 80 * 1024 + 1;
    check(!f.load(maximum_handoff), "v3 rejects handoffs exceeding 80 KiB");
    auto invalid_resize = resize_worker;
    invalid_resize["window_lifecycle"]["motion_trigger"] = "selected";
    check(!f.load(invalid_resize), "normalized worker requires translation");
    invalid_resize = resize_worker;
    invalid_resize["passes"][1]["clear"] = false;
    check(!f.load(invalid_resize), "normalized worker requires clear-first final");
    invalid_resize = resize_worker;
    invalid_resize["passes"][1]["blend"] = "premultiplied";
    check(!f.load(invalid_resize), "normalized worker rejects blended final");
    invalid_resize = resize_worker;
    invalid_resize["events"] = {"move"};
    check(!f.load(invalid_resize), "normalized worker rejects Move");
    if (indexed_loaded) {
        auto u32_worker = indexed_worker;
        u32_worker["meshes"]["triangles"]["index_stream"]["format"] = "u32";
        check(bool(f.load(u32_worker)), "worker accepts U32 mesh-index output");

        auto invalid_index = indexed_worker;
        invalid_index["passes"][0]["outputs"] = {"positions", "mesh.missing.indices"};
        check(!f.load(invalid_index), "worker rejects an output for an unknown mesh slot");
        invalid_index = indexed_worker;
        invalid_index["passes"][0]["outputs"] = {"positions"};
        check(!f.load(invalid_index), "worker rejects a mesh index consumer without its producer");

        auto exact_cap = indexed_worker;
        exact_cap["buffers"]["positions"]["bytes"] =
            hyprimate::wasm::WorkerMaxPayloadBytes - 8;
        check(bool(f.load(exact_cap)), "worker buffer and U16 index capacities may exactly fill aggregate cap");
        exact_cap["buffers"]["positions"]["bytes"] = hyprimate::wasm::WorkerMaxPayloadBytes - 4;
        check(!f.load(exact_cap), "worker buffer and index capacities share aggregate payload cap");

        auto bad_slot = *indexed_loaded;
        bad_slot.passes[0].outputs[1].index = 1;
        check(!validate_package(bad_slot), "programmatic worker rejects an out-of-range mesh output slot");

        auto synchronous = indexed_worker;
        synchronous["events"] = {"open", "close"};
        synchronous["window_lifecycle"].erase("worker");
        synchronous["passes"] = Json::array({
            {{"name", "initialize"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "observe"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "project"}, {"phase", "update"}, {"cpu", "project"},
                {"outputs", {"mesh.triangles.indices"}}},
            raster("present", "render", "output"),
        });
        synchronous["passes"][3]["mesh"] = "triangles";
        check(!f.load(synchronous), "synchronous lifecycle refuses streamed mesh-index admission");

        auto programmatic = *indexed_loaded;
        check(bool(validate_package(programmatic)), "programmatic worker mesh-index output accepted");
        programmatic.passes[0].outputs.pop_back();
        check(!validate_package(programmatic), "programmatic worker rejects missing index-stream producer");
        programmatic = *indexed_loaded;
        programmatic.passes[0].outputs[1].kind = ResourceKind::Buffer;
        check(!validate_package(programmatic), "programmatic worker rejects a buffer used as index-stream producer");
        programmatic = *indexed_loaded;
        programmatic.passes[0].outputs[1].index = 1;
        check(!validate_package(programmatic), "programmatic worker rejects invalid mesh-index producer slot");
    }
    invalid = worker;
    invalid["passes"][0]["phase"] = "initialize";
    check(!f.load(invalid), "worker quantum must be Update");
    invalid = worker;
    invalid["passes"].insert(invalid["passes"].begin() + 1,
        Json{{"name", "second"}, {"phase", "update"}, {"cpu", "second"}});
    check(!f.load(invalid), "worker forbids additional Update work");
    invalid = worker;
    invalid["fields"] = {{"state", {{"type", "f32"}, {"domain", {1}}}}};
    check(!f.load(invalid), "worker forbids fields");
    if (loaded) {
        auto package = *loaded;
        package.window_lifecycle->worker_version = 2;
        check(!validate_package(package), "programmatic unsupported worker version rejected");
        package = *loaded;
        package.events = {Event::Move, Event::Close};
        check(!validate_package(package), "programmatic worker event set rejected");
        package = *loaded;
        package.passes[0].cpu_parameters.push_back(0);
        check(!validate_package(package), "programmatic worker parameter write rejected");
        package = *loaded;
        package.fields.push_back(Field{});
        check(!validate_package(package), "programmatic worker field rejected");
        package = *loaded;
        package.passes[0].iterations = 2;
        check(!validate_package(package), "programmatic worker quantum count rejected");
        package = *loaded;
        package.buffers[0].bytes = hyprimate::wasm::WorkerMaxPayloadBytes + 4;
        check(!validate_package(package), "programmatic worker payload capacity rejected");
    }
}
void window_lifecycle_material_contract() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    auto manifest = Json{
        {"version", 2},
        {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"buffers", {
            {"geometry", {{"bytes", 48}}},
            {"other", {{"bytes", 48}}},
        }},
        {"window_lifecycle", {{"version", 1}}},
        {"passes", Json::array({
            {{"name", "initialize"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "observe"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "project"}, {"phase", "update"}, {"cpu", "project"},
                {"outputs", Json::array({"geometry"})}},
            {{"name", "base"}, {"phase", "render"}, {"fragment", "simple.frag"},
                {"outputs", Json::array({"output"})}},
            {{"name", "material"}, {"phase", "render"}, {"fragment", "simple.frag"},
                {"outputs", Json::array({"output"})}, {"clear", false},
                {"blend", "destination_over"},
                {"blocks", {{"materialData", "geometry"}}}},
        })},
    };
    check(bool(f.load(manifest)),
        "lifecycle render accepts destination-over preserving Project material block");
    auto invalid = manifest;
    invalid["passes"][4]["blocks"]["materialData"] = "other";
    check(!f.load(invalid), "lifecycle render block must bind a Project output");
    auto update = manifest;
    update["textures"] = {{"scratch", {{"width", 4}, {"height", 4}}}};
    auto &passes = update["passes"];
    passes.insert(passes.begin() + 3,
        Json{{"name", "raster_update"}, {"phase", "update"}, {"fragment", "simple.frag"},
            {"outputs", Json::array({"scratch"})}});
    check(bool(f.load(update)), "lifecycle permits private raster Update without blocks");
    passes[3]["blocks"] = {{"materialData", "geometry"}};
    check(!f.load(update), "lifecycle Update render blocks remain forbidden");
    invalid = manifest;
    invalid["passes"][4]["blend"] = "additive";
    check(!f.load(invalid), "lifecycle final output rejects other custom blends");
    invalid = manifest;
    invalid["passes"][4]["clear"] = true;
    check(!f.load(invalid), "lifecycle destination-over must preserve output");
    auto ordinary = manifest;
    ordinary.erase("window_lifecycle");
    ordinary.erase("wasm");
    ordinary["passes"] = Json::array({
        {{"name", "present"}, {"phase", "render"}, {"fragment", "simple.frag"},
            {"outputs", Json::array({"output"})}, {"blend", "destination_over"},
            {"clear", false}},
    });
    ordinary.erase("buffers");
    check(!f.load(ordinary), "ordinary final output cannot use lifecycle destination-over");
}
void window_lifecycle_programmatic_validation() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    f.file("lifecycle.frag",
        "layout(location=0) out vec4 color; void main() { color=hypr_sample_source(hypr_uv); }\n");
    Json manifest{
        {"version", 2}, {"events", {"open", "close"}},
        {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"buffers", {{"geometry", {{"bytes", 48}}}}},
        {"window_lifecycle", {{"version", 1}}},
        {"passes", Json::array({
            {{"name", "first"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "second"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "third"}, {"phase", "update"}, {"cpu", "project"},
                {"outputs", Json::array({"geometry"})}},
            {{"name", "draw"}, {"phase", "render"}, {"fragment", "lifecycle.frag"},
                {"outputs", Json::array({"output"})}},
        })},
    };
    auto loaded = f.load(manifest);
    check(bool(loaded), "programmatic profile source");
    auto package = *loaded;
    check(bool(validate_package(package)), "programmatic profile accepted");
    package.window_lifecycle->version = 2;
    check(!validate_package(package), "programmatic unsupported profile version rejected");
    package = *loaded;
    package.window_lifecycle->motion_trigger = static_cast<WindowMotionTrigger>(99);
    check(!validate_package(package), "programmatic invalid motion trigger rejected");
    package = *loaded;
    package.window_lifecycle->drive_body = true;
    package.events = {Event::Close};
    check(!validate_package(package), "programmatic body/event mismatch rejected");
    package = *loaded;
    package.window_lifecycle->close_edge = WindowEdgeFrame{};
    package.events = {Event::Open};
    check(!validate_package(package), "programmatic close edge/event mismatch rejected");
    package = *loaded;
    package.window_lifecycle->open_edge = WindowEdgeFrame{};
    package.window_lifecycle->open_edge->preferred_parameter = 0;
    package.window_lifecycle->open_edge->side = WindowCloseSide::Nearest;
    package.parameters.push_back(Parameter{.name = "edge_choice",
        .initial = Value{.type = ValueType::Int, .integer = 0}, .minimum = -1, .maximum = 4});
    check(!validate_package(package), "programmatic preferred edge requires Auto side");

    package = *loaded;
    package.passes[1].phase = Phase::Initialize;
    check(!validate_package(package), "programmatic CPU phase order rejected");
    package = *loaded;
    package.passes[0].outputs.push_back({ResourceKind::Buffer, 0, Side::Single});
    check(!validate_package(package), "programmatic initialize mutation rejected");
    package = *loaded;
    package.passes[2].outputs[0].side = Side::Read;
    check(!validate_package(package), "programmatic project output side rejected");
    package = *loaded;
    package.passes[3].clear = false;
    check(!validate_package(package), "programmatic first render must clear");
    package = *loaded;
    package.bounds[0] = 0.1F;
    check(!validate_package(package), "programmatic legacy bounds rejected");
    package = *loaded;
    package.passes[3].inputs.push_back(
        {"window", {ResourceKind::Source, 0, Side::Single}});
    check(bool(validate_package(package)), "programmatic profile render can read source");
    package = *loaded;
    Parameter count;
    count.name = "draw_count";
    count.initial.type = ValueType::Int;
    count.initial.integer = 0;
    count.minimum = 0;
    count.maximum = 6;
    package.parameters.push_back(count);
    Mesh mesh;
    mesh.name = "dynamic";
    mesh.primitive = Primitive::Triangles;
    mesh.count = 6;
    mesh.drawCountParameter = 0;
    package.meshes.push_back(mesh);
    package.passes[3].mesh = 0;
    check(bool(validate_package(package)), "profile permits triangle-prefix dynamic draw mesh");
    package.meshes[0].primitive = Primitive::Lines;
    package.meshes[0].indices = {0, 1, 2, 3, 4, 5};
    check(bool(validate_package(package)), "profile permits immutable indexed zero-or-full draw mesh");
    package.meshes[0].indices.clear();
    check(!validate_package(package), "profile rejects dynamic non-triangle mesh");
}
void window_gpu_update_contract() {
    Fixture f;
    f.file("simulation.wasm", std::string("\0asm\1\0\0\0", 8));
    auto manifest = Json{
        {"version", 2}, {"events", {"open", "close"}},
        {"wasm", {{"path", "simulation.wasm"}, {"abi", 1}}},
        {"buffers", {{"geometry", {{"bytes", 48}}}}},
        {"parameters", {
            {"grid_width", {{"type", "int"}, {"default", 320}, {"min", 1}, {"max", 1024}}},
            {"grid_height", {{"type", "int"}, {"default", 240}, {"min", 1}, {"max", 1024}}},
            {"advance", {{"type", "bool"}, {"default", true}}},
        }},
        {"textures", {{"state", {{"extent", "first_owner"}, {"ping_pong", true}}}}},
        {"window_lifecycle", {
            {"version", 1},
            {"gpu_update", {
                {"extent_parameters", {"grid_width", "grid_height"}},
                {"run_parameter", "advance"},
            }},
        }},
        {"passes", Json::array({
            {{"name", "first"}, {"phase", "initialize"}, {"cpu", "initialize"}},
            {{"name", "second"}, {"phase", "update"}, {"cpu", "observe"}},
            {{"name", "third"}, {"phase", "update"}, {"cpu", "project"},
                {"parameters", {"grid_width", "grid_height", "advance"}},
                {"outputs", {"geometry"}}},
            {{"name", "step"}, {"phase", "update"}, {"fragment", "lifecycle.frag"},
                {"inputs", {{"prior", "state.read"}}}, {"outputs", {"state.write"}}},
            {{"name", "draw"}, {"phase", "render"}, {"fragment", "lifecycle.frag"},
                {"inputs", {{"prior", "state.read"}}}, {"outputs", {"output"}}},
        })},
    };
    f.file("lifecycle.frag",
        "layout(location=0) out vec4 color; void main() { color=hypr_sample_source(hypr_uv); }\n");
    auto loaded = f.load(manifest);
    check(loaded && loaded->window_lifecycle && loaded->window_lifecycle->gpu_update &&
              loaded->window_lifecycle->gpu_update->extent_parameters &&
              loaded->window_lifecycle->gpu_update->run_parameter && loaded->textures[0].first_owner_extent,
        "first_owner extent and GPU update descriptors are exposed to package consumers");
    const auto &gpu = *loaded->window_lifecycle->gpu_update;
    const auto [width, height] = *gpu.extent_parameters;
    check(loaded->parameters.at(width).name == "grid_width" &&
              loaded->parameters.at(height).name == "grid_height" &&
              loaded->parameters.at(*gpu.run_parameter).name == "advance",
        "extent axes and run gate resolve by declared name");

    auto bad = manifest;
    bad["window_lifecycle"]["gpu_update"] = Json::object();
    check(!f.load(bad), "empty GPU update options rejected");
    bad = manifest;
    bad["window_lifecycle"]["gpu_update"]["extent_parameters"] = {"grid_width", "grid_width"};
    check(!f.load(bad), "duplicate extent parameter rejected");
    bad = manifest;
    bad["parameters"]["grid_width"]["max"] = 9000;
    check(!f.load(bad), "extent parameter exceeding extent cap rejected");
    bad = manifest;
    bad["parameters"]["grid_width"].erase("max");
    check(!f.load(bad), "unbounded extent parameter rejected");
    bad = manifest;
    bad["parameters"]["grid_width"]["type"] = "float";
    bad["parameters"]["grid_width"]["default"] = 320.0;
    check(!f.load(bad), "non-integer extent parameter rejected");
    bad = manifest;
    bad["passes"][2]["parameters"] = {"grid_width", "grid_height"};
    check(!f.load(bad), "Project must write the run gate");
    bad = manifest;
    bad["passes"][2]["parameters"] = {"grid_width", "advance"};
    check(!f.load(bad), "Project must write both extent parameters");
    bad = manifest;
    bad["textures"]["state"]["lifetime"] = "transient";
    check(!f.load(bad), "first_owner transient texture rejected");
    bad = manifest;
    bad["textures"]["state"]["path"] = "art.png";
    check(!f.load(bad), "first_owner texture cannot be an asset");
    bad = manifest;
    bad["passes"][3]["phase"] = "render";
    check(!f.load(bad), "first_owner texture cannot be written outside Update");
    bad = manifest;
    bad["textures"]["fixed"] = {{"width", 16}, {"height", 16}};
    bad["passes"][3]["outputs"] = {"state.write", "fixed"};
    check(!f.load(bad), "first_owner texture cannot share an MRT with another allocation extent");
    bad = manifest;
    bad["window_lifecycle"]["gpu_update"].erase("extent_parameters");
    check(!f.load(bad), "first_owner texture requires extent parameters");

    auto package = *loaded;
    package.window_lifecycle->gpu_update->extent_parameters =
        std::array<unsigned, 2>{width, width};
    check(!validate_package(package), "programmatic duplicate extent indices rejected");
    package = *loaded;
    package.parameters.at(width).maximum = 9000;
    check(!validate_package(package), "programmatic extent cap enforced");
    package = *loaded;
    package.textures[0].lifetime = Lifetime::Transient;
    check(!validate_package(package), "programmatic transient first_owner rejected");
    package = *loaded;
    package.passes[3].outputs.push_back({ResourceKind::Texture, 0, Side::Write});
    check(!validate_package(package), "programmatic duplicate group output rejected");
    package = *loaded;
    package.window_lifecycle.reset();
    check(!validate_package(package), "programmatic first_owner texture requires lifecycle extent descriptor");
    bad = manifest;
    bad["parameters"]["grid_width"]["max"] = 8192;
    bad["parameters"]["grid_height"]["max"] = 8192;
    check(!f.load(bad), "worst-case first_owner reservation includes both ping-pong copies");
    f.file("field_step.glsl",
        "void kernel(ivec3 id, inout float value) { value += 1.0; }\n");
    auto gated = manifest;
    gated["window_lifecycle"]["gpu_update"] = {{"run_parameter", "advance"}};
    gated["textures"].erase("state");
    gated["fields"] = {{"simulation", {
        {"type", "float"}, {"domain", {8, 8}}, {"ping_pong", true},
    }}};
    gated["passes"].erase(gated["passes"].begin() + 3);
    gated["passes"].insert(gated["passes"].begin() + 3, Json{
        {"name", "field_step"}, {"phase", "update"}, {"kernel", "field_step.glsl"},
        {"inputs", {{"prior", "simulation.read"}}},
        {"outputs", {"simulation.write"}},
    });
    gated["passes"][4]["inputs"] = {{"simulation", "simulation.read"}};
    check(bool(f.load(gated)), "run-only GPU update admits a persistent field kernel and Render sampling");
    auto invalid_fields = gated;
    invalid_fields["fields"]["simulation"]["lifetime"] = "transient";
    check(!f.load(invalid_fields), "window lifecycle fields must be persistent");
    invalid_fields = gated;
    invalid_fields["passes"][3]["phase"] = "initialize";
    check(!f.load(invalid_fields), "window lifecycle kernels cannot initialize fields");
    invalid_fields = gated;
    invalid_fields["passes"][3]["phase"] = "render";
    check(!f.load(invalid_fields), "window lifecycle kernels cannot run in Render");
    invalid_fields = gated;
    invalid_fields["passes"][3]["inputs"] = {{"prior", "simulation.write"}};
    check(!f.load(invalid_fields), "kernel cannot read a write-side field");
    invalid_fields = gated;
    invalid_fields["passes"][2]["outputs"] = {"simulation"};
    check(!f.load(invalid_fields), "Project cannot initialize persistent GPU fields");
    invalid_fields = gated;
    invalid_fields["passes"].erase(invalid_fields["passes"].begin() + 3);
    check(!f.load(invalid_fields), "window lifecycle fields require an Update kernel");

    auto gated_package = f.load(gated);
    check(bool(gated_package), "kernel-only lifecycle package loads");
    if (!gated_package)
        return;
    package = *gated_package;
    check(bool(validate_package(package)), "programmatic persistent kernel field accepted");
    package.fields[0].lifetime = Lifetime::Transient;
    check(!validate_package(package), "programmatic lifecycle transient field rejected");
    package = *gated_package;
    package.passes[3].phase = Phase::Initialize;
    check(!validate_package(package), "programmatic lifecycle initialization kernel rejected");
    package = *gated_package;
    package.textures.push_back(Texture{.name = "private", .size = {.width = 16, .height = 16}, .image = {}});
    auto raster = package.passes.back();
    raster.name = "raster";
    raster.phase = Phase::Update;
    raster.inputs.clear();
    raster.outputs = {{ResourceKind::Texture, 0, Side::Single}};
    package.passes.insert(package.passes.begin() + 4, std::move(raster));
    check(bool(validate_package(package)), "programmatic mixed raster and compute updates accepted");
    package.passes[4].inputs = {{"simulation", {ResourceKind::Field, 0, Side::Read}}};
    check(!validate_package(package), "programmatic raster Update cannot read fields");

    auto raster_gated = manifest;
    raster_gated["window_lifecycle"]["gpu_update"] = {{"run_parameter", "advance"}};
    raster_gated["textures"]["state"] = {{"width", 16}, {"height", 16}, {"ping_pong", true}};
    check(bool(f.load(raster_gated)), "run-only GPU update admits a fixed-size private texture tail");
    raster_gated["passes"].erase(raster_gated["passes"].begin() + 3);
    check(!f.load(raster_gated), "run-only GPU update requires a private Update tail");
}
void workspace_capture_contract() {
    Fixture f;
    f.file("views.frag", "layout(location=0) out vec4 color; void main(){color=texture(beforeView,hypr_uv);}\n");
    Json j = {{"version", 2}, {"events", {"workspace"}},
        {"workspace_capture", {{"profile", "window_coverage"}}},
        {"passes", Json::array({{{"name", "show"}, {"phase", "render"}, {"fragment", "views.frag"},
            {"inputs", {{"beforeView", "workspace.source.before_windows"}}}, {"outputs", {"output"}}}})}};
    auto loaded = f.load(j);
    check(bool(loaded), "workspace capture manifest");
    check(loaded->workspace_capture.timing == WorkspaceCaptureTiming::Configured, "workspace timing default");
    check(!loaded->workspace_capture.live_layers, "isolated captures include shell layers by default");
    auto live = j;
    live["workspace_capture"] = {{"profile", "scene_stack"}, {"live_layers", true}};
    const auto live_package = f.load(live);
    check(live_package && live_package->workspace_capture.live_layers,
        "scene stack can opt in to compositor-owned live layers");
    live["workspace_capture"].erase("live_layers");
    const auto baked_package = f.load(live);
    check(baked_package && baked_package->workspace_capture != live_package->workspace_capture,
        "changing layer ownership invalidates capture policy identity");
    live["workspace_capture"]["live_layers"] = "true";
    check(!f.load(live), "live layer selection is strictly boolean");
    live = j;
    live["workspace_capture"]["live_layers"] = true;
    check(!f.load(live), "window coverage cannot change compositor layer routing");
    auto bad = j; bad["workspace_capture"]["live_boundary"] = 1; check(!f.load(bad), "unknown boundary rejected");
    bad = j; bad["workspace_capture"]["extra"] = true; check(!f.load(bad), "unknown capture field");
    bad = j; bad["version"] = 1; check(!f.load(bad), "capture requires v2");
    bad = j; bad["events"] = {"workspace", "open"}; check(!f.load(bad), "capture requires workspace only");
    bad = j; bad["bounds"] = {0, 0, 0, 0}; check(!f.load(bad), "explicit legacy bounds forbidden");
    bad = j; bad["blur_mask"] = false; check(!f.load(bad), "explicit legacy mask forbidden");
    bad = j; bad["environment"] = Json::object(); check(!f.load(bad), "explicit environment forbidden");
    bad = j; bad["passes"][0]["inputs"]["beforeView"] = "workspace.source.composite"; check(!f.load(bad), "profile mismatch");
    bad = j; bad["passes"][0]["inputs"]["beforeView"] = "source"; check(!f.load(bad), "legacy source forbidden");
    bad = j; bad["passes"][0]["inputs"] = Json::object(); check(!f.load(bad), "capture must declare view");
    bad = j; bad["passes"][0]["phase"] = "update"; check(!f.load(bad), "view cannot be used in update");
    auto p = *loaded;
    p.passes[0].inputs[0].resource.index = WORKSPACE_VIEW_COUNT;
    check(!validate_package(p), "programmatic out-of-range view rejected");
    p = *loaded; p.passes[0].outputs[0] = {ResourceKind::WorkspaceView, 1, Side::Single};
    check(!validate_package(p), "view cannot be an output");
    p = *loaded; p.passes[0].fragment += "\nvec4 illegal() { return texture(hypr_destination, vec2(0)); }\n";
    check(!validate_package(p), "legacy sampler forbidden in programmatic shaders");
    p = *loaded; p.passes[0].fragment =
        "uniform lowp sampler2D beforeView; layout(location=0) out vec4 color; void main(){color=texture(beforeView,hypr_uv);}";
    check(!validate_package(p), "workspace view uniform cannot be redeclared");
    p = *loaded; p.workspace_capture.profile = WorkspaceCaptureProfile::Legacy;
    check(!validate_package(p), "legacy profile cannot access workspace views");
    bad = j; bad["workspace_capture"] = {{"profile", "composite"}, {"timing", "native"}};
    bad["passes"][0]["inputs"]["beforeView"] = "workspace.destination.composite";
    check(bool(f.load(bad)), "composite and native timing accepted");
    bad["textures"]["workspace.source.composite"] = Json::object();
    check(!f.load(bad), "opted-in workspace view namespace cannot shadow resources");
    auto legacy = j;
    legacy.erase("workspace_capture");
    legacy["textures"]["workspace.source.composite"] = Json::object();
    legacy["passes"][0]["inputs"]["beforeView"] = "workspace.source.composite";
    auto legacy_loaded = f.load(legacy);
    check(legacy_loaded && legacy_loaded->passes[0].inputs[0].resource.kind == ResourceKind::Texture,
        "legacy package still resolves a dotted resource name");
}
} // namespace
int main() {
    try {
        shorthand_and_abi();strict_schema();depth_attachment_contract();parameters();dependencies();mutable_texture_extents();blend_modes();assets_and_buffers();volume_assets();raw_half_texture_assets();meshes_and_feedback();
        event_capability_manifest();
        mesh_index_assets();
        precision_and_transient_initialization();
        environment_contracts();
        compute_fields_and_kernels();
        cpu_stages();
        continuation_manifest();
        screen_layer_manifest();
        window_lifecycle_manifest();
        window_capture_projection_manifest();
        window_worker_contract();
        window_lifecycle_material_contract();
        window_lifecycle_programmatic_validation();
        window_gpu_update_contract();
        std::cout << "PackageTests passed\n";return 0;
    } catch(const std::exception &error) {std::cerr << "PackageTests: " << error.what() << '\n';return 1;}
}
