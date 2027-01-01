// Windows backend of SysInfo.h: NtQuerySystemInformation for CPU and processes, GpuCounters
// and DXGI for the GPU.
#include "GpuCounters.h"
#include "SysInfo.h"
#include <windows.h>
#include <winternl.h>
#include <dxgi.h>
#include <psapi.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <future>
#include <mutex>
#include <unordered_map>

namespace {

typedef NTSTATUS(NTAPI* NtQuerySystemInformationFn)(SYSTEM_INFORMATION_CLASS, PVOID, ULONG, PULONG);

NtQuerySystemInformationFn GetNtQuery() {
    static NtQuerySystemInformationFn fn = reinterpret_cast<NtQuerySystemInformationFn>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
    return fn;
}

uint64_t QpcNow100ns() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return static_cast<uint64_t>(c.QuadPart / static_cast<double>(f.QuadPart) * 1e7);
}

struct SystemQuery {
    std::vector<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION> prevCpu;
    std::unordered_map<ULONG_PTR, uint64_t> prevProcTime;
    uint64_t prevSampleQpc = 0;
    std::vector<unsigned char> procBuffer;
    GpuCounters gpuCounters;
    bool hasGpuCounters = false;
    bool gpuTried = false;
    std::string gpuName = "GPU";
    double vramTotalGB = 0.0;

    void InitGpu() {
        gpuTried = true;
        IDXGIFactory1* factory = nullptr;
        if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
            IDXGIAdapter1* adapter = nullptr;
            if (factory->EnumAdapters1(0, &adapter) == S_OK) {
                DXGI_ADAPTER_DESC1 desc = {};
                if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                    char name[128] = "GPU";
                    WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), NULL, NULL);
                    gpuName = name;
                    vramTotalGB = desc.DedicatedVideoMemory / (1024.0 * 1024.0 * 1024.0);
                }
                adapter->Release();
            }
            factory->Release();
        }
        hasGpuCounters = gpuCounters.Open();
        double load = 0.0, memory = 0.0;
        if (hasGpuCounters) gpuCounters.Read(load, memory); // later loads count from here
    }

    SysReadings Sample(bool withGpu, bool withProcesses) {
        SysReadings r;
        NtQuerySystemInformationFn query = GetNtQuery();
        const uint64_t nowQpc = QpcNow100ns();
        const double elapsed100ns = prevSampleQpc ? static_cast<double>(nowQpc - prevSampleQpc) : 0.0;

        // Per-core CPU
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        const int cores = (std::max)(1, static_cast<int>(si.dwNumberOfProcessors));
        std::vector<SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION> cpu(cores);
        if (query && query(SystemProcessorPerformanceInformation, cpu.data(), static_cast<ULONG>(cpu.size() * sizeof(cpu[0])), NULL) >= 0) {
            if (prevCpu.size() == cpu.size()) {
                double sum = 0.0;
                for (int i = 0; i < cores; ++i) {
                    const double idle = static_cast<double>(cpu[i].IdleTime.QuadPart - prevCpu[i].IdleTime.QuadPart);
                    const double busy = static_cast<double>((cpu[i].KernelTime.QuadPart - prevCpu[i].KernelTime.QuadPart) +
                                                            (cpu[i].UserTime.QuadPart - prevCpu[i].UserTime.QuadPart));
                    const double use = busy > 0.0 ? std::clamp(1.0 - idle / busy, 0.0, 1.0) : 0.0;
                    r.cores.push_back(use);
                    sum += use;
                }
                r.total = sum / cores;
            } else {
                r.cores.assign(cores, 0.0);
            }
            prevCpu = cpu;
        }

        // Memory
        MEMORYSTATUSEX ms = { sizeof(ms) };
        if (GlobalMemoryStatusEx(&ms)) {
            r.memTotalGB = ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);
            r.memUsedGB = (ms.ullTotalPhys - ms.ullAvailPhys) / (1024.0 * 1024.0 * 1024.0);
        }

        // GPU
        if (withGpu) {
            if (!gpuTried) InitGpu();
            double memory = 0.0;
            if (hasGpuCounters) {
                r.gpuValid = gpuCounters.Read(r.gpuLoad, memory);
                r.vramUsedGB = memory / (1024.0 * 1024.0 * 1024.0);
            }
            r.vramTotalGB = vramTotalGB;
        }

        // Processes, all in one call
        if (withProcesses && query) {
            ULONG needed = 0;
            if (procBuffer.empty()) procBuffer.resize(512 * 1024);
            NTSTATUS st;
            while ((st = query(SystemProcessInformation, procBuffer.data(), static_cast<ULONG>(procBuffer.size()), &needed)) == static_cast<NTSTATUS>(0xC0000004L)) {
                procBuffer.resize((std::max)(static_cast<size_t>(needed) + 64 * 1024, procBuffer.size() * 2));
            }
            if (st >= 0) {
                std::unordered_map<ULONG_PTR, uint64_t> seen;
                size_t offset = 0;
                for (;;) {
                    const auto* p = reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(procBuffer.data() + offset);
                    const ULONG_PTR pid = reinterpret_cast<ULONG_PTR>(p->UniqueProcessId);
                    // UserTime and KernelTime sit at bytes 32 and 40 of the reserved block.
                    LARGE_INTEGER user, kernel;
                    memcpy(&user, p->Reserved1 + 32, sizeof(user));
                    memcpy(&kernel, p->Reserved1 + 40, sizeof(kernel));
                    const uint64_t time = static_cast<uint64_t>(user.QuadPart + kernel.QuadPart);
                    seen[pid] = time;
                    if (pid != 0) {
                        SysProcess row;
                        row.pid = static_cast<unsigned long>(pid);
                        for (USHORT i = 0; p->ImageName.Buffer && i < p->ImageName.Length / sizeof(WCHAR); ++i) {
                            const WCHAR c = p->ImageName.Buffer[i];
                            row.name += (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
                        }
                        if (row.name.empty()) row.name = "System";
                        auto prev = prevProcTime.find(pid);
                        if (prev != prevProcTime.end() && elapsed100ns > 0.0 && time >= prev->second) {
                            row.cpu = static_cast<double>(time - prev->second) / (elapsed100ns * cores) * 100.0;
                        }
                        row.memMB = p->WorkingSetSize / (1024.0 * 1024.0);
                        r.processes.push_back(row);
                    }
                    if (p->NextEntryOffset == 0) break;
                    offset += p->NextEntryOffset;
                }
                prevProcTime.swap(seen);
                KeepBusiestProcesses(r.processes);
            }
        }

        prevSampleQpc = nowQpc;
        return r;
    }
};

