#pragma once
#include "Frame.h"
#include "PixelCanvas.h"
#include "ScreenData.h"
#include "TileDamage.h"
#include <algorithm>
#include <cstddef>
#include <vector>

// Lets a text grid redraw only the cells that changed, pixel for pixel like a full redraw.
// Register the saver with skipsClear so the host keeps the frame between calls.
class CellDamage {
public:
    // Where the cells are in the frame, and how far a cell may draw outside of itself.
    struct Layout {
        int x = 0, y = 0;
        int cellW = 1, cellH = 1;
        int cols = 0, rows = 0;
        int reachX = 0, reachY = 0;
        bool operator==(const Layout&) const = default;
    };

    // Compares `cells` with those of the last call and redraws the places where they differ, or the
    // whole frame when it does not hold the last call's cells. Each place is filled with the color
    // `background`, then drawCell(canvas, x, y, cell) is called for all cells that reach into it, row
    // by row; (x, y) is the cell's origin on the canvas, which ends at the borders of the place.
    template <typename Cell, typename DrawCell>
    void Draw(const Frame& f, ScreenData& data, const Layout& newLayout, const std::vector<Cell>& cells,
              std::vector<Cell>& last, uint32_t background, DrawCell&& drawCell) {
        places.clear();
        if (data.fullRedraw || newLayout != layout || last.size() != cells.size()) {
            layout = newLayout;
            places.push_back(f.Bounds());
        } else {
            FindChanges(f, cells, last);
            damage.Begin(f);
            for (const IRect& r : places) damage.Add(r);
            damage.Report(data);
        }
        last = cells;

        for (const IRect& r : places) {
            PixelCanvas canvas;
            canvas.Begin(f, r.left, r.top, r.right - r.left, r.bottom - r.top);
            canvas.Clear(background);
            const int col0 = (std::max)(0, FloorDiv(r.left - layout.reachX - layout.x, layout.cellW));
            const int row0 = (std::max)(0, FloorDiv(r.top - layout.reachY - layout.y, layout.cellH));
            const int col1 = (std::min)(layout.cols, FloorDiv(r.right - 1 + layout.reachX - layout.x, layout.cellW) + 1);
            const int row1 = (std::min)(layout.rows, FloorDiv(r.bottom - 1 + layout.reachY - layout.y, layout.cellH) + 1);
            for (int row = row0; row < row1; ++row) {
                const Cell* line = cells.data() + static_cast<size_t>(row) * layout.cols;
                const int y = layout.y + row * layout.cellH - r.top;
                for (int col = col0; col < col1; ++col) {
                    drawCell(canvas, layout.x + col * layout.cellW - r.left, y, line[col]);
                }
            }
        }
    }

private:
    static int FloorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

    template <typename Cell>
    void FindChanges(const Frame& f, const std::vector<Cell>& cells, const std::vector<Cell>& last) {
        constexpr int MAX_GAP = 4; // changed cells this close together are redrawn as one place
        for (int row = 0; row < layout.rows; ++row) {
            const size_t start = static_cast<size_t>(row) * layout.cols;
            int from = -1, to = -1;
            for (int col = 0; col < layout.cols; ++col) {
                if (cells[start + col] == last[start + col]) continue;
                if (from >= 0 && col - to > MAX_GAP) {
                    Add(f, from, to, row);
                    from = -1;
                }
                if (from < 0) from = col;
                to = col + 1;
            }
            if (from >= 0) Add(f, from, to, row);
        }
    }

    void Add(const Frame& f, int col0, int col1, int row) {
        const IRect r = { layout.x + col0 * layout.cellW - layout.reachX, layout.y + row * layout.cellH - layout.reachY,
                          layout.x + col1 * layout.cellW + layout.reachX, layout.y + (row + 1) * layout.cellH + layout.reachY };
        const IRect clipped = IntersectRects(r, f.Bounds());
        if (!clipped.Empty()) places.push_back(clipped);
    }

    Layout layout;
    std::vector<IRect> places;
    TileDamage damage;
};
