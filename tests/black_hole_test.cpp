// The Black Hole saver through its whole cycle, which is longer than the golden frames: partial
// redraws must match full ones and be reported, and it must ask for few copies of the desktop.
#include "Clock.h"
#include "DamageCheck.h"
#include "Random.h"
#include "ScreenData.h"
#include "settings/BlackHoleSettings.h"
#include <cstdio>
#include <vector>

void RenderBlackHole(const Frame& frame, ScreenData* data);

static int failures = 0;

static void Check(bool ok, const char* what, int width, int height) {
    if (!ok) {
        std::printf("FAIL: %s at %dx%d\n", what, width, height);
        ++failures;
    }
}

constexpr int FRAME_MS = 33;
constexpr int COPY_FRAMES = 3; // how long the host takes to copy the desktop

struct Run {
    std::vector<uint64_t> frames; // a hash of each
    int unreported = 0;
    int copies = 0;
    int seeThrough = 0; // frames that show nothing but the desktop
    int opaque = 0;     // frames without any of the live desktop
};

// Every `forceEvery` frames the saver has to draw everything again.
static Run Play(int width, int height, int frames, bool overDesktop, int forceEvery) {
    Run run;
    SeedRand(7);
    ScreenData data;
    data.canCopyDesktop = overDesktop;
    std::vector<uint32_t> px(static_cast<size_t>(width) * height, 0);
    const Frame frame = { px.data(), width, height, width };
    DamageCheck damage;
    std::vector<IRect> pending;
    int pendingSince = 0;
    for (int f = 0; f < frames; ++f) {
        SetTestClock(true, 100000 + static_cast<uint64_t>(f) * FRAME_MS);
        if (pending.empty()) {
            pending.swap(data.desktopCopyRequests);
            pendingSince = f;
        } else if (f - pendingSince >= COPY_FRAMES) {
            for (const IRect& r : pending) {
                ScreenData::DesktopCopy copy;
                copy.rect = r;
                for (int y = r.top; y < r.bottom; ++y) {
                    for (int x = r.left; x < r.right; ++x) copy.px.push_back(static_cast<uint32_t>(x * 7919 + y * 104729) & 0xFFFFFF);
                }
                data.desktopCopies.push_back(std::move(copy));
                ++run.copies;
            }
            pending.clear();
        }
        if (forceEvery > 0 && f % forceEvery == 0) data.fullRedraw = true;
        data.BeginFrameDamage();
        RenderBlackHole(frame, &data);
        if (!damage.Present(frame, data, true)) ++run.unreported;
        data.fullRedraw = false;

        uint64_t hash = 14695981039346656037ull;
        size_t clear = 0, solid = 0;
        for (const uint32_t p : px) {
            hash = (hash ^ p) * 1099511628211ull;
            clear += p == 0;
            solid += p >> 24 == 255;
        }
        run.frames.push_back(hash);
        run.seeThrough += clear == px.size();
        run.opaque += solid == px.size();
    }
    SetTestClock(false);
    return run;
}

static void TestCycle(int width, int height, bool overDesktop) {
    // 5 s of drifting, then 24 s for swallowing the desktop and bringing it back
    constexpr int FRAMES = 33 * 1000 / FRAME_MS;
    const Run partial = Play(width, height, FRAMES, overDesktop, 0);
    const Run full = Play(width, height, FRAMES, overDesktop, 7);
    Check(partial.frames == full.frames, "a partial redraw differs from a full one", width, height);
    Check(partial.unreported == 0 && full.unreported == 0, "a change was not reported", width, height);
    if (!overDesktop) return;
    Check(partial.opaque > 300, "the desktop is not swallowed", width, height);
    Check(partial.seeThrough > 50, "the desktop does not come back", width, height);
    Check(partial.copies >= 5 && partial.copies <= 16, "asks for too few or too many copies of the desktop", width, height);
}

int main() {
    g_BlackHoleInterval = 5;
    TestCycle(480, 270, true);
    TestCycle(333, 217, true);
    TestCycle(217, 391, false);
    TestCycle(961, 541, true);

    g_BlackHoleSwallow = false;
    g_BlackHoleSpeed = 3.0f;
    const Run drift = Play(480, 270, 900, true, 0);
    Check(drift.opaque == 0, "swallows the desktop although that is off", 480, 270);
    Check(drift.unreported == 0, "a change was not reported while drifting", 480, 270);

    if (failures == 0) std::printf("All black hole tests passed.\n");
    return failures == 0 ? 0 : 1;
}
