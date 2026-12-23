#include <bit>
#include <cstdint>
#include <cstdio>

#include "window/bubble/BubbleOptics.hpp"

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    const auto table = hyprimate::bubble_thin_film_table();
    if (table.thickness_samples != 512 || table.cosine_samples != 32 ||
        table.rgb.size() != 512 * 32 * 3) return 1;
    auto *file = std::fopen(argv[1], "wb");
    if (!file) return 1;
    bool ok = true;
    for (std::size_t i = 0; i < table.rgb.size(); i += 3) {
        for (int channel = 0; channel < 4; ++channel) {
            const _Float16 half = channel == 3 ? _Float16(1) : _Float16(table.rgb[i + channel]);
            const auto bits = std::bit_cast<std::uint16_t>(half);
            const unsigned char bytes[2]{static_cast<unsigned char>(bits), static_cast<unsigned char>(bits >> 8)};
            ok = std::fwrite(bytes, 1, 2, file) == 2 && ok;
        }
    }
    if (std::fclose(file) != 0 || !ok) return 1;
    // Shader generation consumes the same physical extent as the pixels just written.
    return std::printf("%.17e\n", table.max_thickness) > 0 ? 0 : 1;
}
