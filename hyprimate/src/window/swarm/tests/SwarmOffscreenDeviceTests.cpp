#include "../../../../tests/GlesOffscreenDevice.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;
namespace device = offscreen_device;

int main() {
    char pattern[] = "/tmp/swarm-device-test-XXXXXX";
    const char *directory = mkdtemp(pattern);
    if (!directory) throw std::runtime_error("cannot create test directory");
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code error; fs::remove_all(path, error); }
    } cleanup{directory};
    const auto root = cleanup.path;
    const device::Roots roots{root / "fds", root / "drm", root / "nvidia"};
    fs::create_directories(roots.fds);
    fs::create_directories(roots.drm / "renderD129");
    fs::create_directories(root / "pci" / "0000:0a:00.0");
    fs::create_directory_symlink(root / "pci" / "0000:0a:00.0", roots.drm / "renderD129" / "device");
    fs::create_symlink("/dev/dri/renderD129", roots.fds / "7");
    const auto rejected = [](auto &&action) {
        try { action(); } catch (const std::runtime_error &) { return true; }
        return false;
    };
    device::require_renderer("NVIDIA GeForce RTX 5060 Ti/PCIe/SSE2", "NVIDIA GeForce RTX 5060 Ti");
    if (!rejected([] { device::require_renderer("other", "NVIDIA GeForce RTX 5060 Ti"); }))
        throw std::runtime_error("wrong renderer accepted");
    device::require_owned_pci("0000:0a:00.0", roots);
    if (!rejected([&] { device::require_owned_pci("0000:0b:00.0", roots); }))
        throw std::runtime_error("wrong PCI accepted");
    fs::remove(roots.fds / "7");
    if (!rejected([&] { device::require_owned_pci("0000:0a:00.0", roots); }))
        throw std::runtime_error("missing descriptor accepted");
    fs::create_directories(roots.nvidia / "0000:0a:00.0");
    const auto info = roots.nvidia / "0000:0a:00.0" / "information";
    { std::ofstream output(info); output << "Device Minor: 2\n"; }
    fs::create_symlink("/dev/nvidia2", roots.fds / "8");
    device::require_owned_pci("0000:0a:00.0", roots);
    { std::ofstream output(info); output << "Device Minor: 2\nDevice Minor: 3\n"; }
    if (!rejected([&] { device::require_owned_pci("0000:0a:00.0", roots); }))
        throw std::runtime_error("ambiguous NVIDIA minor accepted");
    return 0;
}
