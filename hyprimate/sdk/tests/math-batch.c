#include "hyprimate_math_v1.h"
#include <stdint.h>
#include <string.h>

#define EXPORT(name) __attribute__((export_name(name)))

static const double unary_inputs[4] = {0.0, -0.0, 0x1p-1074, -0x1p-1074};
static const double pair_inputs[8] = {
    0.0, 1.0, -0.0, -1.0, 0x1p-1074, 2.0, -0x1p-1074, 0.5
};
static const double pow_inputs[8] = {
    0.0, 1.0, -0.0, 1.0, 0x1p-1074, 2.0, 0.5, 0.5
};
static const double triple_inputs[12] = {
    0.0, 1.0, 2.0, -0.0, -1.0, 0.5,
    0x1p-1074, 2.0, 3.0, -0x1p-1074, 0.5, 1.5
};

static int compare(uint32_t operation, const double *inputs, uint32_t arity,
                   double (*scalar)(double, double, double)) {
    double batched[4];
    hyprimate_math_batch(operation, inputs, batched, 4);
    for (uint32_t i = 0; i < 4; ++i) {
        const double a = inputs[i * arity];
        const double b = arity > 1 ? inputs[i * arity + 1] : 0.0;
        const double c = arity > 2 ? inputs[i * arity + 2] : 0.0;
        const double expected = scalar(a, b, c);
        if (memcmp(&batched[i], &expected, sizeof(double)) != 0) return 1;
    }
    return 0;
}

static double do_sin(double x, double b, double c) { (void)b; (void)c; return hyprimate_math_sin(x); }
static double do_cos(double x, double b, double c) { (void)b; (void)c; return hyprimate_math_cos(x); }
static double do_exp(double x, double b, double c) { (void)b; (void)c; return hyprimate_math_exp(x); }
static double do_expm1(double x, double b, double c) { (void)b; (void)c; return hyprimate_math_expm1(x); }
static double do_atan2(double y, double x, double c) { (void)c; return hyprimate_math_atan2(y, x); }
static double do_hypot(double x, double y, double c) { (void)c; return hyprimate_math_hypot(x, y); }
static double do_hypot3(double x, double y, double z) { return hyprimate_math_hypot3(x, y, z); }
static double do_pow(double x, double y, double c) { (void)c; return hyprimate_math_pow(x, y); }

EXPORT("begin") int32_t begin(void) { return 0; }
EXPORT("observe") int32_t observe(void) {
    int mismatch = 0;
    mismatch |= compare(HYPRIMATE_MATH_SIN, unary_inputs, 1, do_sin);
    mismatch |= compare(HYPRIMATE_MATH_COS, unary_inputs, 1, do_cos);
    mismatch |= compare(HYPRIMATE_MATH_EXP, unary_inputs, 1, do_exp);
    mismatch |= compare(HYPRIMATE_MATH_EXPM1, unary_inputs, 1, do_expm1);
    mismatch |= compare(HYPRIMATE_MATH_ATAN2, pair_inputs, 2, do_atan2);
    mismatch |= compare(HYPRIMATE_MATH_HYPOT, pair_inputs, 2, do_hypot);
    mismatch |= compare(HYPRIMATE_MATH_HYPOT3, triple_inputs, 3, do_hypot3);
    mismatch |= compare(HYPRIMATE_MATH_POW, pow_inputs, 2, do_pow);
    return mismatch;
}
EXPORT("project") int32_t project(void) { return 0; }
