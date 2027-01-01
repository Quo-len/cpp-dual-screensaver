#pragma once
#include "Frame.h"
#include <cstddef>
#include <cstdint>
#include <vector>

// Joins rectangles where copying the unchanged pixels between them costs less than one more copy.
// `copyCost` is what starting a copy costs, in pixels. The result covers every given rectangle.
inline void MergeDamage(std::vector<IRect>& rects, int64_t copyCost) {
    auto area = [](const IRect& r) { return static_cast<int64_t>(r.right - r.left) * (r.bottom - r.top); };
    IRect box;
    int64_t pixels = 0;
    for (const IRect& r : rects) {
        box = UnionRects(box, r);
        pixels += area(r);
    }
    if (rects.size() > 1 && area(box) <= pixels + copyCost) {
        rects.assign(1, box);
        return;
    }
    for (bool joined = true; joined;) {
        joined = false;
        for (size_t i = 0; i < rects.size(); ++i) {
            for (size_t j = i + 1; j < rects.size();) {
                const IRect both = UnionRects(rects[i], rects[j]);
                if (area(both) > area(rects[i]) + area(rects[j]) + copyCost) {
                    ++j;
                    continue;
                }
                rects[i] = both;
                rects[j] = rects.back();
                rects.pop_back();
                joined = true;
            }
        }
    }
    pixels = 0;
    for (const IRect& r : rects) pixels += area(r) + copyCost;
    if (rects.size() > 1 && area(box) + copyCost <= pixels) rects.assign(1, box);
}