// Monitors requesting the same counters can consume one machine-wide reading.
// Keep the future last so its worker finishes before the query is destroyed.
struct SharedQuery {
    SystemQuery query;
    std::mutex lock;
    uint64_t generation = 0;
    std::shared_future<SysReadings> pending;
};

std::shared_ptr<SharedQuery> AcquireQuery(int key) {
    static std::mutex lock;
    static std::weak_ptr<SharedQuery> queries[4];
    std::lock_guard guard(lock);
    auto current = queries[key].lock();
    if (!current) queries[key] = current = std::make_shared<SharedQuery>();
    return current;
}

} // namespace

struct SysSampler::Impl {
    int key = -1;
    uint64_t consumed = 0;
    std::shared_ptr<SharedQuery> shared;
    std::string shownGpuName = "GPU";
};

SysSampler::SysSampler() : impl(std::make_unique<Impl>()) {}
SysSampler::~SysSampler() = default;

bool SysSampler::Sample(bool withGpu, bool withProcesses, SysReadings& out) {
    const int key = (withGpu ? 1 : 0) + (withProcesses ? 2 : 0);
    if (key != impl->key) {
        impl->shared = AcquireQuery(key);
        impl->key = key;
        impl->consumed = 0;
    }
    auto& shared = *impl->shared;
    std::lock_guard guard(shared.lock);
    if (impl->consumed == shared.generation) {
        shared.pending = std::async(std::launch::async, [query = &shared.query, withGpu, withProcesses] {
            return query->Sample(withGpu, withProcesses);
        });
        ++shared.generation;
    }
    if (shared.pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    out = shared.pending.get();
    impl->consumed = shared.generation;
    impl->shownGpuName = shared.query.gpuName;
    return true;
}

const std::string& SysSampler::GpuName() const {
    return impl->shownGpuName;
}

ProcessUsage ReadProcessUsage() {
    ProcessUsage u;
    FILETIME created, exited, kernel, user;
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        const auto ticks = [](const FILETIME& t) { return (static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
        u.cpuSeconds = static_cast<double>(ticks(kernel) + ticks(user)) / 1e7;
    }
    PROCESS_MEMORY_COUNTERS pmc = { sizeof(pmc) };
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        u.ramMB = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    }
    return u;
}
