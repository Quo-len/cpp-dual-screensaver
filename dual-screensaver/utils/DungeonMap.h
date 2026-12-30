#pragma once
#include <cstdint>

// The endless map of the Stone Dungeon saver. Nothing of it is stored: what a cell is follows
// from its place and the seed of the level.
namespace dungeon {

inline float CellHash(int a, int b, int c, uint32_t seed) {
    uint32_t h = (static_cast<uint32_t>(a) * 374761393u) ^
                 (static_cast<uint32_t>(b) * 668265263u) ^
                 ((static_cast<uint32_t>(c) + seed) * 2147483629u);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return static_cast<float>(h) * (1.0f / 4294967296.0f);
}

inline int FloorDiv(int a, int b) {
    const int res = a / b;
    return a % b != 0 && ((a < 0) != (b < 0)) ? res - 1 : res;
}

inline bool WallAt(int x, int y, uint32_t seed) {
    const int xo = x & 1;
    const int yo = y & 1;
    if (xo && yo) return false;
    const int bx = FloorDiv(x, 10);
    const int by = FloorDiv(y, 10);
    const int lx = x - bx * 10;
    const int ly = y - by * 10;
    if (lx >= 2 && lx <= 7 && ly >= 2 && ly <= 7 && CellHash(bx, by, 5, seed) < 0.22f) {
        return (lx == 2 || lx == 6) && (ly == 2 || ly == 6);
    }
    if (!xo && !yo) return true;
    return CellHash(x, y, 1, seed) > 0.60f;
}

inline bool TorchAt(int x, int y, uint32_t seed) {
    return CellHash(x, y, 9, seed) < 0.10f;
}

} // namespace dungeon
