#pragma once
#include <functional>

// Settings window for the SDL app, laid out and behaving like the Win32 one: saver list and
// random pool, live preview, display assignment and every saver's settings. Saves with
// SaveSettings(). SDL must be initialized. Returns 0, or 1 when no window can be made.
// Sets `startSaver` when the user asked for the saver to run next. `runSaver` shows the saver over
// the open settings and returns when the user is back.
int RunConfigScreen(bool& startSaver, std::function<void()> runSaver);
