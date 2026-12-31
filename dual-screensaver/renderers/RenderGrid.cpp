#include "ScreensaverRegistry.h"
#include <cstdint>
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "Random.h"
#include "Clock.h"

namespace {

constexpr char GRID_CODES[12][3] = {
    "55", "BD", "1C", "E9", "7A", "FF", "1A", "C3", "00", "8F", "42", "4B"
};

struct GridCell {
    uint8_t code = 0;
    bool bright = false;
    bool operator==(const GridCell&) const = default;
};

struct GridState {
    std::vector<uint8_t> hexGrid;
    std::vector<GridCell> cells;
    std::vector<GridCell> lastCells;
    bool trackMoved = true;
    int hexCols = 0;
    int hexRows = 0;
    int activeRow = 0;
    int activeCol = 0;
    bool isRowActive = true;
    uint32_t lastHexUpdate = 0;
    int hexLastWidth = 0;
    int cWidth = 0;
    int cHeight = 0;
    GlyphAtlas atlas;
};

// Draws the grid with its top left corner at (startX, startY), but only the `area` of its cells
// and the lines around them.
void DrawGrid(const GridState& state, PixelCanvas& canvas, int startX, int startY, const IRect& area) {
    const int cWidth = state.cWidth;
    const int cHeight = state.cHeight;
    const int cellSizeX = cWidth * 4;
    const int cellSizeY = (int)(cHeight * 1.5);
    const int gridW = state.hexCols * cellSizeX;
    const int gridH = state.hexRows * cellSizeY;

    // Outer corner brackets (2px thick, 0x00B4FF)
    constexpr uint32_t COL_OUTER = 0x00B4FF;
    constexpr uint32_t COL_CROSS = 0x1E3C5A;
    constexpr uint32_t COL_HIGHLIGHT = 0xFF3C3C;
    const int br = 40;
    const int pad = 15;

    // Top-left
    canvas.FillRect(startX - pad, startY - pad, 2, br, COL_OUTER);
    canvas.FillRect(startX - pad, startY - pad, br, 2, COL_OUTER);
    // Top-right
    canvas.FillRect(startX + gridW + pad - br, startY - pad, br, 2, COL_OUTER);
    canvas.FillRect(startX + gridW + pad - 1, startY - pad, 2, br, COL_OUTER);
    // Bottom-left
    canvas.FillRect(startX - pad, startY + gridH + pad - br, 2, br, COL_OUTER);
    canvas.FillRect(startX - pad, startY + gridH + pad - 1, br, 2, COL_OUTER);
    // Bottom-right
    canvas.FillRect(startX + gridW + pad - br, startY + gridH + pad - 1, br, 2, COL_OUTER);
    canvas.FillRect(startX + gridW + pad - 1, startY + gridH + pad - br, 2, br, COL_OUTER);

    // Grid intersection crosses
    for (int r = area.top; r <= area.bottom; r++) {
        const int cy = startY + r * cellSizeY;
        for (int c = area.left; c <= area.right; c++) {
            const int cx = startX + c * cellSizeX;
            canvas.FillRect(cx - 6, cy, 13, 1, COL_CROSS);
            canvas.FillRect(cx, cy - 6, 1, 13, COL_CROSS);
        }
    }

    // Active row/column highlight band
    if (state.isRowActive) {
        const int ry = startY + state.activeRow * cellSizeY;
        canvas.FillRect(startX, ry, gridW, cellSizeY, 0x0F0F1E);
        canvas.FillRect(startX, ry, gridW, 1, COL_HIGHLIGHT);
        canvas.FillRect(startX, ry + cellSizeY, gridW, 1, COL_HIGHLIGHT);
    }
    else {
        const int cx = startX + state.activeCol * cellSizeX;
        canvas.FillRect(cx, startY, cellSizeX, gridH, 0x1E0A0F);
        canvas.FillRect(cx, startY, 1, gridH, COL_HIGHLIGHT);
        canvas.FillRect(cx + cellSizeX, startY, 1, gridH, COL_HIGHLIGHT);
    }

    // Cells + Hex text via GlyphAtlas
    const int textOffsetX = (cellSizeX - (cWidth * 2)) / 2;
    const int textOffsetY = (cellSizeY - cHeight) / 2;

    for (int r = area.top; r < area.bottom; r++) {
        const int cellY = startY + r * cellSizeY;
        const int tY = cellY + textOffsetY;
        for (int c = area.left; c < area.right; c++) {
            const int cellX = startX + c * cellSizeX;
            const GridCell& cell = state.cells[r * state.hexCols + c];
            const char* code = GRID_CODES[cell.code];
            const int g0 = code[0] - ' ';
            const int g1 = code[1] - ' ';
            const int tX = cellX + textOffsetX;

            const bool isActiveCell = (r == state.activeRow && c == state.activeCol);
            const bool isInTrack = ((state.isRowActive && r == state.activeRow) || (!state.isRowActive && c == state.activeCol));

            if (isActiveCell) {
                canvas.FillRect(cellX + 2, cellY + 2, cellSizeX - 4, cellSizeY - 4, 0xB4FFFF);
                canvas.FillRect(cellX + 5, cellY + 5, 10, 1, COL_HIGHLIGHT);
                canvas.FillRect(cellX + 5, cellY + 5, 1, 10, COL_HIGHLIGHT);
                state.atlas.DrawBlend(canvas, tX, tY, g0, 0x000000);
                state.atlas.DrawBlend(canvas, tX + cWidth, tY, g1, 0x000000);
            }
            else if (isInTrack) {
                state.atlas.DrawBlend(canvas, tX, tY, g0, 0xFF5A5A);
                state.atlas.DrawBlend(canvas, tX + cWidth, tY, g1, 0xFF5A5A);
            }
            else {
                const uint32_t textCol = cell.bright ? 0xC8FFFF : 0x006EBE;
                state.atlas.Draw(canvas, tX, tY, g0, textCol);
                state.atlas.Draw(canvas, tX + cWidth, tY, g1, textCol);
            }
        }
    }
}

} // namespace

