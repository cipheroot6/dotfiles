#include "shader/GlesRuntime.hpp"

#include <EGL/egl.h>
#include <GLES3/gl3.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

#include "Check.hpp"
#include "GlHarness.hpp"

namespace {
    using namespace hyprimate::shader;
    using Pixel = std::array<std::uint8_t, 4>;
    constexpr std::array<WorkspaceView, 4> PLANES{
        WorkspaceView::Wallpaper, WorkspaceView::BeforeWindows,
        WorkspaceView::AfterWindows, WorkspaceView::AfterShell};
    constexpr std::array<std::string_view, 4> PLANE_NAMES{
        "Wallpaper", "Before", "Windows", "Shell"};

    struct RenderTarget {
        Target target;
        RenderTarget() {
            target.width = target.height = 1;
            glGenTextures(1, &target.texture);
            glBindTexture(GL_TEXTURE_2D, target.texture);
            glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glGenFramebuffers(1, &target.framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                target.texture, 0);
            CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
            clear({17, 29, 43, 255});
        }
        RenderTarget(const RenderTarget &) = delete;
        RenderTarget &operator=(const RenderTarget &) = delete;
        ~RenderTarget() {
            glDeleteFramebuffers(1, &target.framebuffer);
            glDeleteTextures(1, &target.texture);
        }
        void clear(Pixel value) const {
            const std::array<GLfloat, 4> COLOR{
                static_cast<float>(value[0]) / 255.F, static_cast<float>(value[1]) / 255.F,
                static_cast<float>(value[2]) / 255.F, static_cast<float>(value[3]) / 255.F};
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.framebuffer);
            glClearBufferfv(GL_COLOR, 0, COLOR.data());
        }
        Pixel pixel() const {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, target.framebuffer);
            Pixel value{};
            glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data());
            return value;
        }
    };

    GLuint texture(Pixel value) {
        GLuint name = 0;
        glGenTextures(1, &name);
        glBindTexture(GL_TEXTURE_2D, name);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data());
        return name;
    }

    void fill_bank(std::array<GLuint, WORKSPACE_VIEW_COUNT> &views, bool destination,
        bool previous, Pixel wallpaper, Pixel before, Pixel windows, Pixel shell) {
        const std::array<Pixel, 4> colors{wallpaper, before, windows, shell};
        for (std::size_t plane = 0; plane < PLANES.size(); ++plane)
            views[workspace_view_index(destination, PLANES[plane], previous)] = texture(colors[plane]);
    }

    void delete_views(const std::array<GLuint, WORKSPACE_VIEW_COUNT> &views) {
        for (const auto name : views)
            if (name) glDeleteTextures(1, &name);
    }

    Package stack_package() {
        Package package;
        package.version = 2;
        package.events = {Event::Workspace};
        package.workspace_capture.profile = WorkspaceCaptureProfile::SceneStack;
        Pass pass;
        pass.name = "stack";
        pass.vertex = std::string(default_vertex());
        pass.outputs = {{ResourceKind::Output, 0, Side::Single}};
        for (const bool previous : {false, true}) {
            for (const bool destination : {false, true}) {
                for (std::size_t plane = 0; plane < PLANES.size(); ++plane) {
                    std::string name = previous ? "old" : "now";
                    name += destination ? "Destination" : "Source";
                    name += PLANE_NAMES[plane];
                    pass.inputs.push_back({name, {ResourceKind::WorkspaceView,
                        static_cast<std::uint16_t>(workspace_view_index(destination, PLANES[plane], previous)),
                        Side::Single}});
                }
            }
        }
        pass.fragment = R"(
layout(location=0) out vec4 color;
vec3 reconstructed(vec4 wallpaper, vec4 layer) {
    return wallpaper.rgb * (1.0 - layer.a) + layer.rgb * layer.a;
}
void main() {
    vec2 uv = hypr_uv;
    vec3 sourceNow = reconstructed(texture(nowSourceWallpaper, uv), texture(nowSourceWindows, uv));
    vec3 destinationNow = reconstructed(texture(nowDestinationWallpaper, uv), texture(nowDestinationWindows, uv));
    vec3 sourceOld = reconstructed(texture(oldSourceWallpaper, uv), texture(oldSourceWindows, uv));
    vec3 destinationOld = reconstructed(texture(oldDestinationWallpaper, uv), texture(oldDestinationWindows, uv));
    vec3 source;
    vec3 destination;
    if (hypr_workspace_live_mix.x == 1.0 && hypr_workspace_live_mix.y == 1.0) {
        source = reconstructed(texture(oldSourceWallpaper, uv), texture(oldSourceWindows, uv));
        destination = reconstructed(texture(oldDestinationWallpaper, uv), texture(oldDestinationWindows, uv));
    } else {
        source = mix(sourceOld, sourceNow, hypr_workspace_live_mix.x);
        destination = mix(destinationOld, destinationNow, hypr_workspace_live_mix.y);
    }
    vec4 coverage = texture(nowSourceBefore, uv) + texture(nowSourceShell, uv) +
        texture(nowDestinationBefore, uv) + texture(nowDestinationShell, uv) +
        texture(oldSourceBefore, uv) + texture(oldSourceShell, uv) +
        texture(oldDestinationBefore, uv) + texture(oldDestinationShell, uv);
    color = vec4(source.r, destination.g, source.b, 1.0) + coverage * 0.000001;
}
)";
        package.passes.push_back(std::move(pass));
        return package;
    }

    bool near(Pixel actual, Pixel expected) {
        for (std::size_t channel = 0; channel < actual.size(); ++channel) {
            if (std::abs(static_cast<int>(actual[channel]) - static_cast<int>(expected[channel])) > 2) {
                (void)std::fprintf(stderr, "pixel (%u,%u,%u,%u), expected (%u,%u,%u,%u)\n",
                    unsigned{actual[0]}, unsigned{actual[1]}, unsigned{actual[2]}, unsigned{actual[3]},
                    unsigned{expected[0]}, unsigned{expected[1]}, unsigned{expected[2]}, unsigned{expected[3]});
                return false;
            }
        }
        return true;
    }

    std::array<float, 3> over(Pixel background, Pixel layer) {
        std::array<float, 3> result{};
        const float alpha = layer[3] / 255.F;
        for (std::size_t channel = 0; channel < result.size(); ++channel)
            result[channel] = background[channel] / 255.F * (1.F - alpha) + layer[channel] / 255.F * alpha;
        return result;
    }

    Pixel expected(Pixel source_background, Pixel source_layer, Pixel destination_background,
        Pixel destination_layer, Pixel old_source_background, Pixel old_source_layer,
        Pixel old_destination_background, Pixel old_destination_layer, float source_mix,
        float destination_mix) {
        const auto source_now = over(source_background, source_layer);
        const auto source_old = over(old_source_background, old_source_layer);
        const auto destination_now = over(destination_background, destination_layer);
        const auto destination_old = over(old_destination_background, old_destination_layer);
        const float source_red = source_old[0] * (1.F - source_mix) + source_now[0] * source_mix;
        const float source_blue = source_old[2] * (1.F - source_mix) + source_now[2] * source_mix;
        const float destination_green = destination_old[1] * (1.F - destination_mix) +
            destination_now[1] * destination_mix;
        return {static_cast<std::uint8_t>(std::lround(source_red * 255.F)),
            static_cast<std::uint8_t>(std::lround(destination_green * 255.F)),
            static_cast<std::uint8_t>(std::lround(source_blue * 255.F)), 255};
    }

    void workspace_stack_sampling_and_validation() {
        const Pixel source_bg{20, 40, 60, 255}, source_layer{220, 100, 20, 128};
        const Pixel destination_bg{10, 80, 120, 255}, destination_layer{210, 30, 90, 64};
        const Pixel old_source_bg{100, 20, 10, 255}, old_source_layer{40, 240, 60, 192};
        const Pixel old_destination_bg{70, 30, 150, 255}, old_destination_layer{50, 200, 10, 160};
        std::array<GLuint, WORKSPACE_VIEW_COUNT> views{};
        fill_bank(views, false, false, source_bg, {5, 7, 11, 255}, source_layer, {13, 17, 19, 255});
        fill_bank(views, true, false, destination_bg, {23, 29, 31, 255}, destination_layer, {37, 41, 43, 255});
        fill_bank(views, false, true, old_source_bg, {47, 53, 59, 255}, old_source_layer, {61, 67, 71, 255});
        fill_bank(views, true, true, old_destination_bg, {73, 79, 83, 255}, old_destination_layer, {89, 97, 101, 255});

        const auto package = stack_package();
        Program program;
        Instance instance;
        std::string error;
        RenderTarget output;
        if (!program.initialize(package, {}, error, eglGetProcAddress)) {
            (void)std::fprintf(stderr, "workspace stack program: %s\n", error.c_str());
            CHECK(false);
            delete_views(views);
            return;
        }
        if (!instance.initialize(program, 1, 1, error)) {
            (void)std::fprintf(stderr, "workspace stack instance: %s\n", error.c_str());
            CHECK(false);
            delete_views(views);
            return;
        }
        Source source{.width = 1, .height = 1, .workspace_views = views,
            .workspace_view_mix = {0.25F, 0.75F}, .workspace_same_wallpaper = false};
        instance.advance({.tick = 1, .event = Event::Workspace, .progress = 0.5F});
        CHECK(instance.render(source, output.target, true, error));
        CHECK(near(output.pixel(), expected(source_bg, source_layer, destination_bg,
            destination_layer, old_source_bg, old_source_layer, old_destination_bg,
            old_destination_layer, 0.25F, 0.75F)));

        source.workspace_view_mix = {1.F, 1.F};
        for (const bool destination : {false, true})
            for (const auto plane : PLANES)
                views[workspace_view_index(destination, plane, true)] = 0;
        output.clear({17, 29, 43, 255});
        CHECK(instance.render(source, output.target, false, error));
        CHECK(near(output.pixel(), expected(source_bg, source_layer, destination_bg,
            destination_layer, source_bg, source_layer, destination_bg, destination_layer,
            1.F, 1.F)));

        const auto expect_rejected_without_draw = [&](std::array<GLuint, WORKSPACE_VIEW_COUNT> &bad_views,
                                                       std::array<float, 2> mix) {
            source.workspace_views = bad_views;
            source.workspace_view_mix = mix;
            output.clear({17, 29, 43, 255});
            const auto draws = instance.statistics().draws;
            CHECK(!instance.render(source, output.target, false, error));
            CHECK(instance.statistics().draws == draws);
            CHECK(near(output.pixel(), {17, 29, 43, 255}));
        };

        auto incomplete = views;
        incomplete[workspace_view_index(false, WorkspaceView::AfterShell)] = 0;
        expect_rejected_without_draw(incomplete, {1.F, 1.F});
        expect_rejected_without_draw(views, {0.5F, 1.F});
        auto aliased = views;
        aliased[workspace_view_index(false, WorkspaceView::AfterShell)] =
            aliased[workspace_view_index(false, WorkspaceView::BeforeWindows)];
        expect_rejected_without_draw(aliased, {1.F, 1.F});
        delete_views(views);
    }
}  // namespace

int main(int argc, char **argv) {
    const bool require_es30 = argc == 2 && std::string_view(argv[1]) == "--require-es30";
    const gl_harness::CContext context(32, 32);
    if (!context.valid()) return 77;
    if (require_es30) {
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (major != 3 || minor != 0) {
            (void)std::fprintf(stderr, "test requires an actual GLES 3.0 context\n");
            return 77;
        }
    }
    workspace_stack_sampling_and_validation();
    return g_failures == 0 ? 0 : 1;
}
