// Headless golden-frame and benchmark runs for the SDL app. They render into a plain pixel
// buffer, so they need no window, and follow Benchmark.cpp: same frames, clock and hashes.
#include "Harness.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "settings/ClockSettings.h"
#include "Clock.h"
#include "DamageCheck.h"
#include "PixelCanvas.h"
#include "Random.h"
#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr int GOLDEN_W = 1280;
constexpr int GOLDEN_H = 720;
constexpr int GOLDEN_FRAMES[] = { 1, 30, 90 };
constexpr uint64_t GOLDEN_CLOCK_START = 1000000;

// Savers that show live data (wall clock, system load) cannot have fixed frames. Off Windows,
// glibc picks its libm per CPU (FMA or not), and Curl Noise's chaotic particles amplify those
// last-bit differences, so its frames depend on the machine.
bool GoldenSkips(int mode) {
#ifdef _WIN32
    return mode == 11 || mode == 41;
#else
    return mode == 11 || mode == 21 || mode == 41;
#endif
}

uint64_t HashPixels(const uint32_t* px, size_t count) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < count; ++i) {
        h ^= px[i] & 0x00FFFFFFu;
        h *= 1099511628211ull;
    }
    return h;
}

void WriteBmp(const std::filesystem::path& path, const uint32_t* px, int w, int h) {
    const uint32_t imageSize = static_cast<uint32_t>(w) * h * 4;
    uint8_t header[54] = { 'B', 'M' };
    auto put32 = [&](int at, uint32_t v) {
        for (int i = 0; i < 4; ++i) header[at + i] = static_cast<uint8_t>(v >> (8 * i));
    };
    put32(2, 54 + imageSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, static_cast<uint32_t>(w));
    put32(22, static_cast<uint32_t>(-h));  // top-down rows
    header[26] = 1;
    header[28] = 32;
    put32(34, imageSize);
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(header), sizeof(header));
    f.write(reinterpret_cast<const char*>(px), imageSize);
}

// One saver drawing into its own buffer, as a host window would.
struct HeadlessScreen {
    std::vector<uint32_t> pixels;
    ScreenData data;
    RenderContext ctx;

    HeadlessScreen(int w, int h) : pixels(static_cast<size_t>(w) * h, 0xFF000000) {
        data.isPrimary = true;
        data.termFont = TerminalFont(g_TextSize);
        data.startTime = NowMs();
        ctx.data = &data;
        ctx.width = w;
        ctx.height = h;
        ctx.frame = Frame{ pixels.data(), w, h, w };
        const FontMetrics fm = MeasureFont(data.termFont);
        ctx.SetCell(fm.charWidth, fm.height);
        ctx.deltaTime = 0.033f;
    }

    void Render(const ScreensaverDef& def, uint64_t frameIndex) {
        ctx.frameIndex = frameIndex;
        ctx.totalTime = static_cast<double>(frameIndex) * 0.033;
        if (!def.skipsClear) ClearFrame(ctx.frame, ctx.frame.Bounds());
        data.BeginFrameDamage();
        ScreensaverRegistry::Execute(def.id, ctx);
        data.fullRedraw = false;
    }
};

std::string NarrowName(const wchar_t* name) {
    std::string out;
    for (; name && *name; ++name) out += (*name < 128) ? static_cast<char>(*name) : '?';
    return out;
}

} // namespace

