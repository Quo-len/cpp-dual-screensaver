#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "BlackHoleLens.h"
#include "PixelCanvas.h"
#include "settings/BlackHoleSettings.h"
#include "Clock.h"
#include "Random.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace {

constexpr int BLACK_HOLE_ID = 52;
constexpr float PI = 3.14159265f;

constexpr float GROW_S = 2.5f;
constexpr float SWALLOW_S = 15.0f;
constexpr float COARSE_FROM = 0.22f;   // of the swallowing: from here on the desktop moves fast
constexpr float SPACE_S = 4.0f;
constexpr float COLLAPSE_S = 0.9f;
constexpr float RETURN_S = 1.4f;
constexpr float REST_S = 2.5f;
constexpr float REFRESH_S = 1.0f;      // how old the picture of the desktop around the hole may get
constexpr float COPY_TIMEOUT_S = 2.0f;
constexpr float SWALLOW_GROWTH = 1.1f; // how much the hole grows while swallowing, in its own size

enum class Phase : uint8_t { Waiting, Drift, Swallow, Space, Collapse, Return, Rest };

struct BlackHoleState {
    Phase phase = Phase::Waiting;
    float phaseTime = 0.0f;
    float time = 0.0f;
    uint64_t lastTick = 0;

    BlackHoleView view;
    float path = 0.0f; // how far along its path the hole is
    float pathX = 0, pathY = 0; // where on it the hole started

    ScreenPicture desktop;
    bool requested = false;
    float requestAge = 0.0f;

    bool ready = false;
    BlackHoleLens lens;
    int color = -1;

    SwallowState swallow;
    bool swallowStep = false;
    bool drawnAll = false;       // the whole screen shows this phase
    float drawnRadius = 0.0f;    // of the bent picture on the screen
    SwallowState drawnSwallow;
    IRect lastBox;               // what the last frame drew over the background
};

float RandomTurn() { return static_cast<float>(Rand() % 10000) / 10000.0f * 2.0f * PI; }

uint32_t Rgb(float r, float g, float b) {
    auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 255.0f)); };
    return channel(r) << 16 | channel(g) << 8 | channel(b);
}

IRect ScreenRect(const BlackHoleState& s) { return { 0, 0, s.view.width, s.view.height }; }

int ShortSide(const BlackHoleState& s) { return (std::min)(s.view.width, s.view.height); }

// Without a desktop to swallow (preview, benchmark, other systems) the hole gets a nebula.
void BuildNebula(BlackHoleState& s) {
    constexpr int PERIOD = 16;
    const std::vector<float> cells = NoiseCells(PERIOD);
    const int w = s.view.width, h = s.view.height;
    s.desktop.rect = { 0, 0, w, h };
    s.desktop.px.resize(static_cast<size_t>(w) * h);

    const int cell = std::clamp(h / 135, 2, 16);
    const int gw = w / cell + 2, gh = h / cell + 2;
    std::vector<float> light(static_cast<size_t>(gw) * gh), tint(light.size());
    for (int y = 0; y < gh; ++y) {
        for (int x = 0; x < gw; ++x) {
            // Bent by more noise, or the clouds would line up with the noise's square cells
            const float u0 = static_cast<float>(x * cell) / h * 4.0f, v0 = static_cast<float>(y * cell) / h * 4.0f;
            const float u = u0 + 1.6f * WrapNoise(cells, PERIOD, u0 * 0.9f + 5.0f, v0 * 0.9f);
            const float v = v0 + 1.6f * WrapNoise(cells, PERIOD, u0 * 0.9f, v0 * 0.9f + 8.0f);
            const float n = 0.5f * WrapNoise(cells, PERIOD, u, v) + 0.3f * WrapNoise(cells, PERIOD, u * 2.1f + 3.0f, v * 2.1f)
                          + 0.2f * WrapNoise(cells, PERIOD, u * 4.7f, v * 4.7f + 5.0f);
            light[y * gw + x] = powf(std::clamp((n - 0.28f) * 2.0f, 0.0f, 1.0f), 1.6f);
            tint[y * gw + x] = WrapNoise(cells, PERIOD, u * 0.8f + 9.0f, v * 0.8f + 2.0f);
        }
    }
    for (int y = 0; y < h; ++y) {
        const int gy = y / cell;
        const float fy = static_cast<float>(y % cell) / cell;
        for (int x = 0; x < w; ++x) {
            const int gx = x / cell;
            const float fx = static_cast<float>(x % cell) / cell;
            auto mix = [&](const std::vector<float>& g) {
                const float* p = g.data() + gy * gw + gx;
                return (p[0] * (1 - fx) + p[1] * fx) * (1 - fy) + (p[gw] * (1 - fx) + p[gw + 1] * fx) * fy;
            };
            const float l = mix(light), t = mix(tint);
            const uint32_t star = s.lens.Star(x, y);
            s.desktop.px[static_cast<size_t>(y) * w + x] =
                Rgb(((star >> 16) & 0xFF) + l * (60.0f + 170.0f * t), ((star >> 8) & 0xFF) + l * (50.0f + 50.0f * (1 - t)),
                    (star & 0xFF) + l * (210.0f - 60.0f * t));
        }
    }
}

