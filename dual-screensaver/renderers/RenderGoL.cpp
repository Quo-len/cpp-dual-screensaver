#include "ScreensaverRegistry.h"
#include <cstdint>
#include <cstring>
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "TileDamage.h"
#include "../settings/GolSettings.h"
#include "Random.h"
#include "Clock.h"
#include "Simd.h"

struct GolState {
    uint32_t lastUpdate = 0;
    TileDamage damage;
};

// First frame row that shows row `cell` of the grid, scaled like PresentScaledPixels does.
static int FirstShown(int cell, int rows, int height) {
    return static_cast<int>((static_cast<int64_t>(cell) * height + rows - 1) / rows);
}

#if DS_HAVE_SSE2
static __m128i LoadCells(const unsigned char* p) { return _mm_loadu_si128(reinterpret_cast<const __m128i*>(p)); }

// Steps the 16 cells from `cell` on by the same rules as the loop in RenderGoL and returns the new ones.
static __m128i StepCells(const unsigned char* cell, int stride) {
    __m128i n = _mm_add_epi8(LoadCells(cell - 1), LoadCells(cell + 1));
    for (const unsigned char* row : { cell - stride, cell + stride }) {
        n = _mm_add_epi8(n, _mm_add_epi8(LoadCells(row), _mm_add_epi8(LoadCells(row - 1), LoadCells(row + 1))));
    }
    // Alive when n | state is 3: three neighbors, or two and the cell itself.
    return _mm_and_si128(_mm_cmpeq_epi8(_mm_or_si128(n, LoadCells(cell)), _mm_set1_epi8(3)), _mm_set1_epi8(1));
}
#endif

static void ColorCells(const unsigned char* cells, uint32_t* px, int count) {
    int x = 0;
#if DS_HAVE_SSE2
    const __m128i zero = _mm_setzero_si128();
    for (; x + 16 <= count; x += 16) {
        const __m128i alive = _mm_sub_epi8(zero, LoadCells(cells + x)); // 0xFF where alive, for the green byte
        const __m128i half[2] = { _mm_unpacklo_epi8(zero, alive), _mm_unpackhi_epi8(zero, alive) };
        for (int h = 0; h < 2; ++h) {
            _mm_storeu_si128(reinterpret_cast<__m128i*>(px + x + h * 8), _mm_unpacklo_epi16(half[h], zero));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(px + x + h * 8 + 4), _mm_unpackhi_epi16(half[h], zero));
        }
    }
#endif
    for (; x < count; ++x) px[x] = cells[x] ? 0x0000FF00 : 0x00000000;
}

