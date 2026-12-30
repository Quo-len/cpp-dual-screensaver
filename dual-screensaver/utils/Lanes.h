#pragma once
#include "Simd.h"
#include <cmath>
#include <cstdint>

// Some floats that are handled at once: four with SSE2, a single one elsewhere. A loop written
// with them needs no second version for the other processors.
struct Lanes {
#if DS_HAVE_SSE2
    static constexpr int COUNT = 4;
    __m128 v;

    Lanes(__m128 value) : v(value) {}
    Lanes(float value) : v(_mm_set1_ps(value)) {}
    static Lanes Load(const float* p) { return _mm_loadu_ps(p); }
    void Store(float* p) const { _mm_storeu_ps(p, v); }
    float Sum() const {
        const __m128 pairs = _mm_add_ps(v, _mm_movehl_ps(v, v));
        return _mm_cvtss_f32(_mm_add_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
    }
    bool AnyAbove(float limit) const { return _mm_movemask_ps(_mm_cmpgt_ps(v, _mm_set1_ps(limit))) != 0; }
    // Writes a, b, c and d of the first lane, then those of the second, and so on.
    static void StoreColumns(float* p, Lanes a, Lanes b, Lanes c, Lanes d) {
        _MM_TRANSPOSE4_PS(a.v, b.v, c.v, d.v);
        a.Store(p);
        b.Store(p + 4);
        c.Store(p + 8);
        d.Store(p + 12);
    }
    static void LoadColumns(const float* p, Lanes& a, Lanes& b, Lanes& c, Lanes& d) {
        a = Load(p);
        b = Load(p + 4);
        c = Load(p + 8);
        d = Load(p + 12);
        _MM_TRANSPOSE4_PS(a.v, b.v, c.v, d.v);
    }
#else
    static constexpr int COUNT = 1;
    float v;

    Lanes(float value) : v(value) {}
    static Lanes Load(const float* p) { return *p; }
    void Store(float* p) const { *p = v; }
    float Sum() const { return v; }
    bool AnyAbove(float limit) const { return v > limit; }
    static void StoreColumns(float* p, Lanes a, Lanes b, Lanes c, Lanes d) {
        a.Store(p);
        b.Store(p + 1);
        c.Store(p + 2);
        d.Store(p + 3);
    }
    static void LoadColumns(const float* p, Lanes& a, Lanes& b, Lanes& c, Lanes& d) {
        a = Load(p);
        b = Load(p + 1);
        c = Load(p + 2);
        d = Load(p + 3);
    }
#endif

    // 1 in the first `count` lanes, 0 in the others.
    static Lanes Ones(int count) {
        static constexpr float ones[2 * COUNT] = {
#if DS_HAVE_SSE2
            1.0f, 1.0f, 1.0f,
#endif
            1.0f
        };
        return Load(ones + (count < COUNT ? COUNT - count : 0));
    }
};

// As many integers.
struct IntLanes {
#if DS_HAVE_SSE2
    __m128i v;

    IntLanes(__m128i value) : v(value) {}
    IntLanes(int value) : v(_mm_set1_epi32(value)) {}
    explicit IntLanes(Lanes value) : v(TruncateToInt(value.v)) {}
    explicit operator Lanes() const { return _mm_cvtepi32_ps(v); }
    static IntLanes Load(const int* p) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(p)); }
    // Straight into a register: it is slow to load what was just written in smaller pieces.
    static IntLanes Pick(const uint32_t* table, const int* places) {
        return _mm_set_epi32(static_cast<int>(table[places[3]]), static_cast<int>(table[places[2]]),
                             static_cast<int>(table[places[1]]), static_cast<int>(table[places[0]]));
    }
    void Store(int* p) const { _mm_storeu_si128(reinterpret_cast<__m128i*>(p), v); }