void SetPhase(BlackHoleState& s, Phase phase) {
    s.phase = phase;
    s.phaseTime = 0.0f;
    s.drawnAll = false;
}

float FullRadius(const BlackHoleState& s) { return 0.062f * g_BlackHoleSize * ShortSide(s); }

// Keeps the picture of the desktop fresh. Returns whether one that covers `need` is there. New
// ones cover `ask`, which leaves the hole room to move until the next arrives.
bool UpdateDesktop(BlackHoleState& s, ScreenData& data, const IRect& need, const IRect& ask, float dt) {
    if (!data.canCopyDesktop) {
        if (s.desktop.px.empty()) BuildNebula(s);
        return true;
    }
    s.requestAge += dt;
    for (ScreenData::DesktopCopy& copy : data.desktopCopies) {
        s.desktop.rect = copy.rect;
        s.desktop.px = std::move(copy.px);
        s.requested = false;
    }
    data.desktopCopies.clear();
    const bool covered = s.desktop.Covers(need);
    if (s.requested ? s.requestAge > COPY_TIMEOUT_S : !covered || s.requestAge > REFRESH_S) {
        data.desktopCopyRequests.push_back(ask);
        s.requested = true;
        s.requestAge = 0.0f;
    }
    return covered;
}

void MoveHole(BlackHoleState& s, float dt) {
    s.path += dt * 0.16f * g_BlackHoleSpeed;
    s.view.cx = s.view.width * (0.5f + 0.30f * sinf(s.path + s.pathX));
    s.view.cy = s.view.height * (0.5f + 0.26f * sinf(s.path * 1.31f + s.pathY));
}

// The desktop is gone once `t` is 1.
void SwallowTo(BlackHoleState& s, float t) {
    s.view.radius = FullRadius(s) * (1.0f + SWALLOW_GROWTH * SmoothStep01(t));
    const float far = s.view.FarCorner();
    s.swallow.reach = s.view.LensReach() + far * 2.0f * SmoothStep01(t * 3.0f);
    s.swallow.pull = (far * 1.05f + 3.6f * s.view.radius) * t * t;
    s.swallow.spin = 5.0f * t * t;
    s.lens.SetCoarse(t > COARSE_FROM && t < 1.0f ? &s.desktop : nullptr);
}

void Advance(BlackHoleState& s, ScreenData& data, float dt) {
    s.time += dt;
    s.phaseTime += dt;

    switch (s.phase) {
    case Phase::Waiting:
    case Phase::Drift: {
        MoveHole(s, dt);
        const IRect screen = ScreenRect(s);
        const float lens = FullRadius(s) * BlackHoleView::LENS_REACH;
        const bool hungry = s.phase == Phase::Drift && g_BlackHoleSwallow && s.phaseTime >= g_BlackHoleInterval;
        const bool covered = hungry ? UpdateDesktop(s, data, screen, screen, dt)
                                    : UpdateDesktop(s, data, s.view.BoxAround(lens), s.view.BoxAround(lens + 0.15f * ShortSide(s)), dt);
        if (s.phase == Phase::Waiting) {
            if (covered) SetPhase(s, Phase::Drift);
            break;
        }
        s.view.radius = FullRadius(s) * SmoothStep01(s.phaseTime / GROW_S);
        if (hungry && covered) {
            SetPhase(s, Phase::Swallow);
            SwallowTo(s, 0.0f);
        }
        break;
    }
    case Phase::Swallow:
        // The whole screen moves, so that part advances every second frame; the disk always does.
        s.swallowStep = !s.swallowStep;
        if (s.swallowStep) SwallowTo(s, s.phaseTime / SWALLOW_S);
        if (s.phaseTime >= SWALLOW_S) {
            SetPhase(s, Phase::Space);
            SwallowTo(s, 1.0f);
        }
        break;
    case Phase::Space:
        if (s.phaseTime >= SPACE_S) SetPhase(s, Phase::Collapse);
        break;
    case Phase::Collapse:
        s.view.radius = FullRadius(s) * (1.0f + SWALLOW_GROWTH) * (1.0f - SmoothStep01(s.phaseTime / (COLLAPSE_S * 0.45f)));
        if (s.phaseTime >= COLLAPSE_S) SetPhase(s, Phase::Return);
        break;
    case Phase::Return:
        if (s.phaseTime >= RETURN_S) SetPhase(s, Phase::Rest);
        break;
    case Phase::Rest:
        if (s.phaseTime >= REST_S) {
            if (data.canCopyDesktop) s.desktop = {};
            s.pathX = RandomTurn();
            s.pathY = RandomTurn();
            SetPhase(s, Phase::Waiting);
        }
        break;
    }
}

