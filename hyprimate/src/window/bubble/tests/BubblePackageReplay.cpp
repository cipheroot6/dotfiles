// Same-context package/native comparison. The package target is always private.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include "GlHarness.hpp"
#include "bubble_shaders_generated.hpp"
#include "shader/GlesRuntime.hpp"
#include "window/bubble/Bubble.hpp"
#include "window/bubble/BubbleMaterial.hpp"
#include "window/bubble/BubbleOptics.hpp"

namespace {
namespace s = hyprimate::shader;
using Pixel = std::array<unsigned char, 4>;
using Image = std::vector<Pixel>;
void require(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }

void check_film_asset(const s::Package &package) {
    const auto found = std::ranges::find(package.textures, std::string_view{"film"}, &s::Texture::name);
    require(found != package.textures.end() && found->format == s::Format::RGBA16F &&
        found->image_width == 512 && found->image_height == 32 &&
        found->image.size() == 512u * 32u * 8u && found->linear && !found->repeat,
        "loaded film texture has incorrect format, dimensions, or sampling");
    const auto table = hyprimate::bubble_thin_film_table();
    require(table.thickness_samples == 512 && table.cosine_samples == 32 &&
        table.rgb.size() == 512u * 32u * 3u, "invalid native film table");
    for (std::size_t pixel = 0; pixel < table.rgb.size() / 3; ++pixel) {
        for (std::size_t channel = 0; channel < 4; ++channel) {
            const _Float16 value = channel == 3 ? _Float16(1) : _Float16(table.rgb[pixel * 3 + channel]);
            const auto expected = std::bit_cast<std::uint16_t>(value);
            std::uint16_t actual = 0;
            std::memcpy(&actual, found->image.data() + (pixel * 4 + channel) * 2, sizeof(actual));
            require(actual == expected, "loaded RGBA16F film texel differs from native table");
        }
    }
}

struct Target {
    GLuint texture = 0, fbo = 0;
    unsigned width, height;
    Target(unsigned w, unsigned h) : width(w), height(h) {
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "incomplete framebuffer");
    }
    ~Target() { glDeleteFramebuffers(1, &fbo); glDeleteTextures(1, &texture); }
    s::Target descriptor() const {
        return {.framebuffer=fbo, .texture=texture, .width=width, .height=height,
            .clear_before_render=true};
    }
    void bind() const { glBindFramebuffer(GL_FRAMEBUFFER, fbo); glViewport(0, 0, width, height); }
    void clear(float r=0, float g=0, float b=0, float a=0) const {
        bind(); glDisable(GL_SCISSOR_TEST); glClearColor(r,g,b,a); glClear(GL_COLOR_BUFFER_BIT);
    }
    Image pixels() const {
        Image result(width * height);
        bind(); glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
        return result;
    }
};

struct Native {
    CBubbleMaterial material;
    SBubblePrograms programs{};
    Native() {
        programs = {
            .membrane=gl_harness::build_program(bubble_shader::VERTEX.data(), bubble_shader::FRAGMENT.data()),
            .curl=gl_harness::build_program(bubble_shader::CURL_VERTEX.data(), bubble_shader::CURL_FRAGMENT.data()),
            .particles=gl_harness::build_program(bubble_shader::PARTICLE_VERTEX.data(), bubble_shader::PARTICLE_FRAGMENT.data()),
            .film=gl_harness::build_program(bubble_shader::FILM_VERTEX.data(), bubble_shader::FILM_FRAGMENT.data()),
            .micro=gl_harness::build_program(bubble_shader::MICROBUBBLE_VERTEX.data(), bubble_shader::MICROBUBBLE_FRAGMENT.data())};
        require(programs.membrane && programs.curl && programs.particles && programs.film && programs.micro &&
            material.initialize(programs), "native material initialization failed");
    }
    ~Native() {
        material.release();
        for (auto p : {programs.membrane, programs.curl, programs.particles, programs.film, programs.micro}) glDeleteProgram(p);
    }
    SBubbleTarget target(const Target &t) const {
        return {.canvas={double(t.width),double(t.height)}, .origin={0,0}, .source_pos={0,0},
            .source_size={double(t.width),double(t.height)}};
    }
    void bubbles(const Target &t, std::span<const hyprimate::BubbleMicro> bubbles) {
        t.bind(); glDisable(GL_SCISSOR_TEST); glEnable(GL_BLEND);
        glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_ONE_MINUS_DST_ALPHA, GL_ONE, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
        material.draw_microbubbles(bubbles, {double(t.width),double(t.height)}, target(t));
        glDisable(GL_BLEND);
    }
};

