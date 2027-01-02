#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "DungeonMap.h"
#include "DungeonView.h"
#include "../settings/DungeonSettings.h"
#include <vector>
#include <unordered_map>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include "Random.h"
#include "Clock.h"

// ============================================================================
// STONE DUNGEON WALK SCREENSAVER
// Authentic procedural 3D raycaster dungeon exploration with grey stone brick themes,
// lantern illumination, wall-mounted flickering torches, soft bloom halos,
// auto-navigation exploration AI, depth descent transitions, and a retro minimap.
// ============================================================================

using namespace dungeon;

static constexpr int BASE_DUNGEON_H = 270;
static constexpr int MIN_DUNGEON_W  = 270;
static constexpr int MAX_DUNGEON_W  = 1280;

// Available Themes (Default 0 = Crypt Slate Grey from dungeon-stone.bak.html)
static const Theme DUNGEON_THEMES[5] = {
    // 0: Crypt - Cool Slate Grey (exact grey theme from dungeon-stone.bak.html)
    {
        6.0f, 7.0f, 11.0f,
        118.0f, 126.0f, 142.0f,
        206.0f / 255.0f, 218.0f / 255.0f, 240.0f / 255.0f,
        170.0f, 200.0f, 255.0f,
        0xFFE9ECF6,
        0xFF4A5568,
        0xFF141A24,
        0xFFAAC8FF,
        0xFF2D3748
    },
    // 1: Neutral Ash Grey (True neutral grey stone with warm torches)
    {
        8.0f, 8.0f, 8.0f,
        135.0f, 135.0f, 135.0f,
        225.0f / 255.0f, 225.0f / 255.0f, 225.0f / 255.0f,
        255.0f, 176.0f, 90.0f,
        0xFFE0E0E0,
        0xFF585858,
        0xFF1E1E1E,
        0xFFFFB05A,
        0xFF383838
    },
    // 2: Warm Sandstone (Classic Stone)
    {
        8.0f, 7.0f, 6.0f,
        152.0f, 144.0f, 132.0f,
        255.0f / 255.0f, 220.0f / 255.0f, 176.0f / 255.0f,
        255.0f, 176.0f, 90.0f,
        0xFFF0E8DA,
        0xFF585450,
        0xFF242220,
        0xFFFFB05A,
        0xFF36322E
    },
    // 3: Moss
    {
        6.0f, 8.0f, 6.0f,
        124.0f, 134.0f, 116.0f,
        240.0f / 255.0f, 232.0f / 255.0f, 190.0f / 255.0f,
        255.0f, 190.0f, 100.0f,
        0xFFEEF5E2,
        0xFF4A5844,
        0xFF1A2218,
        0xFFFFBE64,
        0xFF2A3626
    },
    // 4: Ember
    {
        10.0f, 6.0f, 5.0f,
        150.0f, 120.0f, 108.0f,
        255.0f / 255.0f, 190.0f / 255.0f, 140.0f / 255.0f,
        255.0f, 140.0f, 70.0f,
        0xFFFBE9DE,
        0xFF5A443E,
        0xFF241612,
        0xFFFF8C46,
        0xFF3A2822
    }
};

// Directions: 0: +X, 1: +Y, 2: -X, 3: -Y
static const int DX[4] = { 1, 0, -1, 0 };
static const int DY[4] = { 0, 1, 0, -1 };

struct DungeonState {
    int virtualW = 0;
    int virtualH = 0;
    std::vector<uint32_t> fb;
    View view;

    int ci = 1, cj = 1;
    int ti = 1, tj = 1;
    float s = 1.0f;
    int dir = 0;
    float ang = 0.0f;
    int steps = 0;
    int sinceNew = 0;
    float levelTime = 0.0f;
    float phase = 0.0f;
    uint32_t seed = 1337;
    int depth = 1;
    float clock = 0.0f;
    float fade = 1.0f;
    float fadeDir = -1.0f;
    bool pending = false;
    uint64_t lastTick = 0;
    bool initialized = false;

    std::unordered_map<uint64_t, int> visits;
};

static inline uint64_t PackCoord(int x, int y) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) |
            static_cast<uint64_t>(static_cast<uint32_t>(y));
}

static std::vector<int> OpenDirs(const DungeonState& s, int i, int j) {
    std::vector<int> o;
    for (int d = 0; d < 4; ++d) {
        if (!WallAt(i + DX[d], j + DY[d], s.seed)) {
            o.push_back(d);
        }
    }
    return o;
}

