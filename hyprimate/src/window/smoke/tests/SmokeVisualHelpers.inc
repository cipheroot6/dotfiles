#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <ranges>
#include <utility>
#include <sstream>
#include <vector>
#include <time.h>

#include <EGL/egl.h>
#include <GLES3/gl32.h>

#include "shader/GlesRuntime.hpp"
#include "window/shared/EdgeFrame.hpp"

namespace {
    namespace smoke_package_replay {
        namespace s = hyprimate::shader;
        using hyprimate::Box;
        using hyprimate::Smoke;
        using hyprimate::SmokeFrame;
        using hyprimate::SmokeParams;
        using hyprimate::SmokeRoute;
        using hyprimate::Vec2;

        unsigned CANVAS_WIDTH = 1024;
        unsigned CANVAS_HEIGHT = 512;
        constexpr std::uint64_t ACQUISITION_SEED = 5;
        constexpr double FRAME_SECONDS = 1.0 / 60.0;
        // Match the native Smoke Open fallback duration on both lifecycle routes.
        constexpr double OPEN_SECONDS = 1.4;
        constexpr double CLOSE_SECONDS = 1.6;

        constexpr double BOUNDS_TOLERANCE = 1.0e-4;
        constexpr double TIME_TOLERANCE = 1.0e-4;
        // Compare each package to the native material on the same driver.
        // Allow small sampling/derivative differences, not changed trail structure.
        constexpr double FULL_MEAN_TOLERANCE = 0.125;
        constexpr unsigned FULL_P99_TOLERANCE = 4;
        constexpr unsigned FULL_MAX_TOLERANCE = 24;
        constexpr double ACTIVE_MEAN_TOLERANCE = 0.25;
        constexpr unsigned ACTIVE_P99_TOLERANCE = 8;
        constexpr unsigned ACTIVE_MAX_TOLERANCE = FULL_MAX_TOLERANCE;

        [[noreturn]] void fail(std::string message) {
            throw std::runtime_error(std::move(message));
        }

        void require(bool condition, std::string message) {
            if (!condition) fail(std::move(message));
        }

        void put_box(double (&destination)[4], const Box &box) {
            destination[0] = box.x;
            destination[1] = box.y;
            destination[2] = box.w;
            destination[3] = box.h;
        }

        Box read_box(const double (&source)[4]) {
            return {.x = source[0], .y = source[1], .w = source[2], .h = source[3]};
        }

        Box native_capture_bounds(const Box &model_bounds) {
            // SmokeLiveStyle expands the model's capture-local bounds by two logical pixels per side.
            return {.x = model_bounds.x - 2, .y = model_bounds.y - 2,
                .w = model_bounds.w + 4, .h = model_bounds.h + 4};
        }

        Box physical_box(const Box &box, double scale) {
            return {.x = box.x * scale, .y = box.y * scale,
                .w = box.w * scale, .h = box.h * scale};
        }

        bool close(double a, double b, double tolerance = BOUNDS_TOLERANCE) {
            return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tolerance;
        }

        void compare_box(const double (&wire)[4], const Box &native, std::string_view what, std::uint64_t tick) {
            const std::array expected{native.x, native.y, native.w, native.h};
            for (std::size_t i = 0; i < expected.size(); ++i) {
                if (!close(wire[i], expected[i])) {
                    fail("input contract mismatch at tick " + std::to_string(tick) + " (" +
                        std::string(what) + " component " + std::to_string(i) + "): native=" +
                        std::to_string(expected[i]) + " candidate=" + std::to_string(wire[i]));
                }
            }
        }

        const s::Value &parameter(const s::Package &package, const s::Values &values, std::string_view name) {
            const auto found = std::ranges::find(package.parameters, name, &s::Parameter::name);
            require(found != package.parameters.end(), "input contract mismatch: missing package parameter " +
                std::string(name));
            const auto index = static_cast<std::size_t>(found - package.parameters.begin());
            require(index < values.size(), "input contract mismatch: missing parameter value " + std::string(name));
            return values[index];
        }

        double scalar(const s::Package &package, const s::Values &values, std::string_view name) {
            const auto &value = parameter(package, values, name);
            require(value.type == s::ValueType::Float, "input contract mismatch: " + std::string(name) +
                " is not a float");
            return value.numbers[0];
        }