void compare(const Image &actual, const Image &expected, int tolerance, const char *label) {
    require(actual.size() == expected.size(), "image dimensions differ");
    int maximum=0; std::size_t worst=0;
    for (std::size_t i=0; i<actual.size(); ++i) for (int c=0; c<4; ++c) {
        const int d=std::abs(int(actual[i][c])-int(expected[i][c]));
        if (d>maximum) { maximum=d; worst=i; }
    }
    if (maximum>tolerance) throw std::runtime_error(std::string(label)+" max error "+std::to_string(maximum)+" at pixel "+std::to_string(worst));
}
Image over(const Image &front, const Image &back) {
    Image out=front;
    for (std::size_t i=0; i<out.size(); ++i) for (int c=0; c<4; ++c)
        out[i][c]=static_cast<unsigned char>(std::clamp(std::lround(front[i][c] + back[i][c]*(255-front[i][3])/255.0),0L,255L));
    return out;
}
void initialize(s::Program &program, s::Instance &instance, s::Package package, unsigned w, unsigned h,
    bool expanded=false) {
    std::string error;
    auto values=s::parameter_values(package,expanded ? R"({"expanded_canvas":true})" : "{}");
    require(bool(values), values ? "" : values.error());
    require(program.initialize(std::move(package), *values, error, eglGetProcAddress), error);
    require(instance.initialize(program, w, h, error), error);
}
void render(s::Instance &instance, const Target &target, s::Frame frame) {
    std::string error;
    instance.advance(frame);
    require(instance.render_source_free(target.descriptor(), true, error), error);
}

// Exercise the production geometry: the framebuffer is larger than the logical owner
// and the owner's position within it is fractional. Render the native parent first,
// then destination-over the private guest layer into that same framebuffer.
void expanded_owner(const s::Package &package, Native &native, std::uint64_t seed) {
    constexpr unsigned W=401, H=307;
    constexpr hyprimate::Vec2 SIZE{320,230};
    const SBubbleTarget placement{.canvas={W,H}, .origin={0,0},
        .source_pos={37.25,29.75}, .source_size=SIZE};
    const std::array<float,4> domain{
        float(-placement.source_pos.x / SIZE.x), float(-placement.source_pos.y / SIZE.y),
        float(W / SIZE.x), float(H / SIZE.y)};
    Target guest(W,H), actual(W,H), reference(W,H), transparent(W,H);
    s::Program program; s::Instance instance;
    initialize(program,instance,package,W,H,true);
    const auto composite=gl_harness::build_program(
        R"(#version 300 es
void main() {
    vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));
    gl_Position=vec4(p*2.0-1.0,0,1);
})",
        R"(#version 300 es