static void SpawnDungeon(DungeonState& s) {
    int i = 1 + 2 * (Rand() % 201 - 100);
    int j = 1 + 2 * (Rand() % 201 - 100);
    for (int k = 0; k < 400; ++k) {
        if (OpenDirs(s, i, j).size() >= 2) break;
        i += 2 * (Rand() % 3 - 1);
        j += 2 * (Rand() % 3 - 1);
    }
    s.ci = s.ti = i;
    s.cj = s.tj = j;
    s.s = 1.0f;
    auto o = OpenDirs(s, i, j);
    s.dir = !o.empty() ? o[Rand() % o.size()] : 0;
    s.ang = s.dir * (3.1415926535f * 0.5f);
    s.visits.clear();
    s.steps = 0;
    s.sinceNew = 0;
    s.levelTime = 0.0f;
}

static void PickNext(DungeonState& s) {
    auto o = OpenDirs(s, s.ci, s.cj);
    int opp = (s.dir + 2) & 3;
    float tot = 0.0f;
    std::vector<float> w;
    w.reserve(o.size());
    for (int d : o) {
        uint64_t key = PackCoord(s.ci + 2 * DX[d], s.cj + 2 * DY[d]);
        auto it = s.visits.find(key);
        int v = (it != s.visits.end()) ? it->second : 0;
        float base = (d == s.dir) ? 3.0f : ((d == opp) ? 0.12f : 2.0f);
        float q = base / (1.0f + v * 1.6f);
        w.push_back(q);
        tot += q;
    }
    float r = (static_cast<float>(Rand()) / (static_cast<float>(DS_RAND_MAX) + 1.0f)) * tot;
    int chosenDir = !o.empty() ? o.back() : opp;
    for (size_t k = 0; k < o.size(); ++k) {
        r -= w[k];
        if (r <= 0.0f) {
            chosenDir = o[k];
            break;
        }
    }
    s.dir = chosenDir;
    uint64_t nextKey = PackCoord(s.ci + 2 * DX[chosenDir], s.cj + 2 * DY[chosenDir]);
    if (s.visits.find(nextKey) == s.visits.end()) {
        s.sinceNew = 0;
    } else {
        s.sinceNew++;
    }
    s.visits[nextKey]++;
    if (s.visits.size() > 6000) s.visits.clear();
    s.ti = s.ci + 2 * DX[chosenDir];
    s.tj = s.cj + 2 * DY[chosenDir];
    s.s = 0.0f;
    s.steps++;
}

static void DescendDungeon(DungeonState& s) {
    s.seed = static_cast<uint32_t>(Rand()) ^ (static_cast<uint32_t>(Rand()) << 15);
    s.depth++;
    SpawnDungeon(s);
}

// 5x7 Retro Bitmap Font for HUD
static const uint8_t* GetDungeonGlyph(char c) {
    static const uint8_t GLYPH_BLANK[7] = { 0 };
    switch (c) {
    case '0': { static const uint8_t g[7] = { 0x1F, 0x11, 0x13, 0x15, 0x19, 0x11, 0x1F }; return g; }
    case '1': { static const uint8_t g[7] = { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }; return g; }
    case '2': { static const uint8_t g[7] = { 0x1F, 0x01, 0x01, 0x1F, 0x10, 0x10, 0x1F }; return g; }
    case '3': { static const uint8_t g[7] = { 0x1F, 0x01, 0x01, 0x0F, 0x01, 0x01, 0x1F }; return g; }
    case '4': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x1F, 0x01, 0x01, 0x01 }; return g; }
    case '5': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case '6': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1F, 0x11, 0x11, 0x1F }; return g; }
    case '7': { static const uint8_t g[7] = { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }; return g; }
    case '8': { static const uint8_t g[7] = { 0x1F, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x1F }; return g; }
    case '9': { static const uint8_t g[7] = { 0x1F, 0x11, 0x11, 0x1F, 0x01, 0x01, 0x1F }; return g; }
    case 'D': { static const uint8_t g[7] = { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }; return g; }
    case 'E': { static const uint8_t g[7] = { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }; return g; }
    case 'P': { static const uint8_t g[7] = { 0x1F, 0x11, 0x11, 0x1F, 0x10, 0x10, 0x10 }; return g; }
    case 'T': { static const uint8_t g[7] = { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }; return g; }
    case 'H': { static const uint8_t g[7] = { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }; return g; }
    case ' ': { return GLYPH_BLANK; }
    default: return GLYPH_BLANK;
    }
}

