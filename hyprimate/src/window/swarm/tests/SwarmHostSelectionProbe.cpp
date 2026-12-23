#include "window/swarm/tests/SwarmHostSelectionProbe.hpp"

#include <bit>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <ranges>
#include <string_view>
#include <utility>
#include "window/shared/PackageWindowStyle.hpp"

namespace hyprimate::shader::test {
    namespace {
        bool fail(std::string &error, std::string message) {
            error = std::move(message);
            return false;
        }
    }

    bool verify_swarm_host_selection_cache(const Package &package, const Values &values,
        std::string &error) {
        error.clear();
        if (values.size() != 54) return fail(error, "Swarm parameter bank must contain 54 sorted values");

        std::string detail;
        const auto prepare = [&](const Package &source, const Values &bank, WindowProgramOrigin origin) {
            return prepare_window_selection_from_package(Event::Open, source, bank, origin, detail);
        };
        auto user = prepare(package, values, WindowProgramOrigin::User);
        if (!user.program) return fail(error, "user-origin preparation failed: " + detail);
        auto user_reuse = prepare(package, values, WindowProgramOrigin::User);
        if (!user_reuse.program || user_reuse.program != user.program ||
            user.program->origin != WindowProgramOrigin::User)
            return fail(error, "identical user-origin package did not reuse its user generation");

        auto trusted = prepare(package, values, WindowProgramOrigin::TrustedSwarm);
        if (!trusted.program) return fail(error, "trusted Swarm preparation failed: " + detail);
        if (trusted.program == user.program || trusted.program->origin != WindowProgramOrigin::TrustedSwarm)
            return fail(error, "trusted Swarm reused or upgraded a user-origin generation");

        const auto count = std::ranges::find(package.parameters, std::string_view{"count"}, &Parameter::name);
        if (count == package.parameters.end() || count->initial.type != ValueType::Int)
            return fail(error, "Swarm package is missing its integer count parameter");
        const auto count_index = static_cast<std::size_t>(count - package.parameters.begin());
        if (count_index >= values.size() || values[count_index].type != ValueType::Int)
            return fail(error, "Swarm count value has the wrong type");
        auto changed_controls = values;
        const auto current_count = static_cast<std::int64_t>(changed_controls[count_index].integer);
        auto changed_count = current_count + 1;
        if (changed_count > count->maximum) changed_count = current_count - 1;
        if (changed_count < count->minimum || changed_count > count->maximum ||
            changed_count < std::numeric_limits<int>::min() || changed_count > std::numeric_limits<int>::max())
            return fail(error, "Swarm count range has no alternate valid selection value");
        changed_controls[count_index].integer = static_cast<int>(changed_count);
        auto trusted_reuse = prepare(package, changed_controls, WindowProgramOrigin::TrustedSwarm);
        if (!trusted_reuse.program || trusted_reuse.program != trusted.program ||
            trusted_reuse.values != changed_controls)
            return fail(error, "trusted generation did not reuse across independent event value banks");

        Package changed_image = package;
        const auto image = std::ranges::find_if(changed_image.textures, [](const Texture &texture) {
            return texture.format == Format::RGBA8 && !texture.image.empty() && !texture.image_depth;
        });
        if (image == changed_image.textures.end())
            return fail(error, "Swarm package is missing its RGBA8 atlas image");
        image->image[0] ^= 1U;
        auto image_generation = prepare(changed_image, values, WindowProgramOrigin::TrustedSwarm);
        if (!image_generation.program || image_generation.program == trusted.program)
            return fail(error, "changed RGBA image bytes reused a stale trusted generation: " + detail);

        Package changed_dimensions = package;
        const auto dimension_image = std::ranges::find_if(changed_dimensions.textures,
            [](const Texture &texture) {
                return texture.format == Format::RGBA8 && !texture.image.empty() && !texture.image_depth;
            });
        if (dimension_image == changed_dimensions.textures.end())
            return fail(error, "Swarm package is missing its RGBA8 atlas dimensions");
        const std::uint64_t pixels = dimension_image->image.size() / 4;
        bool dimensions_changed = false;
        for (unsigned width = 1; width <= 4096; ++width) {
            if (pixels % width) continue;
            const auto height = pixels / width;
            if (height <= 4096 &&
                (width != dimension_image->image_width || height != dimension_image->image_height)) {
                dimension_image->image_width = width;
                dimension_image->image_height = static_cast<unsigned>(height);
                dimensions_changed = true;
                break;
            }
        }
        if (!dimensions_changed)
            return fail(error, "Swarm RGBA image has no distinct valid dimensions for cache isolation");
        auto dimension_generation = prepare(changed_dimensions, values, WindowProgramOrigin::TrustedSwarm);
        if (!dimension_generation.program || dimension_generation.program == trusted.program)
            return fail(error, "changed RGBA image dimensions reused a stale trusted generation: " + detail);

        Package changed_defaults = package;
        auto &count_default = changed_defaults.parameters[count_index];
        const auto current_default = static_cast<std::int64_t>(count_default.initial.integer);
        auto next_default = current_default + 1;
        if (next_default > count_default.maximum) next_default = current_default - 1;
        if (next_default < count_default.minimum || next_default > count_default.maximum ||
            next_default < std::numeric_limits<int>::min() || next_default > std::numeric_limits<int>::max())
            return fail(error, "Swarm count default has no alternate valid metadata value");
        count_default.initial.integer = static_cast<int>(next_default);
        auto default_values = parameter_values(changed_defaults);
        if (!default_values) return fail(error, "changed metadata defaults are invalid: " + default_values.error());
        auto default_generation = prepare(changed_defaults, *default_values, WindowProgramOrigin::TrustedSwarm);
        if (!default_generation.program || default_generation.program == trusted.program)
            return fail(error, "changed metadata defaults reused a stale trusted generation: " + detail);

        auto user_after = prepare(package, values, WindowProgramOrigin::User);
        if (!user_after.program || user_after.program != user.program ||
            trusted.program->origin != WindowProgramOrigin::TrustedSwarm)
            return fail(error, "interleaved trusted generations changed user-origin cache identity");

        SPackageWindowBackend::ResourceData resources;
        std::string adapter_error;
        if (!SPackageWindowBackend::prepare_package_selection(resources, Event::Move, package, values, -1.0F,
                WindowProgramOrigin::TrustedSwarm, adapter_error))
            return fail(error, "natural Swarm Move selection failed: " + adapter_error);
        const auto &move = resources.prepared[2];
        if (!move.program || move.program->origin != WindowProgramOrigin::TrustedSwarm ||
            std::bit_cast<std::uint32_t>(move.duration) != std::bit_cast<std::uint32_t>(-0.001F))
            return fail(error, "natural Swarm Move did not retain the exact -0.001 second sentinel");
        if (!SPackageWindowBackend::can_begin_motion(resources, hyprimate::animation::MotionKind::Move, false))
            return fail(error, "natural TrustedSwarm Move was rejected as inactive");
        if (!SPackageWindowBackend::prepare_package_selection(resources, Event::Open, package, values, 2.0F,
                WindowProgramOrigin::TrustedSwarm, adapter_error) ||
            std::bit_cast<std::uint32_t>(resources.prepared[0].duration) !=
                std::bit_cast<std::uint32_t>(2.0F * 0.001F))
            return fail(error, "positive Swarm duration did not remain fixed in seconds");
        if (!SPackageWindowBackend::prepare_package_selection(resources, Event::Open, package, values, 0.0F,
                WindowProgramOrigin::TrustedSwarm, adapter_error) || resources.prepared[0].program ||
            !resources.prepared[0].request_valid)
            return fail(error, "zero Swarm duration did not decline without a program");
        auto invalid_package = package;
        invalid_package.window_lifecycle.reset();
        if (SPackageWindowBackend::prepare_package_selection(resources, Event::Move,
                std::move(invalid_package), values, -1.0F, WindowProgramOrigin::TrustedSwarm, adapter_error) ||
            resources.prepared[2].program ||
            !resources.prepared[2].selected || resources.prepared[2].request_valid)
            return fail(error, "failed Swarm preparation reused stale selection state");

        SPackageWindowState lifecycle_state;
        lifecycle_state.renderer = std::make_unique<WindowRenderer>(trusted.program, 0);
        const hyprimate::Box capture{0, 0, 32, 32};
        std::string rebind_error;
        if (!lifecycle_state.renderer->resize(capture, 1, rebind_error))
            return fail(error, "trusted Swarm renderer initialization failed: " + rebind_error);
        lifecycle_state.banks[0] = {.program = trusted.program, .values = values, .duration = -0.001F,
            .selected = true, .request_valid = true};
        lifecycle_state.monitor = 1;
        lifecycle_state.scale = 1;
        auto *retained_renderer = lifecycle_state.renderer.get();
        hyprimate::animation::Step step{};
        step.capture = {4, 6, 32, 32};
        step.monitor = 2;
        step.scale = 2;
        step.workspace = 3;
        if (!SPackageWindowBackend::rebind_trusted_window_lifecycle(lifecycle_state, step) ||
            lifecycle_state.renderer.get() != retained_renderer || lifecycle_state.monitor != 2 ||
            lifecycle_state.scale != 2 || lifecycle_state.workspace != 3 || !lifecycle_state.rebind_pending ||
            !lifecycle_state.renderer->resize(step.capture, step.scale, rebind_error) ||
            lifecycle_state.renderer->window_pose(WindowPoseSelection::Staged) ||
            lifecycle_state.renderer->window_pose(WindowPoseSelection::Committed) ||
            lifecycle_state.renderer->capture_model_observation())
            return fail(error, "trusted Swarm monitor/scale rebind did not retain and fence its active renderer");
        SPackageWindowState generic_state;
        generic_state.renderer = std::make_unique<WindowRenderer>(user.program, 0);
        generic_state.banks[0] = {.program = user.program, .values = values, .duration = 0.001F,
            .selected = true, .request_valid = true};
        generic_state.monitor = 1;
        generic_state.scale = 1;
        if (SPackageWindowBackend::rebind_trusted_window_lifecycle(generic_state, step) ||
            generic_state.monitor != 1 || generic_state.scale != 1 || generic_state.rebind_pending)
            return fail(error, "generic user-origin renderer crossed the trusted Swarm rebind boundary");
        return true;
    }
}
