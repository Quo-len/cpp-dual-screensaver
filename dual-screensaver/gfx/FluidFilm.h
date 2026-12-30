#pragma once
#include "FluidLight.h"
#include "FluidSolver.h"
#include "Frame.h"
#include <cstdint>
#include <vector>

namespace fluid {

constexpr float WET_FROM = 0.035f; // less fluid than this is not drawn
constexpr float WET_TO = 0.32f;

// The surface `part` of the way from a to b.
inline FluidSurface Between(const FluidSurface& a, const FluidSurface& b, float part) {
#if DS_HAVE_SSE2
    FluidSurface out;
    const __m128 from = _mm_loadu_ps(&a.x);
    _mm_storeu_ps(&out.x, _mm_add_ps(from, _mm_mul_ps(_mm_sub_ps(_mm_loadu_ps(&b.x), from), _mm_set1_ps(part))));
    return out;
#else
    return { a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part, a.mass + (b.mass - a.mass) * part };
#endif
}

inline FluidSurface Minus(const FluidSurface& a, const FluidSurface& b) {
#if DS_HAVE_SSE2
    FluidSurface out;
    _mm_storeu_ps(&out.x, _mm_sub_ps(_mm_loadu_ps(&a.x), _mm_loadu_ps(&b.x)));
    return out;
#else
    return { a.x - b.x, a.y - b.y, a.mass - b.mass };
#endif
}

// Some columns side by side.
struct Extent {
    int from = 0;
    int to = 0;
};
using Extents = std::vector<Extent>; // from left to right, with gaps between them

// The mean of two rows of pixels, each channel rounded up.
void MeanRow(uint32_t* out, const uint32_t* a, const uint32_t* b, int count);
// Writes `count` pixels at twice the width, with means in between. Reads one more pixel.
void Widen(uint32_t* out, const uint32_t* px, int count);

// The smooth part of the picture: the surface of a fluid under a FluidLight. It is drawn from top
// to bottom, some rows at a time, and only where there is fluid.
class FluidFilm {
public:
    // For a picture of this size and a surface of columns * rows cells.
    void Resize(int width, int height, int columns, int rows);
    // The next frame does not have to clear what the last one drew.
    void Forget();

    // Starts a frame at the top of the picture. The surface has to stay as it is until its end.
    void Start(const FluidSurface* surface, const FluidLight& light, float opacity);
    // Draws the next rows, at least up to `end`, into `out`, which begins with row `top` of the
    // picture. Returns up to where it came, which can be MOST_AHEAD further.
    int Draw(const Frame& out, int top, int end);
    static constexpr int MOST_AHEAD = 1;

    // The columns of row `y` where this frame or the last one can have drawn the film or grains.
    const Extents& Changed(int y) const { return changed[RowAt(y).row]; }
    // Calls visit(extent) for the columns of row `y` that Draw() writes. These also hold the
    // neighbors of what changed in this row and the one above.
    template <typename Visit>
    void EachWritten(int y, Visit visit) const {
        const int row = RowAt(y).row;
        if (y > 0 && RowAt(y - 1).row != row) {
            for (const Extent& e : changed[row - 1]) visit(Extent{ e.from, e.to < width ? e.to + 1 : width });
        }
        for (const Extent& e : changed[row]) visit(Extent{ e.from, e.to < width ? e.to + 1 : width });
    }
    // How far the grains can reach out of the film, in pixels.
    static constexpr int GRAIN_REACH = 5;

private:
    // A row of the film at full width, transparent outside of `wet`.
    struct FilmRow {
        std::vector<uint32_t> px;
        Extents wet;
    };
    // The cells above a row of the picture, and how far below them it is.
    struct Place {
        int row;
        float part;
    };

    Place RowAt(int y) const;
    void FindCells();
    void Shade(FilmRow& out, int y);
    void ShadeSpan(int from, int to);

    int width = 0;
    int height = 0;
    int columns = 1;
    int rows = 1;
    const FluidSurface* surface = nullptr;
    const FluidLight* light = nullptr;
    float opacity = 1.0f;

    // The film is smooth, so it is shaded only at every `grid`th pixel of every `grid`th row and
    // averaged in between: 1 or 2.
    int grid = 1;
    std::vector<int> cellStart; // first shaded column of each cell
    std::vector<int> cellOf;    // cell of each shaded column, and how far into it
    std::vector<float> partOf;
    // By row of cells: the wet ones with a dry one on both sides, the same for this row and the
    // next one, and the columns of the picture that are drawn between those two.
    std::vector<Extents> wetCells;
    std::vector<Extents> filmCells;
    std::vector<Extents> drawn;
    std::vector<Extents> changed;

    std::vector<FluidSurface> line;
    std::vector<uint32_t> shaded;
    int nextRow = 0;
    FilmRow above; // the shaded rows around the one being drawn
    FilmRow below;
};

} // namespace fluid
