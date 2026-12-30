#include "FluidMarks.h"
#include "FluidLight.h"
#include "Simd.h"
#include <algorithm>
#include <cmath>

namespace fluid {

namespace {

// Draws marks. Across the square, from its middle, a pixel (dx, dy) away is at
// (ax, ay) = (dx, dy) - stretch * (dx, dy).
class MarkBrush {
public:
    explicit MarkBrush(const Mark& mark)
        : m(mark), reach(0.5f * mark.side + 0.5f), most(Least(1.0f, mark.side)), cover(mark.cover * 256.0f)
#if DS_HAVE_SSE2
        , reach4(_mm_set1_ps(reach)), most4(_mm_set1_ps(most)), cover4(_mm_set1_ps(cover))
        , stepsX(_mm_mul_ps(_mm_setr_ps(0.0f, 1.0f, 2.0f, 3.0f), _mm_set1_ps(1.0f - mark.stretchX)))
        , stepsY(_mm_mul_ps(_mm_setr_ps(0.0f, 1.0f, 2.0f, 3.0f), _mm_set1_ps(-mark.stretchY)))
        , inkLow(_mm_and_si128(_mm_set1_epi32(static_cast<int>(mark.ink)), _mm_set1_epi32(0x00FF00FF)))
        , inkHigh(_mm_srli_epi16(_mm_set1_epi32(static_cast<int>(mark.ink)), 8))
#endif
    {
    }

    void Draw(const Frame& frame) const {
        // The bounding box of the stretched square, but never more than a little over its side.
        const float box = 0.75f * m.side + 1.0f;
        const float grown = reach / (1.0f - m.stretchX * m.stretchX - m.stretchY * m.stretchY);
        const float halfX = Least(box, grown * (1.0f + m.stretchX + std::fabs(m.stretchY)));
        const float halfY = Least(box, grown * (1.0f - m.stretchX + std::fabs(m.stretchY)));
        const int left = (std::max)(static_cast<int>(m.x - halfX + 0.5f), 0);
        const int right = (std::min)(static_cast<int>(m.x + halfX + 0.5f), frame.width);
        const int top = (std::max)(static_cast<int>(m.y - halfY + 0.5f), 0);
        const int bottom = (std::min)(static_cast<int>(m.y + halfY + 0.5f), frame.height);
#if DS_HAVE_SSE2
        // Most marks fit 4x4 pixels. Always drawing all of those saves the unpredictable loops.
        if (right - left <= 4 && bottom - top <= 4 && left + 4 <= frame.width && top + 4 <= frame.height) {
            for (int k = 0; k < 4; ++k) Four(frame.Row(top + k), left, top + k);
            return;
        }
#endif
        for (int y = top; y < bottom; ++y) {
            uint32_t* row = frame.Row(y);
            int x = left;
#if DS_HAVE_SSE2
            for (; x < right && x + 4 <= frame.width; x += 4) Four(row, x, y);
#endif
            for (; x < right; ++x) One(row, x, y);
        }
    }

private:
    float AcrossX(float dx, float dy) const { return dx - m.stretchX * dx - m.stretchY * dy; }
    float AcrossY(float dx, float dy) const { return dy + m.stretchX * dy - m.stretchY * dx; }

    void One(uint32_t* row, int x, int y) const {
        const float dx = static_cast<float>(x) + 0.5f - m.x;
        const float dy = static_cast<float>(y) + 0.5f - m.y;
        const float partX = (std::min)(reach - std::fabs(AcrossX(dx, dy)), most);
        const float partY = (std::min)(reach - std::fabs(AcrossY(dx, dy)), most);
        if (partX <= 0.0f || partY <= 0.0f) return;
        row[x] = MixPixel(row[x], m.ink, static_cast<uint32_t>(partX * partY * cover));
    }

#if DS_HAVE_SSE2
    // One() for the pixels x to x + 3.
    void Four(uint32_t* row, int x, int y) const {
        const float dx = static_cast<float>(x) + 0.5f - m.x;
        const float dy = static_cast<float>(y) + 0.5f - m.y;
        auto part = [&](float start, __m128 steps) {
            const __m128 noSign = _mm_castsi128_ps(_mm_set1_epi32(0x7FFFFFFF));
            const __m128 off = _mm_and_ps(_mm_add_ps(_mm_set1_ps(start), steps), noSign);
            return _mm_max_ps(_mm_min_ps(_mm_sub_ps(reach4, off), most4), _mm_setzero_ps());
        };
        const __m128i parts = _mm_cvttps_epi32(
            _mm_mul_ps(_mm_mul_ps(part(AcrossX(dx, dy), stepsX), part(AcrossY(dx, dy), stepsY)), cover4));
        const __m128i weight = _mm_or_si128(parts, _mm_slli_epi32(parts, 16));
        const __m128i rest = _mm_sub_epi16(_mm_set1_epi16(256), weight);
        const __m128i low = _mm_set1_epi32(0x00FF00FF);
        __m128i* p = reinterpret_cast<__m128i*>(row + x);
        const __m128i dst = _mm_loadu_si128(p);
        const __m128i rb = _mm_add_epi16(_mm_mullo_epi16(_mm_and_si128(dst, low), rest), _mm_mullo_epi16(inkLow, weight));
        const __m128i ag = _mm_add_epi16(_mm_mullo_epi16(_mm_srli_epi16(dst, 8), rest), _mm_mullo_epi16(inkHigh, weight));
        _mm_storeu_si128(p, _mm_or_si128(_mm_srli_epi16(rb, 8), _mm_andnot_si128(low, ag)));
    }
#endif

