#include "shader/GlesRuntime.hpp"
#include "GlHarness.hpp"
#include "compute/tests/DrmEglContext.hpp"
#include <memory>
#include <array>
#include <cstdio>
#include <string_view>
using namespace hyprimate::shader;

struct Image {
    GLuint texture = 0, fb = 0;
    Image() {
        glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 64, 64);
        glGenFramebuffers(1, &fb); glBindFramebuffer(GL_FRAMEBUFFER, fb);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const GLfloat clear[] = {0, 0, 0, 0}; glClearBufferfv(GL_COLOR, 0, clear);
    }
    ~Image() { glDeleteFramebuffers(1, &fb); glDeleteTextures(1, &texture); }
    Target target() const { return {.framebuffer=fb, .texture=texture, .width=64, .height=64}; }
    std::array<unsigned char,4> pixel(int x, int y) const {
        std::array<unsigned char,4> p{}; glBindFramebuffer(GL_FRAMEBUFFER, fb);
        glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,p.data()); return p;
    }
};
int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) return 2;
    std::unique_ptr<gl_harness::CContext> context;
    std::unique_ptr<hyprimate::compute::fixture::DrmEglContext> device;
    if (argc == 3 && std::string_view(argv[2]).starts_with("/dev/dri/")) {
        device = std::make_unique<hyprimate::compute::fixture::DrmEglContext>(argv[2],64,64);
        if (!device->valid()) return 77;
    } else {
        context = std::make_unique<gl_harness::CContext>(64,64);
        if (!context->valid()) return 77;
    }
    GLint major=0, minor=0; glGetIntegerv(GL_MAJOR_VERSION,&major); glGetIntegerv(GL_MINOR_VERSION,&minor);
    std::printf("GL %s; renderer %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    if (argc == 3 && std::string_view(argv[2]) == "--require-es30" && (major != 3 || minor != 0)) return 77;
    auto package = load_package(argv[1]);
    if (!package) { std::fprintf(stderr,"load: %s\n",package.error().c_str()); return 1; }
    if (package->continuations.size() != 1 || package->continuations[0].diagnostic_only) return 1;
    auto values = parameter_values(*package); std::string error; Program program;
    if (!values || !program.initialize_window(std::move(*package), *values, error, eglGetProcAddress)) {
        std::fprintf(stderr,"prepare: %s\n",error.c_str()); return 1;
    }
    HyprimateContinuationScreenV1 screen{.tick=1, .elapsed_s=1, .delta_s=.016, .width=64, .height=64};
    HyprimateContinuationOutputV1 output{.logical={0,0,64,64}, .scale=1, .regular_scope=1, .stream_seed=1};
    std::array<HyprimateContinuationDrawV1,1> draws{}; HyprimateContinuationFrameResultV1 result{};
    Image scratch, target;
    Instance empty;
    if (!empty.initialize_continuation(program,0,64,64,error) ||
        !empty.update_continuation(screen,output,{},scratch.target(),result,draws,error) ||
        result.status != HYPRIMATE_CONTINUATION_COMPLETE || result.draw_count != 0 ||
        target.pixel(25,40) != std::array<unsigned char,4>{0,0,0,0}) {
        std::fprintf(stderr,"no-record: %s\n",error.c_str()); return 1;
    }
    Instance consumer;
    std::array<float,2> record{20,16};
    ContinuationInput input{.producer_token=7,.progress=.5f,.scope_tag=1,.records=std::as_bytes(std::span(&record,1))};
    if (!consumer.initialize_continuation(program,0,64,64,error) ||
        !consumer.update_continuation(screen,output,std::span(&input,1),scratch.target(),result,draws,error) ||
        result.status != HYPRIMATE_CONTINUATION_RUNNING || result.draw_count != 1 ||
        !consumer.render_continuation(0,target.target(),error) ||
        target.pixel(25,40) != std::array<unsigned char,4>{255,0,255,255} ||
        target.pixel(10,40) != std::array<unsigned char,4>{0,0,0,0} ||
        !consumer.accept_continuation(1)) {
        std::fprintf(stderr,"positive: %s\n",error.c_str()); return 1;
    }
    screen.tick=2; screen.elapsed_s=3;
    if (!consumer.update_continuation(screen,output,{},scratch.target(),result,draws,error) ||
        result.status != HYPRIMATE_CONTINUATION_COMPLETE || result.draw_count != 0) {
        std::fprintf(stderr,"expiry: %s\n",error.c_str()); return 1;
    }
    std::puts("PASS: exact marker, no-record, expiry");
}
