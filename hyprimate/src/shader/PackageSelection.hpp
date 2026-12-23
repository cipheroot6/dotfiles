#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace hyprimate::shader {
    // Non-bundled selections pass through unchanged. The root overload permits
    // testing the exact production resolution rules without installing files.
    std::expected<std::string, std::string> resolve_package_selection(
        std::string_view selection, const std::filesystem::path &bundled_root);
    std::expected<std::string, std::string> resolve_package_selection(std::string_view selection);
}  // namespace hyprimate::shader
