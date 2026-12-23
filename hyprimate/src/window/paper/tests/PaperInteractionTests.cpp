#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "Check.hpp"
#include "window/paper/PaperCrumple.hpp"
#include "window/paper/PaperInteraction.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"

using namespace hyprimate;
using namespace hyprimate::animation;

namespace {
    double distance(Vec3 first, Vec3 second) {
        return std::sqrt((first.x - second.x) * (first.x - second.x) +
                         (first.y - second.y) * (first.y - second.y) +
                         (first.z - second.z) * (first.z - second.z));
    }
    Vec3 native(const PaperSurface &surface, Vec2 uv) {
        const double scale = std::sqrt(surface.size.x * surface.size.y);
        return {(uv.x - 0.5) * surface.size.x / scale, (uv.y - 0.5) * surface.size.y / scale, 0};
    }
    double height(const PaperSurface &surface) {
        double result = 0;
        for (const auto &point : surface.points) result = std::max(result, point.position.z);
        return result;
    }
    double difference(const PaperSurface &first, const PaperSurface &second) {
        double result = 0;
        CHECK(first.points.size() == second.points.size());
        if (first.points.size() != second.points.size()) return std::numeric_limits<double>::infinity();
        for (std::size_t index = 0; index < first.points.size(); ++index)
            result = std::max(
                result, distance(first.points[index].position, second.points[index].position));
        return result;
    }
    void flat(const PaperSurface &surface) {
        for (const auto &point : surface.points)
            CHECK(distance(point.position, native(surface, point.uv)) < 1e-10);
        CHECK(surface.shadow_strength == 0);
    }
    void valid(const PaperSurface &surface) {
        CHECK(surface.interaction_mesh);
        CHECK(!surface.points.empty() && !surface.faces.empty());
        CHECK(surface.points.size() <= 4096);
        CHECK(surface.shadow_strength >= 0 && surface.shadow_strength <= 1);
        CHECK(height(surface) < 1);
        const double scale = std::sqrt(surface.size.x * surface.size.y);
        for (const auto &point : surface.points) {
            CHECK(std::isfinite(point.position.x) && std::isfinite(point.position.y));
            CHECK(std::isfinite(point.position.z) && point.position.z >= 0);
            CHECK(point.uv.x >= 0 && point.uv.x <= 1);
            CHECK(point.uv.y >= 0 && point.uv.y <= 1);
        }
        for (const auto &face : surface.faces)
            for (unsigned edge = 0; edge < 3; ++edge) {
                CHECK(face.vertex[edge] < surface.points.size());
                const auto &first = surface.points[face.vertex[edge]];
                const auto &second = surface.points[face.vertex[(edge + 1) % 3]];
                const double rest = std::hypot((first.uv.x - second.uv.x) * surface.size.x,
                                        (first.uv.y - second.uv.y) * surface.size.y) /
                                    scale;
                CHECK(std::abs(distance(first.position, second.position) / rest - 1) < 0.015);
            }
    }
    struct Harness {
        PaperInteraction interaction;
        PaperSurface surface;
        PaperInteractionParams params;
        Step step{};

