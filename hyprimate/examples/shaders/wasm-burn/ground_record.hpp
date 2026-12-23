#pragma once
#include <cstdint>

// All coordinates are world logical pixels. Scope and owner are host metadata,
// not guest assertions; two words preserve the exact native 64-bit front seed.
struct BurnGroundRecord {
    std::uint32_t event, flags, motion_flags, seed_lo, seed_hi;
    float capture[4], from_capture[4], to_capture[4];
    float progress, sample_s, elapsed_s;
    float variation, front_width, fragment_density, smoke_density, ember_density;
    float wind_direction, wind_strength, gravity_strength, scorch_lifetime, healing_duration;
};
static_assert(sizeof(BurnGroundRecord) == 120);
