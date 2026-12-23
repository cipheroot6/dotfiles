#pragma once

#include <cmath>

#ifdef __wasi__
#include "../../../examples/shaders/hyprimate_math_v1.h"
#endif

namespace hyprimate::paper::math {
#ifdef __wasi__
    inline double sin(double x) { return hyprimate_math_sin(x); }
    inline double cos(double x) { return hyprimate_math_cos(x); }
    inline double exp(double x) { return hyprimate_math_exp(x); }
    inline double expm1(double x) { return hyprimate_math_expm1(x); }
    inline double pow(double x, double y) { return hyprimate_math_pow(x, y); }
    inline double atan2(double y, double x) { return hyprimate_math_atan2(y, x); }
    inline double hypot(double x, double y) { return hyprimate_math_hypot(x, y); }
#else
    inline double sin(double x) { return std::sin(x); }
    inline double cos(double x) { return std::cos(x); }
    inline double exp(double x) { return std::exp(x); }
    inline double atan2(double y, double x) { return std::atan2(y, x); }
    inline double expm1(double x) { return std::expm1(x); }
    inline double pow(double x, double y) { return std::pow(x, y); }
    inline double hypot(double x, double y) { return std::hypot(x, y); }
#endif

    inline double hypot(double x, double y, double z) {
        // Match the scaled three-dimensional norm on both targets without
        // crossing the guest/host boundary for every constraint evaluation.
        x = std::abs(x);
        y = std::abs(y);
        z = std::abs(z);
        const double scale = x < y ? (y < z ? z : y) : (x < z ? z : x);
        if (scale == 0)
            return 0;
        return scale * std::sqrt((x / scale) * (x / scale) +
                                 (y / scale) * (y / scale) +
                                 (z / scale) * (z / scale));
    }
}
