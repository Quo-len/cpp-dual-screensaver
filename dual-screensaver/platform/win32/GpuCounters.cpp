#include "GpuCounters.h"
#include <algorithm>
#include <cstring>
#include <cwchar>
#include <string_view>
#include <vector>

#pragma comment(lib, "advapi32.lib")

namespace {

constexpr ULONG UTILIZATION = 2;     // of "GPU Engine"
constexpr ULONG DEDICATED_USAGE = 2; // of "GPU Adapter Memory"

bool FindCounterSets(GUID& engine, GUID& memory) {
    DWORD count = 0;
    if (PerfEnumerateCounterSet(NULL, NULL, 0, &count) != ERROR_NOT_ENOUGH_MEMORY) return false;
    std::vector<GUID> sets(count);
    if (PerfEnumerateCounterSet(NULL, sets.data(), count, &count) != ERROR_SUCCESS) return false;
    bool hasEngine = false;
    bool hasMemory = false;
    for (const GUID& set : sets) {
        wchar_t name[64];
        DWORD size = 0;
        // Longer names fail, and are none of these two.
        if (PerfQueryCounterSetRegistrationInfo(NULL, &set, PERF_REG_COUNTERSET_ENGLISH_NAME, 0,
                                                reinterpret_cast<BYTE*>(name), sizeof(name), &size) != ERROR_SUCCESS) continue;
        if (std::wcscmp(name, L"GPU Engine") == 0) {
            engine = set;
            hasEngine = true;
        } else if (std::wcscmp(name, L"GPU Adapter Memory") == 0) {
            memory = set;
            hasMemory = true;
        }
        if (hasEngine && hasMemory) return true;
    }
    return false;
}

// A query for all instances of one counter: the order of several in one query is not fixed.
HANDLE OpenCounter(const GUID& set, ULONG counter) {
    HANDLE query = NULL;
    if (PerfOpenQueryHandle(NULL, &query) != ERROR_SUCCESS) return NULL;
    struct {
        PERF_COUNTER_IDENTIFIER id;
        wchar_t instance[4]; // padded to 8 bytes
    } block = {};
    block.id.CounterSetGuid = set;
    block.id.Size = sizeof(block);
    block.id.CounterId = counter;
    block.id.InstanceId = 0xFFFFFFFF;
    wcscpy_s(block.instance, PERF_WILDCARD_INSTANCE);
    if (PerfAddCounters(query, &block.id, sizeof(block)) == ERROR_SUCCESS && block.id.Status == ERROR_SUCCESS) return query;
    PerfCloseQueryHandle(query);
    return NULL;
}

// Calls visit(name, value) for every instance. Returns the time of the reading in units of 100 ns,
// or 0 when it failed.
template <typename Visit>
LONGLONG ReadCounter(HANDLE query, Visit visit) {
    DWORD size = 0;
    std::vector<BYTE> buffer;
    ULONG status = PerfQueryCounterData(query, NULL, 0, &size);
    while (status == ERROR_NOT_ENOUGH_MEMORY) {
        buffer.resize(size + 4096); // processes can start in between
        status = PerfQueryCounterData(query, reinterpret_cast<PERF_DATA_HEADER*>(buffer.data()), static_cast<DWORD>(buffer.size()), &size);
    }
    if (status != ERROR_SUCCESS || buffer.empty()) return 0;

    const auto* header = reinterpret_cast<const PERF_DATA_HEADER*>(buffer.data());
    const auto* counter = reinterpret_cast<const PERF_COUNTER_HEADER*>(header + 1);
    if (header->dwNumCounters != 1 || counter->dwStatus != ERROR_SUCCESS || counter->dwType != PERF_MULTIPLE_INSTANCES) return 0;
    const auto* all = reinterpret_cast<const PERF_MULTI_INSTANCES*>(counter + 1);
    const BYTE* at = reinterpret_cast<const BYTE*>(all + 1);
    for (ULONG i = 0; i < all->dwInstances; ++i) {
        const auto* instance = reinterpret_cast<const PERF_INSTANCE_HEADER*>(at);
        const auto* data = reinterpret_cast<const PERF_COUNTER_DATA*>(at + instance->Size);
        uint64_t value = 0;
        std::memcpy(&value, data + 1, (std::min)(static_cast<size_t>(data->dwDataSize), sizeof(value)));
        visit(std::wstring_view(reinterpret_cast<const wchar_t*>(instance + 1)), value);
        at += instance->Size + data->dwSize;
    }
    return header->PerfTime100NSec;
}

} // namespace

GpuCounters::~GpuCounters() {
    if (engines) PerfCloseQueryHandle(engines);
    if (memory) PerfCloseQueryHandle(memory);
}

bool GpuCounters::Open() {
    GUID engineSet = {};
    GUID memorySet = {};
    if (!FindCounterSets(engineSet, memorySet)) return false;
    engines = OpenCounter(engineSet, UTILIZATION);
    memory = OpenCounter(memorySet, DEDICATED_USAGE);
    return engines && memory;
}

bool GpuCounters::Read(double& load, double& memoryBytes) {
    memoryBytes = 0.0;
    ReadCounter(memory, [&](std::wstring_view, uint64_t value) { memoryBytes += static_cast<double>(value); });

    std::unordered_map<std::wstring, uint64_t> busyNow;
    uint64_t busy = 0;
    const LONGLONG now = ReadCounter(engines, [&](std::wstring_view name, uint64_t value) {
        if (!name.ends_with(L"engtype_3D")) return;
        const auto before = busyBefore.find(std::wstring(name));
        if (before != busyBefore.end() && value > before->second) busy += value - before->second;
        busyNow.emplace(name, value);
    });
    if (now == 0) return false;
    const LONGLONG passed = now - timeBefore;
    const bool first = timeBefore == 0;
    busyBefore.swap(busyNow);
    timeBefore = now;
    if (first || passed <= 0) return false;
    load = (std::min)(static_cast<double>(busy) / static_cast<double>(passed), 1.0);
    return true;
}