static void DrawDungeonText(DungeonState& s, int px, int py, const char* str, uint32_t color) {
    while (*str) {
        const uint8_t* rows = GetDungeonGlyph(*str);
        for (int r = 0; r < 7; ++r) {
            uint8_t bits = rows[r];
            for (int col = 0; col < 5; ++col) {
                if (bits & (0x10 >> col)) {
                    int x = px + col;
                    int y = py + r;
                    if (x >= 0 && x < s.virtualW && y >= 0 && y < s.virtualH) {
                        s.fb[y * s.virtualW + x] = color;
                    }
                }
            }
        }
        px += 6;
        str++;
    }
}

// ============================================================================
// SIMULATION STEP
// ============================================================================
static void StepDungeonSimulation(DungeonState& s, float dt) {
    s.clock += dt;
    s.levelTime += dt;
    if (s.fade < 1.0f) {
        s.s += dt * 1.25f * 0.5f * g_DungeonWalkSpeed;
        s.phase += dt * 1.25f * 3.1f * g_DungeonWalkSpeed;
        if (s.s >= 1.0f) {
            s.s = 1.0f;
            s.ci = s.ti;
            s.cj = s.tj;
            PickNext(s);
        }
    }
    float target = s.dir * (3.1415926535f * 0.5f);
    float diff = atan2f(sinf(target - s.ang), cosf(target - s.ang));
    s.ang += diff * (1.0f - expf(-dt * 2.4f)) + sinf(s.clock * 0.45f) * 0.0012f;

    if (!s.pending && (s.sinceNew > 260 || s.levelTime > 120.0f)) {
        s.pending = true;
        s.fadeDir = 1.0f;
    }
    if (s.fadeDir > 0.0f) {
        s.fade = (std::min)(1.0f, s.fade + dt * 0.5f);
        if (s.fade >= 1.0f && s.pending) {
            DescendDungeon(s);
            s.pending = false;
            s.fadeDir = -1.0f;
        }
    } else if (s.fade > 0.0f) {
        s.fade = (std::max)(0.0f, s.fade - dt / 2.2f);
    }
}

// ============================================================================
// PICTURE
// ============================================================================
static void RenderDungeonFrame(DungeonState& s) {
    int tIdx = g_DungeonTheme;
    if (tIdx < 0 || tIdx >= 5) tIdx = 0;
    const auto& th = DUNGEON_THEMES[tIdx];

    float px = s.ci + 0.5f + (s.ti - s.ci) * s.s;
    float py = s.cj + 0.5f + (s.tj - s.cj) * s.s;

    float bob = sinf(s.phase) * s.virtualH * 0.0022f;
    float flick = 1.0f + 0.05f * sinf(s.clock * 7.1f) + 0.04f * sinf(s.clock * 13.7f) + 0.03f * sinf(s.clock * 3.3f);
    s.view.Draw(s.fb.data(), { px, py, s.ang, bob, flick }, th, s.seed);

    // Optional Minimap in top-right corner
    if (g_DungeonMinimap) {
        const int cell = 3;
        const int R = 8;
        int ox = s.virtualW - (2 * R + 1) * cell - 8;
        int oy = 8;
        int pcx = static_cast<int>(floorf(px));
        int pcy = static_cast<int>(floorf(py));

        for (int my = -1; my <= (2 * R + 1) * cell; ++my) {
            for (int mx = -1; mx <= (2 * R + 1) * cell; ++mx) {
                int pxMap = ox + mx;
                int pyMap = oy + my;
                if (pxMap >= 0 && pxMap < s.virtualW && pyMap >= 0 && pyMap < s.virtualH) {
                    if (my == -1 || my == (2 * R + 1) * cell || mx == -1 || mx == (2 * R + 1) * cell) {
                        s.fb[pyMap * s.virtualW + pxMap] = th.mapBorderColor;
                    } else {
                        uint32_t cur = s.fb[pyMap * s.virtualW + pxMap];
                        uint32_t cr = ((cur >> 16) & 0xFF) >> 1;
                        uint32_t cg = ((cur >> 8)  & 0xFF) >> 1;
                        uint32_t cb = (cur & 0xFF) >> 1;
                        s.fb[pyMap * s.virtualW + pxMap] = 0xFF000000u | (cr << 16) | (cg << 8) | cb;
                    }
                }
            }
        }

        for (int j = -R; j <= R; ++j) {
            for (int i = -R; i <= R; ++i) {
                int gx = pcx + i;
                int gy = pcy + j;
                uint32_t col = 0;
                if (WallAt(gx, gy, s.seed)) {
                    col = th.mapWallColor;
                } else if (s.visits.find(PackCoord(gx, gy)) != s.visits.end()) {
                    col = th.mapVisitedColor;
                } else {
                    continue;
                }
                int bx = ox + (i + R) * cell;
                int by = oy + (j + R) * cell;
                for (int cy = 0; cy < cell - 1; ++cy) {
                    for (int cx = 0; cx < cell - 1; ++cx) {
                        int pxMap = bx + cx;
                        int pyMap = by + cy;
                        if (pxMap >= 0 && pxMap < s.virtualW && pyMap >= 0 && pyMap < s.virtualH) {
                            s.fb[pyMap * s.virtualW + pxMap] = col;
                        }
                    }
                }
            }
        }

        // Player torch position blip
        int pBlipX = ox + R * cell;
        int pBlipY = oy + R * cell;
        for (int cy = 0; cy < cell - 1; ++cy) {
            for (int cx = 0; cx < cell - 1; ++cx) {
                int pxMap = pBlipX + cx;
                int pyMap = pBlipY + cy;
                if (pxMap >= 0 && pxMap < s.virtualW && pyMap >= 0 && pyMap < s.virtualH) {
                    s.fb[pyMap * s.virtualW + pxMap] = th.mapPlayerColor;
                }
            }
        }
    }

    // Depth display in HUD
    char depthBuf[32];
    snprintf(depthBuf, sizeof(depthBuf), "DEPTH %d", s.depth);
    DrawDungeonText(s, 10, 10, depthBuf, th.hudColor);

    // Fade descent transition (fade to dark dungeon background)
    if (s.fade > 0.0f) {
        float f = (std::min)(1.0f, s.fade);
        float invF = 1.0f - f;
        for (auto& pix : s.fb) {
            int pr = (pix >> 16) & 0xFF;
            int pg = (pix >> 8)  & 0xFF;
            int pb = pix & 0xFF;
            pr = static_cast<int>(pr * invF + th.bgR * f);
            pg = static_cast<int>(pg * invF + th.bgG * f);
            pb = static_cast<int>(pb * invF + th.bgB * f);
            pix = 0xFF000000u | (pr << 16) | (pg << 8) | pb;
        }
    }
}

