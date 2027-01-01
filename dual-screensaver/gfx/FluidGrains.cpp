#include "FluidGrains.h"
#include "FluidFilm.h"
#include <algorithm>
#include <cmath>

namespace fluid {

namespace {

constexpr uint32_t GLINT = 0xFF000000u | (Byte(PAPER.x) << 16) | (Byte(PAPER.y) << 8) | Byte(PAPER.z);
constexpr float GLINT_FROM = 0.96f; // the noise from which on a part glints

double Fract(double v) { return v - std::floor(v); }

float Hash(size_t id) {
    double x = Fract(static_cast<double>(id) * 0.1031);
    double y = Fract(static_cast<double>(id) * 0.1030);
    double z = Fract(static_cast<double>(id) * 0.0973);
    const double d = x * (y + 33.33) + y * (z + 33.33) + z * (x + 33.33);
    x += d;
    y += d;
    z += d;
    return static_cast<float>(Fract((x + y) * z));
}

// The surface around a place: there, and how it changes from there to the right and down.
struct Slope {
    FluidSurface here, right, down;

    Slope(const FluidSolver& solver, float x, float y) {
        const FluidSpace& space = solver.Space();
        const float cellX = Least(Most(x / FLUID_CELL, 0.0f), static_cast<float>(space.columns) - 1.001f);
        const float cellY = Least(Most(y / FLUID_CELL, 0.0f), static_cast<float>(space.rows) - 1.001f);
        const int column = static_cast<int>(cellX);
        const int row = static_cast<int>(cellY);
        const float partX = cellX - static_cast<float>(column);
        const float partY = cellY - static_cast<float>(row);
        const FluidSurface* s = solver.Surface().data() + static_cast<size_t>(row) * space.columns + column;
        const FluidSurface above = Between(s[0], s[1], partX);
        const FluidSurface below = Between(s[space.columns], s[space.columns + 1], partX);
        here = Between(above, below, partY);
        down = Minus(below, above);
        right = Minus(Between(s[1], s[space.columns + 1], partY), Between(s[0], s[space.columns], partY));
    }