        SmokeParams movement_parameters(const s::Package &package, const s::Values &values) {
            SmokeParams result;
            result.strength = scalar(package, values, "cfg_strength");
            result.turbulence = scalar(package, values, "cfg_turbulence");
            result.trail = scalar(package, values, "cfg_trail");
            result.trail_length = scalar(package, values, "cfg_trail_length");
            const double lifetime_ms = scalar(package, values, "cfg_trail_lifetime");
            result.trail_lifetime = lifetime_ms > 0 ? std::max(0.1, lifetime_ms / 1000.0) : 0;
            result.trail_thickness = scalar(package, values, "cfg_trail_thickness");
            result.reform = scalar(package, values, "cfg_reform");
            result.settle_speed = scalar(package, values, "cfg_settle_speed");
            result.mass = scalar(package, values, "cfg_mass");
            result.roundness = scalar(package, values, "cfg_roundness");
            result.density = scalar(package, values, "cfg_density");
            result.variation = scalar(package, values, "cfg_variation");
            result.drag_follow = scalar(package, values, "cfg_drag_follow");
            const auto &color = parameter(package, values, "cfg_color");
            require(color.type == s::ValueType::Vec4,
                "input contract mismatch: cfg_color is not a vec4");
            const auto channel = [&](std::size_t lane) {
                return static_cast<std::uint32_t>(std::clamp(
                    std::lround(static_cast<double>(color.numbers[lane]) * 255.0), 0L, 255L));
            };
            result.color = (channel(3) << 24) | (channel(0) << 16) | (channel(1) << 8) | channel(2);
            return result;
        }

        void validate_package_contract(const s::Package &package) {
            require(package.window_lifecycle.has_value(),
                "input contract mismatch: package is not a window-lifecycle effect");
            require(package.supports(s::Event::Open) && package.supports(s::Event::Move) &&
                    package.supports(s::Event::Resize) && package.supports(s::Event::Close),
                "input contract mismatch: package must support Open, Move, Resize, and Close");
            const auto &lifecycle = *package.window_lifecycle;
            require(lifecycle.close_placement == s::WindowClosePlacement::Fixed && lifecycle.close_edge &&
                    lifecycle.close_edge->bounds == s::WindowEdgeBounds::Screen &&
                    lifecycle.close_edge->fallback == s::WindowEdge::Bottom &&
                    lifecycle.close_edge->side == s::WindowCloseSide::Auto &&
                    lifecycle.close_edge->preferred_parameter &&
                    *lifecycle.close_edge->preferred_parameter < package.parameters.size() &&
                    package.parameters[*lifecycle.close_edge->preferred_parameter].name == "direction" &&
                    package.parameters[*lifecycle.close_edge->preferred_parameter].initial.integer == -1,
                "input contract mismatch: package close policy is not fixed Bottom-on-screen via default direction fallback");
            require(lifecycle.open_edge &&
                    lifecycle.open_edge->bounds == s::WindowEdgeBounds::Screen &&
                    lifecycle.open_edge->preferred_parameter &&
                    *lifecycle.open_edge->preferred_parameter < package.parameters.size() &&
                    package.parameters[*lifecycle.open_edge->preferred_parameter].name == "direction" &&
                    package.parameters[*lifecycle.open_edge->preferred_parameter].initial.type == s::ValueType::Int &&
                    package.parameters[*lifecycle.open_edge->preferred_parameter].initial.integer == -1,
                "input contract mismatch: package Open policy is not screen-relative with default Inside direction");
            for (const auto &[pass_name, sampler_name] :
                std::array<std::pair<std::string_view, std::string_view>, 2>{{
                    {"dye", "u_window"}, {"composite", "u_window"}}}) {
                const auto pass = std::ranges::find(package.passes, pass_name, &s::Pass::name);
                require(pass != package.passes.end(),
                    "input contract mismatch: missing package pass " + std::string(pass_name));
                const auto binding = std::ranges::find(pass->inputs, sampler_name, &s::Binding::name);
                require(binding != pass->inputs.end() && binding->resource.kind == s::ResourceKind::Source,
                    "input contract mismatch: " + std::string(pass_name) +
                        " must bind u_window to the named source");
            }

            const std::array<std::pair<std::string_view, unsigned>, 6> SOLVER{{
                {"velocity", 1}, {"divergence", 1},
                {"pressure", 22},
                {"project", 1}, {"advect", 1}, {"dye", 1}}};
            std::size_t next = 0;
            for (const auto &pass : package.passes) {
                if (pass.phase != s::Phase::Update || !pass.cpu.empty() || !pass.kernel.empty())
                    continue;
                require(next < SOLVER.size() && pass.name == SOLVER[next].first &&
                        pass.iterations == SOLVER[next].second && !pass.compute,
                    "input contract mismatch: package GPU solver order/iteration schedule differs at pass " +
                        pass.name);
                ++next;
            }
            require(next == SOLVER.size(),
                "input contract mismatch: package is missing a native Smoke solver pass");
        }
        struct OutputTarget {
            GLuint texture = 0;
            GLuint framebuffer = 0;
            unsigned width = 0, height = 0;