void RenderGrid(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;

    auto& state = data->GetCustomState<GridState>(8);

    if (state.hexLastWidth != width) {
        int fontHeight = (width / 45) * 2;
        if (fontHeight < 12) fontHeight = 12;

        FontSpec font = TerminalFont(fontHeight);
        font.weight = 700;
        font.quality = FontQuality::ClearType;
        const FontMetrics fm = MeasureFont(font);
        state.cWidth = fm.charWidth > 0 ? fm.charWidth : 8;
        state.cHeight = fm.height > 0 ? fm.height : 16;

        state.atlas.Build(font, L' ', 95);
        state.hexLastWidth = width;
    }

    const int cWidth = state.cWidth;
    const int cHeight = state.cHeight;

    const int cellSizeX = cWidth * 4;
    const int cellSizeY = (int)(cHeight * 1.5);

    int targetCols = width / cellSizeX;
    int targetRows = height / cellSizeY;

    if (targetCols <= 0) targetCols = 1;
    if (targetRows <= 0) targetRows = 1;

    if (state.hexCols != targetCols || state.hexRows != targetRows || state.hexGrid.empty()) {
        state.hexCols = targetCols;
        state.hexRows = targetRows;
        state.hexGrid.resize(static_cast<size_t>(targetCols) * targetRows);
        state.cells.resize(state.hexGrid.size());
        state.trackMoved = true;
        for (int i = 0; i < targetCols * targetRows; i++) {
            state.hexGrid[i] = static_cast<uint8_t>(Rand() % 11);
        }
        state.activeRow = Rand() % targetRows;
        state.activeCol = Rand() % targetCols;
        state.isRowActive = true;
        state.lastHexUpdate = (uint32_t)NowMs();
    }

    uint32_t now = (uint32_t)NowMs();
    if (now - state.lastHexUpdate > 800) {
        if (state.isRowActive) {
            state.activeCol = Rand() % state.hexCols;
            state.isRowActive = false;
        }
        else {
            state.activeRow = Rand() % state.hexRows;
            state.isRowActive = true;
        }
        state.lastHexUpdate = now;
        state.trackMoved = true;
    }

    const int gridW = state.hexCols * cellSizeX;
    const int gridH = state.hexRows * cellSizeY;
    const int startX = (width - gridW) / 2;
    const int startY = (height - gridH) / 2;

    for (int r = 0; r < state.hexRows; r++) {
        for (int c = 0; c < state.hexCols; c++) {
            const int idx = r * state.hexCols + c;
            if (Rand() % 1000 > 980) {
                state.hexGrid[idx] = static_cast<uint8_t>(Rand() % 12);
            }
            const bool isInTrack = state.isRowActive ? r == state.activeRow : c == state.activeCol;
            state.cells[idx] = { state.hexGrid[idx], !isInTrack && Rand() % 1000 > 990 };
        }
    }

    const IRect cellArea = { 0, 0, state.hexCols, state.hexRows };
    if (data->fullRedraw || state.trackMoved) {
        ClearFrame(frame, frame.Bounds());
        PixelCanvas canvas;
        canvas.Begin(frame, 0, 0, width, height);
        DrawGrid(state, canvas, startX, startY, cellArea);
    } else {
        // Only texts change while the highlighted row or column stays.
        const int reachX = state.atlas.ReachX(cWidth);
        const int reachY = state.atlas.ReachY(cHeight);
        data->MarkClean();
        for (int r = 0; r < state.hexRows; r++) {
            for (int c = 0; c < state.hexCols; c++) {
                const int idx = r * state.hexCols + c;
                if (state.cells[idx] == state.lastCells[idx]) continue;
                const int tX = startX + c * cellSizeX + (cellSizeX - cWidth * 2) / 2;
                const int tY = startY + r * cellSizeY + (cellSizeY - cHeight) / 2;
                const IRect place = IntersectRects({ tX - reachX, tY - reachY, tX + cWidth * 2 + reachX, tY + cHeight + reachY },
                                                   frame.Bounds());
                if (place.Empty()) continue;
                ClearFrame(frame, place);
                PixelCanvas canvas;
                canvas.Begin(frame, place.left, place.top, place.right - place.left, place.bottom - place.top);
                DrawGrid(state, canvas, startX - place.left, startY - place.top, IntersectRects({ c - 1, r - 1, c + 2, r + 2 }, cellArea));
                data->MarkDirty(place);
            }
        }
    }
    state.lastCells = state.cells;
    state.trackMoved = false;
}

REGISTER_SCREENSAVER(
    8,
    L"Grid",
    "grid",
    { "grid" },
    WRAP_FRAME(RenderGrid),
    {},
    true
);
