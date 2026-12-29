#include "Overlay.h"
#include "PixelCanvas.h"
#include "ScreenData.h"
#include "Simd.h"
#include <algorithm>
#include <initializer_list>
#include <vector>

#if DS_HAVE_SSE2
// (v * mul + 127) / 255 for each byte of v; `mul` holds one factor per 16-bit lane. Exact, see
// GlyphAtlas::Draw.
static inline __m128i ScaleBytes(__m128i v, __m128i mul) {
    const __m128i zero = _mm_setzero_si128();
    auto half = [&](__m128i v16) {
        const __m128i u = _mm_add_epi16(_mm_mullo_epi16(v16, mul), _mm_set1_epi16(127));
        return _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(u, _mm_set1_epi16(1)), _mm_srli_epi16(u, 8)), 8);
    };
    return _mm_packus_epi16(half(_mm_unpacklo_epi8(v, zero)), half(_mm_unpackhi_epi8(v, zero)));
}
#endif

void BlendRow(uint32_t* dst, int n, uint32_t col) {
    const uint32_t a = col >> 24;
    if (a == 0) return;
    int x = 0;
#if DS_HAVE_SSE2
    const __m128i src = _mm_set1_epi32(static_cast<int>(col));
    const __m128i inv = _mm_set1_epi16(static_cast<short>(255 - a));
    for (; x + 4 <= n; x += 4) {
        __m128i* p = reinterpret_cast<__m128i*>(dst + x);
        _mm_storeu_si128(p, _mm_adds_epu8(src, ScaleBytes(_mm_loadu_si128(p), inv)));
    }
#endif
    for (; x < n; ++x) BlendPremul(dst[x], col);
}

void BlendRow(uint32_t* dst, const uint32_t* rgb, int n, uint8_t alpha) {
    if (alpha == 0) return;
    int x = 0;
#if DS_HAVE_SSE2
    const __m128i rgbMask = _mm_set1_epi32(0x00FFFFFF);
    const __m128i alphaV = _mm_set1_epi32(static_cast<int>(static_cast<uint32_t>(alpha) << 24));
    const __m128i mul = _mm_set1_epi16(alpha);
    const __m128i inv = _mm_set1_epi16(static_cast<short>(255 - alpha));
    for (; x + 4 <= n; x += 4) {
        const __m128i c = _mm_and_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(rgb + x)), rgbMask);
        const __m128i src = _mm_or_si128(ScaleBytes(c, mul), alphaV);
        __m128i* p = reinterpret_cast<__m128i*>(dst + x);
        _mm_storeu_si128(p, _mm_adds_epu8(src, ScaleBytes(_mm_loadu_si128(p), inv)));
    }
#endif
    for (; x < n; ++x) {
        const uint32_t c = rgb[x];
        BlendPremul(dst[x], PremulARGB(alpha, static_cast<uint8_t>(c >> 16), static_cast<uint8_t>(c >> 8), static_cast<uint8_t>(c)));
    }
}

void FillRectPremul(const Frame& f, int x0, int y0, int x1, int y1, uint32_t col) {
    const IRect r = IntersectRects({ x0, y0, x1, y1 }, f.Bounds());
    for (int y = r.top; y < r.bottom; ++y) BlendRow(f.Row(y) + r.left, r.right - r.left, col);
}

