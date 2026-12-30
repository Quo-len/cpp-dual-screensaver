#include "FluidFilm.h"
#include "Simd.h"
#include <algorithm>

namespace fluid {

namespace {

constexpr float DEEP_FROM = 0.19f;
constexpr float DEEP_TO = 0.88f;
constexpr float DEEP_LIGHT = 0.012f; // share of the light that deep fluid shows between the grains

// Adds `e` to extents that all start before it does.
void Append(Extents& all, const Extent& e) {
    if (all.empty() || all.back().to < e.from) all.push_back(e);
    else all.back().to = (std::max)(all.back().to, e.to);
}

// Puts everything a or b covers into `out`.
void Join(const Extents& a, const Extents& b, Extents& out) {
    out.clear();
    for (size_t i = 0, j = 0; i < a.size() || j < b.size();) {
        const bool takeA = j == b.size() || (i < a.size() && a[i].from <= b[j].from);
        Append(out, takeA ? a[i++] : b[j++]);
    }
}

uint32_t Mean(uint32_t a, uint32_t b) { return (a | b) - (((a ^ b) >> 1) & 0x7F7F7F7Fu); }

Lanes Smooth(float from, float to, Lanes v) {
    const Lanes t = Min(Max((v - from) * (1.0f / (to - from)), 0.0f), 1.0f);
    return t * t * (Lanes(3.0f) - t - t);
}

// Writes some pixels of the colors of `lights` over `dark`, where `color` and `all` (0 to 256) are
// the shares of the color and of both. Their alpha is `all`.
void MixDark(uint32_t* out, const Lights& lights, uint32_t dark, Lanes color, Lanes all) {
#if DS_HAVE_SSE2
    const __m128i low = _mm_set1_epi32(0x00FF00FF);
    const __m128i c = lights.Opaque().v;
    const __m128i d = _mm_set1_epi32(static_cast<int>(dark));
    const __m128i ofC = _mm_cvttps_epi32(color.v);
    const __m128i ofD = _mm_sub_epi32(_mm_cvttps_epi32(all.v), ofC);
    const __m128i c2 = _mm_or_si128(ofC, _mm_slli_epi32(ofC, 16));
    const __m128i d2 = _mm_or_si128(ofD, _mm_slli_epi32(ofD, 16));
    const __m128i rb = _mm_add_epi16(_mm_mullo_epi16(_mm_and_si128(c, low), c2), _mm_mullo_epi16(_mm_and_si128(d, low), d2));
    const __m128i ag = _mm_add_epi16(_mm_mullo_epi16(_mm_srli_epi16(c, 8), c2), _mm_mullo_epi16(_mm_srli_epi16(d, 8), d2));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out), _mm_or_si128(_mm_srli_epi16(rb, 8), _mm_andnot_si128(low, ag)));
#else
    const uint32_t ofC = static_cast<uint32_t>(color.v);
    const uint32_t ofD = static_cast<uint32_t>(all.v) - ofC;
    const uint32_t c = static_cast<uint32_t>(lights.Opaque().v);
    const uint32_t rb = (c & 0x00FF00FFu) * ofC + (dark & 0x00FF00FFu) * ofD;
    const uint32_t ag = (c >> 8 & 0x00FF00FFu) * ofC + (dark >> 8 & 0x00FF00FFu) * ofD;
    *out = (rb >> 8 & 0x00FF00FFu) | (ag & 0xFF00FF00u);
#endif
}

} // namespace

void MeanRow(uint32_t* out, const uint32_t* a, const uint32_t* b, int count) {
    int x = 0;
#if DS_HAVE_SSE2
    for (; x + 4 <= count; x += 4) {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out + x),
            _mm_avg_epu8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a + x)), _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + x))));
    }
#endif
    for (; x < count; ++x) out[x] = Mean(a[x], b[x]);
}

