#include "XScreenSaverFile.h"
#include <cstdio>

// Adding DualSaver to the text of ~/.xscreensaver and removing it again.

static int g_failures = 0;

static void Check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL: %s\n", what);
    ++g_failures;
}

int main() {
    const std::string file = "timeout:\t0:10:00\n"
                             "programs:\t\t\t\\\n"
                             "  GL:  maze --root  \\n\\\n"
                             "-      qix -root  \\n\\\n"
                             "\n\npointerPollTime: 0:00:05\n";
    std::string text = file;
    Check(!xscreensaver::IsListed(text), "not listed at first");
    Check(xscreensaver::AddModule(text), "can be added");
    Check(text.find("programs:\t\t\t\\\n  \"DualSaver\"  dualsaver --xscreensaver  \\n\\\n  GL:") != std::string::npos,
          "is the first program");
    const std::string once = text;
    Check(xscreensaver::AddModule(text) && text == once, "is added only once");
    xscreensaver::RemoveModule(text);
    Check(text == file, "removing it gives the old file back");

    std::string none = "timeout:\t0:10:00\n";
    Check(!xscreensaver::AddModule(none) && none == "timeout:\t0:10:00\n", "a file without a list stays as it is");
    std::string empty = "programs:\n\ntimeout: 0:10:00 \\\n";
    Check(!xscreensaver::AddModule(empty), "an empty list is not guessed at");

    if (g_failures == 0) std::printf("All .xscreensaver checks passed.\n");
    return g_failures == 0 ? 0 : 1;
}
