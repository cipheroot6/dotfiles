#include "hyprimate_math_v1.h"

#define EXPORT(name) __attribute__((export_name(name)))
static double inputs[512 * 3];
static double outputs[512];
static volatile double sink;

static double scalar(unsigned op, const double *v) {
    switch (op) {
    case 1: return hyprimate_math_sin(v[0]);
    case 2: return hyprimate_math_cos(v[0]);
    case 3: return hyprimate_math_exp(v[0]);
    case 4: return hyprimate_math_expm1(v[0]);
    case 5: return hyprimate_math_atan2(v[0], v[1]);
    case 6: return hyprimate_math_hypot(v[0], v[1]);
    case 7: return hyprimate_math_hypot3(v[0], v[1], v[2]);
    default: return hyprimate_math_pow(v[0], v[1]);
    }
}
static int run(unsigned op, unsigned size) {
    unsigned arity = op <= 4 ? 1 : op == 7 ? 3 : 2;
    for (unsigned i = 0; i < 512; ++i) {
        inputs[i * arity] = 0.25 + (double)(i % 17) * 0.01;
        if (arity > 1) inputs[i * arity + 1] = 0.75;
        if (arity > 2) inputs[i * arity + 2] = 1.5;
    }
    if (size) {
        for (unsigned i = 0; i < 512; i += size)
            hyprimate_math_batch(op, inputs + i * arity, outputs + i, size);
    } else {
        for (unsigned i = 0; i < 512; ++i) outputs[i] = scalar(op, inputs + i * arity);
    }
    sink = outputs[511];
    return 0;
}
#define CASE(op, size) EXPORT("m" #op "_" #size) int m##op##_##size(void) { return run(op, size); }
#define OP(op) CASE(op, 0) CASE(op, 1) CASE(op, 8) CASE(op, 64) CASE(op, 256) CASE(op, 512)
OP(1) OP(2) OP(3) OP(4) OP(5) OP(6) OP(7) OP(8)
EXPORT("empty_scalar") int empty_scalar(void) { return 0; }
EXPORT("empty_batch") int empty_batch(void) { hyprimate_math_batch(1, inputs, outputs, 0); return 0; }
