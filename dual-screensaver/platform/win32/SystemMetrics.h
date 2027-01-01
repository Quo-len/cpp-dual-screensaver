#pragma once
#include <windows.h>
#include <cstdint>

struct ProcessMetrics {
    double cpuPercent = 0.0;
    double ramMB = 0.0;
    double peakRamMB = 0.0;
    double commitMB = 0.0;
    double vramMB = 0.0;
    char gpuName[128] = { 0 };
    DWORD gdiHandles = 0;
};

namespace SystemMetrics {
    // CPU time used so far by the process and by the calling thread, measured in cycles.
    double ProcessCpuMs();
    double ThreadCpuMs();
    // Time all processors together have spent idle since the PC started, measured in cycles.
    double IdleCpuMs();
    double CyclesToMs(ULONG64 cycles);
    double GetCpuUsage();
    double GetVramUsageMB(char* outAdapterName = nullptr, size_t nameBufSize = 0);
    ProcessMetrics GetCurrentMetrics();
}
