// SSE subset used by the cloth solver, mapped to wasm SIMD128.
#pragma once
#include <wasm_simd128.h>
typedef v128_t __m128;
inline __m128 _mm_add_ps(__m128 a, __m128 b) { return wasm_f32x4_add(a, b); }
inline __m128 _mm_sub_ps(__m128 a, __m128 b) { return wasm_f32x4_sub(a, b); }
inline __m128 _mm_mul_ps(__m128 a, __m128 b) { return wasm_f32x4_mul(a, b); }
inline __m128 _mm_div_ps(__m128 a, __m128 b) { return wasm_f32x4_div(a, b); }
inline __m128 _mm_sqrt_ps(__m128 a) { return wasm_f32x4_sqrt(a); }
inline __m128 _mm_min_ps(__m128 a, __m128 b) { return wasm_f32x4_pmin(b, a); }
inline __m128 _mm_and_ps(__m128 a, __m128 b) { return wasm_v128_and(a, b); }
inline __m128 _mm_or_ps(__m128 a, __m128 b) { return wasm_v128_or(a, b); }
inline __m128 _mm_xor_ps(__m128 a, __m128 b) { return wasm_v128_xor(a, b); }
inline __m128 _mm_andnot_ps(__m128 a, __m128 b) { return wasm_v128_andnot(b, a); }
inline __m128 _mm_cmpeq_ps(__m128 a, __m128 b) { return wasm_f32x4_eq(a, b); }
inline __m128 _mm_cmplt_ps(__m128 a, __m128 b) { return wasm_f32x4_lt(a, b); }
inline __m128 _mm_cmpgt_ps(__m128 a, __m128 b) { return wasm_f32x4_gt(a, b); }
inline __m128 _mm_set1_ps(float v) { return wasm_f32x4_splat(v); }
inline __m128 _mm_setr_ps(float a, float b, float c, float d) { return wasm_f32x4_make(a, b, c, d); }
inline __m128 _mm_setzero_ps() { return wasm_f32x4_splat(0.0F); }
inline int _mm_movemask_ps(__m128 a) { return wasm_i32x4_bitmask(a); }
inline void _mm_store_ps(float *p, __m128 a) { wasm_v128_store(p, a); }
inline void _mm_storeu_ps(float *p, __m128 a) { wasm_v128_store(p, a); }