// Shows `r` as if there were no hole: see-through over a desktop, the nebula otherwise.
void DrawUntouched(const Frame& f, const BlackHoleState& s, const IRect& r, bool overDesktop) {
    if (overDesktop) {
        ClearFrame(f, r);
        return;
    }
    for (int y = r.top; y < r.bottom; ++y) {
        const uint32_t* src = s.desktop.px.data() + static_cast<size_t>(y) * s.view.width;
        uint32_t* dst = f.Row(y);
        for (int x = r.left; x < r.right; ++x) dst[x] = 0xFF000000u | src[x];
    }
}

// Reports the part that changes in this frame: `box` and what the last frame drew, or
// everything when the background has to be drawn again.
IRect ChangedArea(BlackHoleState& s, ScreenData& data, const IRect& box) {
    IRect area = ScreenRect(s);
    if (s.drawnAll && !data.fullRedraw) {
        area = UnionRects(box, s.lastBox);
        data.MarkClean();
        data.MarkDirty(area);
    }
    s.lastBox = box;
    s.drawnAll = true;
    return area;
}

float DiskStrength(const BlackHoleState& s) { return SmoothStep01(s.view.radius / FullRadius(s)); }

void DrawDrift(const Frame& f, BlackHoleState& s, ScreenData& data, bool overDesktop) {
    const bool visible = s.phase == Phase::Drift && s.view.radius >= 1.0f;
    const IRect area = ChangedArea(s, data, visible ? s.view.LensBox() : IRect{});
    if (!visible) {
        DrawUntouched(f, s, area, overDesktop);
        return;
    }
    // DrawBent overwrites the inscribed square, including the alpha at the lens edge.
    const float half = s.view.LensReach() * 0.70f;
    const int left = std::clamp(static_cast<int>(s.view.cx - half) + 1, area.left, area.right);
    const int right = std::clamp(static_cast<int>(s.view.cx + half), left, area.right);
    const int top = std::clamp(static_cast<int>(s.view.cy - half) + 1, area.top, area.bottom);
    const int bottom = std::clamp(static_cast<int>(s.view.cy + half), top, area.bottom);
    DrawUntouched(f, s, { area.left, area.top, area.right, top }, overDesktop);
    DrawUntouched(f, s, { area.left, top, left, bottom }, overDesktop);
    DrawUntouched(f, s, { right, top, area.right, bottom }, overDesktop);
    DrawUntouched(f, s, { area.left, bottom, area.right, area.bottom }, overDesktop);
    s.lens.DrawBent(f, s.view, s.desktop, overDesktop);
    s.lens.DrawHole(f, s.view, DiskStrength(s), s.time, false);
}

// On the grid of DrawSwallowed, so a part drawn alone gets the same pixels as the whole.
IRect OnGrid(const BlackHoleState& s, const IRect& r) {
    constexpr int LAST = BlackHoleLens::GRID - 1;
    return IntersectRects({ r.left & ~LAST, r.top & ~LAST, (r.right + LAST) & ~LAST, (r.bottom + LAST) & ~LAST }, ScreenRect(s));
}

