#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "../settings/DonutSettings.h"
#include "../settings/JuliaSettings.h"
#include "ColorTheme.h"
#include "GlyphAtlas.h"
#include "CellDamage.h"
#include <algorithm>
#include <math.h>
#include <vector>

struct JuliaState {
    float A = 0.0f;
    std::vector<uint32_t> cells, lastCells; // character << 24 | color, 0 when blank
    GlyphAtlas atlas;
    FontSpec atlasFont;
    CenteredTextBlock layout;
    CellDamage damage;
};

void RenderJulia(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    auto& state = data->GetCustomState<JuliaState>(5);

    const FontMetrics fm = MeasureFont(data->termFont);

    int W = width / fm.charWidth;
    int H = height / fm.height;
    if (W <= 0) W = 1;
    if (H <= 0) H = 1;

    state.cells.assign(static_cast<size_t>(W) * H, 0);

    double zoom = 1.0 + 0.15 * sin(state.A * 0.3);
    double widthInComplex = 3.5 / zoom;
    double heightInComplex = widthInComplex * ((double)H / W) * 2.0;

    double minX = -widthInComplex / 2.0;
    double minY = -heightInComplex / 2.0;

    double dx = widthInComplex / W;
    double dy = heightInComplex / H;

    double cx = 0.7885 * cos(state.A * 0.5);
    double cy = 0.7885 * sin(state.A * 0.5);

    const char* charset = " .,-~:;=!*#$@";
    const char* insideChars = "WM#0@&8Q";
    int maxIter = 80;

    uint32_t colors[81]; // by iteration count
    for (int it = 0; it <= maxIter; it++) {
        if (g_JuliaTheme == COLOR_THEME_DEFAULT) colors[it] = 0xFFFFFF;
        else if (it == maxIter) colors[it] = GetColorThemeBase(g_JuliaTheme, 0xFFFFFF);
        else colors[it] = ScaleColorTheme(g_JuliaTheme, static_cast<uint8_t>(100 + (it * 155) / maxIter), 0xFFFFFF);
    }

    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            double zx = minX + x * dx;
            double zy = minY + y * dy;
            int iter = 0;
            while (zx * zx + zy * zy < 4.0 && iter < maxIter) {
                double tmp = zx * zx - zy * zy + cx;
                zy = 2.0 * zx * zy + cy;
                zx = tmp;
                iter++;
            }
            char c;
            if (iter == maxIter) c = insideChars[(x * 17 + y * 31) % 8];
            else c = iter < 3 ? ' ' : charset[iter % 13];
            if (c != ' ') state.cells[y * W + x] = static_cast<uint32_t>(c) << 24 | colors[iter];
        }
    }

    if (state.atlasFont != data->termFont) {
        state.atlas.Build(data->termFont, L' ', 95);
        state.atlasFont = data->termFont;
    }
    state.layout.Update(data->termFont, frame.Bounds(), W, H);

    const CellDamage::Layout layout = { state.layout.x, state.layout.y, fm.charWidth, fm.height, W, H,
                                        state.atlas.ReachX(fm.charWidth), state.atlas.ReachY(fm.height) };
    state.damage.Draw(frame, *data, layout, state.cells, state.lastCells, 0x000000,
        [&](PixelCanvas& canvas, int x, int y, uint32_t cell) {
            if (cell != 0) state.atlas.Draw(canvas, x, y, static_cast<int>(cell >> 24) - ' ', cell & 0x00FFFFFF);
        });

    state.A += g_ASpeed * 0.5f * std::clamp(g_JuliaSpeed, 0.2f, 4.0f);
}

REGISTER_SCREENSAVER(
    5,
    L"Julia Spirals",
    "julia",
    { "julia", "spirals" },
    WRAP_FRAME(RenderJulia),
    GetJuliaSettings(),
    true
);