void Widen(uint32_t* out, const uint32_t* px, int count) {
    int x = 0;
#if DS_HAVE_SSE2
    for (; x + 4 <= count; x += 4) {
        const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(px + x));
        const __m128i mean = _mm_avg_epu8(a, _mm_loadu_si128(reinterpret_cast<const __m128i*>(px + x + 1)));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 2 * x), _mm_unpacklo_epi32(a, mean));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 2 * x + 4), _mm_unpackhi_epi32(a, mean));
    }
#endif
    for (; x < count; ++x) {
        out[2 * x] = px[x];
        out[2 * x + 1] = Mean(px[x], px[x + 1]);
    }
}

void FluidFilm::Resize(int newWidth, int newHeight, int newColumns, int newRows) {
    width = newWidth;
    height = newHeight;
    columns = newColumns;
    rows = newRows;
    grid = width / columns >= 8 ? 2 : 1;
    const int samples = width / grid + 2; // up to and past the right edge
    cellStart.assign(static_cast<size_t>(columns), samples);
    // ShadeSpan() can go on over the end.
    const size_t padded = static_cast<size_t>(samples) + Lanes::COUNT;
    cellOf.assign(padded, 0);
    partOf.assign(padded, 0.0f);
    for (int i = samples - 1; i >= 0; --i) {
        const float at = (static_cast<float>(i * grid) + 0.5f) * static_cast<float>(columns) / static_cast<float>(width);
        const int cell = (std::min)(static_cast<int>(at), columns - 2);
        cellOf[i] = cell;
        partOf[i] = (std::min)(at - static_cast<float>(cell), 1.0f);
        cellStart[cell] = i;
    }
    // On screens narrower than the grid some cells have no pixels.
    for (int cell = columns - 2; cell >= 0; --cell) cellStart[cell] = (std::min)(cellStart[cell], cellStart[cell + 1]);
    line.assign(static_cast<size_t>(columns), {});
    shaded.assign(padded, 0);
    above = { std::vector<uint32_t>(static_cast<size_t>(samples) * grid, 0), {} };
    below = above;
    for (auto* byRow : { &wetCells, &filmCells, &drawn, &changed }) byRow->assign(static_cast<size_t>(rows), {});
}

void FluidFilm::Forget() {
    for (Extents& e : drawn) e.clear();
}

void FluidFilm::Start(const FluidSurface* newSurface, const FluidLight& newLight, float newOpacity) {
    surface = newSurface;
    light = &newLight;
    opacity = newOpacity;
    FindCells();
    nextRow = 0;
    Shade(above, 0);
}

FluidFilm::Place FluidFilm::RowAt(int y) const {
    const float at = (static_cast<float>(y) + 0.5f) * static_cast<float>(rows) / static_cast<float>(height);
    const int row = (std::min)(static_cast<int>(at), rows - 2);
    return { row, (std::min)(at - static_cast<float>(row), 1.0f) };
}

void FluidFilm::FindCells() {
    const FluidSurface* cell = surface;
    for (Extents& wet : wetCells) {
        wet.clear();
        for (int i = 0; i < columns; ++i, ++cell) {
            if (cell->mass > WET_FROM) Append(wet, { (std::max)(i - 1, 0), (std::min)(i + 2, columns) });
        }
    }
    for (int row = 0; row + 1 < rows; ++row) Join(wetCells[row], wetCells[row + 1], filmCells[row]);

    // The film and its grains reach this many rows of cells further than the wet ones.
    const int reach = 1 + GRAIN_REACH * rows / height;
    Extents near;
    Extents joined;
    for (int row = 0; row < rows; ++row) {
        near.clear();
        for (int k = (std::max)(row - reach, 0); k <= (std::min)(row + reach, rows - 1); ++k) {
            Join(near, filmCells[k], joined);
            near.swap(joined);
        }
        for (Extent& e : near) {
            e = { (std::max)(cellStart[e.from] * grid - GRAIN_REACH, 0), (std::min)(cellStart[e.to - 1] * grid + GRAIN_REACH, width) };
        }
        joined.clear();
        for (const Extent& e : near) Append(joined, e);
        Join(joined, drawn[row], changed[row]);
        drawn[row].swap(joined);
    }
}