precision highp float;
uniform sampler2D layer;
out vec4 color;
void main() { color=texelFetch(layer,ivec2(gl_FragCoord.xy),0); })");
    require(composite != 0, "private composition shader failed");
    GLuint vao=0; glGenVertexArrays(1,&vao);
    hyprimate::Bubble bubble;
    bubble.begin(hyprimate::Transition::Open, hyprimate::BubbleDuration{2}, seed, SIZE);
    transparent.clear();
    bool overlap=false, visible=false;
    for (unsigned tick=1; tick<=64 && bubble.opening(); ++tick) {
        bubble.advance(.025);
        const auto sample=bubble.formation_sample();
        const auto &frame=bubble.frame(SIZE);
        std::string error;
        instance.advance({.tick=tick, .seed=sample.seed, .event=s::Event::Open,
            .progress=sample.progress(), .width=float(SIZE.x), .height=float(SIZE.y),
            .geometry=domain});
        auto target=guest.descriptor(); target.domain=domain;
        require(instance.render_source_free(target,true,error), error);
        SBubbleImages images{}; images.window=transparent.texture; images.texture_size={W,H};
        auto parent=frame; parent.formation_count=0;
        reference.clear(); reference.bind(); glDisable(GL_BLEND);
        native.material.draw_membranes(frame,placement,images);
        actual.clear(); actual.bind(); glDisable(GL_BLEND);
        native.material.draw_membranes(parent,placement,images);
        const auto front=actual.pixels(), layer=guest.pixels();
        for (unsigned y=0; y<H; ++y) for (unsigned x=0; x<W; ++x) {
            const auto i=std::size_t(y)*W+x;
            overlap |= front[i][3]>0 && front[i][3]<255 && layer[i][3]>0;
            visible |= layer[i][3]>0;
        }
        actual.bind(); glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD);
        glBlendFuncSeparate(GL_ONE_MINUS_DST_ALPHA,GL_ONE,GL_ONE_MINUS_DST_ALPHA,GL_ONE);
        glUseProgram(composite); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,guest.texture);
        glUniform1i(glGetUniformLocation(composite,"layer"),0);
        glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES,0,3); glDisable(GL_BLEND);
        compare(actual.pixels(),reference.pixels(),6,"expanded owner destination-over");
    }
    // The next fixture enters the runtime with the caller's program still current.
    // Deleting a bound program leaves it pending deletion until it is unbound.
    glUseProgram(0);
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glDeleteVertexArrays(1,&vao); glDeleteProgram(composite);
    require(overlap,"expanded parent and guest never overlapped");
    require(visible,"expanded guest layer was empty");
}

void replay(const s::Package &package, Native &native, unsigned width, unsigned height, std::uint64_t seed,
    bool &small, bool &large, bool &visible) {
    Target result(width,height), reference(width,height);
    s::Program program; s::Instance instance;
    initialize(program,instance,package,width,height);
    hyprimate::BubbleFormation model;
    hyprimate::Vec2 size{double(width),double(height)};
    model.begin(size,seed);
    for (unsigned tick=1; tick<=64; ++tick) {
        const float progress=float(tick-1)/63.f;
        model.advance(progress,size);
        hyprimate::BubbleFrame frame{}; frame.size=size; model.writeFrame(frame);
        auto bubbles=std::span(frame.formation).first(frame.formation_count);
        for (const auto &b:bubbles) if (b.visibility>0 && b.radius>0) {
            small |= b.radius<3; large |= b.radius>10; visible=true;
        }
        render(instance,result,{.tick=tick,.seed=seed,.event=s::Event::Open,.progress=progress,
            .elapsed=progress,.delta=1.f/63,.duration=1,.width=float(width),.height=float(height)});
        reference.clear(); native.bubbles(reference,bubbles);
        compare(result.pixels(),reference.pixels(),5,"formation RGBA");
    }
}

