#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#include "Check.hpp"
#include "window/cloth/ClothHandoff.hpp"

int main() {
    using namespace hyprimate;
    using namespace hyprimate::cloth_detail;
    SheetGrid positions = rest_grid(), velocities{};
    for (std::size_t i = 0; i < positions.size(); ++i) {
        positions[i].z = .000031 * static_cast<double>(i);
        velocities[i] = {-.000021 * static_cast<double>(i), .125, -.25};
    }
    handoff::Buffer bytes{};
    CHECK(handoff::encode(positions, velocities, .3F, .75F, 71, bytes));
    SheetGrid decoded{}, decoded_velocities{};
    double opacity = 0, springiness = 0;
    CHECK(handoff::decode(bytes, 71, decoded, decoded_velocities, opacity, springiness));
    CHECK(opacity == static_cast<double>(.3F));
    CHECK(springiness == static_cast<double>(.75F));
    for (std::size_t i = 0; i < positions.size(); ++i) {
        CHECK(decoded[i].x == static_cast<float>(positions[i].x));
        CHECK(decoded[i].y == static_cast<float>(positions[i].y));
        CHECK(decoded[i].z == static_cast<float>(positions[i].z));
        CHECK(decoded_velocities[i].x == static_cast<float>(velocities[i].x));
        CHECK(decoded_velocities[i].y == static_cast<float>(velocities[i].y));
        CHECK(decoded_velocities[i].z == static_cast<float>(velocities[i].z));
    }
    CHECK(!handoff::decode(bytes, 72, decoded, decoded_velocities, opacity, springiness));
    auto corrupt = bytes;
    corrupt[0] ^= std::byte{1};
    CHECK(!handoff::decode(corrupt, 71, decoded, decoded_velocities, opacity, springiness));
    corrupt = bytes;
    handoff::Header header{};
    std::memcpy(&header, corrupt.data(), sizeof(header));
    header.reserved = 1;
    std::memcpy(corrupt.data(), &header, sizeof(header));
    CHECK(!handoff::decode(corrupt, 71, decoded, decoded_velocities, opacity, springiness));
    corrupt = bytes;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::memcpy(corrupt.data() + sizeof(handoff::Header), &nan, sizeof(nan));
    CHECK(!handoff::decode(corrupt, 71, decoded, decoded_velocities, opacity, springiness));
    positions[0].x = std::numeric_limits<double>::infinity();
    CHECK(!handoff::encode(positions, velocities, 1, 0, 71, bytes));
    return g_failures == 0 ? 0 : 1;
}
