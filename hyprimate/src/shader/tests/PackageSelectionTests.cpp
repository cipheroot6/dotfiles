#include "shader/BackendSelection.hpp"
#include "shader/Package.hpp"
#include "shader/PackageSelection.hpp"
#include "window/paper/PaperInteractionHandoff.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace hyprimate::shader;

namespace {
    void check(bool condition, const char *message) {
        if (!condition) throw std::runtime_error(message);
    }

    struct Fixture {
        fs::path directory;
        Fixture() {
            auto pattern = (fs::temp_directory_path() / "hyprimate-selection-XXXXXX").string();
            const char *result = mkdtemp(pattern.data());
            check(result != nullptr, "mkdtemp");
            directory = result;
        }
        ~Fixture() { std::error_code error; fs::remove_all(directory, error); }
    };

    void selectors() {
        Fixture fixture;
        const auto root = fixture.directory / "root";
        fs::create_directories(root / "sample");
        std::ofstream(root / "sample" / "effect.json") << "{}";
        std::ofstream(root / "sample" / "alternate.json") << "{}";
        std::ofstream(fixture.directory / "outside.json") << "{}";
        auto plain = resolve_package_selection("~/my/effect.json", root);
        check(plain && *plain == "~/my/effect.json", "ordinary paths pass through");
        auto unqualified = resolve_package_selection("sample", root);
        check(unqualified && *unqualified == "sample", "unqualified paths do not select bundled packages");
        auto standard = resolve_package_selection("bundled:sample", root);
        check(standard && fs::path(*standard) == fs::canonical(root / "sample" / "effect.json"), "default manifest");
        auto variant = resolve_package_selection("bundled:sample/alternate", root);
        check(variant && fs::path(*variant) == fs::canonical(root / "sample" / "alternate.json"), "variant manifest");
        for (const auto *invalid : {"bundled:", "bundled:../outside", "bundled:/sample", "bundled:sample/",
                 "bundled:sample/../outside", "bundled:sample/effect.json", "bundled:Sample", "bundled:missing"})
            check(!resolve_package_selection(invalid, root), "reject invalid or missing selector");
        fs::create_symlink(fixture.directory / "outside.json", root / "sample" / "escape.json");
        check(!resolve_package_selection("bundled:sample/escape", root), "reject manifest symlink escape");
        fs::create_directory_symlink(fixture.directory, root / "escape");
        check(!resolve_package_selection("bundled:escape/outside", root), "reject package symlink escape");
        check(!resolve_package_selection("bundled:sample", fixture.directory / "missing"), "missing root fails");
    }

    void installed(const fs::path &root) {
        for (const auto *name : {"compute-particles", "compute-stencil", "cube", "depth", "diffusion",
                 "environment-emitter", "fade", "lava", "motion", "particles", "planet-hop", "private-blend",
                 "reactive-burn", "reactive-water", "refraction", "rotation", "wallpaper",
                 "workspace", "workspace-stack"})
            check(fs::is_directory(root / name), "installed package missing");

        // Also load every installed package and its named manifests.
        for (const auto &package_dir : fs::directory_iterator(root)) {
            if (!package_dir.is_directory()) continue;
            const auto &dir = package_dir.path();
            const auto name = dir.filename().string();
            bool found = false;
            for (const auto &entry : fs::directory_iterator(dir)) {
                if (entry.path().extension() != ".json") continue;
                found = true;
                const auto stem = entry.path().stem().string();
                const std::string selector = std::string("bundled:") + name + (stem == "effect" ? "" : "/" + stem);
                const auto resolved = resolve_package_selection(selector, root);
                check(bool(resolved), "installed selector resolution");
                auto selected = load_package(*resolved);
                auto explicit_path = load_package(entry.path().string());
                if (!selected) throw std::runtime_error(selector + ": " + selected.error());
                check(bool(explicit_path), "explicit installed manifest load");
                selected->path.clear();
                explicit_path->path.clear();
                check(*selected == *explicit_path, "selector and path have identical cache content");
            }
            check(found, "installed package has no manifests");
        }
        for (const auto &[name, event] : {std::pair{"fade", Event::Open},
                 std::pair{"rotation", Event::Workspace}, std::pair{"wallpaper", Event::Wallpaper}}) {
            const auto path = resolve_package_selection(std::string("bundled:") + name, root);
            check(bool(path), "event selector resolution");
            const auto package = load_package(*path);
            check(package && package->supports(event), "installed selector supports its event");
            if (event == Event::Open) {
                check(!package->supports(Event::Move), "Fade cannot be selected for Move");
                const auto tint = parameter_values(*package, R"({"tint":[0.25,0.5,0.75]})");
                check(tint && tint->size() == 1 &&
                          tint->front().numbers == std::array<float, 4>{0.25F, 0.5F, 0.75F, 0.F},
                      "bundled Fade uses the selected manifest's typed tint");
                check(!parameter_values(*package, R"({"tint":[0.25,0.5]})"),
                      "bundled Fade rejects a malformed tint rather than using its default");
            }
        }
    }

    bool same_bytes(const fs::path &left, const fs::path &right) {
        std::ifstream a(left, std::ios::binary), b(right, std::ios::binary);
        return a && b && std::equal(std::istreambuf_iterator<char>(a), std::istreambuf_iterator<char>(),
                                    std::istreambuf_iterator<char>(b), std::istreambuf_iterator<char>());
    }

