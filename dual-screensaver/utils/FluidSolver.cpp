#include "FluidSolver.h"
#include "Random.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr int USUAL_DROPS = 2048;
constexpr int MOST_DROPS = static_cast<int>(USUAL_DROPS * FluidSolver::MOST_AMOUNT);
constexpr int MOST_GRAINS = MOST_DROPS * FLUID_GRAINS_PER_DROP;

// The first drops are loose ones, in small groups that wander over the screen.
constexpr int SPRAY = 64;
constexpr int SPRAY_GROUPS = 12;
// So much fluid for each part of the screen that is open.
constexpr float FILL = 1.5f;
constexpr float LEAST_FILL = 0.25f;
constexpr float MOST_STEP = 1.2f;
// The grains spread out only this often, and just follow their drops in between.
constexpr float SPREAD_EVERY = 1.5f;
constexpr float MOST_SPREAD = 2.0f;
constexpr int GROWTH = 8;
constexpr int FADE = 32;
// Passes that make the surface smooth, from coarse to fine.
constexpr int SMOOTHING[] = { 8, 8, 8, 8, 8, 6, 5, 4, 3, 3, 2, 2, 1, 1 };
constexpr float TURN = 2.3999632f;
constexpr float QUARTER = 1.570796f;
// The currents start anywhere in this time, long enough that no two starts look alike.
constexpr double LONGEST_PAST = 10000.0;
constexpr float POUR_SPREAD = 0.7f; // how far from the middle of a pocket it starts, as a share of its room

const float REACH = std::sqrt(270000.0f / USUAL_DROPS); // of a drop
const float GRAIN_REACH = std::sqrt(90000.0f / (USUAL_DROPS * FLUID_GRAINS_PER_DROP));

// floor() for values that fit an int, without the library call.
inline int Floor(float v) {
    const int i = static_cast<int>(v);
    return i - (v < static_cast<float>(i) ? 1 : 0);
}

// Almost a sine, but faster.
inline float Wave(float angle) {
    const float turns = angle * 0.15915494f + 0.5f;
    const float part = turns - static_cast<float>(Floor(turns)) - 0.5f;
    const float s = part * (8.0f - 16.0f * std::fabs(part));
    return s * (0.775f + 0.225f * std::fabs(s));
}

// An angle that grows with time, kept small so it stays exact after days.
inline float Phase(double angle) { return static_cast<float>(std::fmod(angle, 6.283185307179586)); }

float Rand01() { return static_cast<float>(Rand()) / static_cast<float>(DS_RAND_MAX); }

} // namespace

FluidSolver::FluidSolver(FluidSpace newSpace, float newAmount)
    : space(std::move(newSpace)), amount(std::clamp(newAmount, 0.0f, MOST_AMOUNT)) {
    for (auto* v : { &x, &y, &vx, &vy, &ax, &ay }) v->assign(MOST_DROPS, 0.0f);
    for (auto* v : { &nearVx, &nearVy, &pressure, &tension }) v->assign(MOST_DROPS + Lanes::COUNT, 0.0f);
    offsets.assign(MOST_GRAINS, {});
    time = LONGEST_PAST * Rand01();
    side = Rand() % 2 == 0 ? 1.0f : -1.0f;
    Prepare();
    if (target > 0) Pour();
}

void FluidSolver::SetSpace(FluidSpace newSpace) {
    const float sx = newSpace.width / space.width;
    const float sy = newSpace.height / space.height;
    for (int i = 0; i < count; ++i) {
        x[i] = std::clamp(x[i] * sx, FLUID_EDGE, newSpace.width - FLUID_EDGE);
        y[i] = std::clamp(y[i] * sy, FLUID_EDGE, newSpace.height - FLUID_EDGE);
    }
    space = std::move(newSpace);
    Prepare();
}

void FluidSolver::SetAmount(float newAmount) {
    newAmount = std::clamp(newAmount, 0.0f, MOST_AMOUNT);
    if (newAmount == amount) return;
    amount = newAmount;
    SetTarget();
}

size_t FluidSolver::MostGrains() { return MOST_GRAINS; }

