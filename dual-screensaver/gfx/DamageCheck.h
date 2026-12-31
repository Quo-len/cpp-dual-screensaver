#pragma once
#include "Frame.h"
#include "ScreenData.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// For the golden test: finds changes that a saver did not report. A host copies only the reported
// parts of a frame to the screen, so any other change would leave old pixels there.
class DamageCheck {
public:
    // Copies what `data` reports as changed in `f` to an imagined screen, all of it the first time.
    // False when the screen then differs from the frame. Alpha counts only when `useAlpha` is set.
    bool Present(const Frame& f, const ScreenData& data, bool useAlpha) {
        const uint32_t mask = useAlpha ? 0xFFFFFFFFu : 0x00FFFFFFu;
        const size_t count = static_cast<size_t>(f.width) * f.height;
        if (screen.size() != count || data.dirtyAll) {
            screen.resize(count);
            Copy(f, f.Bounds());
            return true;
        }
        for (const IRect& r : data.dirtyRects) Copy(f, IntersectRects(r, f.Bounds()));
        for (int y = 0; y < f.height; ++y) {
            const uint32_t* row = f.Row(y);
            if (!std::equal(row, row + f.width, screen.data() + static_cast<size_t>(y) * f.width,
                            [mask](uint32_t a, uint32_t b) { return ((a ^ b) & mask) == 0; })) return false;
        }
        return true;
    }

private:
    void Copy(const Frame& f, const IRect& r) {
        for (int y = r.top; y < r.bottom; ++y) {
            std::copy(f.Row(y) + r.left, f.Row(y) + r.right, screen.data() + static_cast<size_t>(y) * f.width + r.left);
        }
    }

    std::vector<uint32_t> screen;
};
