#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "Random.h"
#include "Simd.h"
#include <bit>

// States
static const unsigned char BB_OFF    = 0;
static const unsigned char BB_FIRE   = 1;
static const unsigned char BB_DYING  = 2;

// Pixel colours (BGRA in memory, but StretchDIBits treats as RGB)
static const uint32_t COL_OFF   = 0xFF000000;
static const uint32_t COL_FIRE  = 0xFFFFFFFF; // white
static const uint32_t COL_DYING = 0xFF2244AA; // blue

static const int BB_CELL = 3; // pixels per cell

void RenderBriansBrain(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;

    int cols = width  / BB_CELL;
    int rows = height / BB_CELL;
    // The scaled grid overwrites everything except the incomplete cells at the edges.
    if (cols * BB_CELL < width) ClearFrame(frame, { cols * BB_CELL, 0, width, height });
    if (rows * BB_CELL < height) ClearFrame(frame, { 0, rows * BB_CELL, cols * BB_CELL, height });
    if (cols <= 0 || rows <= 0) return;

    const int stride = cols + 2;
    const int gridSz = stride * (rows + 2);
    const int pxSz = cols * rows;

    if (data->cols != cols || data->rows != rows || data->stride != stride || (int)data->grid.size() != gridSz) {
        data->cols = cols;
        data->rows = rows;
        data->stride = stride;
        data->grid.assign(gridSz, BB_OFF);
        data->nextGrid.assign(gridSz, BB_OFF);
        data->pixels.assign(pxSz, COL_OFF);
        for (int y = 1; y <= rows; y++) {
            for (int x = 1; x <= cols; x++) {
                data->grid[y * stride + x] = (Rand() % 4 == 0) ? BB_FIRE : BB_OFF;
            }
        }
    }

    const unsigned char* g = data->grid.data();
    unsigned char* next = data->nextGrid.data();
    uint32_t* px = data->pixels.data();

    int aliveCount = 0;
    for (int y = 1; y <= rows; y++) {
        int idx = y * stride + 1;
        uint32_t* pxRow = px + (y - 1) * cols;
        int x = 0;
#if DS_HAVE_SSE2
        // 16 cells at a time, by the same rules as the loop below.
        const __m128i fire = _mm_set1_epi8(BB_FIRE);
        const __m128i dying = _mm_set1_epi8(BB_DYING);
        const __m128i colOff = _mm_set1_epi32(static_cast<int>(COL_OFF));
        const __m128i colDying = _mm_set1_epi32(static_cast<int>(COL_DYING));
        auto isFire = [&](int i) {
            return _mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(g + i)), fire);
        };
        for (; x + 16 <= cols; x += 16, idx += 16) {
            const __m128i st = _mm_loadu_si128(reinterpret_cast<const __m128i*>(g + idx));
            __m128i cnt = _mm_setzero_si128(); // minus the number of firing neighbors
            for (int row = idx - stride; row <= idx + stride; row += stride) {
                cnt = _mm_add_epi8(cnt, _mm_add_epi8(isFire(row - 1), isFire(row + 1)));
                if (row != idx) cnt = _mm_add_epi8(cnt, isFire(row));
            }
            const __m128i dies = _mm_cmpeq_epi8(st, fire);
            const __m128i born = _mm_and_si128(_mm_cmpeq_epi8(st, _mm_setzero_si128()), _mm_cmpeq_epi8(cnt, _mm_set1_epi8(-2)));
            aliveCount += std::popcount(static_cast<unsigned>(_mm_movemask_epi8(born)));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(next + idx),
                             _mm_or_si128(_mm_and_si128(dies, dying), _mm_and_si128(born, fire)));

            const __m128i bornHalf[2] = { _mm_unpacklo_epi8(born, born), _mm_unpackhi_epi8(born, born) };
            const __m128i diesHalf[2] = { _mm_unpacklo_epi8(dies, dies), _mm_unpackhi_epi8(dies, dies) };
            for (int h = 0; h < 2; ++h) {
                auto store = [&](int at, __m128i bornMask, __m128i diesMask) {
                    _mm_storeu_si128(reinterpret_cast<__m128i*>(pxRow + x + at),
                                     _mm_or_si128(colOff, _mm_or_si128(bornMask, _mm_and_si128(diesMask, colDying))));
                };
                store(h * 8, _mm_unpacklo_epi16(bornHalf[h], bornHalf[h]), _mm_unpacklo_epi16(diesHalf[h], diesHalf[h]));
                store(h * 8 + 4, _mm_unpackhi_epi16(bornHalf[h], bornHalf[h]), _mm_unpackhi_epi16(diesHalf[h], diesHalf[h]));
            }
        }
#endif
        for (; x < cols; x++, idx++) {
            const unsigned char st = g[idx];
            unsigned char ns;
            uint32_t col;

            if (st == BB_FIRE) {
                ns = BB_DYING;
                col = COL_DYING;
            } else if (st == BB_DYING) {
                ns = BB_OFF;
                col = COL_OFF;
            } else {
                const int cnt =
                    (g[idx - stride - 1] == BB_FIRE) + (g[idx - stride] == BB_FIRE) + (g[idx - stride + 1] == BB_FIRE) +
                    (g[idx - 1] == BB_FIRE) + (g[idx + 1] == BB_FIRE) +
                    (g[idx + stride - 1] == BB_FIRE) + (g[idx + stride] == BB_FIRE) + (g[idx + stride + 1] == BB_FIRE);
                if (cnt == 2) {
                    ns = BB_FIRE;
                    col = COL_FIRE;
                    aliveCount++;
                } else {
                    ns = BB_OFF;
                    col = COL_OFF;
                }
            }

            next[idx] = ns;
            pxRow[x] = col;
        }
    }
    data->grid.swap(data->nextGrid);

    if (aliveCount < 8) {
        for (int y = 1; y <= rows; y++) {
            for (int x = 1; x <= cols; x++) {
                data->grid[y * stride + x] = (Rand() % 4 == 0) ? BB_FIRE : BB_OFF;
            }
        }
        data->pixels.assign(pxSz, COL_OFF);
    }

    PresentScaledPixels(frame, 0, 0, cols * BB_CELL, rows * BB_CELL, data->pixels.data(), cols, rows);
}

REGISTER_SCREENSAVER(18, L"Brian's Brain", "brain", { "brain", "brian" }, WRAP_FRAME(RenderBriansBrain), {}, true);
