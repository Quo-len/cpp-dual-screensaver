#include "DesktopWeb.h"
#include <emscripten/emscripten.h>
#include <algorithm>

namespace {

struct Desktop {
    int width = 0;
    int height = 0;
    int taskbarTop = 0;
    std::vector<uint32_t> pixels;  // 0x00RRGGBB
    std::vector<IRect> windows;    // none of them overlap
};

Desktop g_desktop;

std::vector<DesktopPlatform> Platforms(const Desktop& d) {
    std::vector<DesktopPlatform> out;
    for (size_t i = 0; i < d.windows.size(); ++i) {
        const IRect visible = IntersectRects(d.windows[i], { 0, 0, d.width, d.height });
        // Same limits as the Windows host: room to stand on the top edge and beside a climbed side.
        if (visible.right - visible.left < 60 || visible.bottom - visible.top < 32 || d.windows[i].top < 24) continue;
        DesktopPlatform p;
        p.rect = visible;
        p.owner = i + 1;
        p.ownerLeft = d.windows[i].left;
        p.climbLeft = d.windows[i].left >= 16;
        p.climbRight = d.windows[i].right <= d.width - 16;
        out.push_back(p);
    }
    DesktopPlatform floor;
    floor.rect = { 0, d.taskbarTop, d.width, d.height };
    out.push_back(floor);
    return out;
}

} // namespace

void ApplyDesktop(ScreenData& data, int width, int height) {
    const Desktop& d = g_desktop;
    data.canCopyDesktop = !d.pixels.empty() && d.width == width && d.height == height;
    data.desktopPlatforms.clear();
    data.desktopWindows.clear();
    data.desktopObstacles.clear();
    data.desktopGridW = data.desktopGridH = data.workBottom = 0;
    data.desktopPlatformsVersion++;
    if (!data.canCopyDesktop) return;

    data.workBottom = d.taskbarTop;
    data.desktopPlatforms = Platforms(d);
    data.desktopWindows = d.windows;

    constexpr int CELL = 8;
    data.desktopGridW = (width + CELL - 1) / CELL;
    data.desktopGridH = (height + CELL - 1) / CELL;
    for (int y = 0; y < data.desktopGridH; ++y) {
        for (int x = 0; x < data.desktopGridW; ++x) {
            const IRect cell = { x * CELL, y * CELL, (x + 1) * CELL, (y + 1) * CELL };
            const bool covered = cell.bottom > d.taskbarTop || std::any_of(d.windows.begin(), d.windows.end(),
                [&](const IRect& window) { return !IntersectRects(cell, window).Empty(); });
            data.desktopObstacles.push_back(covered ? 1 : 0);
        }
    }
}

void ServeDesktopCopies(ScreenData& data) {
    if (data.desktopCopyRequests.empty()) return;
    const Desktop& d = g_desktop;
    for (const IRect& r : data.desktopCopyRequests) {
        if (r.Empty()) continue;
        ScreenData::DesktopCopy copy;
        copy.rect = r;
        copy.px.assign(static_cast<size_t>(r.right - r.left) * (r.bottom - r.top), 0);
        const IRect part = IntersectRects(r, { 0, 0, d.width, d.height });
        for (int y = part.top; y < part.bottom; ++y) {
            const uint32_t* row = d.pixels.data() + static_cast<size_t>(y) * d.width;
            std::copy(row + part.left, row + part.right,
                      copy.px.data() + static_cast<size_t>(y - r.top) * (r.right - r.left) + (part.left - r.left));
        }
        data.desktopCopies.push_back(std::move(copy));
    }
    data.desktopCopyRequests.clear();
}

extern "C" {

// Starts a desktop of this size; the page fills the returned buffer with RGBA bytes, adds the
// windows and calls ds_desktop_end.
EMSCRIPTEN_KEEPALIVE uint32_t* ds_desktop_begin(int width, int height) {
    g_desktop = Desktop{};
    g_desktop.width = width;
    g_desktop.height = height;
    g_desktop.pixels.resize(static_cast<size_t>(width) * height);
    return g_desktop.pixels.data();
}

EMSCRIPTEN_KEEPALIVE void ds_desktop_window(int left, int top, int right, int bottom) {
    g_desktop.windows.push_back({ left, top, right, bottom });
}

EMSCRIPTEN_KEEPALIVE void ds_desktop_end(int taskbarTop) {
    g_desktop.taskbarTop = taskbarTop;
    for (uint32_t& p : g_desktop.pixels) p = ((p & 0xFF) << 16) | (p & 0xFF00) | ((p >> 16) & 0xFF);
}

} // extern "C"
