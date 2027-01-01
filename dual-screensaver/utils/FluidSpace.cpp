#include "FluidSpace.h"
#include "Lanes.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace {

constexpr float CELLS = 23296.0f;
constexpr size_t LEAST_ROOM = 90; // cells; smaller rooms are left empty
constexpr size_t MOST_POCKETS = 6;
constexpr float POCKET_DISTANCE = 110.0f;
constexpr float SQRT2 = 1.41421356f;

struct Neighbor {
    int dx;
    int dy;
    float length;
};
constexpr Neighbor AROUND[] = {
    { -1, 0, 1.0f }, { 1, 0, 1.0f }, { 0, -1, 1.0f }, { 0, 1, 1.0f },
    { -1, -1, SQRT2 }, { 1, -1, SQRT2 }, { -1, 1, SQRT2 }, { 1, 1, SQRT2 }
};

float DistanceTo(const FluidBox& box, float x, float y) {
    const float dx = (std::max)(box.left - x, x - box.right);
    const float dy = (std::max)(box.top - y, y - box.bottom);
    if (dx <= 0.0f || dy <= 0.0f) return (std::max)(dx, dy);
    return std::sqrt(dx * dx + dy * dy);
}

// Calls visit for the cells left, right, above and below.
template <typename Visit>
void EachNext(size_t cell, size_t columns, size_t size, Visit visit) {
    const size_t column = cell % columns;
    if (column > 0) visit(cell - 1);
    if (column + 1 < columns) visit(cell + 1);
    if (cell >= columns) visit(cell - columns);
    if (cell + columns < size) visit(cell + columns);
}

void CloseSmallRooms(std::vector<uint8_t>& isOpen, size_t columns) {
    std::vector<uint8_t> seen(isOpen.size(), 0);
    std::vector<size_t> room;
    for (size_t start = 0; start < isOpen.size(); ++start) {
        if (!isOpen[start] || seen[start]) continue;
        room.assign(1, start);
        seen[start] = 1;
        for (size_t k = 0; k < room.size(); ++k) {
            EachNext(room[k], columns, isOpen.size(), [&](size_t next) {
                if (!isOpen[next] || seen[next]) return;
                seen[next] = 1;
                room.push_back(next);
            });
        }
        if (room.size() < LEAST_ROOM) {
            for (size_t cell : room) isOpen[cell] = 0;
        }
    }
}

std::vector<uint32_t> FindExits(const std::vector<uint8_t>& isOpen, size_t columns) {
    std::vector<uint32_t> exit(isOpen.size());
    std::vector<uint8_t> seen = isOpen;
    std::vector<size_t> queue;
    queue.reserve(isOpen.size());
    for (size_t i = 0; i < exit.size(); ++i) {
        exit[i] = static_cast<uint32_t>(i);
        if (isOpen[i]) queue.push_back(i);
    }
    for (size_t k = 0; k < queue.size(); ++k) {
        const size_t cell = queue[k];
        EachNext(cell, columns, exit.size(), [&](size_t next) {
            if (seen[next]) return;
            seen[next] = 1;
            exit[next] = exit[cell];
            queue.push_back(next);
        });
    }
    return exit;
}

// How far every open cell is from `target`. Open cells never touch the edge of the grid.
std::vector<float> FindFar(const std::vector<uint8_t>& isOpen, int columns, size_t target) {
    std::vector<float> far(isOpen.size(), FLUID_FAR);
    far[target] = 0.0f;
    // Buckets as wide as the shortest step, so each cell is done when its turn comes. The longest
    // step reaches two buckets ahead, so three take turns.
    std::array<std::vector<size_t>, 3> waiting;
    waiting[0].push_back(target);
    size_t left = 1; // cells in all buckets
    for (size_t turn = 0; left > 0; ++turn) {
        std::vector<size_t>& now = waiting[turn % waiting.size()];
        for (size_t k = 0; k < now.size(); ++k) {
            const size_t cell = now[k];
            const float here = far[cell];
            if (static_cast<size_t>(here / FLUID_CELL) != turn) continue; // a shorter way was found
            for (const Neighbor& n : AROUND) {
                const size_t next = cell + static_cast<ptrdiff_t>(n.dy) * columns + n.dx;
                if (!isOpen[next]) continue;
                const float way = here + n.length * FLUID_CELL;
                // Rounding alone would go on forever.
                if (way >= far[next] - 0.001f) continue;
                far[next] = way;
                waiting[static_cast<size_t>(way / FLUID_CELL) % waiting.size()].push_back(next);
                ++left;
            }
        }
        left -= now.size();
        now.clear();
    }
    return far;
}