#else
    int v;

    IntLanes(int value) : v(value) {}
    explicit IntLanes(Lanes value) : v(static_cast<int>(value.v)) {}
    explicit operator Lanes() const { return static_cast<float>(v); }
    static IntLanes Load(const int* p) { return *p; }
    static IntLanes Pick(const uint32_t* table, const int* places) { return static_cast<int>(table[places[0]]); }
    void Store(int* p) const { *p = v; }
#endif
};

#if DS_HAVE_SSE2
inline IntLanes operator+(IntLanes a, IntLanes b) { return _mm_add_epi32(a.v, b.v); }
inline IntLanes operator-(IntLanes a, IntLanes b) { return _mm_sub_epi32(a.v, b.v); }
inline IntLanes operator&(IntLanes a, IntLanes b) { return _mm_and_si128(a.v, b.v); }
inline IntLanes operator|(IntLanes a, IntLanes b) { return _mm_or_si128(a.v, b.v); }
inline IntLanes operator^(IntLanes a, IntLanes b) { return _mm_xor_si128(a.v, b.v); }
inline IntLanes operator<<(IntLanes a, int bits) { return _mm_slli_epi32(a.v, bits); }
inline IntLanes operator>>(IntLanes a, int bits) { return _mm_srli_epi32(a.v, bits); } // fills with zeros
// Only for factors from 0 to 32767.
inline IntLanes operator*(IntLanes a, IntLanes b) { return _mm_madd_epi16(a.v, b.v); }
// 1 or 0 in each lane.
inline IntLanes operator>(IntLanes a, IntLanes b) { return _mm_srli_epi32(_mm_cmpgt_epi32(a.v, b.v), 31); }
// For any factors: the lower 32 bits of the product.
inline IntLanes Multiply(IntLanes a, uint32_t b) {
#ifdef __wasm_simd128__
    return (__m128i)wasm_i32x4_mul((v128_t)a.v, wasm_i32x4_splat(static_cast<int>(b)));
#else
    const __m128i factor = _mm_set1_epi32(static_cast<int>(b));
    const __m128i even = _mm_mul_epu32(a.v, factor);
    const __m128i odd = _mm_mul_epu32(_mm_srli_epi64(a.v, 32), factor);
    return _mm_unpacklo_epi32(_mm_shuffle_epi32(even, _MM_SHUFFLE(0, 0, 2, 0)), _mm_shuffle_epi32(odd, _MM_SHUFFLE(0, 0, 2, 0)));
#endif
}
inline bool Same(IntLanes a, IntLanes b) { return _mm_movemask_epi8(_mm_cmpeq_epi32(a.v, b.v)) == 0xFFFF; }
// Masks for Choose(): all bits are set in the lanes where a < b.
inline IntLanes Less(IntLanes a, IntLanes b) { return _mm_cmplt_epi32(a.v, b.v); }
inline IntLanes Less(Lanes a, Lanes b) { return _mm_castps_si128(_mm_cmplt_ps(a.v, b.v)); }
// `a` in the lanes where the mask is set, `b` in the others.
inline IntLanes Choose(IntLanes mask, IntLanes a, IntLanes b) {
    return _mm_or_si128(_mm_and_si128(mask.v, a.v), _mm_andnot_si128(mask.v, b.v));
}
inline Lanes Choose(IntLanes mask, Lanes a, Lanes b) {
    const __m128 m = _mm_castsi128_ps(mask.v);
    return _mm_or_ps(_mm_and_ps(m, a.v), _mm_andnot_ps(m, b.v));
}
#else
inline IntLanes operator+(IntLanes a, IntLanes b) { return a.v + b.v; }
inline IntLanes operator-(IntLanes a, IntLanes b) { return a.v - b.v; }
inline IntLanes operator&(IntLanes a, IntLanes b) { return a.v & b.v; }
inline IntLanes operator|(IntLanes a, IntLanes b) { return a.v | b.v; }
inline IntLanes operator^(IntLanes a, IntLanes b) { return a.v ^ b.v; }
inline IntLanes operator<<(IntLanes a, int bits) { return a.v << bits; }
inline IntLanes operator>>(IntLanes a, int bits) { return static_cast<int>(static_cast<uint32_t>(a.v) >> bits); }
inline IntLanes operator*(IntLanes a, IntLanes b) { return a.v * b.v; }
inline IntLanes operator>(IntLanes a, IntLanes b) { return a.v > b.v ? 1 : 0; }
inline IntLanes Multiply(IntLanes a, uint32_t b) { return static_cast<int>(static_cast<uint32_t>(a.v) * b); }
inline bool Same(IntLanes a, IntLanes b) { return a.v == b.v; }
inline IntLanes Less(IntLanes a, IntLanes b) { return a.v < b.v ? -1 : 0; }
inline IntLanes Less(Lanes a, Lanes b) { return a.v < b.v ? -1 : 0; }
inline IntLanes Choose(IntLanes mask, IntLanes a, IntLanes b) { return mask.v ? a : b; }
inline Lanes Choose(IntLanes mask, Lanes a, Lanes b) { return mask.v ? a : b; }
#endif

