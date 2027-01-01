#pragma once
#include "FluidLight.h"
#include "FluidMarks.h"
#include "FluidSolver.h"
#include "Frame.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fluid {

// Draws the texture of a fluid: every grain of a FluidSolver as some marks in its light.
class GrainPainter {
public:
    GrainPainter();

    // Starts a frame for a picture of this size, which is drawn in strips from top to bottom.
    void Start(const FluidSolver& solver, const FluidLight& light, int width, int height);
    // Draws the grains in a strip, with a share of `cover` and with `opacity`. `out` begins with
    // row `top` of the picture.
    void Draw(const Frame& out, int top, int strip, float cover, float opacity);
    static constexpr int STRIPS = 16;

private:
    static constexpr int MOST_SPLIT = 3;
    static constexpr int MOST_PARTS = 12; // MOST_SPLIT * MOST_SPLIT, in fours

    // Each strip has this many columns, by which its grains are sorted too.
    static constexpr int COLUMNS = 64;

    struct Grain : FluidGrain {
        uint32_t id;
    };
    struct Turn {
        float x, y;
    };
    // What makes the parts of the grains different. A grain takes the ones from FirstPart() on,
    // and there are enough that nobody sees them come again with later grains.
    static constexpr size_t SHADES = 1024;
    static size_t FirstPart(uint32_t grain) { return grain * 13 % SHADES; }
    template <int Split>
    void AddGrain(const Frame& out, int top, const Grain& g, float cover, uint32_t dim);

    std::array<Turn, 256> turns; // direction in which the parts of a grain lie
    std::array<float, SHADES + MOST_PARTS> sizes;    // added to the strength of the light
    std::array<uint8_t, SHADES + MOST_PARTS> glints; // how much of a part glints, of 256
    MarkPainter painter;

    const FluidSolver* solver = nullptr;
    const FluidLight* light = nullptr;
    int width = 0;
    int height = 0;
    float scaleX = 1.0f; // from the solver's world to the picture
    float scaleY = 1.0f;
    int split = 1; // large screens split each grain, so that they do not get coarse
    std::array<float, MOST_PARTS> placeX = {};
    std::array<float, MOST_PARTS> placeY = {};
    // Sorted by strip and column: what a grain needs is still in the processor's cache then
    // from the ones before it.
    std::vector<Grain> grains;
    std::vector<uint16_t> tileOf;
    std::array<uint32_t, STRIPS * COLUMNS + 1> tileStart = {};
    // One list for each kind of mark and part of the grains. The marks in one hardly ever touch
    // the one before, and it is slow to blend pixels that were written just now.
    static constexpr int LISTS = MarkPainter::KINDS * MOST_SPLIT * MOST_SPLIT;
    std::array<std::vector<SmallMark>, LISTS> lists;
    std::array<size_t, LISTS> listed = {};
    std::vector<Mark> large;
};

} // namespace fluid
