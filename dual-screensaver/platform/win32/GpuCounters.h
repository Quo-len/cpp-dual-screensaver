#pragma once
#include <windows.h>
#include <perflib.h>
#include <cstdint>
#include <string>
#include <unordered_map>

// Reads the 3D load and the dedicated memory in use of all GPUs. PDH offers the same counters, but
// opening them there keeps a processor busy for half a second while it reads every counter name.
class GpuCounters {
public:
    GpuCounters() = default;
    ~GpuCounters();
    GpuCounters(const GpuCounters&) = delete;
    GpuCounters& operator=(const GpuCounters&) = delete;

    // False when this PC has no such counters.
    bool Open();
    // `load` is 0 to 1 since the last call. Returns false when there is no load to report yet.
    bool Read(double& load, double& memoryBytes);

private:
    HANDLE engines = NULL;
    HANDLE memory = NULL;
    std::unordered_map<std::wstring, uint64_t> busyBefore; // by engine, in units of 100 ns
    LONGLONG timeBefore = 0;
};