namespace {

// Glow: alpha is the brightest channel. Solid: any color is opaque.
template <OverlayKey Key>
uint32_t KeyPixel(uint32_t p) {
    const uint32_t rgb = p & 0x00FFFFFFu;
    uint32_t a = 0;
    if constexpr (Key == OverlayKey::Solid) {
        a = rgb != 0 ? 255u : 0u;
    } else {
        a = (std::max)((std::max)(rgb >> 16, (rgb >> 8) & 0xFF), rgb & 0xFF);
    }
    return (a << 24) | rgb;
}

template <OverlayKey Key>
void KeyRow(uint32_t* row, int x0, int x1) {
    int x = x0;
#if DS_HAVE_SSE2
    const __m128i rgbMask = _mm_set1_epi32(0x00FFFFFF);
    const __m128i zero = _mm_setzero_si128();
    for (; x + 4 <= x1; x += 4) {
        __m128i* p = reinterpret_cast<__m128i*>(row + x);
        const __m128i px = _mm_loadu_si128(p);
        // A cleared frame is mostly transparent black, which keys to itself.
        if (_mm_movemask_epi8(_mm_cmpeq_epi32(px, zero)) == 0xFFFF) continue;
        const __m128i rgb = _mm_and_si128(px, rgbMask);
        __m128i alpha;
        if constexpr (Key == OverlayKey::Solid) {
            alpha = _mm_andnot_si128(_mm_cmpeq_epi32(rgb, zero), _mm_set1_epi32(static_cast<int>(0xFF000000u)));
        } else {
            const __m128i m = _mm_max_epu8(_mm_max_epu8(rgb, _mm_srli_epi32(rgb, 8)), _mm_srli_epi32(rgb, 16));
            alpha = _mm_slli_epi32(m, 24);
        }
        _mm_storeu_si128(p, _mm_or_si128(rgb, alpha));
    }
#endif
    for (; x < x1; ++x) row[x] = KeyPixel<Key>(row[x]);
}

template <OverlayKey Key>
void KeyRect(const Frame& f, const IRect& c) {
    for (int y = c.top; y < c.bottom; ++y) KeyRow<Key>(f.Row(y), c.left, c.right);
}

constexpr uint32_t HALO_ALPHA = 0xC0;

uint32_t OutlinePixel(uint32_t p, const uint32_t* near3) {
    const uint32_t rgb = p & 0x00FFFFFFu;
    uint32_t a = 0;
    if (rgb != 0) a = 255;
    else if ((near3[0] | near3[1] | near3[2]) != 0) a = HALO_ALPHA;
    return (a << 24) | rgb;
}

// Colored pixels become opaque; black ones next to a color (8 neighbours) become the halo.
// Keying changes only alpha, so the colors of the rows around are still the drawn ones.
void KeyOutlineRect(const Frame& f, const IRect& c) {
    if (c.Empty()) return;
    const int x0 = (std::max)(0, c.left - 1);
    const int x1 = (std::min)(f.width, c.right + 1);
    // The color bits of each column in this row and the rows above and below, with one zero
    // entry padding each end.
    thread_local std::vector<uint32_t> near;
    near.assign(static_cast<size_t>(x1 - x0) + 2, 0);
    uint32_t* n = near.data() + 1; // n[x - x0] is column x
    for (int y = c.top; y < c.bottom; ++y) {
        uint32_t* row = f.Row(y);
        const uint32_t* up = y > 0 ? f.Row(y - 1) : row;
        const uint32_t* down = y + 1 < f.height ? f.Row(y + 1) : row;
        int x = x0;
#if DS_HAVE_SSE2
        const __m128i rgbMask = _mm_set1_epi32(0x00FFFFFF);
        for (; x + 4 <= x1; x += 4) {
            const __m128i v = _mm_or_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(row + x)),
                _mm_or_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(up + x)),
                             _mm_loadu_si128(reinterpret_cast<const __m128i*>(down + x))));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(n + (x - x0)), _mm_and_si128(v, rgbMask));
        }
#endif
        for (; x < x1; ++x) n[x - x0] = (row[x] | up[x] | down[x]) & 0x00FFFFFFu;

        x = c.left;
#if DS_HAVE_SSE2
        const __m128i zero = _mm_setzero_si128();
        for (; x + 4 <= c.right; x += 4) {
            // Transparent pixels with nothing around them key to themselves.
            const __m128i px = _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + x));
            const uint32_t* nx = n + (x - x0);
            const __m128i around = _mm_or_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(nx - 1)),
                                                _mm_loadu_si128(reinterpret_cast<const __m128i*>(nx + 1)));
            if (_mm_movemask_epi8(_mm_cmpeq_epi32(_mm_or_si128(px, around), zero)) == 0xFFFF) continue;
            for (int k = 0; k < 4; ++k) row[x + k] = OutlinePixel(row[x + k], nx + k - 1);
        }
#endif
        for (; x < c.right; ++x) row[x] = OutlinePixel(row[x], n + (x - x0) - 1);
    }
}

} // namespace

void KeyOutBlack(const Frame& f, const IRect& r, OverlayKey key) {
    const IRect c = IntersectRects(r, f.Bounds());
    if (key == OverlayKey::Solid) KeyRect<OverlayKey::Solid>(f, c);
    else if (key == OverlayKey::Outline) KeyOutlineRect(f, c);
    else KeyRect<OverlayKey::Glow>(f, c);
}

// Adds `box` to the disjoint set, absorbing every rectangle it overlaps.
void OverlayDamage::Merge(IRect box) {
    for (size_t i = 0; i < rects.size();) {
        if (IntersectRects(rects[i], box).Empty()) {
            ++i;
            continue;
        }
        box = UnionRects(box, rects[i]);
        rects[i] = rects.back();
        rects.pop_back();
        i = 0;
    }
    rects.push_back(box);
}

void OverlayDamage::Begin(const Frame& f, ScreenData& data) {
    const bool full = data.fullRedraw || !started;
    started = true;
    rects.clear();
    if (full) {
        rects.push_back(f.Bounds());
    } else {
        for (const std::vector<IRect>* list : { &previous, &current }) {
            for (const IRect& box : *list) {
                const IRect clipped = IntersectRects(box, f.Bounds());
                if (!clipped.Empty()) Merge(clipped);
            }
        }
        data.MarkClean();
        for (const IRect& r : rects) data.MarkDirty(r);
    }
    for (const IRect& r : rects) ClearFrame(f, r);
    previous.swap(current);
    current.clear();
}