// Writes a, b, c and d of the first lane, then those of the second, and so on.
inline void StoreColumns(int* p, IntLanes a, IntLanes b, IntLanes c, IntLanes d) {
#if DS_HAVE_SSE2
    const __m128i ab = _mm_unpacklo_epi32(a.v, b.v);
    const __m128i cd = _mm_unpacklo_epi32(c.v, d.v);
    const __m128i abHigh = _mm_unpackhi_epi32(a.v, b.v);
    const __m128i cdHigh = _mm_unpackhi_epi32(c.v, d.v);
    IntLanes(_mm_unpacklo_epi64(ab, cd)).Store(p);
    IntLanes(_mm_unpackhi_epi64(ab, cd)).Store(p + 4);
    IntLanes(_mm_unpacklo_epi64(abHigh, cdHigh)).Store(p + 8);
    IntLanes(_mm_unpackhi_epi64(abHigh, cdHigh)).Store(p + 12);
#else
    a.Store(p);
    b.Store(p + 1);
    c.Store(p + 2);
    d.Store(p + 3);
#endif
}

#if DS_HAVE_SSE2
inline Lanes operator+(Lanes a, Lanes b) { return _mm_add_ps(a.v, b.v); }
inline Lanes operator-(Lanes a, Lanes b) { return _mm_sub_ps(a.v, b.v); }
inline Lanes operator*(Lanes a, Lanes b) { return _mm_mul_ps(a.v, b.v); }
inline Lanes operator/(Lanes a, Lanes b) { return _mm_div_ps(a.v, b.v); }
inline Lanes Min(Lanes a, Lanes b) { return _mm_min_ps(a.v, b.v); }
inline Lanes Max(Lanes a, Lanes b) { return _mm_max_ps(a.v, b.v); }
inline Lanes Sqrt(Lanes a) { return _mm_sqrt_ps(a.v); }
#else
inline Lanes operator+(Lanes a, Lanes b) { return a.v + b.v; }
inline Lanes operator-(Lanes a, Lanes b) { return a.v - b.v; }
inline Lanes operator*(Lanes a, Lanes b) { return a.v * b.v; }
inline Lanes operator/(Lanes a, Lanes b) { return a.v / b.v; }
inline Lanes Min(Lanes a, Lanes b) { return a.v < b.v ? a : b; }
inline Lanes Max(Lanes a, Lanes b) { return a.v > b.v ? a : b; }
inline Lanes Sqrt(Lanes a) { return std::sqrt(a.v); }
#endif

inline IntLanes FloorToInt(Lanes a) {
    const IntLanes i(a);
    return i + Less(a, Lanes(i));
}
inline Lanes UnsignedToFloat(IntLanes a) { return Lanes(a >> 16) * 65536.0f + Lanes(a & 0xFFFF); }