int RunGolden(const std::string& file, bool update, const std::vector<int>& modes) {
    for (int mode : modes) {
        if (!GoldenSkips(mode)) continue;
        std::printf("%s has no golden frames.\n", NarrowName(ScreensaverRegistry::GetById(mode)->name).c_str());
        return 2;
    }

    std::map<std::string, std::string> expected;
    {
        std::ifstream in(file);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t sp = line.find(' ');
            if (sp != std::string::npos && line[0] != '#') expected[line.substr(0, sp)] = line.substr(sp + 1);
        }
    }
    if (!update && expected.empty()) {
        std::printf("No golden data in %s; run with --update first.\n", file.c_str());
        return 1;
    }

    std::stringstream out;
    out << "# Golden frame hashes: mode frame1 frame30 frame90 at " << GOLDEN_W << "x" << GOLDEN_H
        << ", seed 1, 33 ms per frame. Regenerate with --golden <file> --update.\n";
    int fails = 0, checked = 0;
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        if (GoldenSkips(def.id)) continue;
        const std::string key = std::to_string(def.id);
        if (!modes.empty() && std::find(modes.begin(), modes.end(), def.id) == modes.end()) {
            // Updating some savers keeps the hashes of the others.
            const auto kept = expected.find(key);
            if (kept != expected.end()) out << key << " " << kept->second << "\n";
            continue;
        }
        SetTestClock(true, GOLDEN_CLOCK_START);
        SeedRand(1);
        HeadlessScreen screen(GOLDEN_W, GOLDEN_H);
        ClearFrame(screen.ctx.frame, screen.ctx.frame.Bounds());

        std::string hashes;
        DamageCheck damage;
        int unreported = 0;  // the first frame with changes that the saver did not report
        const int lastFrame = GOLDEN_FRAMES[std::size(GOLDEN_FRAMES) - 1];
        for (int f = 1; f <= lastFrame; ++f) {
            SetTestClock(true, GOLDEN_CLOCK_START + static_cast<uint64_t>(f) * 33);
            screen.Render(def, static_cast<uint64_t>(f - 1));
            if (!damage.Present(screen.ctx.frame, screen.data, def.transparent) && unreported == 0) unreported = f;
            if (std::find(std::begin(GOLDEN_FRAMES), std::end(GOLDEN_FRAMES), f) == std::end(GOLDEN_FRAMES)) continue;

            char buf[24];
            std::snprintf(buf, sizeof(buf), "%016" PRIx64, HashPixels(screen.pixels.data(), screen.pixels.size()));
            const size_t slot = (hashes.size() + 1) / 17;
            hashes += (hashes.empty() ? "" : " ") + std::string(buf);
            if (!update) {
                const std::string& want = expected[key];
                if (want.size() < (slot + 1) * 17 - 1 || want.compare(slot * 17, 16, buf) != 0) {
                    std::filesystem::create_directories("golden_diff");
                    WriteBmp("golden_diff/" + key + "_" + std::to_string(f) + ".bmp", screen.pixels.data(), GOLDEN_W, GOLDEN_H);
                }
            }
        }
        ++checked;
        out << def.id << " " << hashes << "\n";
        if (!update) {
            const bool ok = expected[key] == hashes && unreported == 0;
            if (!ok) ++fails;
            std::printf("%s%d  %s", ok ? "  ok    " : "  FAIL  ", def.id, NarrowName(def.name).c_str());
            if (unreported > 0) std::printf(": unreported change in frame %d", unreported);
            std::printf("\n");
        }
    }
    SetTestClock(false);

    if (update) {
        std::ofstream(file, std::ios::trunc) << out.str();
        std::printf("Wrote golden hashes for %d savers.\n", checked);
        return 0;
    }
    std::printf("%d / %d savers match their golden frames%s\n", checked - fails, checked,
                fails ? "; mismatching frames are in golden_diff/" : "");
    return fails == 0 ? 0 : 1;
}

int RunBenchmark(int width, int height, int warmupFrames, int benchFrames, const std::vector<int>& modes,
                 const BenchmarkView& view) {
    std::ofstream report("benchmark_report.txt", std::ios::trunc);
    auto log = [&](const std::string& text) {
        std::fputs(text.c_str(), stdout);
        report << text;
    };
    char line[256];
    std::snprintf(line, sizeof(line), "DualSaver %sbenchmark %dx%d, %d warm-up + %d measured frames\n\n"
                  "%-4s %-28s %10s %10s %10s  %s\n", view ? "visual " : "", width, height, warmupFrames, benchFrames,
                  "ID", "Screensaver", "Avg ms", "P95 ms", "Max FPS", "Status");
    log(line);

    // Headless runs draw as fast as they can, but the savers see the 30 fps clock of real use:
    // without it one that starts slowly would be measured before it shows anything.
    const uint64_t clockStart = NowMs();
    auto setFrameClock = [&](int frame) {
        if (!view) SetTestClock(true, clockStart + static_cast<uint64_t>(frame) * 33);
    };

    int warnings = 0, run = 0;
    bool stopped = false;
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        if (stopped) break;
        if (!modes.empty() && std::find(modes.begin(), modes.end(), def.id) == modes.end()) continue;
        SeedRand(1);
        setFrameClock(0);
        HeadlessScreen screen(width, height);
        std::vector<double> times;
        times.reserve(static_cast<size_t>(benchFrames));
        for (int f = 0; f < warmupFrames + benchFrames; ++f) {
            setFrameClock(f);
            const auto t0 = std::chrono::steady_clock::now();
            screen.Render(def, static_cast<uint64_t>(f));
            const auto t1 = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            if (f >= warmupFrames) times.push_back(ms);
            if (view) {
                char caption[160];
                std::snprintf(caption, sizeof(caption), "[%02d/%02d] %s | Frame: %.2f ms%s | Esc to exit", def.id,
                              ScreensaverRegistry::GetCount() - 1, NarrowName(def.name).c_str(), ms,
                              f < warmupFrames ? " (warm-up)" : "");
                if (!view(screen.pixels.data(), width, height, caption)) {
                    stopped = true;
                    break;
                }
            }
        }
        if (stopped) break;
        ++run;
        double total = 0;
        for (double t : times) total += t;
        const double avg = times.empty() ? 0.0 : total / static_cast<double>(times.size());
        std::sort(times.begin(), times.end());
        const double p95 = times.empty() ? 0.0 : times[std::min(times.size() - 1, times.size() * 95 / 100)];
        const bool slow = avg > 16.67;
        if (slow) ++warnings;
        std::snprintf(line, sizeof(line), "%-4d %-28s %10.3f %10.3f %10.0f  %s\n", def.id, NarrowName(def.name).c_str(),
                      avg, p95, avg > 0.0001 ? 1000.0 / avg : 99999.0, slow ? "WARN (>60fps)" : "PASS");
        log(line);
    }
    std::snprintf(line, sizeof(line), "\n%d savers, %d slower than 60 FPS%s\n", run, warnings, stopped ? " (stopped early)" : "");
    log(line);
    return 0;
}
