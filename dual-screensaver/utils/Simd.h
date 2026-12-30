#pragma once
// SSE2 fast paths are compiled on x86 only. Elsewhere (Apple Silicon, ARM Linux) the scalar
// loop that finishes each SSE2 loop handles every pixel and gives the same colors.
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define DS_HAVE_SSE2 1
#include <emmintrin.h>
#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif

// _mm_cvttps_epi32, which Emscripten makes out of four slow conversions.
inline __m128i TruncateToInt(__m128 v) {
#ifdef __wasm_simd128__
    return (__m128i)wasm_i32x4_trunc_sat_f32x4((v128_t)v);
#else
    return _mm_cvttps_epi32(v);
#endif
}
#else
#define DS_HAVE_SSE2 0
#endif
