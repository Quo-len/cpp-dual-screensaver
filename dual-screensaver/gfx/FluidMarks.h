#pragma once
#include "Frame.h"
#include "Lanes.h"
#include <cstddef>
#include <cstdint>

// Draws the grains of a fluid (utils/FluidSolver.h): thousands of squares of a few pixels.
namespace fluid {

// A square of the color `ink`, stretched along the current, with soft edges.
struct Mark {
    float x, y, side;
    float stretchX, stretchY;
    float cover; // 0 to 1
    uint32_t ink;
};

// Blends `part` of 256 of src over dst.
inline uint32_t MixPixel(uint32_t dst, uint32_t src, uint32_t part) {
    const uint32_t rest = 256 - part;
    const uint32_t rb = (((dst & 0x00FF00FFu) * rest + (src & 0x00FF00FFu) * part) >> 8) & 0x00FF00FFu;
    const uint32_t ag = (((dst >> 8) & 0x00FF00FFu) * rest + ((src >> 8) & 0x00FF00FFu) * part) & 0xFF00FF00u;
    return rb | ag;
}

// A mark that fits 4x4 pixels and is not stretched, ready to be drawn.
struct SmallMark {
    int at;    // the pixel of the frame where its pixels begin
    int ink;
    int stamp; // see MarkPainter::Stamp
    int cover; // 0 to 257
};

class MarkPainter {
public:
    static constexpr int STEP_BITS = 3;
    static constexpr int STEPS = 1 << STEP_BITS; // places in a pixel, and sizes in a pixel of the side
    static constexpr float MOST_SIDE = 3.0f; // of small marks
    static constexpr float LEAST_STRETCH = 0.08f; // less than this cannot be seen on small marks
    // Small marks take four columns, and two rows of pixels for the first kind, one more for
    // each next one. They begin this many STEPS left of and above the middle.
    static constexpr int KINDS = 3;
    static constexpr int TO_LEFT = 3 * STEPS / 2;
    static IntLanes ToTop(IntLanes kind) { return (kind + 1) * (STEPS / 2); }
    // The kind of a mark with this side in STEPS.
    static IntLanes KindOf(IntLanes side) { return (side > STEPS) + (side > 2 * STEPS); }

    MarkPainter();
    void Draw(const Frame& frame, const Mark& m) const;
    // Draws small marks of one kind.
    void Draw(const Frame& frame, int kind, const SmallMark* marks, size_t count) const;

    // The stamp for a side and a place inside of the first pixel, all in STEPS of a pixel.
    static IntLanes Stamp(IntLanes side, IntLanes x, IntLanes y) { return (((side << STEP_BITS) + y) << STEP_BITS) + x; }

private:
    template <int ROWS>
    void DrawRows(const Frame& frame, const SmallMark* marks, size_t count) const;

    static constexpr int SIDES = static_cast<int>(MOST_SIDE) * STEPS + 1;

    // The soft squares of small marks, drawn once for each size and place.
    uint8_t stamps[SIDES * STEPS * STEPS][16];
};

} // namespace fluid
