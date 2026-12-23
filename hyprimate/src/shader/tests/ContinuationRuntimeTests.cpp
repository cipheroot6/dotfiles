#include "shader/GlesRuntime.hpp"
#include "GlHarness.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>

using namespace hyprimate::shader;
namespace animation = hyprimate::animation;

namespace {
int failures = 0;
void check(bool value, const char *message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); ++failures; }
}
Pass cpu(const char *name, Phase phase) {
    Pass pass; pass.name = name; pass.cpu = name; pass.phase = phase; pass.clear = false; return pass;
}
Pass raster(const char *name) {
    Pass pass; pass.name = name; pass.phase = Phase::Render;
    pass.vertex = std::string(default_vertex());
    pass.fragment = "layout(location=0) out vec4 color; void main(){color=vec4(1,0,0,1);}";
    pass.outputs.push_back({ResourceKind::Output, 0, Side::Single});
    return pass;
}
Package package(std::string wasm) {
    Package result; result.version = 2; result.wasm = std::move(wasm);
    result.events = {Event::Open}; result.window_lifecycle.emplace();
    result.passes = {cpu("begin", Phase::Initialize), cpu("observe", Phase::Update),
        cpu("project", Phase::Update), raster("window_draw"),
        cpu("consumer_init", Phase::Initialize), cpu("consumer_update", Phase::Update), raster("screen_draw")};
    ContinuationDeclaration decl;
    decl.id = "marks"; decl.begin = 4; decl.end = 7; decl.max_draws = 1;
    decl.limits = {.stride = 4, .packet_records = 4, .tick_records = 16,
        .packet_bytes = 16, .tick_bytes = 64, .placements = 1ULL << 2};
    decl.lanes.push_back({.offset = 0, .kind = animation::RecordLaneKind::F32});
    decl.slices.push_back({ContinuationPlacement::PostWindows, 6, 7});
    result.continuations.push_back(std::move(decl));
    return result;
}
struct Image {
    GLuint texture = 0, framebuffer = 0;
    Image() {
        glGenTextures(1, &texture); glBindTexture(GL_TEXTURE_2D, texture);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 32, 32);
        glGenFramebuffers(1, &framebuffer); glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    }
    ~Image() { glDeleteFramebuffers(1, &framebuffer); glDeleteTextures(1, &texture); }
    Target target() const { return {.framebuffer = framebuffer, .texture = texture, .width = 32, .height = 32}; }
    std::array<unsigned char, 4> pixel() const {
        std::array<unsigned char, 4> value{}; glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glReadPixels(16, 16, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data()); return value;
    }
};
}

