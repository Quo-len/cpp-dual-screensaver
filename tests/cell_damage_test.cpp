// Partial redraws: CellDamage must give the same picture as drawing every cell again, and it and
// TileDamage must report every pixel that changed.
#include "CellDamage.h"
#include "DamageCheck.h"
#include "PixelCanvas.h"
#include "Random.h"
#include "ScreenData.h"
#include "TileDamage.h"
#include <cstdio>
#include <vector>

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

struct TestCell {
    int value = 0;
    bool operator==(const TestCell&) const = default;
};

constexpr uint32_t BACKGROUND = 0x102030;

// Cells stick out on all sides, so they cover parts of each other and the order matters.
static void DrawTestCell(PixelCanvas& canvas, int x, int y, const TestCell& cell, const CellDamage::Layout& at) {
    if (cell.value == 0) return;
    canvas.FillRect(x, y, at.cellW, at.cellH, 0x010101u * cell.value);
    canvas.FillRect(x - at.reachX, y - at.reachY, at.cellW, 3, 0x00FF00u + cell.value);
    canvas.FillRect(x + at.reachX, y + at.reachY, at.cellW, at.cellH, 0xFF0000u + cell.value);
}

// Some layouts end before the frame does, others reach over its edges.
static void TestCells(int width, int height, const CellDamage::Layout& layout) {
    std::vector<uint32_t> px(static_cast<size_t>(width) * height, 0xDEADBEEFu);
    std::vector<uint32_t> fullPx = px;
    const Frame frame = { px.data(), width, height, width };
    const Frame full = { fullPx.data(), width, height, width };
    std::vector<TestCell> cells(static_cast<size_t>(layout.cols) * layout.rows), last;
    ScreenData data;
    CellDamage damage;
    DamageCheck check;
    bool same = true, reported = true;
    auto draw = [&](PixelCanvas& canvas, int x, int y, const TestCell& cell) { DrawTestCell(canvas, x, y, cell, layout); };

    for (int step = 0; step < 60; ++step) {
        const int changes = step % 7 == 0 ? 0 : Rand() % 30;
        for (int i = 0; i < changes; ++i) {
            const size_t at = static_cast<size_t>(Rand()) % cells.size();
            cells[at].value = Rand() % 5;
        }
        if (step == 40) {
            // The host lost the frame.
            px.assign(px.size(), 0x12345678u);
            data.fullRedraw = true;
        }
        data.BeginFrameDamage();
        damage.Draw(frame, data, layout, cells, last, BACKGROUND, draw);
        data.fullRedraw = false;
        reported &= check.Present(frame, data, true);

        PixelCanvas canvas;
        canvas.Begin(full, 0, 0, width, height);
        canvas.Clear(BACKGROUND);
        for (int row = 0; row < layout.rows; ++row) {
            for (int col = 0; col < layout.cols; ++col) {
                draw(canvas, layout.x + col * layout.cellW, layout.y + row * layout.cellH, cells[static_cast<size_t>(row) * layout.cols + col]);
            }
        }
        same &= px == fullPx;
    }
    Check(same, "cells: a partial redraw equals a full one");
    Check(reported, "cells: every change is reported");
}

static void TestTiles() {
    constexpr int W = 333, H = 217;
    std::vector<uint32_t> px(static_cast<size_t>(W) * H, 0);
    const Frame frame = { px.data(), W, H, W };
    ScreenData data;
    TileDamage damage;
    DamageCheck check;
    check.Present(frame, data, true);
    bool reported = true;
    for (int step = 0; step < 60; ++step) {
        damage.Begin(frame);
        const int left = Rand() % W, top = Rand() % H;
        const IRect r = { left, top, left + 1 + Rand() % (W - left), top + 1 + Rand() % (H - top) };
        for (int y = r.top; y < r.bottom; ++y) {
            for (int x = r.left; x < r.right; ++x) frame.Row(y)[x] ^= 0x00FFFFFFu;
        }
        damage.Add(r);
        const int x = Rand() % W, y = Rand() % H;
        frame.Row(y)[x] = static_cast<uint32_t>(step);
        damage.Add(x, y);
        data.BeginFrameDamage();
        damage.Report(data);
        reported &= check.Present(frame, data, true);
    }
    Check(reported, "tiles: every change is reported");

    damage.Begin(frame);
    data.BeginFrameDamage();
    damage.Report(data);
    Check(!data.dirtyAll && data.dirtyRects.empty(), "tiles: no change, nothing to copy");
}

int main() {
    SeedRand(1);
    TestCells(200, 120, { 0, 0, 10, 12, 18, 9, 3, 2 });
    TestCells(203, 121, { 7, 5, 9, 11, 21, 10, 4, 5 });
    TestCells(90, 60, { -6, -4, 10, 12, 14, 8, 2, 6 });
    TestTiles();
    if (failures == 0) std::printf("All partial redraw tests passed\n");
    return failures == 0 ? 0 : 1;
}
