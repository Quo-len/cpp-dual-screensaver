#include "IdleStart.h"
#include <cstdio>

// When the saver that the scheduled task starts shows itself, waits or goes away again.

static int g_failures = 0;

static void Check(const IdleState& state, IdleDecision expected, const char* what) {
    if (DecideIdleStart(state) == expected) return;
    std::printf("FAIL: %s\n", what);
    ++g_failures;
}

int main() {
    constexpr uint32_t MINUTE = 60000;
    Check({ 5 * MINUTE, 5 * MINUTE }, IdleDecision::Show, "shows after the chosen time");
    Check({ 4 * MINUTE, 12 * MINUTE }, IdleDecision::Wait, "waits while it is too early");
    Check({ 1000, 12 * MINUTE, true }, IdleDecision::Quit, "goes away when the user comes back");
    Check({ 20 * MINUTE, 5 * MINUTE, true }, IdleDecision::Quit, "input counts even if it was long ago");
    Check({ 9 * MINUTE, 5 * MINUTE, false, true }, IdleDecision::Quit, "does not cover a video or game");
    Check({ 4 * MINUTE, 5 * MINUTE, false, true }, IdleDecision::Wait, "a video may end before the time is over");
    Check({ 9 * MINUTE, 5 * MINUTE, false, false, true }, IdleDecision::Quit, "does not start on a locked PC");

    if (g_failures == 0) std::printf("All idle start checks passed.\n");
    return g_failures == 0 ? 0 : 1;
}
