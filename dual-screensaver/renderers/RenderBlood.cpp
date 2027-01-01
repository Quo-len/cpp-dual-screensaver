#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Overlay.h"
#include "PixelCanvas.h"
#include "Clock.h"
#include "FluidFilm.h"
#include "FluidGrains.h"
#include "FluidLight.h"
#include "FluidSolver.h"
#include "Random.h"
#include "settings/BloodSettings.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

// A glossy liquid that flows over the desktop: a film (gfx/FluidFilm.h) with fine grains on it
// (gfx/FluidGrains.h), both lit by gfx/FluidLight.h and moved by utils/FluidSolver.h.

using namespace fluid;

namespace {

constexpr int BLOOD_ID = 51;
constexpr float LEAST_OPEN = 0.08f; // with less room than this between windows it ignores them
constexpr float STEP_PER_MS = 0.033f;
constexpr int BANDS = 8;
constexpr int SETTLE_PER_FRAME = 5; // about the work of a usual frame

constexpr Vec3 kTints[BLOOD_COLOR_COUNT] = {
    { 0.97f, 0.037f, 0.114f }, { 0.52f, 0.012f, 0.045f }, { 0.07f, 0.075f, 0.1f }, { 0.22f, 0.85f, 0.08f },
    { 0.05f, 0.2f, 0.95f }, { 0.52f, 0.08f, 0.9f }, { 1.0f, 0.6f, 0.06f }
};

struct BloodState {
    int settleLeft = FluidSolver::SETTLE_STEPS; // the fluid is shown once it is 0
    std::unique_ptr<FluidSolver> solver;
    GrainPainter grains;
    FluidLight light;
    FluidFilm film;
    std::vector<IRect> boxes;     // windows it flows around, cut out of the picture
    bool avoidsWindows = false;
    int desktopVersion = -1;
    int width = 0;                // of the picture; large screens show it at `zoom` times the size
    int height = 0;
    int zoom = 1;
    int frameWidth = 0;
    int frameHeight = 0;
    uint64_t lastTick = 0;
    float splashIn = 0.0f;        // seconds
    // Only when `zoom` is 2: some rows of the picture, and one on its way to the frame.
    std::vector<uint32_t> strip;
    std::vector<uint32_t> mean;
    std::vector<uint32_t> wide;
};

float Rand01() { return static_cast<float>(Rand()) / static_cast<float>(DS_RAND_MAX); }

FluidSpace MakeSpace(BloodState& s, const ScreenData& data) {
    s.boxes.clear();
    if (s.avoidsWindows) {
        s.boxes = data.desktopWindows;
        const int floorY = data.FloorY(s.frameHeight, true);
        if (floorY < s.frameHeight) s.boxes.push_back({ 0, floorY, s.frameWidth, s.frameHeight });
    }
    std::vector<FluidBox> walls;
    for (const IRect& b : s.boxes) {
        walls.push_back({ static_cast<float>(b.left), static_cast<float>(b.top),
                          static_cast<float>(b.right), static_cast<float>(b.bottom) });
    }
    FluidSpace space = CreateFluidSpace(s.frameWidth, s.frameHeight, walls);
    if (space.open >= LEAST_OPEN || walls.empty()) return space;
    s.boxes.clear();
    return CreateFluidSpace(s.frameWidth, s.frameHeight, {});
}

void Resize(BloodState& s, const FluidSpace& space) {
    s.zoom = s.frameWidth / space.columns >= 16 ? 2 : 1;
    s.width = (s.frameWidth + s.zoom - 1) / s.zoom;
    s.height = (s.frameHeight + s.zoom - 1) / s.zoom;
    s.film.Resize(s.width, s.height, space.columns, space.rows);
    const int rows = s.height / GrainPainter::STRIPS + 1 + 2 * FluidFilm::GRAIN_REACH + FluidFilm::MOST_AHEAD;
    s.strip.assign(s.zoom == 1 ? 0 : static_cast<size_t>(s.width) * rows, 0);
    s.mean.assign(s.zoom == 1 ? 0 : static_cast<size_t>(s.width) + 1, 0);
    s.wide.assign(2 * s.mean.size(), 0);
}

float SplashDelay() {
    return 60.0f / static_cast<float>((std::max)(g_BloodSplashes, 1)) * (0.5f + Rand01());
}

void Advance(BloodState& s, float ms) {
    FluidSolver& solver = *s.solver;
    solver.SetAmount(static_cast<float>(g_BloodAmount) / 100.0f);

    if (g_BloodSplashes > 0 && solver.DropCount() > 0) {
        s.splashIn = (std::min)(s.splashIn, 90.0f / static_cast<float>(g_BloodSplashes)) - ms / 1000.0f;
        if (s.splashIn <= 0.0f) {
            const int drop = Rand() % solver.DropCount();
            solver.Splash(solver.DropX(drop), solver.DropY(drop));
            s.splashIn = SplashDelay();
        }
    }

    if (ms <= 0.0f) return;
    solver.Advance(ms * STEP_PER_MS * g_BloodSpeed, g_BloodFlow);
    solver.UpdateSurface();
}

// Shows the rows from `from` to `to` of the picture at twice the size, with means in between.
// `strip` begins with row `top`.
void ShowDoubled(BloodState& s, const Frame& frame, const Frame& strip, int top, int from, int to) {
    for (int y = from; y < to; ++y) {
        const uint32_t* row = strip.Row(y - top);
        const uint32_t* next = y + 1 < s.height ? strip.Row(y + 1 - top) : row;
        for (const Extent& e : s.film.Changed(y)) {
            const int count = e.to - e.from;
            const bool atEdge = e.to == s.width; // the last column has no neighbor
            auto show = [&](const uint32_t* px, int frameY) {
                if (frameY >= frame.height) return;
                Widen(s.wide.data(), px, atEdge ? count - 1 : count);
                if (atEdge) s.wide[2 * static_cast<size_t>(count) - 2] = s.wide[2 * static_cast<size_t>(count) - 1] = px[count - 1];
                std::copy_n(s.wide.data(), (std::min)(2 * count, frame.width - 2 * e.from), frame.Row(frameY) + 2 * e.from);
            };
            show(row + e.from, 2 * y);
            MeanRow(s.mean.data(), row + e.from, next + e.from, atEdge ? count : count + 1);
            show(s.mean.data(), 2 * y + 1);
        }
    }
}

// Clears what was drawn where windows are.
void CutBoxes(const BloodState& s, const Frame& frame) {
    for (const IRect& box : s.boxes) {
        const IRect part = IntersectRects(box, frame.Bounds());
        for (int y = part.top; y < part.bottom; ++y) {
            for (const Extent& e : s.film.Changed(y / s.zoom)) {
                const int from = (std::max)(e.from * s.zoom, part.left);
                const int to = (std::min)(e.to * s.zoom, part.right);
                if (from < to) std::fill(frame.Row(y) + from, frame.Row(y) + to, 0u);
            }
        }
    }
}

// Goes down the picture strip by strip, so that the grains find the film they go on still in the
// processor's cache.
void DrawFluid(BloodState& s, const Frame& frame, float opacity) {
    constexpr int margin = FluidFilm::GRAIN_REACH;
    constexpr int STRIPS = GrainPainter::STRIPS;
    s.film.Start(s.solver->Surface().data(), s.light, opacity);
    if (g_BloodGrain > 0.0f) s.grains.Start(*s.solver, s.light, s.width, s.height);

    const bool doubled = s.zoom == 2;
    const Frame out = doubled ? Frame{ s.strip.data(), s.width, static_cast<int>(s.strip.size()) / s.width, s.width } : frame;
    int top = 0; // the row of the picture with which `out` begins
    for (int k = 0; k < STRIPS; ++k) {
        const int end = s.height * (k + 1) / STRIPS;
        const int filmTo = s.film.Draw(out, top, (std::min)(end + margin, s.height));
        if (g_BloodGrain > 0.0f) s.grains.Draw(out, top, k, g_BloodGrain, opacity);
        if (!doubled) continue;

        // The grains of the next strips can still reach the last rows, so these stay.
        const int shownTo = k + 1 < STRIPS ? (std::max)(end - margin, top) : s.height;
        ShowDoubled(s, frame, out, top, top, shownTo);
        for (int y = shownTo; y < filmTo; ++y) {
            const uint32_t* from = out.Row(y - top);
            uint32_t* to = out.Row(y - shownTo);
            s.film.EachWritten(y, [&](const Extent& e) { std::copy(from + e.from, from + e.to, to + e.from); });
        }
        top = shownTo;
    }
    CutBoxes(s, frame);
}

// Reports what changed as a few rectangles, one for each band of rows.
void MarkChanged(const BloodState& s, ScreenData& data) {
    for (int band = 0; band < BANDS; ++band) {
        IRect all;
        for (int y = s.height * band / BANDS; y < s.height * (band + 1) / BANDS; ++y) {
            const Extents& changed = s.film.Changed(y);
            if (!changed.empty()) all = UnionRects(all, { changed.front().from, y, changed.back().to, y + 1 });
        }
        data.MarkDirty(IntersectRects({ all.left * s.zoom, all.top * s.zoom, all.right * s.zoom, all.bottom * s.zoom },
                                      { 0, 0, s.frameWidth, s.frameHeight }));
    }
}

} // namespace

