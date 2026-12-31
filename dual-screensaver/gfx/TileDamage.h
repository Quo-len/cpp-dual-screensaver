#pragma once
#include "Frame.h"
#include "ScreenData.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Reports many small changes, scattered over the frame, as a few rectangles made of whole tiles.
class TileDamage {
public:
    void Begin(const Frame& f) {
        bounds = f.Bounds();
        tilesX = (f.width + TILE - 1) >> SHIFT;
        tilesY = (f.height + TILE - 1) >> SHIFT;
        tiles.assign(static_cast<size_t>(tilesX) * tilesY, 0);
    }

    // The pixel (x, y), which must lie inside the frame, changed.
    void Add(int x, int y) { tiles[static_cast<size_t>(y >> SHIFT) * tilesX + (x >> SHIFT)] = 1; }

    // The pixels of `r`, which must lie inside the frame and not be empty, changed.
    void Add(const IRect& r) {
        for (int ty = r.top >> SHIFT; ty <= (r.bottom - 1) >> SHIFT; ++ty) {
            uint8_t* row = tiles.data() + static_cast<size_t>(ty) * tilesX;
            std::fill(row + (r.left >> SHIFT), row + ((r.right - 1) >> SHIFT) + 1, uint8_t{ 1 });
        }
    }

    void Report(ScreenData& data) const {
        data.MarkClean();
        for (int ty = 0; ty < tilesY; ++ty) {
            const uint8_t* row = tiles.data() + static_cast<size_t>(ty) * tilesX;
            for (int tx = 0; tx < tilesX; ++tx) {
                if (!row[tx]) continue;
                const int from = tx;
                while (tx < tilesX && row[tx]) ++tx;
                data.MarkDirty(IntersectRects({ from << SHIFT, ty << SHIFT, tx << SHIFT, (ty + 1) << SHIFT }, bounds));
            }
        }
    }

private:
    // Large tiles, because copying many rectangles costs more than copying some unchanged pixels.
    static constexpr int SHIFT = 6;
    static constexpr int TILE = 1 << SHIFT;

    IRect bounds;
    int tilesX = 0;
    int tilesY = 0;
    std::vector<uint8_t> tiles;
};
