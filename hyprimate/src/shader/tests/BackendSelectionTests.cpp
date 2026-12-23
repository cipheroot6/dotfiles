#include "shader/BackendSelection.hpp"
#include "shader/PackageSelection.hpp"
#include "window/BackendParameters.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
    using namespace hyprimate::backend;
    namespace config = hyprimate::config;
    namespace shader = hyprimate::shader;

    void check(bool condition, const char *message) {
        if (!condition) throw std::runtime_error(message);
    }

    double float_param(const shader::Values &values, const shader::Package &package,
        const char *name) {
        for (std::size_t i = 0; i < package.parameters.size(); ++i)
            if (package.parameters[i].name == name) return values[i].numbers[0];
        throw std::runtime_error(std::string{"missing param "} + name);
    }

    void parsing_and_defaults() {
        check(parse_backend("package") == Backend::Package, "package parses");
        check(parse_backend("native") == Backend::Native, "native parses");
        check(parse_backend("") == Backend::Native, "empty reads native");
        check(parse_backend("garbage") == Backend::Native, "unknown reads native");
        check(parse_backend("Package") == Backend::Native, "case-sensitive");
        check(backend_name(Backend::Package) == "package", "name round trip");

        // This deliberately tests the unpopulated struct, not the defaults
        // applied by the generated configuration reader.
        const config::SConfig config{};
        for (const auto style : {config::Style::Liquid, config::Style::Paper, config::Style::Cloth,
                 config::Style::Bubble, config::Style::Smoke, config::Style::Burn})
            for (const auto which : {Case::Open, Case::Close, Case::Move, Case::Resize})
                check(window_backend(config, style, which) == Backend::Native,
                    "unpopulated switch selects native");
        check(resolve_backend(Backend::Native, std::nullopt) == Backend::Native, "default shared");
        const auto decision = decide(Backend::Native, true, false);
        check(decision.effective == Backend::Native && !decision.fell_back, "native stays native");
    }

    void missing_package_fallback() {
        // Requested package, but unavailable: native serves the case.
        const auto decision = decide(Backend::Package, false, false);
        check(decision.effective == Backend::Native && decision.fell_back, "missing falls back");
        // Smoke has no bundled package at all, in any case.
        for (const auto which : {Case::Open, Case::Close, Case::Move, Case::Resize})
            check(!bundled_package_selector(config::Style::Smoke, which), "smoke has no package");
        // A bundled selector naming a package that is not installed fails
        // resolution, which is exactly the missing-package signal.
        const auto examples = std::filesystem::path{HYPRIMATE_SHADER_EXAMPLES};
        check(!shader::resolve_package_selection("bundled:wasm-smoke", examples),
            "uninstalled bundled package does not resolve");
        check(!mapped_parameters_json("bundled:wasm-smoke", {}, "{}"),
            "uninstalled package yields no mapped parameters");
    }

    void faulting_package_fallback() {
        FallbackLatch latch;
        const auto open_key = FallbackLatch::key("paper", Case::Open, "bundled:wasm-paper-crumple");
        const auto close_key = FallbackLatch::key("paper", Case::Close, "bundled:wasm-paper-crumple");
        check(latch.record_failure(open_key), "first fault warns");
        check(!latch.record_failure(open_key), "second fault does not warn again");
        check(latch.faulted(open_key) && latch.warned(open_key), "fault latched");

        // The faulted case falls back; the sibling case of the same effect
        // and other effects keep their package decision.
        check(decide(Backend::Package, true, latch.faulted(open_key)).effective == Backend::Native,
            "faulted open falls back to native");
        check(decide(Backend::Package, true, latch.faulted(close_key)).effective == Backend::Package,
            "close unaffected by open fault");

        // A changed request (or reload) resets the latch and may retry.
        latch.reset(open_key);
        check(!latch.faulted(open_key), "reset clears fault");
        check(decide(Backend::Package, true, latch.faulted(open_key)).effective == Backend::Package,
            "reset retries package");
        latch.record_failure(open_key);
        latch.reset_all();
        check(!latch.faulted(open_key) && !latch.warned(open_key), "reset_all clears");
    }

    void per_case_selection() {
        // Shared opt-in with a per-case opt-out: only that case is native.
        check(resolve_backend(Backend::Package, Backend::Native) == Backend::Native, "per-case opt-out");
        check(resolve_backend(Backend::Package, Backend::Package) == Backend::Package, "per-case opt-in");
        check(resolve_backend(Backend::Native, Backend::Package) == Backend::Package,
            "per-case opt-in over shared native");
        check(resolve_backend(Backend::Package, std::nullopt) == Backend::Package, "inherits shared");

        // Partial coverage is per-case: Bubble declares no Resize package.
        // Construction routes every case to its one unified package so a
        // single guest continues Open through Close.
        check(!bundled_package_selector(config::Style::Liquid, Case::Resize), "liquid resize native");
        check(bundled_package_selector(config::Style::Bubble, Case::Open).has_value(), "bubble open");
        check(!bundled_package_selector(config::Style::Bubble, Case::Resize), "bubble resize native");
        for (const auto which : {Case::Open, Case::Close, Case::Move, Case::Resize})
            check(bundled_package_selector(config::Style::Construction, which) ==
                      std::optional{"bundled:wasm-construction/effect-unified"},
                "construction unified manifest");
        check(bundled_package_selector(config::Style::Paper, Case::Move) ==
                  std::optional{"bundled:wasm-paper-worker"},
            "paper move manifest");
        check(bundled_package_selector(config::Style::Paper, Case::Resize) ==
                  std::optional{"bundled:wasm-paper-resize"},
            "paper resize manifest");
        check(bundled_package_selector(config::Style::Cloth, Case::Resize) ==
                  std::optional{"bundled:wasm-cloth-resize"},
            "cloth resize manifest");
        check(!bundled_package_selector(config::Style::Swarm, Case::Open),
            "swarm is not an opt-in backend");
        check(!bundled_package_selector(config::Style::Shader, Case::Open),
            "shader is the package route itself");

        // Mixed decisions across cases of one effect resolve independently.
        const std::array choices{Backend::Package, Backend::Native, Backend::Package,
            Backend::Native};
        const std::array expected{Backend::Package, Backend::Native, Backend::Package,
            Backend::Native};
        for (std::size_t i = 0; i < choices.size(); ++i)
            check(decide(choices[i], true, false).effective == expected[i], "per-case decision");
    }

    void construction_backend() {
        // Construction is the only style without a native substitution: an
        // automatic package request for it must never restart the built-in
        // renderer when the package is missing, denied, or faulted.
        check(!allows_native_fallback(config::Style::Construction), "construction has no native fallback");
        for (const auto style : {config::Style::Liquid, config::Style::Paper, config::Style::Cloth,
                 config::Style::Bubble, config::Style::Smoke, config::Style::Burn, config::Style::Shader})
            check(allows_native_fallback(style), "other styles keep native fallback");

        // The movement variant maps onto the package transport parameter on
        // every event, because the unified guest keeps one transport across
        // the Open -> Move/Resize -> Close lifecycle.
        config::SConfig config{};
        for (const auto which : {Case::Open, Case::Close, Case::Move, Case::Resize})
            check(window_backend(config, config::Style::Construction, which) == Backend::Package,
                "construction always selects its package");
        config.construction.shared.workerSize = 1.5;
        for (const auto [variant, transport] : {std::pair{config::Variant::Native, 0},
                 std::pair{config::Variant::CrewCarry, 1}, std::pair{config::Variant::Crane, 2},
                 std::pair{config::Variant::PieceByPiece, 3}}) {
            config.construction.movement.variant = variant;
            for (const auto which : {Case::Open, Case::Close, Case::Move, Case::Resize}) {
                const auto mapped = window_parameters(config, config::Style::Construction, which);
                const auto found = std::ranges::find_if(mapped, [](const auto &param) {
                    return param.first == "transport";
                });
                check(found != mapped.end() && found->second == int_value(transport),
                    "construction variant maps to transport on every event");
            }
        }
        const auto mapped = window_parameters(config, config::Style::Construction, Case::Move);
        const auto worker = std::ranges::find_if(mapped, [](const auto &param) {
            return param.first == "worker_size";
        });
        check(worker != mapped.end() && std::abs(worker->second.numbers[0] - 1.5F) < 1e-6F,
            "builder maps worker_size");
    }

    void liquid_backend_scope_and_timing() {
        config::SConfig config{};
        using config::Style;
        config.liquid.open.backend = config.liquid.close.backend = config.liquid.movement.backend =
            config::Backend::Package;
        check(window_backend(config, Style::Liquid, Case::Open) == Backend::Package, "standard Liquid Open");
        check(window_backend(config, Style::Liquid, Case::Close) == Backend::Package, "standard Liquid Close");
        check(window_backend(config, Style::Liquid, Case::Move) == Backend::Package, "translated Liquid Move");
        check(window_backend(config, Style::Liquid, Case::Resize) == Backend::Native, "Liquid resize alone stays native");
        config.liquid.open.edgeBounds = config::EdgeBounds::WorkArea;
        config.liquid.close.side = config::Side::Origin;
        check(window_backend(config, Style::Liquid, Case::Open) == Backend::Native, "custom Liquid open edge stays native");
        check(window_backend(config, Style::Liquid, Case::Close) == Backend::Native, "custom Liquid close side stays native");
        check(window_backend(config, Style::Liquid, Case::Move) == Backend::Package, "custom edges do not affect Move");

        for (const auto which : {Case::Open, Case::Close}) {
            auto &duration = which == Case::Open ? config.liquid.open.duration : config.liquid.close.duration;
            for (const auto requested : {-1.0, 0.0, 880.0}) {
                duration = requested;
                const auto values = window_parameters(config, Style::Liquid, which);
                const auto timing = std::ranges::find_if(values, [](const auto &param) {
                    return param.first == "natural_timing";
                });
                check(timing != values.end() && timing->second == bool_value(requested < 0), "Liquid timing mode");
                check(window_backend_duration_ms(config, Style::Liquid, which, 600) ==
                    (requested < 0 ? 600 : requested), "Liquid duration preserves natural, disabled, or explicit timing");
            }
        }
    }

    void parameter_mapping() {
        // Synthetic package mirroring wasm-paper-crumple's declared
        // parameters; the source-tree manifest has no built Wasm binary.
        shader::Package package;
        package.parameters = {
            {"crumpliness", real_value(0.5), 0.0, 1.0},
            {"duration_ms", real_value(600.0), 0.0, 100000.0},
            {"crumple_size", real_value(0.2), 0.0, 0.45},
        };
        auto values = shader::parameter_values(package, "{}");
        check(bool(values), "paper defaults build");

        check(apply_named_parameter(package, *values, "crumpliness", real_value(0.9)),
            "existing config value applies");
        check(std::abs(float_param(*values, package, "crumpliness") - 0.9F) < 1e-6F,
            "mapped value landed");
        check(!apply_named_parameter(package, *values, "no_such_parameter", real_value(1.0)),
            "undeclared name ignored");
        check(!apply_named_parameter(package, *values, "crumpliness", bool_value(true)),
            "type mismatch ignored");
        check(apply_named_parameter(package, *values, "duration_ms", int_value(800)),
            "int coerces to float parameter");
        check(std::abs(float_param(*values, package, "duration_ms") - 800.F) < 1e-3F,
            "coerced value landed");
        check(apply_named_parameter(package, *values, "crumple_size", real_value(5.0)),
            "out-of-range applies clamped");
        check(float_param(*values, package, "crumple_size") <= 0.45F, "value clamped to range");

        // Builder: existing paper options reach package parameter names,
        // including enum-valued options as their package integer codes.
        config::SConfig config{};
        config.paper.open.crumpliness = 0.33;
        config.paper.open.crumpleOrigin = config::CrumpleOrigin::Cursor;
        const auto mapped = window_parameters(config, config::Style::Paper, Case::Open);
        bool saw_crumpliness = false;
        bool saw_origin = false;
        for (const auto &[name, value] : mapped) {
            if (name == "crumpliness") {
                saw_crumpliness = std::abs(value.numbers[0] - 0.33F) < 1e-6F;
            } else if (name == "crumple_origin") {
                saw_origin = value.type == shader::ValueType::Int && value.integer == 2;
            }
        }
        check(saw_crumpliness, "builder maps crumpliness");
        check(saw_origin, "builder maps crumple_origin enum");

        // Explicit effect_parameters keys win over mapped values.
        const auto keys = detail::json_keys(R"({"crumpliness":0.1,"nested":{"x":1}})");
        check(keys.size() == 2 && keys[0] == "crumpliness" && keys[1] == "nested",
            "explicit keys are top-level only");
    }

    void workspace_selection() {
        config::SWorkspaceSettings settings{};
        settings.style = config::WorkspaceStyle::Rotation;
        check(bundled_workspace_selector(settings) == std::optional{"bundled:rotation"},
            "rotation selector");
        settings.style = config::WorkspaceStyle::Lava;
        settings.lava.windowBehavior = config::LavaWindowBehavior::MeltWithWorkspace;
        check(bundled_workspace_selector(settings) == std::optional{"bundled:lava/melt"},
            "lava melt selector");
        settings.lava.windowBehavior = config::LavaWindowBehavior::BurnUp;
        check(bundled_workspace_selector(settings) == std::optional{"bundled:lava/burn-up"},
            "lava burn-up selector");
        settings.style = config::WorkspaceStyle::Cube;
        check(bundled_workspace_selector(settings) == std::optional{"bundled:cube"}, "cube selector");
    }
}  // namespace

int main() {
    try {
        parsing_and_defaults();
        missing_package_fallback();
        faulting_package_fallback();
        per_case_selection();
        liquid_backend_scope_and_timing();
        construction_backend();
        parameter_mapping();
        workspace_selection();
        std::cout << "BackendSelectionTests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "BackendSelectionTests: " << error.what() << '\n';
        return 1;
    }
}