// Shades the columns from `from` to `to`, and up to Lanes::COUNT - 1 more.
void FluidFilm::ShadeSpan(int from, int to) {
    const float grain = light->Grain();
    for (int x = from; x < to; x += Lanes::COUNT) {
        FluidSurface at[Lanes::COUNT];
        for (int k = 0; k < Lanes::COUNT; ++k) {
            const FluidSurface* cell = line.data() + cellOf[x + k];
            at[k] = Between(cell[0], cell[1], partOf[x + k]);
        }
        Lanes nx = 0.0f, ny = 0.0f, mass = 0.0f, unused = 0.0f;
        Lanes::LoadColumns(&at[0].x, nx, ny, mass, unused);
        const Lights lights(*light, nx, ny);
        const Lanes strength = lights.Strength();
        const Lanes thin = Min(strength * strength, 1.0f);
        const Lanes shine = Smooth(SHINE_FROM, SHINE_TO, strength);
        // Between the grains deep fluid is dark, except in reflections; without grains it is filled.
        const Lanes deepLight = Lanes(DEEP_LIGHT) + shine * shine * (1.0f - DEEP_LIGHT);
        const Lanes wet = Smooth(WET_FROM, WET_TO, mass) * (256.0f * opacity);
        const Lanes color = wet * (thin + (deepLight - thin) * Smooth(DEEP_FROM, DEEP_TO, mass) * grain);
        MixDark(&shaded[x], lights, light->Dark(), color, wet);
    }
}

void FluidFilm::Shade(FilmRow& out, int y) {
    const Place at = RowAt(y);
    const FluidSurface* top = surface + static_cast<size_t>(at.row) * columns;
    for (const Extent& e : out.wet) std::fill(out.px.begin() + e.from, out.px.begin() + e.to, 0u);
    out.wet.clear();

    const int last = width / grid + 1;
    auto isWet = [&](int cell) { return line[cell].mass > WET_FROM || line[cell + 1].mass > WET_FROM; };
    for (const Extent& cells : filmCells[at.row]) {
        for (int i = cells.from; i < cells.to; ++i) line[i] = Between(top[i], top[i + columns], at.part);
        for (int i = cells.from; i + 1 < cells.to; ++i) {
            if (!isWet(i)) continue;
            int end = i + 1;
            while (end + 1 < cells.to && isWet(end)) ++end;
            // With a transparent sample on both sides, to which it fades.
            const Extent wet = { (std::max)(cellStart[i] - 1, 0), (std::min)(cellStart[end], last) };
            shaded[wet.from] = 0;
            ShadeSpan(cellStart[i], cellStart[end]);
            if (wet.to >= cellStart[end]) shaded[wet.to] = 0;
            if (grid == 2) Widen(out.px.data() + 2 * static_cast<size_t>(wet.from), shaded.data() + wet.from, wet.to - wet.from);
            else std::copy(shaded.begin() + wet.from, shaded.begin() + wet.to, out.px.begin() + wet.from);
            Append(out.wet, { wet.from * grid, wet.to * grid });
            i = end;
        }
    }
}

int FluidFilm::Draw(const Frame& out, int top, int end) {
    Extents both;
    for (; nextRow < end; nextRow += grid) {
        Shade(below, nextRow + grid);
        for (int y = nextRow; y < (std::min)(nextRow + grid, height); ++y) {
            uint32_t* row = out.Row(y - top);
            EachWritten(y, [&](const Extent& e) { std::fill(row + e.from, row + e.to, 0u); });
            if (y > nextRow) Join(above.wet, below.wet, both);
            for (const Extent& e : y > nextRow ? both : above.wet) {
                const int count = (std::min)(e.to, width) - e.from;
                if (y > nextRow) MeanRow(row + e.from, above.px.data() + e.from, below.px.data() + e.from, count);
                else std::copy_n(above.px.data() + e.from, count, row + e.from);
            }
        }
        std::swap(above, below);
    }
    return (std::min)(nextRow, height);
}

} // namespace fluid