            OutputTarget(unsigned w, unsigned h) : width(w), height(h) {
                glGenTextures(1, &texture);
                glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, static_cast<GLsizei>(width),
                    static_cast<GLsizei>(height));
                glGenFramebuffers(1, &framebuffer);
                glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
                require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                    "cannot create RGBA8 comparison target");
            }

            ~OutputTarget() {
                if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
                if (texture) glDeleteTextures(1, &texture);
            }

            OutputTarget(const OutputTarget &) = delete;
            OutputTarget &operator=(const OutputTarget &) = delete;

            void clear() const {
                glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
                glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
                glDisable(GL_BLEND);
                glDisable(GL_DEPTH_TEST);
                glDisable(GL_CULL_FACE);
                glDisable(GL_SCISSOR_TEST);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glClearColor(0, 0, 0, 0);
                glClear(GL_COLOR_BUFFER_BIT);
            }
        };

        void read_frame(const OutputTarget &target, Image &frame) {
            frame.resize(static_cast<std::size_t>(target.width) * target.height);
            glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
            glReadPixels(0, 0, static_cast<GLsizei>(target.width), static_cast<GLsizei>(target.height),
                GL_RGBA, GL_UNSIGNED_BYTE, frame.data());
        }
        s::Target package_target(const Box &source_box, const OutputTarget &output) {
            const double width = source_box.w;
            const double height = source_box.h;
            require(width > 0 && height > 0, "input contract mismatch: invalid synthetic source extent");
            s::Target target{.framebuffer = output.framebuffer, .texture = output.texture,
                .width = output.width, .height = output.height,
                .domain = {static_cast<float>(-source_box.x / width),
                    static_cast<float>(-source_box.y / height),
                    static_cast<float>(output.width / width), static_cast<float>(output.height / height)},
                .clear_before_render = true};
            target.physical_placement = s::PhysicalPlacement{
                .origin = {0.F, 0.F},
                .source = {static_cast<float>(source_box.x), static_cast<float>(source_box.y),
                    static_cast<float>(source_box.w), static_cast<float>(source_box.h)}};
            return target;
        }
        struct FrameErrors {
            std::array<std::uint64_t, 256> histogram{};
            std::uint64_t pixels = 0, channel_error = 0, reference_nonzero_pixels = 0;
            unsigned maximum = 0;

            [[nodiscard]] double mean() const {
                return pixels ? static_cast<double>(channel_error) / (4.0 * static_cast<double>(pixels)) : 0;
            }
            [[nodiscard]] double pixel_max_mean() const {
                std::uint64_t sum = 0;
                for (std::size_t i = 0; i < histogram.size(); ++i) sum += i * histogram[i];
                return pixels ? static_cast<double>(sum) / static_cast<double>(pixels) : 0;
            }
            [[nodiscard]] bool legacy_visual_pass() const {
                return mean() <= FULL_MEAN_TOLERANCE && percentile(999, 1000) <= FULL_P99_TOLERANCE &&
                    maximum <= FULL_MAX_TOLERANCE;
            }
            [[nodiscard]] bool visual_policy_pass(bool native_reference) const {
                return maximum <= 8 && pixel_max_mean() <= .25 && fraction_above(5) <= .001 &&
                    (!native_reference || reference_nonzero_pixels != 0 || maximum == 0);
            }
            [[nodiscard]] unsigned percentile(unsigned numerator, unsigned denominator) const {
                if (!pixels) return 0;
                const std::uint64_t rank = (pixels * numerator + denominator - 1) / denominator;
                std::uint64_t seen = 0;
                for (unsigned value = 0; value < histogram.size(); ++value) {
                    seen += histogram[value];
                    if (seen >= rank) return value;
                }
                return 255;
            }
            [[nodiscard]] unsigned p95() const { return percentile(95, 100); }
            [[nodiscard]] unsigned p99() const { return percentile(99, 100); }
            [[nodiscard]] unsigned p999() const { return percentile(999, 1000); }
            [[nodiscard]] double fraction_above(unsigned threshold) const {
                std::uint64_t count = 0;
                for (unsigned i = threshold + 1; i < histogram.size(); ++i) count += histogram[i];
                return pixels ? static_cast<double>(count) / static_cast<double>(pixels) : 0;
            }
        };
        struct CaseSpanStatus {
            unsigned compared_frames = 0, legacy_failed_frames = 0, policy_failed_frames = 0;

            void add(const FrameErrors &frame, bool native_reference) {
                ++compared_frames;
                legacy_failed_frames += !frame.legacy_visual_pass();
                policy_failed_frames += !frame.visual_policy_pass(native_reference);
            }
            [[nodiscard]] bool legacy_pass() const { return legacy_failed_frames == 0; }
            [[nodiscard]] bool policy_pass() const { return policy_failed_frames == 0; }
            [[nodiscard]] std::string format() const {
                return "frame_legacy=" + std::string(legacy_pass() ? "PASS" : "FAIL") +
                    " frame_policy=" + (policy_pass() ? "PASS" : "FAIL") +
                    " legacy_failed_frames=" + std::to_string(legacy_failed_frames) +
                    " policy_failed_frames=" + std::to_string(policy_failed_frames) +
                    " compared_frames=" + std::to_string(compared_frames);
            }
        };

        void require_case_span(const CaseSpanStatus &status, bool legacy, bool policy,
            unsigned legacy_failures, unsigned policy_failures, unsigned frames) {
            require(status.legacy_pass() == legacy && status.policy_pass() == policy &&
                status.legacy_failed_frames == legacy_failures &&
                status.policy_failed_frames == policy_failures && status.compared_frames == frames,
                "visual metrics self-test: case span counts");
        }
        FrameErrors frame_errors(const Image &native, const Image &candidate, unsigned width,
            unsigned x0, unsigned y0, unsigned x1, unsigned y1);

        void require_formatted_case_span(const CaseSpanStatus &status, std::string_view expected) {
            require(status.format() == expected, "visual metrics self-test: case span formatting");
        }
        int visual_metrics_self_test() {
            const Image zero(2);
            Image delta{{1, 2, 3, 4}, {8, 0, 0, 0}};
            const auto values = frame_errors(zero, delta, 2, 0, 0, 2, 1);
            require(values.mean() == 2.25 && values.pixel_max_mean() == 6 &&
                values.percentile(999, 1000) == 8 && values.maximum == 8 &&
                values.fraction_above(2) == 1 && values.fraction_above(5) == .5 &&
                values.fraction_above(8) == 0 && values.reference_nonzero_pixels == 0,
                "visual metrics self-test: numeric deltas");
            const auto equal = frame_errors(zero, zero, 2, 0, 0, 2, 1);
            require(equal.mean() == 0 && equal.pixel_max_mean() == 0 && equal.maximum == 0 &&
                equal.visual_policy_pass(true), "visual metrics self-test: zero");
            Image empty(100), leak(100);
            leak[0][0] = 1;
            const auto empty_leak = frame_errors(empty, leak, 100, 0, 0, 100, 1);
            require(empty_leak.mean() < .25 && empty_leak.pixel_max_mean() < .25 &&
                !empty_leak.visual_policy_pass(true) && empty_leak.visual_policy_pass(false),
                "visual metrics self-test: empty native leak");
            empty[1][3] = 1;
            const auto nonempty = frame_errors(empty, leak, 100, 0, 0, 100, 1);
            require(nonempty.reference_nonzero_pixels == 1 && nonempty.visual_policy_pass(true) &&
                empty_leak.reference_nonzero_pixels == 0 && !empty_leak.visual_policy_pass(true),
                "visual metrics self-test: per-frame native empty association");

            Image reference(8), candidate(8);
            for (auto &pixel : reference) pixel = {32, 32, 32, 32};
            candidate = reference;
            CaseSpanStatus failing;
            FrameErrors aggregate;
            for (unsigned frame = 0; frame < 16; ++frame) {
                if (frame == 0)
                    for (auto &pixel : candidate) pixel = {33, 33, 33, 33};
                const auto metrics = frame_errors(reference, candidate, 8, 0, 0, 8, 1);
                if (frame == 0)
                    require(metrics.mean() == 1 && metrics.pixel_max_mean() == 1 &&
                        !metrics.legacy_visual_pass() && !metrics.visual_policy_pass(false),
                        "visual metrics self-test: one-LSB frame fails both gates");
                aggregate.pixels += metrics.pixels;
                aggregate.channel_error += metrics.channel_error;
                aggregate.maximum = std::max(aggregate.maximum, metrics.maximum);
                for (std::size_t i = 0; i < aggregate.histogram.size(); ++i)
                    aggregate.histogram[i] += metrics.histogram[i];
                failing.add(metrics, false);
                candidate = reference;
            }
            require(aggregate.pixels == 128 && aggregate.channel_error == 32 &&
                aggregate.mean() == .0625 && aggregate.pixel_max_mean() == .0625 &&
                aggregate.percentile(999, 1000) == 1 && aggregate.maximum == 1 &&
                aggregate.legacy_visual_pass() && aggregate.visual_policy_pass(false),
                "visual metrics self-test: aggregate passes despite one failed frame");
            require_case_span(failing, false, false, 1, 1, 16);
            require_formatted_case_span(failing,
                "frame_legacy=FAIL frame_policy=FAIL legacy_failed_frames=1 policy_failed_frames=1 compared_frames=16");
            CaseSpanStatus passing;
            for (unsigned frame = 0; frame < 16; ++frame)
                passing.add(frame_errors(reference, reference, 8, 0, 0, 8, 1), false);
            require_case_span(passing, true, true, 0, 0, 16);
            require_formatted_case_span(passing,
                "frame_legacy=PASS frame_policy=PASS legacy_failed_frames=0 policy_failed_frames=0 compared_frames=16");
            std::puts("visual metrics self-test PASS");
            return 0;
        }

        FrameErrors frame_errors(const Image &native, const Image &candidate, unsigned width,
            unsigned x0, unsigned y0, unsigned x1, unsigned y1) {
            require(native.size() == candidate.size(), "RGBA8 frame extent mismatch");
            FrameErrors errors;
            for (unsigned y = y0; y < y1; ++y) {
                for (unsigned x = x0; x < x1; ++x) {
                    const auto &a = native[static_cast<std::size_t>(y) * width + x];
                    const auto &b = candidate[static_cast<std::size_t>(y) * width + x];
                    errors.reference_nonzero_pixels += a[0] != 0 || a[1] != 0 || a[2] != 0 || a[3] != 0;
                    unsigned pixel_max = 0;
                    for (std::size_t channel = 0; channel < 4; ++channel) {
                        const unsigned delta = static_cast<unsigned>(std::abs(int(a[channel]) - int(b[channel])));
                        errors.channel_error += delta;
                        pixel_max = std::max(pixel_max, delta);
                    }
                    ++errors.histogram[pixel_max];
                    errors.maximum = std::max(errors.maximum, pixel_max);
                    ++errors.pixels;
                }
            }
            return errors;
        }
        struct TickState {
            std::uint64_t tick = 0;
            bool terminal = false;
            Box source_box{};
            SmokeFrame native_frame{};
            Box native_bounds{};
            s::WindowPose staged{};
            double native_local_elapsed = 0;
            HyprimateWindowObservationV1 observation{};
        };

        HyprimateWindowObservationV1 make_observation(std::uint64_t tick, s::Event event,
            std::uint32_t previous_event, std::uint32_t flags, double delta, double elapsed,
            const Box &box, const Box &goal, const Box &screen, const std::optional<std::pair<Box, Box>> &motion,
            std::uint64_t event_seed, const std::optional<hyprimate::EdgeFrame> &edge,
            double requested_duration = CLOSE_SECONDS) {
            HyprimateWindowObservationV1 wire{};
            wire.tick = tick;
            wire.acquisition_seed = ACQUISITION_SEED;
            wire.event_seed = event_seed;
            wire.event = static_cast<std::uint32_t>(event);
            wire.previous_event = previous_event;
            wire.phase = HYPRIMATE_WINDOW_OBSERVE;
            wire.flags = flags;
            wire.delta_s = delta;
            wire.event_elapsed_s = elapsed;
            wire.requested_duration_s = requested_duration;
            wire.scale = 1;
            put_box(wire.body, box);
            put_box(wire.capture, box);
            put_box(wire.goal_body, goal);
            put_box(wire.rest_capture, box);
            put_box(wire.screen, screen);
            put_box(wire.work_area, screen);
            if (motion) {
                wire.motion_flags = HYPRIMATE_WINDOW_MOTION_SAMPLE;
                if (!close(motion->first.x, motion->second.x) || !close(motion->first.y, motion->second.y))
                    wire.motion_flags |= HYPRIMATE_WINDOW_TRANSLATED;
                if (!close(motion->first.w, motion->second.w) || !close(motion->first.h, motion->second.h))
                    wire.motion_flags |= HYPRIMATE_WINDOW_RESIZED;
                if ((wire.motion_flags & (HYPRIMATE_WINDOW_TRANSLATED | HYPRIMATE_WINDOW_RESIZED)) != 0)
                    wire.motion_flags |= HYPRIMATE_WINDOW_CAPTURE_CHANGED;
                put_box(wire.motion_from_body, motion->first);
                put_box(wire.motion_from_capture, motion->first);
                put_box(wire.motion_body, motion->second);
                put_box(wire.motion_capture, motion->second);
                wire.sample_s = FRAME_SECONDS;
            }
            if (edge) {
                wire.edge = HYPRIMATE_WINDOW_EDGE_BOTTOM;
                wire.edge_frame[0] = edge->edge_distance;
                wire.edge_frame[1] = edge->capture_far;
                wire.edge_frame[2] = edge->body_near;
                wire.edge_frame[3] = edge->body_far;
                wire.edge_frame[4] = edge->body_t0;
                wire.edge_frame[5] = edge->body_t1;
            }
            return wire;
        }

        TickState observe_project(s::Instance &instance, Smoke &native, const SmokeParams &params,
            const s::Values &values, HyprimateWindowObservationV1 wire,
            double &event_native_origin, std::string &error) {
            const std::string context = "tick " + std::to_string(wire.tick) + " event " +
                std::to_string(wire.event);
            HyprimateWindowStepResultV1 result{};
            error.clear();
            if (!instance.observe_window(wire, values, result, error))
                fail("input contract mismatch at " + context + " Observe: " +
                    (error.empty() ? "runtime returned no diagnostic" : error));

            const bool entry = (wire.flags & HYPRIMATE_WINDOW_EVENT_ENTRY) != 0;
            if (entry) event_native_origin = native.frame({wire.capture[2], wire.capture[3]}).time;
            if (entry && (wire.event == HYPRIMATE_OPEN || wire.event == HYPRIMATE_CLOSE)) {
                const bool opening = wire.event == HYPRIMATE_OPEN;
                const SmokeRoute route{.edge = wire.edge == HYPRIMATE_WINDOW_EDGE_BOTTOM,
                    .direction = {0, 1}, .reach = wire.edge_frame[0]};
                const auto &capture = opening ? wire.rest_capture : wire.capture;
                native.begin(opening ? hyprimate::Transition::Open : hyprimate::Transition::Close,
                    wire.requested_duration_s, {capture[2], capture[3]}, route);
            }
            if (!(wire.flags & HYPRIMATE_WINDOW_DYING) && !(wire.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED))
                native.stop_motion();
            if ((wire.motion_flags & HYPRIMATE_WINDOW_MOTION_SAMPLE) &&
                !(wire.flags & HYPRIMATE_WINDOW_DYING) &&
                (wire.flags & HYPRIMATE_WINDOW_MOVEMENT_ENABLED)) {
                const Box from = read_box(wire.motion_from_capture);
                const Box to = read_box(wire.motion_capture);
                native.drive({to.x + to.w * 0.5 - from.x - from.w * 0.5,
                    to.y + to.h * 0.5 - from.y - from.h * 0.5},
                    (wire.motion_flags & HYPRIMATE_WINDOW_LAYOUT_ANIMATED) != 0,
                    {to.w - from.w, to.h - from.h});
            }
            // The draw source is in physical pixels; the native model frame uses logical pixels.
            const Box draw_source = physical_box(read_box(wire.capture), wire.scale);
            const Vec2 size{draw_source.w / wire.scale, draw_source.h / wire.scale};
            native.advance(std::min(wire.delta_s, hyprimate::STALL_SECONDS), size, params,
                (wire.flags & (HYPRIMATE_WINDOW_POINTER_VALID | HYPRIMATE_WINDOW_MOVE_HELD)) ==
                    (HYPRIMATE_WINDOW_POINTER_VALID | HYPRIMATE_WINDOW_MOVE_HELD));
            const SmokeFrame frame = native.frame(size);
            const bool active = native.active();
            const auto expected_status = active ? HYPRIMATE_WINDOW_DRAW : HYPRIMATE_WINDOW_COMPLETE;
            const auto expected_action = (entry && wire.event == static_cast<std::uint32_t>(s::Event::Open))
                ? HYPRIMATE_WINDOW_DRIVE : HYPRIMATE_WINDOW_ACTION_NONE;
            if (result.status != expected_status || result.action != expected_action)
                fail("input contract mismatch at " + context + " Observe: native status/action=" +
                    std::to_string(expected_status) + "/" + std::to_string(expected_action) +
                    " candidate=" + std::to_string(result.status) + "/" + std::to_string(result.action));

            TickState state{.tick = wire.tick, .terminal = !active,
                .source_box = read_box(wire.capture), .native_frame = frame,
                .native_bounds = native.bounds(size), .native_local_elapsed = frame.time - event_native_origin,
                .observation = wire};
            if (state.terminal) {
                const double interval_start = wire.event_elapsed_s - wire.delta_s;
                const double interval_end = wire.event_elapsed_s;
                if (!(state.native_local_elapsed > interval_start - TIME_TOLERANCE &&
                        state.native_local_elapsed <= interval_end + TIME_TOLERANCE))
                    fail("input contract mismatch at " + context +
                        " terminal native time is outside host observation interval: native=" +
                        std::to_string(state.native_local_elapsed) + " host-interval=(" +
                        std::to_string(interval_start) + ", " + std::to_string(interval_end) + "]");
                return state;
            }

            auto project = wire;
            project.phase = HYPRIMATE_WINDOW_PROJECT;
            project.delta_s = 0;
            const s::Frame shader_frame{.tick = wire.tick,
                .seed = wire.acquisition_seed,
                .event = static_cast<s::Event>(wire.event),
                .elapsed = static_cast<float>(wire.event_elapsed_s),
                .duration = static_cast<float>(wire.requested_duration_s),
                .width = static_cast<float>(size.x),
                .height = static_cast<float>(size.y),
                .scale = static_cast<float>(wire.scale),
                .geometry = {static_cast<float>(wire.capture[0]), static_cast<float>(wire.capture[1]),
                    static_cast<float>(wire.capture[2]), static_cast<float>(wire.capture[3])}};
            error.clear();
            if (!instance.project_window(project, shader_frame, error))
                fail("input contract mismatch at " + context + " Project: " +
                    (error.empty() ? "runtime returned no diagnostic" : error));
            const auto *staged = instance.window_pose(s::WindowPoseSelection::Staged);
            require(staged && staged->tick == wire.tick,
                "input contract mismatch at " + context + " Project: missing staged owner receipt");
            state.staged = *staged;
            compare_box(state.staged.pose.bounds, native_capture_bounds(state.native_bounds),
                "capture-local bounds", wire.tick);
            if (!close(state.staged.frame.elapsed, state.native_local_elapsed, TIME_TOLERANCE))
                fail("input contract mismatch at " + context + " capture-local time: native=" +
                    std::to_string(state.native_local_elapsed) + " candidate=" +
                    std::to_string(state.staged.frame.elapsed));
            return state;
        }
    }
}