int main(int argc, char **argv) {
    const bool es30 = argc == 3 && std::string_view(argv[2]) == "--require-es30";
    if (argc != 2 && !es30) return 2;
    gl_harness::CContext context(32, 32);
    if (!context.valid()) return 77;
    GLint major = 0, minor = 0; glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (es30 && (major != 3 || minor != 0)) return 77;
    std::ifstream file(argv[1], std::ios::binary);
    std::string wasm{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    check(!wasm.empty(), "guest fixture loaded");
    auto spec = package(std::move(wasm));
    check(bool(validate_package(spec)), "continuation package validates");
    auto values = parameter_values(spec);
    Program program; std::string error;
    if (!values || !program.initialize_window(std::move(spec), *values, error, eglGetProcAddress)) {
        std::fprintf(stderr, "FAIL: preparing continuation: %s\n", error.c_str()); return 1;
    }
    Instance consumer, sibling;
    check(consumer.initialize_continuation(program, 0, 32, 32, error), "consumer initializes");
    check(sibling.initialize_continuation(program, 0, 32, 32, error), "separate Store initializes");
    Image scratch, candidate, other;
    HyprimateContinuationScreenV1 screen{.tick = 1, .elapsed_s = 0, .delta_s = 0.016, .width = 32, .height = 32};
    const HyprimateContinuationOutputV1 output{.logical = {0, 0, 32, 32}, .scale = 1, .regular_scope = 1, .stream_seed = 1};
    float record = 1;
    const ContinuationInput input{.producer_token = 7, .progress = 0.5F, .scope_tag = 1,
        .records = std::as_bytes(std::span(&record, 1))};
    check(!consumer.initialize_continuation(program, 0, 32, 32, error), "consumer Store cannot be reinitialized in place");
    std::array<HyprimateContinuationDrawV1, 1> draws{};
    HyprimateContinuationFrameResultV1 result{};
    HyprimateContinuationNoticeV1 notice{.producer_token = 7, .revision = 1, .event_seed = 9,
        .scope_tag = 1, .kind = HYPRIMATE_CONTINUATION_INTERRUPTED, .progress = 0.5F};
    const auto notice_span = std::span(&notice, 1);
    notice.progress = std::numeric_limits<float>::quiet_NaN();
    check(!consumer.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error,
        notice_span), "non-finite notice rejected without mutation");
    notice.progress = 0.5F;
    auto invalid_output = output;
    invalid_output.stream_seed = 0;
    check(!consumer.update_continuation(screen, invalid_output, std::span(&input, 1), scratch.target(), result, draws, error),
        "zero output partition seed rejected");
    check(consumer.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error,
        notice_span), "candidate update with ordered interruption notice");
    check(result.draw_count == 1 && draws[0].count == 3, "bounded result returned");
    check(!consumer.accept_continuation(1), "unaccounted candidate cannot commit");
    check(consumer.render_continuation(0, candidate.target(), error), "candidate draws privately");
    check(candidate.pixel()[0] == 255, "candidate raster contains expected pixels");
    check(!consumer.render_continuation(0, candidate.target(), error), "duplicate candidate draw denied");
    check(consumer.accept_continuation(1), "accounted candidate accepted");
    const auto before = consumer.statistics();
    check(!consumer.render_source_free(other.target(), false, error), "runtime replay cannot execute guest or raster");
    check(consumer.statistics().draws == before.draws && consumer.statistics().update_passes == before.update_passes,
        "denied replay does not mutate simulation");
    screen.tick = 2; screen.elapsed_s = 0.016;
    invalid_output.stream_seed = 2;
    check(!consumer.update_continuation(screen, invalid_output, std::span(&input, 1), scratch.target(), result, draws, error),
        "partition stream seed cannot change within a Store");
    invalid_output = output;
    invalid_output.special_scope = 2;
    check(!consumer.update_continuation(screen, invalid_output, std::span(&input, 1), scratch.target(), result, draws, error),
        "new workspace authority cannot be attached to an existing Store");
    record = std::numeric_limits<float>::quiet_NaN();
    check(!consumer.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error), "NaN intake rejected");
    record = 1;
    check(consumer.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error), "valid second candidate");
    consumer.reject_continuation();
    screen.tick = 3;
    check(!consumer.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error), "rejected mutation retires Store");
    check(sibling.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error), "sibling Store remains independent");
    Instance trapped, malformed, bad_draw;
    check(trapped.initialize_continuation(program, 0, 32, 32, error), "trap fixture initializes");
    check(malformed.initialize_continuation(program, 0, 32, 32, error), "malformed fixture initializes");
    check(bad_draw.initialize_continuation(program, 0, 32, 32, error), "draw failure fixture initializes");
    record = 2;
    check(!trapped.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error),
        "guest trap rejects candidate");
    record = 1;
    check(!trapped.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error),
        "trapped consumer remains retired");
    record = 3;
    check(!malformed.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error),
        "reserved frame result rejects candidate");
    record = 1;
    check(bad_draw.update_continuation(screen, output, std::span(&input, 1), scratch.target(), result, draws, error),
        "draw failure candidate updates");
    Target invalid{};
    check(!bad_draw.render_continuation(0, invalid, error), "invalid private target rejects draw");
    check(!bad_draw.accept_continuation(screen.tick), "failed candidate cannot promote");
    // A special-only or pinned partition must accept its own records and notices,
    // but must reject a regular tag before the guest can see it.
    for (const auto special_tag : {0u, 2u}) {
        Instance scoped;
        check(scoped.initialize_continuation(program, 0, 32, 32, error), "scoped Store initializes");
        auto facts = output;
        facts.regular_scope = 0;
        facts.special_scope = special_tag;
        check(!scoped.update_continuation(screen, facts, std::span(&input, 1), scratch.target(), result, draws, error),
            "out-of-scope regular record rejected");
        auto scoped_input = input;
        auto scoped_notice = notice;
        scoped_input.scope_tag = scoped_notice.scope_tag = special_tag;
        check(!scoped.update_continuation(screen, facts, std::span(&scoped_input, 1), scratch.target(), result, draws,
            error, notice_span), "out-of-scope regular notice rejected");
        check(scoped.update_continuation(screen, facts, std::span(&scoped_input, 1), scratch.target(), result, draws,
            error, std::span(&scoped_notice, 1)), "own scoped record and notice reach guest");
    }
    return failures ? 1 : 0;
}
