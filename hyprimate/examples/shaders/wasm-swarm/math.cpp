#include "../hyprimate_math_v1.h"

#if defined(__wasi__)
#ifndef HYPRIMATE_SWARM_MATH_MODE
#define HYPRIMATE_SWARM_MATH_MODE 5
#endif
// Steering compounds tiny libm differences into different crowd interactions.
// Use the host's native scalar operations without changing the native solver.
extern "C" double sin(double value) { return hyprimate_math_sin(value); }
extern "C" double cos(double value) { return hyprimate_math_cos(value); }
extern "C" double atan2(double y, double x) { return hyprimate_math_atan2(y, x); }
extern "C" double hypot(double x, double y) { return hyprimate_math_hypot(x, y); }
extern "C" double exp(double value) { return hyprimate_math_exp(value); }

#if HYPRIMATE_SWARM_MATH_MODE == 2 || HYPRIMATE_SWARM_MATH_MODE == 5
extern "C" void hyprimate_swarm_hypot_batch(
    const double *inputs, double *outputs, uint32_t count) {
    if (count == 1) {
        outputs[0] = hyprimate_math_hypot(inputs[0], inputs[1]);
    } else if (count > 1) {
        hyprimate_math_batch(HYPRIMATE_MATH_HYPOT, inputs, outputs, count);
    }
}
#endif
#endif
