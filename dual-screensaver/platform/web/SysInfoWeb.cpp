// Browser backend of SysInfo.h. Pages cannot read system load, so every figure is made up:
// slow sine waves, which look like real load and need no random numbers.
#include "SysInfo.h"
#include "Clock.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace {

constexpr int CORES = 8;
constexpr double MEM_TOTAL_GB = 16.0;
constexpr double VRAM_TOTAL_GB = 8.0;

struct FakeProcess {
    const char* name;
    double cpu;
    double memMB;
};

constexpr FakeProcess PROCESSES[] = {
    { "browser", 9.0, 1240.0 }, { "wasm-worker", 7.0, 310.0 },  { "dualsaver", 5.0, 24.0 },
    { "compositor", 3.5, 180.0 }, { "editor", 3.0, 820.0 },     { "music", 1.6, 260.0 },
    { "terminal", 1.2, 95.0 },  { "indexer", 1.0, 140.0 },      { "audio", 0.8, 38.0 },
    { "network", 0.5, 52.0 },   { "clock", 0.2, 12.0 },         { "init", 0.1, 9.0 },
};

// Drifts between 0 and 1; each `phase` gives a different curve.
double Wave(double seconds, double phase) {
    return std::clamp(0.5 + 0.3 * std::sin(seconds * 0.35 + phase * 1.7) + 0.2 * std::sin(seconds * 1.1 + phase * 4.1), 0.0, 1.0);
}

} // namespace

struct SysSampler::Impl {
    std::string gpuName;
};

SysSampler::SysSampler() : impl(std::make_unique<Impl>()) {}
SysSampler::~SysSampler() = default;

const std::string& SysSampler::GpuName() const {
    return impl->gpuName;
}

bool SysSampler::Sample(bool withGpu, bool withProcesses, SysReadings& out) {
    const double t = static_cast<double>(NowMs()) / 1000.0;
    SysReadings r;
    for (int i = 0; i < CORES; ++i) {
        r.cores.push_back(0.05 + 0.75 * Wave(t, i));
        r.total += r.cores.back() / CORES;
    }
    r.memTotalGB = MEM_TOTAL_GB;
    r.memUsedGB = 6.0 + 1.5 * Wave(t * 0.2, 20);
    if (withGpu) {
        impl->gpuName = "Simulated GPU";
        r.gpuValid = true;
        r.gpuLoad = 0.1 + 0.6 * Wave(t, 30);
        r.vramTotalGB = VRAM_TOTAL_GB;
        r.vramUsedGB = 2.0 + Wave(t * 0.3, 31);
    }
    if (withProcesses) {
        for (size_t i = 0; i < std::size(PROCESSES); ++i) {
            const double wave = Wave(t, 40.0 + static_cast<double>(i));
            r.processes.push_back({ PROCESSES[i].name, 100ul + 37ul * i, PROCESSES[i].cpu * 2.0 * wave, PROCESSES[i].memMB });
        }
        KeepBusiestProcesses(r.processes);
    }
    out = std::move(r);
    return true;
}