        explicit Harness(Box body = {100, 100, 800, 800}) {
            step.body = step.capture = body;
            step.elapsed = 1.0 / 60;
            step.movement_enabled = true;
            CHECK(!interaction.advance(surface, params, step));
        }
        bool move(Box body, double seconds = 1.0 / 60, double elapsed = -1) {
            Motion motion{};
            motion.from_body = motion.from_capture = step.body;
            motion.body = motion.capture = body;
            motion.translated = body.x != step.body.x || body.y != step.body.y;
            motion.resized = body.w != step.body.w || body.h != step.body.h;
            motion.sample_seconds = seconds;
            step.body = step.capture = body;
            step.elapsed = elapsed < 0 ? seconds : elapsed;
            step.stalled = false;
            step.motion = motion;
            return interaction.advance(surface, params, step);
        }
        bool idle(double seconds = 1.0 / 60, bool stalled = false) {
            step.motion.reset();
            step.elapsed = seconds;
            step.stalled = stalled;
            return interaction.advance(surface, params, step);
        }
        unsigned settle() {
            bool active = true;
            unsigned frames = 0;
            while (active && frames < 600) {
                active = idle();
                ++frames;
            }
            CHECK(!active);
            flat(surface);
            return frames;
        }
    };
    void speeds_boundaries_aspects() {
        for (const auto size : {Vec2{800, 800}, Vec2{1600, 200}, Vec2{200, 1600}})
            for (const double speed : {30.0, 400.0, 2400.0})
                for (unsigned boundary = 0; boundary < 8; ++boundary) {
                    Harness test({100, 100, size.x, size.y});
                    test.params.stiffness = 0;
                    test.params.resize.fold_intensity = test.params.resize.curl_intensity = 1;
                    test.params.resize.crease_density = 1;
                    const auto points = test.surface.points.capacity();
                    const auto faces = test.surface.faces.capacity();
                    for (unsigned sample = 0; sample < 8; ++sample) {
                        auto body = test.step.body;
                        const double delta = speed / 60 * (sample < 4 ? 1 : -1);
                        if (boundary == 0 || boundary == 4 || boundary == 6) {
                            body.x -= delta;
                            body.w += delta;
                        }
                        if (boundary == 1 || boundary == 5 || boundary == 7) body.w += delta;
                        if (boundary == 2 || boundary == 4 || boundary == 5) {
                            body.y -= delta;
                            body.h += delta;
                        }
                        if (boundary == 3 || boundary == 6 || boundary == 7) body.h += delta;
                        CHECK(test.move(body));
                        valid(test.surface);
                        CHECK(test.surface.points.capacity() == points);
                        CHECK(test.surface.faces.capacity() == faces);
                    }
                }
    }
    void resize_locality_overlap_and_styles() {
        Harness grow, shrink, opposing, flutter_style, glide_style;
        glide_style.params.style = PaperMoveStyle::Glide;
        glide_style.params.glide.shadow_separation = 0;
        for (unsigned sample = 0; sample < 20; ++sample) {
            auto body = grow.step.body;
            body.w += 10;
            CHECK(grow.move(body));
            body = shrink.step.body;
            body.w -= 24;
            CHECK(shrink.move(body));
            body = opposing.step.body;
            body.x -= 5;
            body.w += 10;
            CHECK(opposing.move(body));
            body = flutter_style.step.body;
            body.w += 8;
            body.h -= 5;
            CHECK(flutter_style.move(body));
            CHECK(glide_style.move(body));
            CHECK(difference(flutter_style.surface, glide_style.surface) == 0);
            CHECK(flutter_style.surface.shadow_strength == glide_style.surface.shadow_strength);
        }
        valid(grow.surface);
        valid(shrink.surface);
        valid(opposing.surface);
        // A revealed right edge rises; stationary/central material stays native.
        CHECK(PaperInteraction::sample(grow.surface, {1, 0.5}).z > 0);
        for (const Vec2 uv : {Vec2{0, 0}, Vec2{0, 0.5}, Vec2{0.4, 0.5}, Vec2{0.5, 1}})
            CHECK(distance(PaperInteraction::sample(grow.surface, uv), native(grow.surface, uv)) <
                  1e-10);
        for (const double coordinate : {0.0, 0.1, 0.25, 0.4}) {
            const auto left = PaperInteraction::sample(opposing.surface, {coordinate, 0.5});
            const auto right = PaperInteraction::sample(opposing.surface, {1 - coordinate, 0.5});
            CHECK(std::abs(left.x + right.x) < 1e-10);
            CHECK(std::abs(left.z - right.z) < 1e-10);
        }
        bool overlaps = false;
        for (const auto &face : shrink.surface.faces)
            for (unsigned edge = 0; edge < 3; ++edge) {
                const auto &first = shrink.surface.points[face.vertex[edge]];
                const auto &second = shrink.surface.points[face.vertex[(edge + 1) % 3]];
                if (first.uv.y == second.uv.y && first.uv.x < second.uv.x &&
                    second.position.x < first.position.x && first.position.z > 0)
                    overlaps = true;
            }
        CHECK(overlaps);  // > pi/2 physical tangents, not just surface shading.
        CHECK(shrink.settle() > 1);
        CHECK(grow.settle() > 1);
    }
    void movement_styles_and_residuals() {
        for (const auto style : {PaperMoveStyle::Flutter, PaperMoveStyle::Glide}) {
            Harness test, reverse;
            test.params.style = reverse.params.style = style;
            test.surface.shading = 0.37F;
            for (unsigned sample = 0; sample < 24; ++sample) {
                auto body = test.step.body;
                body.x += 12;
                body.y += 4;
                const auto previous = test.surface;
                CHECK(test.move(body));
                body = reverse.step.body;
                body.x -= 12;
                body.y -= 4;
                CHECK(reverse.move(body));
                CHECK(difference(previous, test.surface) < 0.08);
                valid(test.surface);
            }
            CHECK(height(test.surface) > 1e-5);
            CHECK(test.surface.shadow_strength > 0);
            CHECK(test.surface.shading == 0.37F);
            if (style == PaperMoveStyle::Glide) {
                CHECK(PaperInteraction::sample(test.surface, {0.5, 0.5}).z < 1e-6);
                CHECK(PaperInteraction::sample(test.surface, {0.95, 0.5}).z >
                      PaperInteraction::sample(test.surface, {0.05, 0.5}).z);
                CHECK(PaperInteraction::sample(reverse.surface, {0.05, 0.5}).z >
                      PaperInteraction::sample(reverse.surface, {0.95, 0.5}).z);
                test.params.glide.shadow_separation = 0;
                CHECK(test.idle());
                CHECK(test.surface.shadow_strength == 0);
            }
            CHECK(test.settle() > 1);
            CHECK(test.surface.shading == 0.37F);
        }
        Harness low_friction, high_friction;
        low_friction.params.style = high_friction.params.style = PaperMoveStyle::Glide;
        low_friction.params.glide.friction = 0;
        high_friction.params.glide.friction = 1;
        for (unsigned sample = 0; sample < 24; ++sample) {
            auto body = low_friction.step.body;
            body.x += 12;
            low_friction.move(body);
            high_friction.move(body);
        }
        CHECK(high_friction.settle() < low_friction.settle());
        Harness residual;
        residual.params.style = PaperMoveStyle::Glide;
        residual.params.glide.corner_lift = 0;
        for (unsigned sample = 0; sample < 24; ++sample) {
            auto body = residual.step.body;
            body.x += 12;
            residual.move(body);
        }
        for (unsigned frame = 0; frame < 20; ++frame) residual.idle();
        double previous_height = height(residual.surface);
        for (unsigned frame = 0; frame < 80; ++frame) {
            residual.idle();
            CHECK(height(residual.surface) <= previous_height + 1e-9);
            previous_height = height(residual.surface);
        }
    }
    void flutter_frequency_acceleration_and_isolation() {
        Harness slow, fast, no_air, glide, glide_other;
        slow.params.flutter.frequency = 0.1;
        fast.params.flutter.frequency = 4;
        no_air.params.flutter.air_resistance = 0;
        glide.params.style = glide_other.params.style = PaperMoveStyle::Glide;
        glide_other.params.flutter = {0, 0, 4, 0, 0};
        for (unsigned sample = 0; sample < 24; ++sample) {
            auto body = slow.step.body;
            body.x += 10;
            slow.move(body);
            fast.move(body);
            no_air.move(body);
            glide.move(body);
            glide_other.move(body);
        }
        CHECK(difference(slow.surface, fast.surface) > 1e-5);
        CHECK(difference(glide.surface, glide_other.surface) == 0);
        flat(no_air.surface);
        Harness uniform, accelerated, untwisted;
        untwisted.params.flutter.torsion = 0;
        for (unsigned sample = 0; sample < 12; ++sample) {
            auto body = uniform.step.body;
            body.x += 10;
            body.y += 3;
            uniform.move(body);
            auto faster = accelerated.step.body;
            faster.x += sample < 6 ? 5 : 15;
            faster.y += 3;
            accelerated.move(faster);
            untwisted.move(body);
        }
        CHECK(difference(uniform.surface, accelerated.surface) > 1e-5);
        CHECK(difference(uniform.surface, untwisted.surface) > 1e-7);
    }
    void timing_rebasing_deadband_and_sampling() {
        for (const double seconds : {1.0 / 30, 1.0 / 60, 1.0 / 144, 1.0 / 240, 0.75}) {
            Harness first, second;
            auto body = first.step.body;
            body.x += 100;
            CHECK(first.move(body, seconds, 0));
            CHECK(second.move(body, seconds, 0));
            CHECK(height(first.surface) > 0);
            CHECK(difference(first.surface, second.surface) == 0);
            const auto before = first.surface;
            CHECK(first.idle(0));
            CHECK(difference(before, first.surface) == 0);
            CHECK(first.idle(1, true));
            CHECK(height(first.surface) > 0);  // decay, not a hard-reset flat pose.
            first.settle();
        }
        Harness rebase;
        rebase.step.body.x += 2000;
        rebase.step.capture = rebase.step.body;
        CHECK(!rebase.idle());
        flat(rebase.surface);
        rebase.step.capture = {2090, 90, 820, 820};
        CHECK(!rebase.idle());
        flat(rebase.surface);
        Harness rounding;
        auto body = rounding.step.body;
        body.x += 0.01;
        CHECK(!rounding.move(body));
        flat(rounding.surface);
        rebase.step.body.w = std::numeric_limits<double>::quiet_NaN();
        rebase.step.capture.w = -1;
        CHECK(!rebase.idle());
        Harness sample;
        body = sample.step.body;
        body.w -= 80;
        sample.move(body);
        for (const auto &point : sample.surface.points)
            CHECK(distance(PaperInteraction::sample(sample.surface, point.uv), point.position) <
                  1e-12);
        CHECK(distance(PaperInteraction::sample(sample.surface, {-1, -1}),
                  PaperInteraction::sample(sample.surface, {0, 0})) == 0);
        CHECK(distance(PaperInteraction::sample(sample.surface, {2, 2}),
                  PaperInteraction::sample(sample.surface, {1, 1})) == 0);
        CHECK(distance(PaperInteraction::sample(sample.surface, {0.52 - 1e-8, 0.52}),
                  PaperInteraction::sample(sample.surface, {0.52 + 1e-8, 0.52})) < 1e-6);
    }
    void interaction_handoff() {
        namespace handoff = paper_interaction_handoff;
        Harness test({100, 100, 320, 240});
        auto body = test.step.body;
        body.x += 80;
        body.w -= 48;
        CHECK(test.move(body));
        CHECK(height(test.surface) > 0);
        handoff::Buffer wire{};
        const bool encoded = handoff::encode(test.surface, 42, wire);
        CHECK(encoded);
        if (!encoded) return;
        PaperSurface restored;
        const bool decoded = handoff::decode(wire, 42, restored);
        CHECK(decoded);
        if (!decoded) return;
        CHECK(restored.interaction_mesh && restored.size.x == test.surface.size.x &&
            restored.size.y == test.surface.size.y && restored.shadow_strength == test.surface.shadow_strength &&
            restored.thickness == test.surface.thickness && restored.opacity == test.surface.opacity &&
            restored.shading == test.surface.shading);
        CHECK(difference(test.surface, restored) == 0);
        // Logical capture dimensions can be fractional at any output scale.
        auto fractional = test.surface;
        fractional.size = {320.25, 240.5};
        handoff::Buffer fractional_v2{};
        CHECK(handoff::encode(fractional, 43, fractional_v2));
        PaperSurface fractional_restored;
        CHECK(handoff::decode(fractional_v2, 43, fractional_restored));
        CHECK(fractional_restored.size.x == fractional.size.x &&
            fractional_restored.size.y == fractional.size.y && difference(fractional, fractional_restored) == 0);
        handoff::V3Buffer fractional_v3{};
        CHECK(handoff::encode(fractional, 44, test.interaction.snapshot(), fractional_v3));
        std::optional<PaperInteraction::Snapshot> fractional_snapshot;
        CHECK(handoff::decode(fractional_v3, 44, fractional_restored, fractional_snapshot));
        CHECK(fractional_snapshot && fractional_restored.size.x == fractional.size.x &&
            fractional_restored.size.y == fractional.size.y && difference(fractional, fractional_restored) == 0);
        for (const Vec2 size : {Vec2{1280, 960}, Vec2{2560, 1440}}) {
            auto large = test.surface;
            large.size = size;
            CHECK(handoff::encode(large, 44, test.interaction.snapshot(), fractional_v3));
            CHECK(handoff::decode(fractional_v3, 44, fractional_restored, fractional_snapshot));
            CHECK(fractional_snapshot && fractional_restored.size.x == size.x &&
                fractional_restored.size.y == size.y && difference(large, fractional_restored) == 0);
        }
        for (double bad_size : {0.5, handoff::MaxLogicalExtent + 0.5, std::numeric_limits<double>::infinity(),
                 std::numeric_limits<double>::quiet_NaN()}) {
            auto invalid_size = fractional;
            invalid_size.size.x = bad_size;
            CHECK(!handoff::encode(invalid_size, 43, fractional_v2));
            CHECK(!handoff::encode(invalid_size, 44, test.interaction.snapshot(), fractional_v3));
            auto bad_v2 = fractional_v2;
            std::memcpy(bad_v2.data() + 24, &bad_size, sizeof bad_size);
            auto hash = handoff::detail::checksum(std::span(bad_v2).first(bad_v2.size() - 8));
            std::memcpy(bad_v2.data() + bad_v2.size() - 8, &hash, sizeof hash);
            CHECK(!handoff::decode(bad_v2, 43, fractional_restored));
            auto bad_v3 = fractional_v3;
            std::memcpy(bad_v3.data() + 24, &bad_size, sizeof bad_size);
            hash = handoff::detail::checksum(std::span(bad_v3).first(bad_v3.size() - 8));
            std::memcpy(bad_v3.data() + bad_v3.size() - 8, &hash, sizeof hash);
            CHECK(!handoff::decode(bad_v3, 44, fractional_restored, fractional_snapshot));
        }
        for (std::size_t i = 0; i < test.surface.points.size(); ++i)
            CHECK(restored.points[i].uv.x == test.surface.points[i].uv.x &&
                restored.points[i].uv.y == test.surface.points[i].uv.y);
        CHECK(test.surface.faces[0].crease[0] > 0);
        for (std::size_t i = 0; i < test.surface.faces.size(); ++i) {
            CHECK(restored.faces[i].vertex == test.surface.faces[i].vertex);
            CHECK(restored.faces[i].crease == test.surface.faces[i].crease);
        }
        PaperCrumple direct, transferred;
        PaperParams params;
        params.simulation_quality = PaperQuality::Low;
        direct.begin(Transition::Close, params, 41, restored.size, {.5, .5}, {}, &test.surface);
        transferred.begin(Transition::Close, params, 41, restored.size, {.5, .5}, {}, &restored);
        PaperSurface direct_frame, transferred_frame;
        for (unsigned step = 0; step < 8; ++step) {
            direct.frame(direct_frame);
            transferred.frame(transferred_frame);
            CHECK(direct_frame.points.size() == transferred_frame.points.size());
            CHECK(difference(direct_frame, transferred_frame) == 0);
            CHECK(direct_frame.shadow_strength == transferred_frame.shadow_strength);
            CHECK(direct.advance(1.0 / 240) == transferred.advance(1.0 / 240));
        }
        CHECK(!handoff::decode(std::span(wire).first(wire.size() - 1), 42, restored));
        CHECK(!handoff::decode(wire, 41, restored));
        wire[100] ^= std::byte{1};
        CHECK(!handoff::decode(wire, 42, restored));
        wire[100] ^= std::byte{1};
        for (double value : {std::numeric_limits<double>::quiet_NaN(), 101.0}) {
            auto malformed = wire;
            std::memcpy(malformed.data() + 72, &value, sizeof value);
            const auto hash = handoff::detail::checksum(std::span(malformed).first(malformed.size() - 8));
            std::memcpy(malformed.data() + malformed.size() - 8, &hash, sizeof hash);
            CHECK(!handoff::decode(malformed, 42, restored));
        }
        auto invalid = test.surface;
        invalid.points[7].uv.x += .01;
        CHECK(!handoff::encode(invalid, 42, wire));
        invalid = test.surface;
        invalid.faces[0].vertex[0] = 9;
        CHECK(!handoff::encode(invalid, 42, wire));
        invalid = test.surface;
        invalid.faces[0].crease[0] = 0;
        CHECK(!handoff::encode(invalid, 42, wire));
        invalid = test.surface;
        invalid.points[0].position.x = std::numeric_limits<double>::quiet_NaN();
        CHECK(!handoff::encode(invalid, 42, wire));
    }
    bool same_bits(const PaperSurface &first, const PaperSurface &second) {
        if (first.points.size() != second.points.size()) return false;
        for (std::size_t i = 0; i < first.points.size(); ++i)
            if (std::memcmp(&first.points[i].position, &second.points[i].position, sizeof(Vec3)) != 0)
                return false;
        return true;
    }
    void interaction_snapshot_continuation() {
        using namespace paper_interaction_handoff;
        for (const auto style : {PaperMoveStyle::Flutter, PaperMoveStyle::Glide}) {
            Harness source({100, 100, 320, 240});
            source.params.style = style;
            source.params.resize.fold_intensity = 0.8;
            for (unsigned i = 0; i < 12; ++i) {
                auto body = source.step.body;
                body.x += 5 + i;
                body.w += i % 3 == 0 ? 4 : 0;
                CHECK(source.move(body));
            }
            const auto state = source.interaction.snapshot();
            V3Buffer wire{};
            CHECK(encode(source.surface, 72, state, wire));
            PaperSurface restored_surface;
            std::optional<PaperInteraction::Snapshot> restored_state;
            CHECK(decode(wire, 72, restored_surface, restored_state));
            CHECK(restored_state.has_value());
            PaperInteraction resumed;
            CHECK(resumed.restore(*restored_state));
            auto original_surface = source.surface;
            auto original_step = source.step;
            for (unsigned i = 0; i < 40; ++i) {
                Motion motion{};
                motion.from_body = motion.from_capture = original_step.body;
                auto body = original_step.body;
                body.y += (i % 2 ? -2 : 3);
                motion.body = motion.capture = body;
                motion.translated = true;
                motion.sample_seconds = 1.0 / 60;
                original_step.body = original_step.capture = body;
                original_step.motion = motion;
                original_step.elapsed = 1.0 / 60;
                const auto resumed_step = original_step;
                source.interaction.advance(original_surface, source.params, original_step);
                resumed.advance(restored_surface, source.params, resumed_step);
                CHECK(same_bits(original_surface, restored_surface));
            }
        }
        Harness source;
        auto body = source.step.body;
        body.w += 16; body.h -= 8;
        source.move(body);
        Buffer v2{};
        CHECK(encode(source.surface, 73, v2));
        PaperSurface decoded;
        std::optional<PaperInteraction::Snapshot> absent;
        CHECK(decode(v2, 73, decoded, absent));
        CHECK(!absent.has_value());

        auto invalid = source.interaction.snapshot();
        invalid.grow[0].drive = std::numeric_limits<double>::infinity();
        CHECK(!source.interaction.restore(invalid));
        invalid = source.interaction.snapshot();
        invalid.phase = 100;
        CHECK(!source.interaction.restore(invalid));
        invalid = source.interaction.snapshot();
        invalid.version = 2;
        CHECK(!source.interaction.restore(invalid));
        V3Buffer malformed{};
        CHECK(encode(source.surface, 74, source.interaction.snapshot(), malformed));
        malformed[4] = std::byte{9};
        CHECK(!decode(malformed, 74, decoded, absent));
        malformed[4] = std::byte{3};
        CHECK(!decode(std::span(malformed).first(malformed.size() - 1), 74, decoded, absent));
        const double not_finite = std::numeric_limits<double>::infinity();
        std::memcpy(malformed.data() + Bytes + 4, &not_finite, sizeof not_finite);
        const auto hash = detail::checksum(std::span(malformed).first(V3Bytes - 8));
        std::memcpy(malformed.data() + V3Bytes - 8, &hash, sizeof hash);
        CHECK(!decode(malformed, 74, decoded, absent));
        std::uint32_t wrong_state_version = 2;
        std::memcpy(malformed.data() + Bytes - 8, &wrong_state_version, sizeof wrong_state_version);
        const auto wrong_version_hash = detail::checksum(std::span(malformed).first(V3Bytes - 8));
        std::memcpy(malformed.data() + V3Bytes - 8, &wrong_version_hash, sizeof wrong_version_hash);
        CHECK(!decode(malformed, 74, decoded, absent));
    }
    void parameter_boundaries() {
        for (const double value : {0.0, 1.0}) {
            Harness test;
            test.params.stiffness = value;
            test.params.inertia = value;
            test.params.settle_damping = value;
            test.params.resize.fold_intensity = test.params.resize.curl_intensity = value;
            test.params.resize.crease_density = value;
            for (unsigned sample = 0; sample < 12; ++sample) {
                auto body = test.step.body;
                body.w -= 8;
                body.h += 3;
                CHECK(test.move(body));
            }
            valid(test.surface);
            CHECK(test.settle() > 1);
        }
    }
}  // namespace

int main() {
    speeds_boundaries_aspects();
    resize_locality_overlap_and_styles();
    movement_styles_and_residuals();
    flutter_frequency_acceleration_and_isolation();
    timing_rebasing_deadband_and_sampling();
    parameter_boundaries();
    interaction_handoff();
    interaction_snapshot_continuation();
    return g_failures != 0;
}
