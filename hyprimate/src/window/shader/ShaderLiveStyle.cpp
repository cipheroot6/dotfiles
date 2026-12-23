#include "window/shader/ShaderStyle.hpp"

#include <array>
#include <cmath>
#include <exception>
#include <utility>

#include "shader/GlesRuntime.hpp"
#include "shader/hyprland/HyprShaderProgram.hpp"

namespace {
    namespace shader = hyprimate::shader;
    constexpr std::array EVENTS{shader::Event::Open, shader::Event::Close,
        shader::Event::Move, shader::Event::Resize};
}

std::array<std::string, SShaderModule::EVENT_COUNT> SShaderModule::refresh(ResourceData &resources,
    std::array<Request, EVENT_COUNT> requests, bool force) {
    auto next = resources.prepared;
    std::array<std::string, EVENT_COUNT> errors;
    for (std::size_t i = 0; i < requests.size(); ++i) {
        auto &request = requests[i];
        if (!force && resources.requested[i] == request) continue;
        // A changed (or forced) request retry clears any recorded fault.
        resources.backend_faulted[i] = false;
        resources.backend_warned[i] = false;
        const bool selected = !request.path.empty();
        if (!selected || request.duration == 0) {
            next[i] = {.program = {}, .values = {}, .duration = 0, .selected = selected,
                .allow_native_fallback = request.allow_native_fallback};
        } else {
            shader::WindowSelection candidate;
            try {
                if (!std::isfinite(request.duration) || request.duration < 0 || request.duration > 60000) {
                    errors[i] = "invalid effect duration";
                } else {
                    candidate = shader::prepare_window_selection(EVENTS[i],
                        request.path, request.parameters, errors[i]);
                    const auto *profile = candidate.program && candidate.program->program.package().window_lifecycle
                        ? &*candidate.program->program.package().window_lifecycle : nullptr;
                    if (request.fixed_close_only && profile &&
                        profile->close_placement == shader::WindowClosePlacement::Recenter) {
                        candidate = {};
                        errors[i] = "recentered Liquid Close is unsupported; select a fixed Close package";
                    } else if (candidate.program && !resources.workers) {
                        if (profile && profile->worker_version) {
                            resources.workers = shader::make_window_worker_pool();
                            if (!resources.workers) {
                                candidate = {};
                                errors[i] = "window worker pool unavailable";
                            }
                        }
                    }
                }
            } catch (const std::exception &error) {
                candidate = {};
                errors[i] = error.what();
            }
            if (candidate.program) {
                next[i] = {std::move(candidate.program), std::move(candidate.values),
                    static_cast<float>(request.duration * 0.001), true, true, request.allow_native_fallback};
            } else {
                // Keep the explicit event selected, but never reuse a different
                // prepared package when this request cannot be prepared.
                next[i] = {.program = {}, .values = {}, .duration = 0,
                    .selected = true, .request_valid = false,
                    .allow_native_fallback = request.allow_native_fallback};
            }
        }
        next[i].request_generation = ++resources.request_generation[i];
        resources.requested[i] = std::move(request);
    }
    resources.update(next, SPackageWindowBackend::prepare_settings);
    return errors;
}