void neck_and_parent(s::Package package, Native &native) {
    constexpr unsigned W=256,H=192;
    Target result(W,H), reference(W,H), parent(W,H), transparent(W,H);
    // This synthetic, overlapping pair exercises the exact same material with a neck, collapse,
    // squashing, and unequal thicknesses; formation itself currently emits no attached films.
    std::array<hyprimate::BubbleMicro,3> bubbles{};
    bubbles[0]={.centre={-15,-4},.radius=29,.growth=.72,.anchor={-58,9},.attach=.8,.collapse=.12,
        .thickness=380,.seed=.27,.flow=.6,.visibility=.83,.squash={.08,-.05}};
    bubbles[1]={.centre={7,4},.radius=15,.growth=1,.anchor={7,4},.thickness=780,.seed=.72,.flow=1.1,.visibility=.8};
    bubbles[2]={.centre={22,8},.radius=0,.growth=1,.anchor={22,8},.visibility=1};
    std::array<std::array<float,16>,2> data{};
    for (std::size_t i=0; i<data.size(); ++i) { const auto &b=bubbles[i];
        data[i]={float(b.centre.x),float(b.centre.y),float(b.radius),float(b.growth),float(b.anchor.x),float(b.anchor.y),
            float(b.attach),float(b.collapse),float(b.thickness),float(b.seed),float(b.flow),float(b.visibility),float(b.squash.x),float(b.squash.y),0,0}; }
    package.wasm.clear();
    package.passes.erase(package.passes.begin(),package.passes.begin()+2);
    const auto count=std::ranges::find(package.parameters,std::string_view{"instance_count"},&s::Parameter::name);
    require(count!=package.parameters.end(),"missing instance_count");
    count->initial.integer=2;
    package.buffers[0].initial.resize(sizeof(data));
    std::memcpy(package.buffers[0].initial.data(),data.data(),sizeof(data));
    s::Program program; s::Instance instance;
    initialize(program,instance,std::move(package),W,H);
    render(instance,result,{.tick=1,.width=W,.height=H});
    const Image layer=result.pixels();
    reference.clear(); native.bubbles(reference,bubbles);
    compare(layer,reference.pixels(),5,"synthetic neck RGBA");
    require(std::ranges::any_of(layer,[](const Pixel &p){return p[3]>0;}),"empty synthetic layer");
    // Premultiplied tinted destinations must not tint the soap material itself.
    for (const auto tint : {std::array<float,4>{0,0,0,0}, {0.12f,0.04f,0.02f,0.25f}, {0.02f,0.18f,0.10f,0.4f}}) {
        parent.clear(tint[0],tint[1],tint[2],tint[3]);
        const auto front=parent.pixels();
        native.bubbles(parent,bubbles);
        compare(over(front,layer),parent.pixels(),6,"destination-over tint");
    }
    // A native parent membrane is rendered first, then native companions are drawn behind it.
    parent.clear();
    hyprimate::BubbleFrame frame{}; frame.size={W,H};
    frame.window.half_size={72,52}; frame.window.corner=20; frame.window.visibility=.8;
    frame.window.film=.8; frame.window.thickness=520; frame.window.flow=.5;
    transparent.clear();
    parent.bind(); glDisable(GL_BLEND);
    SBubbleImages images{};
    images.window=transparent.texture;
    images.texture_size={W,H};
    native.material.draw_membranes(frame,native.target(parent),images);
    const auto front=parent.pixels();
    bool overlap=false;
    for (std::size_t i=0; i<front.size(); ++i)
        overlap |= front[i][3]>0 && front[i][3]<255 && layer[i][3]>0;
    require(overlap,"parent and companions did not overlap translucently");
    native.bubbles(parent,bubbles);
    compare(over(front,layer),parent.pixels(),6,"destination-over parent");
}
}
int main(int argc,char **argv) {
    if (argc!=2 && !(argc==3 && std::string_view(argv[2])=="--require-es30")) {
        std::fprintf(stderr,"usage: %s effect.json [--require-es30]\n",argv[0]); return 2;
    }
    try {
        gl_harness::CContext context(512,512); require(context.valid(),"EGL context unavailable");
        GLint major=0,minor=0; glGetIntegerv(GL_MAJOR_VERSION,&major); glGetIntegerv(GL_MINOR_VERSION,&minor);
        require(argc!=3 || (major==3 && minor==0),"actual GLES 3.0 required");
        auto package=s::load_package(argv[1]); require(bool(package),package ? "" : package.error());
        check_film_asset(*package);
        Native native; bool small=false,large=false,visible=false;
        for (auto size : {std::array<unsigned,2>{320,320}, {440,300}, {180,420}})
            for (std::uint64_t seed : {7ULL,0x123456789abcdef0ULL})
                replay(*package,native,size[0],size[1],seed,small,large,visible);
        expanded_owner(*package,native,0x123456789abcdef0ULL);
        require(visible && small && large,"formation size coverage was not reached");
        neck_and_parent(*package,native);
        std::puts("Bubble formation same-driver RGBA and parent composition passed");
        return 0;
    } catch (const std::exception &e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
}