// ============================================================================
// MAIN SCREENSAVER ENTRY POINT
// ============================================================================
void RenderDungeon(const Frame& frame, ScreenData* data) {
    const int width = frame.width;
    const int height = frame.height;
    if (width <= 0 || height <= 0) return;

    auto& s = data->GetCustomState<DungeonState>(37);

    int vH = BASE_DUNGEON_H;
    int vW = static_cast<int>(270.0f * static_cast<float>(width) / static_cast<float>(height));
    if (vW < MIN_DUNGEON_W) vW = MIN_DUNGEON_W;
    if (vW > MAX_DUNGEON_W) vW = MAX_DUNGEON_W;
    if (vW % 2 != 0) vW++;

    if (!s.initialized || s.virtualW != vW || s.virtualH != vH || s.fb.size() != static_cast<size_t>(vW) * vH) {
        s.virtualW = vW;
        s.virtualH = vH;
        s.fb.resize(static_cast<size_t>(vW) * vH);
        s.view.Resize(vW, vH);

        s.seed = static_cast<uint32_t>(Rand()) ^ (static_cast<uint32_t>(Rand()) << 15);
        s.depth = 1;
        SpawnDungeon(s);
        s.lastTick = NowMs();
        s.initialized = true;
    }

    uint64_t now = NowMs();
    uint64_t elapsed = now - s.lastTick;
    if (elapsed > 200) elapsed = 200;
    s.lastTick = now;

    float dt = elapsed > 0 ? (elapsed / 1000.0f) : 0.016f;
    if (dt > 0.05f) dt = 0.05f;

    StepDungeonSimulation(s, dt);
    RenderDungeonFrame(s);

    if (data->takesSmallPicture) {
        data->smallPicture = { s.fb.data(), s.virtualW, s.virtualH };
        return;
    }
    PresentScaledPixels(frame, 0, 0, width, height, s.fb.data(), s.virtualW, s.virtualH);
}

// Register as Screensaver ID 37
REGISTER_SCREENSAVER(
    37,
    L"Stone Dungeon",
    "dungeon",
    { "dungeon", "stone", "stonedungeon", "dungeonwalk" },
    WRAP_FRAME(RenderDungeon),
    GetDungeonSettings(),
    true
);
