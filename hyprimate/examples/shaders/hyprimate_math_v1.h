#ifndef HYPRIMATE_MATH_V1_H
#define HYPRIMATE_MATH_V1_H

#include <stdint.h>

enum HyprimateMathOperationV1 {
    HYPRIMATE_MATH_SIN = 1, HYPRIMATE_MATH_COS = 2,
    HYPRIMATE_MATH_EXP = 3, HYPRIMATE_MATH_EXPM1 = 4,
    HYPRIMATE_MATH_ATAN2 = 5, HYPRIMATE_MATH_HYPOT = 6,
    HYPRIMATE_MATH_HYPOT3 = 7, HYPRIMATE_MATH_POW = 8,
    HYPRIMATE_MATH_BATCH_MAX = 512
};

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__wasi__)
#define HYPRIMATE_MATH_IMPORT(name) __attribute__((import_module("hyprimate_math_v1"), import_name(name)))
double hyprimate_math_sin(double x) HYPRIMATE_MATH_IMPORT("sin");
double hyprimate_math_cos(double x) HYPRIMATE_MATH_IMPORT("cos");
double hyprimate_math_exp(double x) HYPRIMATE_MATH_IMPORT("exp");
double hyprimate_math_expm1(double x) HYPRIMATE_MATH_IMPORT("expm1");
double hyprimate_math_atan2(double y, double x) HYPRIMATE_MATH_IMPORT("atan2");
double hyprimate_math_hypot3(double x, double y, double z) HYPRIMATE_MATH_IMPORT("hypot3");
double hyprimate_math_hypot(double x, double y) HYPRIMATE_MATH_IMPORT("hypot");
double hyprimate_math_pow(double x, double y) HYPRIMATE_MATH_IMPORT("pow");
void hyprimate_math_batch(uint32_t operation, const double *packed_inputs,
                          double *outputs, uint32_t count) HYPRIMATE_MATH_IMPORT("batch");
#undef HYPRIMATE_MATH_IMPORT
#endif

#ifdef __cplusplus
}
#endif
#endif
