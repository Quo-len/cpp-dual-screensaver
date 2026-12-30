#pragma once
#include "Lanes.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

struct FluidPoint {
    float x = 0.0f;
    float y = 0.0f;
};

// The points of a fluid in order of the grid cells they are in, row by row. The cells are as
// wide as a point reaches, so everything near a point is in three short stretches of that order.
class FluidGrid {
public:
    // For up to `most` points (less than 65536) from 0 to width and height.
    void Resize(float width, float height, float reach, int most) {
        inverse = 1.0f / reach;
        columns = 3 + static_cast<int>(width * inverse);
        const int rows = 3 + static_cast<int>(height * inverse);
        start.assign(static_cast<size_t>(columns) * rows + 1, 0);
        cellOf.assign(static_cast<size_t>(most), 0);
        cells.assign(static_cast<size_t>(most), 0);
        order.assign(static_cast<size_t>(most), 0);
        x.assign(static_cast<size_t>(most) + Lanes::COUNT, 0.0f);
        y = x;
    }

    // `place(i)` is the FluidPoint i, from 0 to count - 1.
    template <typename Place>
    void Sort(int count, Place place) {
        std::fill(start.begin(), start.end(), uint16_t{ 0 });
        for (int i = 0; i < count; ++i) {
            const FluidPoint p = place(i);
            cellOf[i] = static_cast<uint32_t>((static_cast<int>(p.y * inverse) + 1) * columns + static_cast<int>(p.x * inverse) + 1);
            ++start[cellOf[i]];
        }
        uint16_t end = 0;
        for (uint16_t& s : start) s = end = static_cast<uint16_t>(end + s);
        for (int i = count - 1; i >= 0; --i) {
            const FluidPoint p = place(i);
            const size_t n = --start[cellOf[i]];
            x[n] = p.x;
            y[n] = p.y;
            cells[n] = cellOf[i];
            order[n] = static_cast<uint32_t>(i);
        }
    }

    // The nth point in order: which one it is, and where.
    uint32_t At(int n) const { return order[n]; }
    const float* X() const { return x.data(); }
    const float* Y() const { return y.data(); }

    // Calls visit(j, real) for everything near the nth point and itself, some at once: the
    // points in order from j on, where `real` is 1. Where it is 0 there is another or none.
    template <typename Visit>
    void EachNear(int n, Visit visit) const {
        for (size_t row = cells[n] - columns - 1; row <= cells[n] + columns; row += columns) {
            const int to = start[row + 3];
            for (int j = start[row]; j < to; j += Lanes::COUNT) visit(j, Lanes::Ones(to - j));
        }
    }

private:
    float inverse = 1.0f;
    int columns = 0;
    std::vector<uint16_t> start; // of each cell in the order
    std::vector<uint32_t> cellOf; // by point
    std::vector<uint32_t> cells;  // by place in the order, like the ones below
    std::vector<uint32_t> order;
    std::vector<float> x, y;
};