void RenderBlood(const Frame& frame, ScreenData* data) {
    if (!data || frame.width <= 0 || frame.height <= 0) return;
    auto& s = data->GetCustomState<BloodState>(BLOOD_ID);
    const uint64_t now = NowMs();

    bool created = false;
    const bool resized = s.frameWidth != frame.width || s.frameHeight != frame.height;
    const bool moved = g_BloodAvoidWindows && s.desktopVersion != data->desktopPlatformsVersion;
    if (resized || moved || s.avoidsWindows != g_BloodAvoidWindows) {
        s.frameWidth = frame.width;
        s.frameHeight = frame.height;
        s.avoidsWindows = g_BloodAvoidWindows;
        s.desktopVersion = data->desktopPlatformsVersion;
        FluidSpace space = MakeSpace(s, *data);
        if (resized) Resize(s, space);
        if (s.solver) {
            s.solver->SetSpace(std::move(space));
        } else {
            s.solver = std::make_unique<FluidSolver>(std::move(space), static_cast<float>(g_BloodAmount) / 100.0f);
            s.splashIn = SplashDelay();
            created = true;
        }
        s.solver->UpdateSurface();
    }

    if (s.settleLeft > 0) {
        // Creating the fluid is enough work for its first frame.
        if (!created) {
            const int steps = (std::min)(s.settleLeft, SETTLE_PER_FRAME);
            s.solver->Settle(steps);
            s.settleLeft -= steps;
            if (s.settleLeft == 0) s.solver->UpdateSurface();
        }
        s.lastTick = now;
        if (data->fullRedraw) ClearFrame(frame, frame.Bounds());
        else data->MarkClean();
        return;
    }

    // After a stall it goes on slowly instead of jumping.
    const float ms = static_cast<float>((std::min)(now - s.lastTick, uint64_t{ 66 }));
    s.lastTick = now;
    Advance(s, ms);

    s.light.Update(kTints[std::clamp(g_BloodColor, 0, BLOOD_COLOR_COUNT - 1)], g_BloodGloss, g_BloodGrain);
    const float opacity = static_cast<float>(g_BloodOpacity) / 100.0f;
    if (data->fullRedraw) {
        ClearFrame(frame, frame.Bounds());
        s.film.Forget();
    } else {
        data->MarkClean();
    }
    DrawFluid(s, frame, opacity);
    MarkChanged(s, *data);
}

REGISTER_SCREENSAVER(
    BLOOD_ID,
    L"Blood",
    "blood",
    { "fluid", "ink", "liquid" },
    WRAP_FRAME(RenderBlood),
    GetBloodSettings(),
    true,
    true
);