void RenderGoL(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<GolState>(1);

    int targetCols = width / g_GolCellSize;
    int targetRows = height / g_GolCellSize;

    if (targetCols <= 0) targetCols = 1;
    if (targetRows <= 0) targetRows = 1;

    bool drawAll = data->fullRedraw;
    if (data->cols != targetCols || data->rows != targetRows || data->grid.empty()) {
        data->cols = targetCols;
        data->rows = targetRows;
        data->stride = targetCols + 2;

        int totalSize = data->stride * (targetRows + 2);
        data->grid.assign(totalSize, 0);
        data->nextGrid.assign(totalSize, 0);
        data->pixels.assign(targetCols, 0);
        drawAll = true;

        for (int y = 1; y <= data->rows; y++) {
            for (int x = 1; x <= data->cols; x++) {
                data->grid[y * data->stride + x] = ((Rand() % 100) > 70) ? 1 : 0;
            }
        }
    }

    uint32_t now = (uint32_t)NowMs();
    if (now - state.lastUpdate >= (uint32_t)g_GolSpeed) {
        unsigned char* grid = data->grid.data();
        unsigned char* next = data->nextGrid.data();
        int stride = data->stride;
        int rows = data->rows;
        int cols = data->cols;

        for (int x = 1; x <= cols; x++) {
            grid[x] = grid[rows * stride + x];
            grid[(rows + 1) * stride + x] = grid[stride + x];
        }
        for (int y = 0; y <= rows + 1; y++) {
            grid[y * stride] = grid[y * stride + cols];
            grid[y * stride + cols + 1] = grid[y * stride + 1];
        }

        bool changed = false;
        bool anyAlive = false;
#if DS_HAVE_SSE2
        __m128i live = _mm_setzero_si128();
        __m128i diff = _mm_setzero_si128();
#endif

        for (int y = 1; y <= rows; y++) {
            int idx = y * stride + 1;
            int x = 1;
#if DS_HAVE_SSE2
            for (; x + 15 <= cols; x += 16, idx += 16) {
                const __m128i born = StepCells(grid + idx, stride);
                diff = _mm_or_si128(diff, _mm_xor_si128(born, LoadCells(grid + idx)));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(next + idx), born);
                live = _mm_or_si128(live, born);
            }
#endif
            for (; x <= cols; x++, idx++) {
                int n = grid[idx - stride - 1] + grid[idx - stride] + grid[idx - stride + 1] +
                    grid[idx - 1] + grid[idx + 1] +
                    grid[idx + stride - 1] + grid[idx + stride] + grid[idx + stride + 1];

                unsigned char state = grid[idx];
                unsigned char nextState = (n == 3 || (n == 2 && state)) ? 1 : 0;

                next[idx] = nextState;

                anyAlive |= nextState != 0;
                if (state != nextState) changed = true;
            }
        }

#if DS_HAVE_SSE2
        anyAlive |= _mm_movemask_epi8(_mm_slli_epi16(live, 7)) != 0;
        changed |= _mm_movemask_epi8(_mm_slli_epi16(diff, 7)) != 0;
#endif
        if (!changed || !anyAlive) {
            for (int y = 1; y <= rows; y++) {
                for (int x = 1; x <= cols; x++) {
                    next[y * stride + x] = ((Rand() % 100) > 70) ? 1 : 0;
                }
            }
        }

        data->grid.swap(data->nextGrid);
        state.lastUpdate = now;
    } else if (!drawAll) {
        data->MarkClean();
        return;
    }

    const unsigned char* grid = data->grid.data();
    const int stride = data->stride;
    const int cols = data->cols;
    const int rows = data->rows;

    // The frame still shows the cells from before this step, which are in nextGrid now.
    const unsigned char* shown = data->nextGrid.data();
    if (!drawAll) state.damage.Begin(frame);
    for (int y = 0; y < rows; y++) {
        const size_t row = static_cast<size_t>(y + 1) * stride + 1;
        const int top = FirstShown(y, rows, height);
        const int bottom = FirstShown(y + 1, rows, height);
        if (top >= bottom || (!drawAll && std::memcmp(grid + row, shown + row, cols) == 0)) continue;
#if DS_HAVE_SSE2
        if (width == 2 * cols && bottom == top + 2 && cols % 16 == 0) {
            // Expand changed groups straight into both scanlines without a staging row.
            const __m128i zero = _mm_setzero_si128();
            for (int x = 0; x < cols; x += 16) {
                const __m128i cells = LoadCells(grid + row + x);
                if (!drawAll && _mm_movemask_epi8(_mm_cmpeq_epi8(cells, LoadCells(shown + row + x))) == 0xFFFF) continue;
                const __m128i green = _mm_sub_epi8(zero, cells);
                auto write = [&](int offset, __m128i pixels) {
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(frame.Row(top) + 2 * x + offset), pixels);
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(frame.Row(top + 1) + 2 * x + offset), pixels);
                };
                auto expand = [&](int offset, __m128i half) {
                    const __m128i a = _mm_unpacklo_epi16(half, zero);
                    const __m128i b = _mm_unpackhi_epi16(half, zero);
                    write(offset, _mm_unpacklo_epi32(a, a));
                    write(offset + 4, _mm_unpackhi_epi32(a, a));
                    write(offset + 8, _mm_unpacklo_epi32(b, b));
                    write(offset + 12, _mm_unpackhi_epi32(b, b));
                };
                expand(0, _mm_unpacklo_epi8(zero, green));
                expand(16, _mm_unpackhi_epi8(zero, green));
            }
        } else
#endif
        {
            ColorCells(grid + row, data->pixels.data(), cols);
            PresentScaledPixels(frame, 0, top, width, bottom - top, data->pixels.data(), cols, 1);
        }
        if (!drawAll) state.damage.Add({ 0, top, width, bottom });
    }
    if (!drawAll) state.damage.Report(*data);
}

REGISTER_SCREENSAVER(
    1,
    L"Game of Life",
    "gol",
    { "gol", "life", "gameoflife" },
    WRAP_FRAME(RenderGoL),
    GetGolSettings(),
    true
);