    // `entry` is name=build-dir; the build dir is empty for a staged package.
    void generated_package(const fs::path &root, std::string_view entry) {
        const auto split = entry.find('=');
        check(split != std::string_view::npos, "generated package argument must be name=build-dir");
        const std::string name{entry.substr(0, split)};
        const fs::path build_dir{std::string{entry.substr(split + 1)}};
        const auto installed_dir = root / name;
        const auto resolved = resolve_package_selection("bundled:" + name, root);
        if (!resolved) throw std::runtime_error(name + ": not installed");
        auto package = load_package(*resolved);
        if (!package) throw std::runtime_error(name + ": " + package.error());
        if (!build_dir.empty())
            for (const auto &asset : fs::directory_iterator(build_dir))
                check(fs::file_size(asset.path()) > 0 && same_bytes(asset.path(), installed_dir / asset.path().filename()),
                      "installed generated asset differs from its build output");

        const auto &lifecycle = package->window_lifecycle;
        if (name == "wasm-liquid") {
            check(package->supports(Event::Open) && package->supports(Event::Move) && package->supports(Event::Close),
                  "installed Liquid supports Open, Move and Close");
            if (!build_dir.empty())
                check(lifecycle && lifecycle->close_placement == WindowClosePlacement::Fixed,
                      "built Liquid uses the qualified fixed Close placement");
        } else if (name == "wasm-construction") {
            // Every manifest loads, and the unified guest serves the whole
            // lifecycle through one instance.
            check(package->supports(Event::Open), "installed Construction default manifest supports Open");
            for (const auto &entry : fs::directory_iterator(installed_dir)) {
                if (entry.path().extension() != ".json") continue;
                check(bool(load_package(entry.path().string())), "construction manifest loads");
            }
            const auto unified_path =
                resolve_package_selection("bundled:wasm-construction/effect-unified", root);
            check(bool(unified_path), "construction unified selector resolution");
            const auto unified = load_package(*unified_path);
            check(unified && unified->supports(Event::Open) && unified->supports(Event::Move) &&
                      unified->supports(Event::Resize) && unified->supports(Event::Close),
                  "construction unified supports Open, Move, Resize and Close");
        } else {
            // Paper and Cloth sheets: one event each, transitions continue Open into Close.
            const bool transition = name == "wasm-paper-crumple" || name == "wasm-cloth-transition";
            const auto event = transition ? Event::Open : name.ends_with("-resize") ? Event::Resize : Event::Move;
            for (const auto candidate : {Event::Open, Event::Close, Event::Move, Event::Resize,
                     Event::Workspace, Event::Wallpaper})
                check(package->supports(candidate) ==
                          (candidate == event || (candidate == Event::Close && transition)),
                      "sheet package event capabilities");
            check(lifecycle && lifecycle->worker_version == 3 && lifecycle->presentation_checkpoints &&
                      lifecycle->handoff_bytes && lifecycle->continue_open_to_close == transition,
                  "sheet package retains worker and continuation capabilities");
            if (name == "wasm-paper-crumple")
                check(lifecycle->handoff_bytes == hyprimate::paper_interaction_handoff::V3Bytes,
                      "installed Paper retains its handoff worker contract");
        }

        // An installed package is self-contained: a copy loads identically,
        // and a copy without its fragment shaders fails instead of finding them elsewhere.
        Fixture external;
        const auto copy = external.directory / name;
        fs::copy(installed_dir, copy, fs::copy_options::recursive);
        auto copied = load_package((copy / "effect.json").string());
        if (!copied) throw std::runtime_error(name + " copy: " + copied.error());
        package->path.clear();
        copied->path.clear();
        check(*package == *copied, "copied generated package loads identically");
        std::vector<fs::path> fragments;
        for (const auto &asset : fs::directory_iterator(copy))
            if (asset.path().extension() == ".frag") fragments.push_back(asset.path());
        check(!fragments.empty(), "generated package has fragment shaders");
        for (const auto &fragment : fragments) fs::remove(fragment);
        check(!load_package((copy / "effect.json").string()), "copy without its shaders must fail to load");
    }

    // Every case whose backend defaults to a bundled package must resolve in
    // an ordinary install.
    void default_package_selectors(const fs::path &root) {
        using hyprimate::backend::Case;
        using hyprimate::config::Style;
        for (const auto style : {Style::Liquid, Style::Paper, Style::Construction})
            for (const auto &[which, event] : {std::pair{Case::Open, Event::Open}, std::pair{Case::Close, Event::Close},
                     std::pair{Case::Move, Event::Move}, std::pair{Case::Resize, Event::Resize}}) {
                const auto selector = hyprimate::backend::bundled_package_selector(style, which);
                if (!selector) continue;
                const auto path = resolve_package_selection(*selector, root);
                if (!path) throw std::runtime_error(std::string(*selector) + ": not installed");
                const auto package = load_package(*path);
                if (!package) throw std::runtime_error(std::string(*selector) + ": " + package.error());
                check(package->supports(event), "default package declares its case");
            }
    }
}

int main(int argc, char **argv) {
    try {
        check(argc >= 2, "expected the installed shader directory and generated package arguments");
        const fs::path root = argv[1];
        selectors();
        installed(root);
        for (int i = 2; i < argc; ++i) generated_package(root, argv[i]);
        default_package_selectors(root);
        std::cout << "PackageSelectionTests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "PackageSelectionTests: " << error.what() << '\n';
        return 1;
    }
}