float FluidSolver::GrainSize(size_t grain) const {
    if (grain < static_cast<size_t>(target) * FLUID_GRAINS_PER_DROP) return 1.0f;
    const float left = static_cast<float>(edge * FLUID_GRAINS_PER_DROP) - static_cast<float>(grain);
    const float t = std::clamp(left / (FADE * FLUID_GRAINS_PER_DROP), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

void FluidSolver::Prepare() {
    const size_t size = static_cast<size_t>(space.columns) * space.rows;
    mass.assign(size, 0.0f);
    field.assign(size, 0.0f);
    other.assign(size, 0.0f);
    surface.assign(size, {});
    shaped.assign(size / BLOCK + 1, 0);
    // It gets flat at the boxes, whatever the drops do.
    room.resize(size);
    for (size_t i = 0; i < size; ++i) room[i] = std::clamp(space.distance[i] / (1.5f * FLUID_CELL), 0.0f, 1.0f);
    dropGrid.Resize(space.width, space.height, REACH, MOST_DROPS);
    grainGrid.Resize(space.width, space.height, GRAIN_REACH, MOST_GRAINS);
    ShareGroups();
    SetTarget();
}

void FluidSolver::SetTarget() {
    const float fill = space.pockets.empty() ? 0.0f : std::clamp(space.open * FILL, LEAST_FILL, 1.0f);
    target = static_cast<int>(USUAL_DROPS * fill * amount);
    edge = count > target ? count + FADE : target;
}

// Wide pockets get more groups.
void FluidSolver::ShareGroups() {
    groupPockets.clear();
    float all = 0.0f;
    for (const FluidPocket& pocket : space.pockets) all += pocket.room;
    float sum = 0.0f;
    for (size_t i = 0; i < space.pockets.size(); ++i) {
        sum += space.pockets[i].room;
        const size_t upTo = static_cast<size_t>(std::lround(sum / all * GROUPS));
        while (groupPockets.size() < upTo) groupPockets.push_back(static_cast<int>(i));
    }
}

void FluidSolver::FindPockets() {
    pocketOf.fill(nullptr);
    if (groupPockets.empty()) return;
    for (size_t i = 0; i < pocketOf.size(); ++i) {
        const double turn = time / 6.0 + static_cast<double>(i) / GROUPS;
        const size_t group = (i + static_cast<size_t>(turn)) % groupPockets.size();
        pocketOf[i] = &space.pockets[static_cast<size_t>(groupPockets[group])];
    }
}

void FluidSolver::Pour() {
    count = target;
    FindPockets();
    std::array<FluidPoint, GROUPS> middles;
    for (size_t i = 0; i < middles.size(); ++i) {
        const float angle = 4.0f * QUARTER * Rand01();
        const float away = pocketOf[i]->room * POUR_SPREAD * std::sqrt(Rand01());
        middles[i] = { pocketOf[i]->x + away * Wave(angle), pocketOf[i]->y + away * Wave(angle + QUARTER) };
    }
    for (int i = 0; i < count; ++i) {
        const FluidPoint& middle = middles[static_cast<size_t>(i % GROUPS)];
        const float angle = static_cast<float>(i) * TURN;
        const float radius = 5.2f * std::sqrt(static_cast<float>(i / GROUPS) + 0.5f);
        x[i] = std::clamp(middle.x + radius * Wave(angle), FLUID_EDGE, space.width - FLUID_EDGE);
        y[i] = std::clamp(middle.y + radius * Wave(angle + QUARTER), FLUID_EDGE, space.height - FLUID_EDGE);
        LeaveWalls(i, FLUID_FAR);
    }
    SeedGrains(0, count);
    Carry(SPREAD_EVERY);
}

void FluidSolver::Settle(int steps) {
    for (int i = 0; i < steps; ++i) Advance(1.1f, 1.0f);
}

void FluidSolver::SeedGrains(int from, int to) {
    const float radius = REACH * 0.16f;
    for (int i = from * FLUID_GRAINS_PER_DROP; i < to * FLUID_GRAINS_PER_DROP; ++i) {
        const float angle = static_cast<float>(i) * TURN;
        offsets[i] = { radius * Wave(angle), radius * Wave(angle + QUARTER), 0.0f, 0.0f, GRAIN_REACH };
    }
}

void FluidSolver::Advance(float span, float flow) {
    const int steps = static_cast<int>(std::ceil(span / MOST_STEP));
    if (steps <= 0) return;
    for (int i = 0; i < steps; ++i) Step(span / static_cast<float>(steps), flow);
    Carry(span);
}

void FluidSolver::Step(float dt, float flow) {
    ChangeCount();
    FindPockets();
    const int spray = (std::min)(SPRAY, count);
    ShareMomentum(0, spray);
    ShareMomentum(spray, count);
    Wander(spray, flow);
    Drift(dt, flow);
    time += dt / 60.0;
}

void FluidSolver::ChangeCount() {
    if (edge > target) {
        edge = (std::max)(edge - 4, target);
        count = (std::min)(count, edge);
    } else if (count < target) {
        const int from = count;
        count = (std::min)(from + GROWTH, target);
        // New drops come out of others, and the pressure moves them apart.
        for (int i = from; i < count; ++i) {
            const int source = from > SPRAY ? SPRAY + (i * 577) % (from - SPRAY) : (std::max)(from - 1, 0);
            const float angle = static_cast<float>(i) * TURN;
            const float px = from > 0 ? x[source] : space.pockets[0].x;
            const float py = from > 0 ? y[source] : space.pockets[0].y;
            x[i] = std::clamp(px + Wave(angle), FLUID_EDGE, space.width - FLUID_EDGE);
            y[i] = std::clamp(py + Wave(angle + QUARTER), FLUID_EDGE, space.height - FLUID_EDGE);
            vx[i] = from > 0 ? vx[source] : 0.0f;
            vy[i] = from > 0 ? vy[source] : 0.0f;
        }
        SeedGrains(from, count);
        edge = target;
    }
}

// The drops push each other apart when they are close, and hold together when they are not.
void FluidSolver::ShareMomentum(int from, int to) {
    dropGrid.Sort(to - from, [&](int i) { return FluidPoint{ x[from + i], y[from + i] }; });
    const float* px = dropGrid.X();
    const float* py = dropGrid.Y();
    // How close the points from j on are: 1 at the same place, 0 at the end of the reach.
    auto closeness = [](Lanes distance, Lanes real) { return Max(Lanes(1.0f) - distance * (1.0f / REACH), 0.0f) * real; };
    auto length = [](Lanes dx, Lanes dy) { return Sqrt(dx * dx + dy * dy + 0.00001f); };

    for (int n = 0; n < to - from; ++n) {
        const uint32_t i = from + dropGrid.At(n);
        nearVx[n] = vx[i];
        nearVy[n] = vy[i];
        Lanes sum2 = 0.0f;
        Lanes sum3 = 0.0f;
        dropGrid.EachNear(n, [&](int j, Lanes real) {
            const Lanes q = closeness(length(Lanes(px[n]) - Lanes::Load(px + j), Lanes(py[n]) - Lanes::Load(py + j)), real);
            sum2 = sum2 + q * q;
            sum3 = sum3 + q * q * q;
        });
        // Without the drop itself. Below 0 the pressure holds the surface together.
        pressure[n] = (sum2.Sum() - 1.0f - 2.68f) * 0.35f;
        tension[n] = (sum3.Sum() - 1.0f) * 0.46f;
    }
    for (int n = 0; n < to - from; ++n) {
        Lanes sumX = 0.0f;
        Lanes sumY = 0.0f;
        dropGrid.EachNear(n, [&](int j, Lanes real) {
            const Lanes dx = Lanes(px[n]) - Lanes::Load(px + j);
            const Lanes dy = Lanes(py[n]) - Lanes::Load(py + j);
            const Lanes d = length(dx, dy);
            const Lanes q = closeness(d, real);
            const Lanes push = q * (Lanes(pressure[n]) + Lanes::Load(&pressure[j]) + q * (Lanes(tension[n]) + Lanes::Load(&tension[j]))) / d;
            const Lanes mix = q * q * 0.16f;
            sumX = sumX + dx * push + (Lanes::Load(&nearVx[j]) - nearVx[n]) * mix;
            sumY = sumY + dy * push + (Lanes::Load(&nearVy[j]) - nearVy[n]) * mix;
        });
        const uint32_t i = from + dropGrid.At(n);
        ax[i] = sumX.Sum();
        ay[i] = sumY.Sum();
    }
}

void FluidSolver::Wander(int spray, float flow) {
    for (int j = 0; j < SPRAY_GROUPS; ++j) {
        const float n = static_cast<float>(j);
        const float phase = n * 2.4f + Phase(time * (0.16 + 0.08 * Wave(n * 7.92f)));
        const float wide = 0.62f + 0.28f * Wave(n * 4.05f + Phase(time * 0.51));
        const float high = 0.62f + 0.26f * Wave(n * 1.33f + Phase(time * 0.72));
        const float goalX = space.width / 2.0f * (1.0f + wide * Wave(phase));
        const float goalY = space.height / 2.0f * (1.0f + high * Wave(phase + 1.57f));
        const int end = (std::min)(SPRAY * (j + 1) * (j + 1) / 144, spray);
        for (int i = SPRAY * j * j / 144; i < end; ++i) {
            ax[i] += std::clamp(goalX - x[i], -60.0f, 60.0f) * 0.0038f * flow;
            ay[i] += std::clamp(goalY - y[i], -60.0f, 60.0f) * 0.0038f * flow;
        }
    }
}

// Tides move the fluid inside of a pocket, and the ways lead it to the next one.
void FluidSolver::Drift(float dt, float flow) {
    const float spin = Wave(Phase(time * 1.27));
    const float tidePhase = Phase(time * 1.18);
    const float eddyPhase = Phase(time * 1.63);
    const float soft = FLUID_WALL + 12.0f;
    const size_t columns = static_cast<size_t>(space.columns);
    const std::vector<float>& distance = space.distance;
    for (int i = 0; i < count; ++i) {
        const float px = x[i];
        const float py = y[i];
        const float fromX = (px - space.width / 2.0f) * side;
        const float fromY = py - space.height / 2.0f;
        const float tide = Wave(0.018f * fromY + tidePhase + fromX * 0.007f);
        const float eddy = Wave(0.027f * fromX - eddyPhase + fromY * 0.011f);
        float pushX = ax[i] + (0.037f * tide - 0.013f * eddy) * side * flow;
        float pushY = ay[i] + (0.041f * eddy - 0.014f * tide) * flow;

        const size_t cell = CellAt(px, py);
        const FluidPocket* pocket = i < SPRAY ? nullptr : PocketOf(i);
        if (pocket && pocket->far[cell] < FLUID_FAR) {
            const float pull = std::clamp((pocket->far[cell] - pocket->room * 0.5f) * 0.0003f, 0.0f, 0.02f) * flow;
            const float wayX = pocket->wayX[cell];
            const float wayY = pocket->wayY[cell];
            pushX += (wayX - wayY * 0.8f * spin) * pull;
            pushY += (wayY + wayX * 0.8f * spin) * pull;
        }

        // Soft before the walls, so that it turns there and does not stick to them.
        if (distance[cell] < soft) {
            const float push = (soft - distance[cell]) * (0.004f / (2 * FLUID_CELL));
            pushX += (distance[cell + 1] - distance[cell - 1]) * push;
            pushY += (distance[cell + columns] - distance[cell - columns]) * push;
        }
        pushX += (std::clamp(px, FLUID_EDGE + 20.0f, space.width - FLUID_EDGE - 20.0f) - px) * 0.022f;
        pushY += (std::clamp(py, FLUID_EDGE + 20.0f, space.height - FLUID_EDGE - 20.0f) - py) * 0.025f;

        const float speedX = vx[i] + (pushX - vx[i] * 0.023f) * dt;
        const float speedY = vy[i] + (pushY - vy[i] * 0.023f) * dt;
        const float scale = 1.0f / std::sqrt(1.0f + (speedX * speedX + speedY * speedY) * 0.006f * dt);
        vx[i] = speedX * scale;
        vy[i] = speedY * scale;
        x[i] = std::clamp(px + vx[i] * dt, FLUID_EDGE, space.width - FLUID_EDGE);
        y[i] = std::clamp(py + vy[i] * dt, FLUID_EDGE, space.height - FLUID_EDGE);
        LeaveWalls(i, 12.0f * dt);
    }
}

size_t FluidSolver::CellAt(float px, float py) const {
    const int column = static_cast<int>(px / FLUID_CELL + 0.5f);
    const int row = static_cast<int>(py / FLUID_CELL + 0.5f);
    return static_cast<size_t>(row) * space.columns + column;
}

// `most`: how far it may go at once. A box that just appeared pushes the fluid away.
void FluidSolver::LeaveWalls(int i, float most) {
    const size_t cell = CellAt(x[i], y[i]);
    const size_t out = space.exit[cell];
    if (out == cell) return;
    const float dx = static_cast<float>(out % space.columns * FLUID_CELL) - x[i];
    const float dy = static_cast<float>(out / space.columns * FLUID_CELL) - y[i];
    const float square = dx * dx + dy * dy;
    if (square <= 0.0f) return;
    const float part = (std::min)(most / std::sqrt(square), 1.0f);
    x[i] += dx * part;
    y[i] += dy * part;
    // Keeps only the speed along the wall.
    const float inward = (std::min)((vx[i] * dx + vy[i] * dy) / square, 0.0f);
    vx[i] -= dx * inward;
    vy[i] -= dy * inward;
}

void FluidSolver::Splash(float px, float py, float force) {
    for (int i = 0; i < count; ++i) {
        const float dx = x[i] - px;
        const float dy = y[i] - py;
        const float d2 = dx * dx + dy * dy;
        const float close = std::clamp(1.0f - d2 / 22500.0f, 0.0f, 1.0f);
        const float push = force * close * close / std::sqrt(d2 + 120.0f);
        vx[i] += dx * push;
        vy[i] += dy * push;
    }
}

// Every drop carries some grains, which spread out evenly.
void FluidSolver::Carry(float dt) {
    unspread += dt;
    if (unspread < SPREAD_EVERY) return;
    SpreadGrains((std::min)(unspread, MOST_SPREAD));
    unspread = 0.0f;
}

void FluidSolver::SpreadGrains(float dt) {
    const int total = count * FLUID_GRAINS_PER_DROP;
    constexpr float inverse2 = USUAL_DROPS * FLUID_GRAINS_PER_DROP / 90000.0f; // of the reach
    grainGrid.Sort(total, [&](int i) {
        const int drop = i / FLUID_GRAINS_PER_DROP;
        return FluidPoint{ std::clamp(x[drop] + offsets[i].x, 0.0f, space.width), std::clamp(y[drop] + offsets[i].y, 0.0f, space.height) };
    });
    const float* px = grainGrid.X();
    const float* py = grainGrid.Y();
    for (int n = 0; n < total; ++n) {
        Lanes sumX = 0.0f;
        Lanes sumY = 0.0f;
        Lanes sum = 0.0f;
        grainGrid.EachNear(n, [&](int j, Lanes real) {
            const Lanes dx = Lanes(px[n]) - Lanes::Load(px + j);
            const Lanes dy = Lanes(py[n]) - Lanes::Load(py + j);
            const Lanes q = Max(Lanes(1.0f) - (dx * dx + dy * dy) * inverse2, 0.0f) * real;
            const Lanes weight = q * q;
            sumX = sumX + dx * weight;
            sumY = sumY + dy * weight;
            sum = sum + weight;
        });
        Offset& o = offsets[grainGrid.At(n)];
        const float density = sum.Sum();
        const float scale = 0.52f / (density + 0.4f);
        o.vx = (sumX.Sum() - 0.07f * o.x) * scale;
        o.vy = (sumY.Sum() - 0.07f * o.y) * scale;
        o.x += o.vx * dt;
        o.y += o.vy * dt;
        o.pitch = 1.0f / std::sqrt(density * inverse2 * 0.95492966f);
    }
}

void FluidSolver::UpdateSurface() {
    Deposit();
    FindWetRuns();
    std::fill(field.begin(), field.end(), 0.0f);
    std::fill(other.begin(), other.end(), 0.0f);
    for (int stride : SMOOTHING) {
        Smooth(field, other, stride);
        Smooth(other, field, stride);
    }
    FindNormals();
}

void FluidSolver::Deposit() {
    std::fill(mass.begin(), mass.end(), 0.0f);
    const float radius = REACH * 0.31f;
    const float inverse = 1.0f / (radius * radius);
    static constexpr float steps[] = { 0.0f, 1.0f, 2.0f, 3.0f };
    for (int k = 0; k < count; ++k) {
        const float cx = x[k] / FLUID_CELL;
        const float cy = y[k] / FLUID_CELL;
        const int left = (std::max)(static_cast<int>(std::ceil(cx - radius)), 1);
        const int right = (std::min)(Floor(cx + radius), space.columns - 2);
        const int top = (std::max)(static_cast<int>(std::ceil(cy - radius)), 1);
        const int bottom = (std::min)(Floor(cy + radius), space.rows - 2);
        for (int row = top; row <= bottom; ++row) {
            const float dy = static_cast<float>(row) - cy;
            const float rest = 1.0f - dy * dy * inverse;
            float* line = mass.data() + static_cast<size_t>(row) * space.columns;
            for (int column = left; column <= right; column += Lanes::COUNT) {
                const Lanes dx = Lanes::Load(steps) + (static_cast<float>(column) - cx);
                const Lanes q = Max(Lanes(rest) - dx * dx * inverse, 0.0f) * Lanes::Ones(right + 1 - column);
                (Lanes::Load(line + column) + q * q * q).Store(line + column);
            }
        }
    }
}

// Turns what the drops left into the mass, and finds the blocks that have any.
void FluidSolver::FindWetRuns() {
    wet.clear();
    // The cells at the edges are always dry, so the last ones may stay out of a block.
    for (int i = 0; i + BLOCK <= static_cast<int>(mass.size()); i += BLOCK) {
        bool any = false;
        for (int k = i; k < i + BLOCK; k += Lanes::COUNT) {
            const Lanes m = Min(Max((Lanes::Load(&mass[k]) - 0.5f) * 0.25f, 0.0f), Lanes::Load(&room[k]));
            m.Store(&mass[k]);
            any = any || m.AnyAbove(0.0f);
        }
        if (!any) continue;
        if (wet.empty() || wet.back().to != i) wet.push_back({ i, i });
        wet.back().to = i + BLOCK;
    }
}

// One smoothing pass: `to` is the mean of the four cells `stride` away in `from`, lifted
// where there is fluid.
void FluidSolver::Smooth(const std::vector<float>& from, std::vector<float>& to, int stride) const {
    const Lanes lift = static_cast<float>(stride * stride);
    const int down = space.columns * stride;
    const int first = (down + BLOCK - 1) / BLOCK * BLOCK;
    const int last = (static_cast<int>(from.size()) - down) / BLOCK * BLOCK;
    const float* f = from.data();
    for (const Run& run : wet) {
        const int end = (std::min)(run.to, last);
        for (int i = (std::max)(run.from, first); i < end; i += Lanes::COUNT) {
            const Lanes vertical = Lanes::Load(f + i - down) + Lanes::Load(f + i + down);
            const Lanes horizontal = Lanes::Load(f + i - stride) + Lanes::Load(f + i + stride);
            (((vertical + horizontal) * 0.25f + lift) * Lanes::Load(&mass[i])).Store(&to[i]);
        }
    }
}

void FluidSolver::FindNormals() {
    const int columns = space.columns;
    const int size = static_cast<int>(field.size());
    for (int i = (columns + BLOCK) / BLOCK * BLOCK; i + BLOCK < size - columns; i += BLOCK) {
        bool any = false;
        for (int k = i; k < i + BLOCK; k += Lanes::COUNT) {
            const Lanes here = Lanes::Load(&field[k]);
            const Lanes left = Lanes::Load(&field[k - 1]);
            const Lanes right = Lanes::Load(&field[k + 1]);
            const Lanes above = Lanes::Load(&field[k - columns]);
            const Lanes below = Lanes::Load(&field[k + columns]);
            const Lanes aboveLeft = Lanes::Load(&field[k - columns - 1]);
            const Lanes aboveRight = Lanes::Load(&field[k - columns + 1]);
            const Lanes belowLeft = Lanes::Load(&field[k + columns - 1]);
            const Lanes belowRight = Lanes::Load(&field[k + columns + 1]);
            if (!(here + left + right + above + below + aboveLeft + aboveRight + belowLeft + belowRight).AnyAbove(0.0f)) {
                if (shaped[i / BLOCK]) std::fill_n(&surface[k], Lanes::COUNT, FluidSurface{});
                continue;
            }
            any = true;
            // The corners matter only where there is nothing else, so that all cells around the
            // fluid face outward.
            const Lanes nx = left - right + (aboveLeft + belowLeft - aboveRight - belowRight) * 0.01f;
            const Lanes ny = above - below + (aboveLeft + aboveRight - belowLeft - belowRight) * 0.01f;
            const Lanes nz = Sqrt(here) * 4.0f;
            const Lanes scale = Lanes(1.0f) / (Sqrt(nx * nx + ny * ny + nz * nz + 1e-9f) + nz);
            Lanes::StoreColumns(&surface[k].x, nx * scale, ny * scale, Lanes::Load(&mass[k]), 0.0f);
        }
        shaped[i / BLOCK] = any ? 1 : 0;
    }
}