    const Mark& m;
    float reach;
    float most;
    float cover;
#if DS_HAVE_SSE2
    __m128 reach4, most4, cover4, stepsX, stepsY;
    __m128i inkLow, inkHigh;
#endif
};

} // namespace

MarkPainter::MarkPainter() {
    // How much of the kth pixel a side covers whose middle is `middle` STEPS from the first one.
    auto across = [](int side, float middle, int k) {
        const float width = static_cast<float>(side) / STEPS;
        const float off = std::fabs(static_cast<float>(k) + 0.5f - middle / STEPS);
        return Least(Most(0.5f * width + 0.5f - off, 0.0f), Least(1.0f, width));
    };
    for (int stamp = 0; stamp < SIDES * STEPS * STEPS; ++stamp) {
        const int side = stamp / (STEPS * STEPS);
        int toTop[Lanes::COUNT];
        ToTop(KindOf(side)).Store(toTop);
        const float x = static_cast<float>(TO_LEFT + stamp % STEPS) + 0.5f;
        const float y = static_cast<float>(toTop[0] + stamp / STEPS % STEPS) + 0.5f;
        for (int k = 0; k < 16; ++k) stamps[stamp][k] = static_cast<uint8_t>(Byte(across(side, x, k % 4) * across(side, y, k / 4)));
    }
}

void MarkPainter::Draw(const Frame& frame, const Mark& m) const { MarkBrush(m).Draw(frame); }

void MarkPainter::Draw(const Frame& frame, int kind, const SmallMark* marks, size_t count) const {
    if (kind == 0) DrawRows<2>(frame, marks, count);
    else if (kind == 1) DrawRows<3>(frame, marks, count);
    else DrawRows<4>(frame, marks, count);
}

template <int ROWS>
void MarkPainter::DrawRows(const Frame& frame, const SmallMark* marks, size_t count) const {
    const SmallMark* end = marks + count;
#if DS_HAVE_SSE2
    const __m128i zero = _mm_setzero_si128();
    const __m128i low = _mm_set1_epi32(0x00FF00FF);
    for (const SmallMark* m = marks; m < end; ++m) {
        const __m128i ink = _mm_set1_epi32(m->ink);
        const __m128i inkLow = _mm_and_si128(ink, low);
        const __m128i inkHigh = _mm_srli_epi16(ink, 8);
        const __m128i stamp = _mm_loadu_si128(reinterpret_cast<const __m128i*>(stamps[m->stamp]));
        const __m128i cover = _mm_set1_epi16(static_cast<short>(m->cover));
        const __m128i upper = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(stamp, zero), cover), 8);
        [[maybe_unused]] const __m128i lower = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(stamp, zero), cover), 8);
        uint32_t* px = frame.px + m->at;
        auto row = [&](uint32_t* out, __m128i weight) {
            __m128i* p = reinterpret_cast<__m128i*>(out);
            const __m128i dst = _mm_loadu_si128(p);
            // 256 * dst + (ink - dst) * weight. The product can overflow, but the sum fits again.
            const __m128i rb = _mm_add_epi16(_mm_slli_epi16(dst, 8), _mm_mullo_epi16(_mm_sub_epi16(inkLow, _mm_and_si128(dst, low)), weight));
            const __m128i ag = _mm_add_epi16(_mm_andnot_si128(low, dst), _mm_mullo_epi16(_mm_sub_epi16(inkHigh, _mm_srli_epi16(dst, 8)), weight));
            _mm_storeu_si128(p, _mm_or_si128(_mm_srli_epi16(rb, 8), _mm_andnot_si128(low, ag)));
        };
        row(px, _mm_unpacklo_epi16(upper, upper));
        row(px + frame.stride, _mm_unpackhi_epi16(upper, upper));
        if constexpr (ROWS > 2) row(px + 2 * static_cast<size_t>(frame.stride), _mm_unpacklo_epi16(lower, lower));
        if constexpr (ROWS > 3) row(px + 3 * static_cast<size_t>(frame.stride), _mm_unpackhi_epi16(lower, lower));
    }
#else
    for (const SmallMark* m = marks; m < end; ++m) {
        for (int k = 0; k < 4 * ROWS; ++k) {
            uint32_t& px = frame.px[m->at + static_cast<size_t>(k / 4) * frame.stride + k % 4];
            px = MixPixel(px, static_cast<uint32_t>(m->ink), static_cast<uint32_t>(stamps[m->stamp][k] * m->cover) >> 8);
        }
    }
#endif
}

} // namespace fluid
