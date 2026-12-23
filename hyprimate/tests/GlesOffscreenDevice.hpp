#pragma once

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace offscreen_device {
    struct Roots {
        std::filesystem::path fds = "/proc/self/fd";
        std::filesystem::path drm = "/sys/class/drm";
        std::filesystem::path nvidia = "/proc/driver/nvidia/gpus";
    };

    inline void require_renderer(std::string_view actual, std::string_view required) {
        if (!required.empty() && actual != required &&
            !(actual.starts_with(required) && actual.size() > required.size() + 1 &&
              actual[required.size()] == '/'))
            throw std::runtime_error("GL renderer mismatch: expected " + std::string(required) +
                ", got " + std::string(actual));
    }

    inline void require_owned_pci(std::string_view pci, const Roots &roots = {}) {
        if (pci.empty()) return;
        if (pci.size() != 12) throw std::runtime_error("invalid required PCI address");
        for (std::size_t i = 0; i < pci.size(); ++i) {
            const char expected = i == 4 || i == 7 ? ':' : i == 10 ? '.' : '\0';
            if (expected ? pci[i] != expected : !std::isxdigit(static_cast<unsigned char>(pci[i])))
                throw std::runtime_error("invalid required PCI address");
        }
        const std::string address{pci};
        std::string nvidia_device;
        std::ifstream information(roots.nvidia / address / "information");
        bool found_minor = false, ambiguous_minor = false;
        std::string line;
        while (std::getline(information, line)) {
            constexpr std::string_view label = "Device Minor:";
            if (!std::string_view(line).starts_with(label)) continue;
            if (found_minor) { ambiguous_minor = true; continue; }
            found_minor = true;
            const auto first = line.find_first_not_of(" \t", label.size());
            if (first == std::string::npos) continue;
            const auto last = line.find_last_not_of(" \t\r");
            const auto minor = line.substr(first, last - first + 1);
            if (!minor.empty() && minor.find_first_not_of("0123456789") == std::string::npos)
                nvidia_device = "/dev/nvidia" + minor;
        }
        if (ambiguous_minor) nvidia_device.clear();
        std::error_code error;
        std::filesystem::directory_iterator it(roots.fds, error), end;
        if (error) throw std::runtime_error("cannot inspect owned device descriptors: " + error.message());
        for (; it != end; it.increment(error)) {
            if (error) throw std::runtime_error("cannot inspect owned device descriptors: " + error.message());
            const auto target = std::filesystem::read_symlink(it->path(), error);
            if (error) { error.clear(); continue; }
            const auto device = target.string();
            bool matches = !nvidia_device.empty() && device == nvidia_device;
            constexpr std::string_view drm_prefix = "/dev/dri/";
            if (std::string_view(device).starts_with(drm_prefix)) {
                const auto name = std::string_view(device).substr(drm_prefix.size());
                const auto digits = name.starts_with("renderD") ? name.substr(7) :
                    name.starts_with("card") ? name.substr(4) : std::string_view{};
                if (!digits.empty() && digits.find_first_not_of("0123456789") == std::string_view::npos) {
                    const auto canonical = std::filesystem::canonical(
                        roots.drm / std::string(name) / "device", error);
                    if (!error && canonical.filename() == address) matches = true;
                    error.clear();
                }
            }
            if (matches) {
                std::fprintf(stderr, "owned PCI %s: fd %s -> %s\n", address.c_str(),
                    it->path().filename().c_str(), device.c_str());
                return;
            }
        }
        if (error) throw std::runtime_error("cannot inspect owned device descriptors: " + error.message());
        throw std::runtime_error("no owned DRM or NVIDIA device descriptor for PCI " + address);
    }
}
