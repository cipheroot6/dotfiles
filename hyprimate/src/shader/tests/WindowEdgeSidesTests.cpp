#include "shader/GlesRuntime.hpp"

#include <EGL/egl.h>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#include "../../../examples/shaders/hyprimate_window_v1.h"
#include "Check.hpp"
#include "GlHarness.hpp"

namespace {
    using namespace hyprimate::shader;

    constexpr std::uint32_t AVAILABLE = HYPRIMATE_WINDOW_EDGE_SIDES_AVAILABLE;
    constexpr std::uint32_t ALONE = HYPRIMATE_WINDOW_EDGE_SIDES_ALONE;
    constexpr std::uint32_t TOP = 1U << HYPRIMATE_WINDOW_EDGE_TOP;
    constexpr std::uint32_t RIGHT = 1U << HYPRIMATE_WINDOW_EDGE_RIGHT;

    Package fixture(std::string wasm) {
        Package package;
        package.version = 2;
        package.wasm = std::move(wasm);
        package.events = {Event::Open, Event::Close, Event::Move, Event::Resize};
        package.window_lifecycle.emplace();
        package.window_lifecycle->edge_sides = true;
        package.parameters.push_back(Parameter{.name = "bounded",
            .initial = Value{.type = ValueType::Int}, .minimum = 0, .maximum = 1});
        package.passes.resize(4);
        for (unsigned i = 0; i < 3; ++i) {
            auto &pass = package.passes[i];
            constexpr const char *entries[]{"begin", "observe", "project"};
            pass.name = entries[i];
            pass.cpu = entries[i];
            pass.phase = i == 0 ? Phase::Initialize : Phase::Update;
            pass.clear = false;
        }
        auto &draw = package.passes.back();
        draw.name = "draw";
        draw.vertex = default_vertex();
        draw.fragment = "layout(location=0) out vec4 color; void main() { color = vec4(0.0); }";
        draw.outputs = {{ResourceKind::Output, 0, Side::Single}};
        return package;
    }

    HyprimateWindowObservationV1 observation(std::uint64_t tick, Event event) {
        HyprimateWindowObservationV1 input{};
        input.tick = tick;
        input.event = static_cast<std::uint32_t>(event);
        input.previous_event = HYPRIMATE_WINDOW_NO_PREVIOUS_EVENT;
        input.phase = HYPRIMATE_WINDOW_OBSERVE;
        input.flags = HYPRIMATE_WINDOW_EVENT_ENTRY;
        input.requested_duration_s = input.scale = 1;
        for (double *box : {input.body, input.capture, input.goal_body, input.rest_capture,
                 input.screen, input.work_area}) box[2] = box[3] = 32;
        return input;
    }

    bool projected_mask(Instance &instance, HyprimateWindowObservationV1 input, std::uint32_t mask,
        std::string &error) {
        input.phase = HYPRIMATE_WINDOW_PROJECT;
        Frame frame{};
        frame.tick = input.tick;
        frame.event = static_cast<Event>(input.event);
        frame.duration = frame.scale = 1;
        frame.width = frame.height = 32;
        if (!instance.project_window(input, frame, error)) {
            std::fprintf(stderr, "project edge summary: %s\n", error.c_str());
            return false;
        }
        const auto *staged = instance.window_pose(WindowPoseSelection::Staged);
        return staged && staged->tick == input.tick && staged->pose.progress == static_cast<float>(mask) / 64.F;
    }

    void run(const char *guest_path) {
        std::ifstream module(guest_path, std::ios::binary);
        auto package = fixture(std::string{std::istreambuf_iterator<char>{module}, {}});
        const auto values = parameter_values(package);
        Program program;
        Instance instance;
        std::string error;
        if (!values || !program.initialize_window(package, *values, error, eglGetProcAddress) ||
            !instance.initialize(program, 32, 32, error)) {
            std::fprintf(stderr, "prepare edge summary fixture: %s\n", error.c_str());
            CHECK(false);
            return;
        }
        package.window_lifecycle->edge_sides = false;
        Program opted_out;
        CHECK(!opted_out.initialize_window(std::move(package), *values, error, eglGetProcAddress));

        HyprimateWindowStepResultV1 step{};
        const auto open = observation(1, Event::Open);
        for (auto invalid : {TOP, AVAILABLE | ALONE | RIGHT, AVAILABLE | (1U << 12)}) {
            CHECK(!instance.observe_window(open, *values, step, error, invalid));
            CHECK(error.find("edge-sides") != std::string::npos);
        }
        CHECK(instance.observe_window(open, *values, step, error, AVAILABLE | TOP | RIGHT));
        auto invalid_bank = *values;
        invalid_bank.front().integer = 2;
        CHECK(!instance.observe_window(observation(2, Event::Close), invalid_bank, step, error, AVAILABLE | ALONE));
        CHECK(projected_mask(instance, open, AVAILABLE | TOP | RIGHT, error));

        const auto close = observation(2, Event::Close);
        CHECK(instance.observe_window(close, *values, step, error, AVAILABLE | ALONE));
        CHECK(projected_mask(instance, close, AVAILABLE | ALONE, error));
        const auto move = observation(3, Event::Move);
        CHECK(!instance.observe_window(move, *values, step, error, AVAILABLE | RIGHT));
        CHECK(instance.observe_window(move, *values, step, error));
        CHECK(projected_mask(instance, move, 0, error));
        const auto resize = observation(4, Event::Resize);
        CHECK(!instance.observe_window(resize, *values, step, error, AVAILABLE | RIGHT));
        CHECK(instance.observe_window(resize, *values, step, error));
        CHECK(projected_mask(instance, resize, 0, error));
        auto bypass = observation(5, Event::Open);
        bypass.flags |= HYPRIMATE_WINDOW_WORKSPACE_BYPASS;
        CHECK(!instance.observe_window(bypass, *values, step, error, AVAILABLE | TOP));
        CHECK(instance.observe_window(bypass, *values, step, error));
    }
}  // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    const gl_harness::CContext context(32, 32);
    if (!context.valid()) return 77;
    run(argv[1]);
    return g_failures == 0 ? 0 : 1;
}