void DrawSwallow(const Frame& f, BlackHoleState& s, ScreenData& data) {
    IRect area = ScreenRect(s);
    if (s.drawnAll && !data.fullRedraw) {
        data.MarkClean();
        if (s.swallow == s.drawnSwallow && s.view.radius == s.drawnRadius) {
            data.MarkDirty(s.view.DiskBox());
            s.lens.TurnDisk(f, s.view, DiskStrength(s), s.time);
            return;
        }
        area = OnGrid(s, UnionRects(s.lastBox, s.view.LensBox()));
        data.MarkDirty(area);
    }
    s.lastBox = s.lens.DrawSwallowed(f, s.view, s.desktop, s.swallow, area);
    s.lens.DrawHole(f, s.view, DiskStrength(s), s.time, true);
    s.drawnAll = true;
    s.drawnSwallow = s.swallow;
    s.drawnRadius = s.view.radius;
}

void DrawCollapse(const Frame& f, BlackHoleState& s, ScreenData& data) {
    const float t = s.phaseTime / COLLAPSE_S;
    const float glow = (0.05f + 0.75f * t) * ShortSide(s);
    const IRect box = OnGrid(s, UnionRects(s.view.LensBox(), s.view.BoxAround(glow)));
    s.lens.DrawSwallowed(f, s.view, {}, s.swallow, ChangedArea(s, data, box));
    s.lens.DrawHole(f, s.view, DiskStrength(s), s.time, false);
    s.lens.AddGlow(f, s.view, 0.0f, glow, 2.2f * SmoothStep01((t - 0.25f) * 4.0f) * (1.0f - SmoothStep01((t - 0.6f) * 2.5f) * 0.6f));
}

// A ring of light runs outward and leaves the untouched desktop behind.
void DrawReturn(const Frame& f, BlackHoleState& s, ScreenData& data, bool overDesktop) {
    const float t = s.phaseTime / RETURN_S;
    const float wave = s.view.FarCorner() * 1.1f * t * t;
    const float width = 0.10f * ShortSide(s);
    const IRect area = ChangedArea(s, data, s.view.BoxAround(wave + width));
    s.lens.DrawStars(f, area);
    for (int y = area.top; y < area.bottom; ++y) {
        const float dy = y - s.view.cy;
        if (wave * wave <= dy * dy) continue;
        const float half = sqrtf(wave * wave - dy * dy);
        DrawUntouched(f, s, { (std::max)(0, static_cast<int>(s.view.cx - half)), y,
                              (std::min)(s.view.width, static_cast<int>(s.view.cx + half) + 1), y + 1 }, overDesktop);
    }
    s.lens.AddGlow(f, s.view, (std::max)(wave, 0.01f), width, 1.0f - 0.6f * t);
}

} // namespace

void RenderBlackHole(const Frame& frame, ScreenData* data) {
    if (frame.width <= 0 || frame.height <= 0) return;
    auto& s = data->GetCustomState<BlackHoleState>(BLACK_HOLE_ID);
    const uint64_t now = NowMs();
    if (!s.ready) {
        s.lens.Build();
        s.pathX = RandomTurn();
        s.pathY = RandomTurn();
        s.ready = true;
    }
    if (s.color != g_BlackHoleColor) {
        s.color = g_BlackHoleColor;
        s.lens.SetColor(s.color);
    }
    if (s.view.width != frame.width || s.view.height != frame.height) {
        s.view = { frame.width, frame.height };
        s.desktop = {};
        s.requested = false;
        s.lastTick = now;
        SetPhase(s, Phase::Waiting);
    }
    const float dt = static_cast<float>((std::min<uint64_t>)(now - s.lastTick, 100)) / 1000.0f;
    s.lastTick = now;
    Advance(s, *data, dt);

    const bool overDesktop = data->canCopyDesktop;
    switch (s.phase) {
    case Phase::Waiting:
    case Phase::Drift:
    case Phase::Rest:
        DrawDrift(frame, s, *data, overDesktop);
        break;
    case Phase::Swallow:
    case Phase::Space:
        DrawSwallow(frame, s, *data);
        break;
    case Phase::Collapse:
        DrawCollapse(frame, s, *data);
        break;
    case Phase::Return:
        DrawReturn(frame, s, *data, overDesktop);
        break;
    }
}

REGISTER_SCREENSAVER(BLACK_HOLE_ID, L"Black Hole", "blackhole", { "blackhole", "hole", "gargantua" }, WRAP_FRAME(RenderBlackHole),
    GetBlackHoleSettings(), true, true);