    // One of the four values of the surface, some cells away.
    Lanes At(float FluidSurface::* value, Lanes x, Lanes y) const { return Lanes(here.*value) + x * (right.*value) + y * (down.*value); }
};

} // namespace

GrainPainter::GrainPainter() : grains(FluidSolver::MostGrains()), tileOf(FluidSolver::MostGrains()) {
    for (size_t i = 0; i < turns.size(); ++i) {
        const float angle = static_cast<float>(i) * 2.3999632f;
        turns[i] = { std::cos(angle), std::sin(angle) };
    }
    for (size_t i = 0; i < sizes.size(); ++i) {
        const float noise = Hash(i % SHADES);
        const float glint = Smooth(GLINT_FROM, 1.0f, noise);
        sizes[i] = 0.46f * (noise - 0.5f) + 0.06f * glint;
        glints[i] = static_cast<uint8_t>(glint * 38.0f);
    }
}

void GrainPainter::Start(const FluidSolver& newSolver, const FluidLight& newLight, int newWidth, int newHeight) {
    solver = &newSolver;
    light = &newLight;
    width = newWidth;
    height = newHeight;
    scaleX = static_cast<float>(width) / solver->Space().width;
    scaleY = static_cast<float>(height) / solver->Space().height;
    split = std::clamp(static_cast<int>(std::lround(scaleX)), 1, MOST_SPLIT);
    for (int k = 0; k < split * split; ++k) {
        placeX[k] = static_cast<float>(k % split) - 0.5f * static_cast<float>(split - 1);
        placeY[k] = static_cast<float>(k / split) - 0.5f * static_cast<float>(split - 1);
    }

    const float columnsPerUnit = COLUMNS / solver->Space().width;
    const float stripsPerUnit = STRIPS / solver->Space().height;
    const size_t count = solver->GrainCount();
    tileStart.fill(0);
    for (size_t i = 0; i < count; ++i) {
        const FluidGrain g = solver->Grain(i);
        const int column = static_cast<int>(Least(Most(g.x * columnsPerUnit, 0.0f), COLUMNS - 1.0f));
        const int strip = static_cast<int>(Least(Most(g.y * stripsPerUnit, 0.0f), STRIPS - 1.0f));
        tileOf[i] = static_cast<uint16_t>(strip * COLUMNS + column);
        ++tileStart[tileOf[i]];
    }
    uint32_t end = 0;
    for (uint32_t& start : tileStart) start = end += start;
    for (size_t i = count; i-- > 0;) grains[--tileStart[tileOf[i]]] = { solver->Grain(i), static_cast<uint32_t>(i) };
}

template <int Split>
void GrainPainter::AddGrain(const Frame& out, int top, const Grain& g, float cover, uint32_t dim) {
    const Turn& turn = turns[g.id % turns.size()];
    const float pitch = g.pitch / static_cast<float>(Split); // of its parts, in the solver's world
    const float size = pitch * scaleX * solver->GrainSize(g.id);
    // How much the current stretches its marks.
    const float speed2 = g.vx * g.vx + g.vy * g.vy;
    const float pull = 0.24f / (12.0f + speed2);
    // Close to the edges of the picture 4x4 pixels may not fit.
    const float middleX = g.x * scaleX;
    const float middleY = g.y * scaleY;
    const float room = 2.0f * pitch * static_cast<float>(Split) * scaleX + 4.0f;
    const bool fits = speed2 * pull < MarkPainter::LEAST_STRETCH && middleX > room && middleY > room &&
                      middleX < static_cast<float>(width) - room && middleY < static_cast<float>(height) - room;

    const Slope slope(*solver, g.x, g.y);
    const float* partSizes = &sizes[FirstPart(g.id)];
    const uint8_t* partGlints = &glints[FirstPart(g.id)];
    for (int first = 0; first < Split * Split; first += Lanes::COUNT) {
        const Lanes placesX = Lanes::Load(&placeX[first]);
        const Lanes placesY = Lanes::Load(&placeY[first]);
        const Lanes offX = (placesX * turn.x - placesY * turn.y) * pitch;
        const Lanes offY = (placesX * turn.y + placesY * turn.x) * pitch;
        const Lanes cellsX = offX * (1.0f / FLUID_CELL);
        const Lanes cellsY = offY * (1.0f / FLUID_CELL);
        // The slope can lead out of the circle of directions.
        auto facing = [&](float FluidSurface::* value) { return Min(Max(slope.At(value, cellsX, cellsY), -1.0f), 1.0f); };
        const Lanes wet = Min(Max((slope.At(&FluidSurface::mass, cellsX, cellsY) - WET_FROM) * (1.0f / (WET_TO - WET_FROM)), 0.0f), 1.0f);
        if (!wet.AnyAbove(0.0f)) continue;
        const Lights lights(*light, facing(&FluidSurface::x), facing(&FluidSurface::y));

        constexpr int STEPS = MarkPainter::STEPS;
        constexpr int STEP_BITS = MarkPainter::STEP_BITS;
        const Lanes x = offX * scaleX + middleX;
        const Lanes y = offY * scaleY + (middleY - static_cast<float>(top));
        const Lanes strength = lights.Strength();
        const Lanes side = Min(Max(strength + Lanes::Load(partSizes + first), 0.13f), 1.15f) * size;
        const IntLanes covers(wet * wet * (Lanes(3.0f) - wet - wet) * (cover * 257.0f));
        const IntLanes sides(side * static_cast<float>(STEPS) + 0.5f);
        const IntLanes kind = MarkPainter::KindOf(sides);
        const IntLanes left = IntLanes(x * static_cast<float>(STEPS)) - MarkPainter::TO_LEFT;
        const IntLanes above = IntLanes(y * static_cast<float>(STEPS)) - MarkPainter::ToTop(kind);
        SmallMark marks[Lanes::COUNT];
        StoreColumns(&marks[0].at, (above >> STEP_BITS) * out.stride + (left >> STEP_BITS), lights.Opaque(),
                     MarkPainter::Stamp(sides, left & (STEPS - 1), above & (STEPS - 1)), covers);
        int kinds[Lanes::COUNT], isSmall[Lanes::COUNT], seen[Lanes::COUNT];
        kind.Store(kinds);
        (IntLanes(static_cast<int>(MarkPainter::MOST_SIDE) * STEPS + 1) > sides).Store(isSmall);
        // In a reflection the film already has the color of the grain.
        ((covers > 0) & (IntLanes(FluidLight::StrengthByte(SHINE_TO)) > (lights.colors >> 24))).Store(seen);

        for (int k = 0; k < (std::min)(Lanes::COUNT, Split * Split - first); ++k) {
            SmallMark& mark = marks[k];
            if (const uint32_t glint = partGlints[first + k]; glint > 0) {
                mark.ink = static_cast<int>(MixPixel(static_cast<uint32_t>(mark.ink), GLINT, glint));
                seen[k] = mark.cover > 0;
            }
            if (dim < 256) mark.ink = static_cast<int>(MixPixel(0, static_cast<uint32_t>(mark.ink), dim));
            // Written always but counted only when it is seen: nobody can guess which ones are.
            const int list = (first + k) * MarkPainter::KINDS + kinds[k];
            lists[list][listed[list]] = mark;
            if (fits && isSmall[k]) {
                listed[list] += seen[k];
            } else if (seen[k]) {
                float px[Lanes::COUNT], py[Lanes::COUNT], sidesPx[Lanes::COUNT];
                x.Store(px);
                y.Store(py);
                side.Store(sidesPx);
                large.push_back({ px[k], py[k], sidesPx[k], (g.vx * g.vx - g.vy * g.vy) * pull, 2.0f * g.vx * g.vy * pull,
                                  static_cast<float>(mark.cover) / 257.0f, static_cast<uint32_t>(mark.ink) });
            }
        }
    }
}

void GrainPainter::Draw(const Frame& out, int top, int strip, float cover, float opacity) {
    const uint32_t from = tileStart[static_cast<size_t>(strip) * COLUMNS];
    const uint32_t to = tileStart[static_cast<size_t>(strip + 1) * COLUMNS];
    const uint32_t dim = static_cast<uint32_t>(opacity * 256.0f + 0.5f);
    large.clear();
    listed.fill(0);
    for (int list = 0; list < split * split * MarkPainter::KINDS; ++list) {
        auto& marks = lists[list];
        if (marks.size() <= to - from) marks.resize(to - from + 1);
    }
    // The common 2x2 split fits exactly one group of four lanes.
    if (split == 2) {
        for (uint32_t n = from; n < to; ++n) AddGrain<2>(out, top, grains[n], cover, dim);
    } else if (split == 1) {
        for (uint32_t n = from; n < to; ++n) AddGrain<1>(out, top, grains[n], cover, dim);
    } else {
        for (uint32_t n = from; n < to; ++n) AddGrain<3>(out, top, grains[n], cover, dim);
    }
    for (int list = 0; list < split * split * MarkPainter::KINDS; ++list) {
        painter.Draw(out, list % MarkPainter::KINDS, lists[list].data(), listed[list]);
    }
    for (const Mark& mark : large) painter.Draw(out, mark);
}

} // namespace fluid