void FindWays(FluidPocket& pocket, const std::vector<uint8_t>& isOpen, int columns) {
    const size_t target = static_cast<size_t>(pocket.y / FLUID_CELL) * columns + static_cast<size_t>(pocket.x / FLUID_CELL);
    pocket.far = FindFar(isOpen, columns, target);
    pocket.wayX.assign(isOpen.size(), 0.0f);
    pocket.wayY.assign(isOpen.size(), 0.0f);
    // Open cells are away from the edge, so the cells around each group are in the grid too.
    const size_t around = static_cast<size_t>(columns) + 1;
    const float* far = pocket.far.data();
    for (size_t cell = around; cell + Lanes::COUNT + around <= isOpen.size(); cell += Lanes::COUNT) {
        const Lanes here = Lanes::Load(far + cell);
        const IntLanes reached = Less(here, FLUID_FAR);
        Lanes x = 0.0f;
        Lanes y = 0.0f;
        for (const Neighbor& n : AROUND) {
            const Lanes other = Lanes::Load(far + cell + static_cast<ptrdiff_t>(n.dy) * columns + n.dx);
            const Lanes closer = Choose(Less(other, FLUID_FAR), here - other, 0.0f);
            x = x + closer * static_cast<float>(n.dx) / n.length;
            y = y + closer * static_cast<float>(n.dy) / n.length;
        }
        const Lanes length = Sqrt(x * x + y * y);
        const Lanes safe = Choose(Less(0.0f, length), length, 1.0f);
        Choose(reached, x / safe, 0.0f).Store(pocket.wayX.data() + cell);
        Choose(reached, y / safe, 0.0f).Store(pocket.wayY.data() + cell);
    }
}

float EdgeDistance(const FluidSpace& s, float x, float y) {
    return (std::min)((std::min)(x, y), (std::min)(s.width - x, s.height - y));
}

void FindPockets(FluidSpace& s, const std::vector<uint8_t>& isOpen) {
    while (s.pockets.size() < MOST_POCKETS) {
        FluidPocket best;
        for (size_t i = 0; i < isOpen.size(); ++i) {
            if (!isOpen[i]) continue;
            const float x = static_cast<float>(i % s.columns * FLUID_CELL);
            const float y = static_cast<float>(i / s.columns * FLUID_CELL);
            const float clear = (std::min)(s.distance[i], EdgeDistance(s, x, y));
            if (clear <= best.room) continue;
            const bool taken = std::any_of(s.pockets.begin(), s.pockets.end(), [&](const FluidPocket& other) {
                const float dx = other.x - x;
                const float dy = other.y - y;
                return dx * dx + dy * dy < POCKET_DISTANCE * POCKET_DISTANCE;
            });
            if (taken) continue;
            best.x = x;
            best.y = y;
            best.room = clear;
        }
        // Much narrower ones would only pull the fluid out of the wide ones.
        if (best.room <= 0.0f || (!s.pockets.empty() && best.room < s.pockets[0].room * 0.35f)) break;
        FindWays(best, isOpen, s.columns);
        s.pockets.push_back(std::move(best));
    }
}

} // namespace

FluidSpace CreateFluidSpace(int screenWidth, int screenHeight, const std::vector<FluidBox>& boxes) {
    FluidSpace s;
    const float aspect = static_cast<float>(screenWidth) / static_cast<float>(screenHeight);
    s.columns = (std::max)(static_cast<int>(std::lround(std::sqrt(CELLS * aspect))), 40);
    s.rows = (std::max)(static_cast<int>(std::lround(CELLS / static_cast<float>(s.columns))), 40);
    s.width = static_cast<float>(s.columns * FLUID_CELL);
    s.height = static_cast<float>(s.rows * FLUID_CELL);

    const float sx = s.width / static_cast<float>(screenWidth);
    const float sy = s.height / static_cast<float>(screenHeight);
    std::vector<FluidBox> walls;
    for (const FluidBox& box : boxes) walls.push_back({ box.left * sx, box.top * sy, box.right * sx, box.bottom * sy });

    const size_t size = static_cast<size_t>(s.columns) * s.rows;
    s.distance.assign(size, FLUID_FAR);
    std::vector<uint8_t> isOpen(size, 0);
    for (size_t i = 0; i < size; ++i) {
        const float x = static_cast<float>(i % s.columns * FLUID_CELL);
        const float y = static_cast<float>(i / s.columns * FLUID_CELL);
        for (const FluidBox& wall : walls) s.distance[i] = (std::min)(s.distance[i], DistanceTo(wall, x, y));
        isOpen[i] = s.distance[i] >= FLUID_WALL && EdgeDistance(s, x, y) >= FLUID_EDGE ? 1 : 0;
    }
    CloseSmallRooms(isOpen, static_cast<size_t>(s.columns));

    s.open = static_cast<float>(std::count(isOpen.begin(), isOpen.end(), uint8_t{ 1 })) / static_cast<float>(size);
    s.exit = FindExits(isOpen, static_cast<size_t>(s.columns));
    FindPockets(s, isOpen);
    return s;
}
