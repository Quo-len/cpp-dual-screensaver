#include "FluidSpace.h"
#include <algorithm>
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
    // Buckets as wide as the shortest step, so each cell is done when its turn comes.
    std::vector<std::vector<size_t>> waiting(1, { target });
    for (size_t turn = 0; turn < waiting.size(); ++turn) {
        for (size_t k = 0; k < waiting[turn].size(); ++k) {
            const size_t cell = waiting[turn][k];
            if (static_cast<size_t>(far[cell] / FLUID_CELL) != turn) continue; // a shorter way was found
            for (const Neighbor& n : AROUND) {
                const size_t next = cell + static_cast<ptrdiff_t>(n.dy) * columns + n.dx;
                if (!isOpen[next]) continue;
                const float way = far[cell] + n.length * FLUID_CELL;
                // Rounding alone would go on forever.
                if (way >= far[next] - 0.001f) continue;
                far[next] = way;
                const size_t bucket = static_cast<size_t>(way / FLUID_CELL);
                if (waiting.size() <= bucket) waiting.resize(bucket + 1);
                waiting[bucket].push_back(next);
            }
        }
    }
    return far;
}

void FindWays(FluidPocket& pocket, const std::vector<uint8_t>& isOpen, int columns) {
    const size_t target = static_cast<size_t>(pocket.y / FLUID_CELL) * columns + static_cast<size_t>(pocket.x / FLUID_CELL);
    pocket.far = FindFar(isOpen, columns, target);
    pocket.wayX.assign(isOpen.size(), 0.0f);
    pocket.wayY.assign(isOpen.size(), 0.0f);
    for (size_t cell = 0; cell < isOpen.size(); ++cell) {
        const float here = pocket.far[cell];
        if (here >= FLUID_FAR) continue;
        float x = 0.0f;
        float y = 0.0f;
        for (const Neighbor& n : AROUND) {
            const float other = pocket.far[cell + static_cast<ptrdiff_t>(n.dy) * columns + n.dx];
            if (other >= FLUID_FAR) continue;
            x += (here - other) * static_cast<float>(n.dx) / n.length;
            y += (here - other) * static_cast<float>(n.dy) / n.length;
        }
        const float length = std::sqrt(x * x + y * y);
        if (length <= 0.0f) continue;
        pocket.wayX[cell] = x / length;
        pocket.wayY[cell] = y / length;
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
