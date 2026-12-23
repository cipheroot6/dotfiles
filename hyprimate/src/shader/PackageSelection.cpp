#include "shader/PackageSelection.hpp"

#include <algorithm>
#include <system_error>

namespace hyprimate::shader {
    namespace {
        bool valid_component(std::string_view name) {
            return !name.empty() && std::ranges::all_of(name, [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
            });
        }

        bool beneath(const std::filesystem::path &path, const std::filesystem::path &root) {
            auto parent = root.begin();
            auto child = path.begin();
            for (; parent != root.end(); ++parent, ++child) {
                if (child == path.end() || *child != *parent) return false;
            }
            return child != path.end();
        }
    }

    std::expected<std::string, std::string> resolve_package_selection(
        std::string_view selection, const std::filesystem::path &bundled_root) {
        constexpr std::string_view prefix = "bundled:";
        if (!selection.starts_with(prefix)) return std::string(selection);
        const auto name = selection.substr(prefix.size());
        const auto slash = name.find('/');
        const auto package = name.substr(0, slash);
        const auto variant = slash == std::string_view::npos ? std::string_view{} : name.substr(slash + 1);
        if (!valid_component(package) || (slash != std::string_view::npos && !valid_component(variant)))
            return std::unexpected("invalid bundled shader selector: " + std::string(selection));

        std::error_code error;
        const auto root = std::filesystem::canonical(bundled_root, error);
        if (error) return std::unexpected("bundled shader directory unavailable: " + bundled_root.string());
        const auto filename = variant.empty() ? "effect.json" : std::string(variant) + ".json";
        const auto manifest = std::filesystem::canonical(root / std::string(package) / filename, error);
        if (error || !beneath(manifest, root))
            return std::unexpected("bundled shader not found or outside its directory: " + std::string(selection));
        if (!std::filesystem::is_regular_file(manifest, error) || error)
            return std::unexpected("bundled shader is not a regular file: " + std::string(selection));
        return manifest.string();
    }

    std::expected<std::string, std::string> resolve_package_selection(std::string_view selection) {
        return resolve_package_selection(selection, HYPRIMATE_BUNDLED_SHADER_DIR);
    }
}  // namespace hyprimate::shader
