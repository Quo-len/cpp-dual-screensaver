#include "SystemMetrics.h"
#include <algorithm>
#include <psapi.h>
#include <dxgi.h>
#include <dxgi1_4.h>
#include <stdio.h>
#include <cstring>
#include <numeric>
#include <vector>

#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "dxgi.lib")

namespace SystemMetrics {

// Cycle counts are exact, while GetProcessTimes counts whole 15.6 ms clock ticks, which is far
// too coarse for a saver that works a few milliseconds per frame.
static double CyclesPerMs()
{
	static const double s_rate = []() {
		LARGE_INTEGER freq, from, to;
		QueryPerformanceFrequency(&freq);
		QueryPerformanceCounter(&from);
		const ULONG64 start = ReadTimeStampCounter();
		Sleep(50);
		QueryPerformanceCounter(&to);
		const ULONG64 end = ReadTimeStampCounter();
		return static_cast<double>(end - start) * freq.QuadPart / (1000.0 * (to.QuadPart - from.QuadPart));
	}();
	return s_rate;
}

double CyclesToMs(ULONG64 cycles) { return static_cast<double>(cycles) / CyclesPerMs(); }

double ProcessCpuMs()
{
	ULONG64 cycles = 0;
	QueryProcessCycleTime(GetCurrentProcess(), &cycles);
	return CyclesToMs(cycles);
}

double ThreadCpuMs()
{
	ULONG64 cycles = 0;
	QueryThreadCycleTime(GetCurrentThread(), &cycles);
	return CyclesToMs(cycles);
}

double IdleCpuMs()
{
	ULONG size = 0;
	QueryIdleProcessorCycleTime(&size, nullptr);
	std::vector<ULONG64> idle(size / sizeof(ULONG64));
	if (!QueryIdleProcessorCycleTime(&size, idle.data())) return 0.0;
	return CyclesToMs(std::accumulate(idle.begin(), idle.end(), 0ull));
}

double GetCpuUsage()
{
	static ULONGLONG s_lastMs = 0;
	static double s_lastCpuMs = 0.0;
	static double s_cpuPercent = 0.0;

	const ULONGLONG now = GetTickCount64();
	if (s_lastMs != 0 && now - s_lastMs < 200) return s_cpuPercent;

	const double cpuMs = ProcessCpuMs();
	if (s_lastMs != 0) {
		SYSTEM_INFO info;
		GetSystemInfo(&info);
		s_cpuPercent = (std::min)(100.0, (cpuMs - s_lastCpuMs) * 100.0 / (static_cast<double>(now - s_lastMs) * info.dwNumberOfProcessors));
	}
	s_lastMs = now;
	s_lastCpuMs = cpuMs;
	return s_cpuPercent;
}

double GetVramUsageMB(char* outAdapterName, size_t nameBufSize)
{
	static IDXGIFactory4* s_pFactory = nullptr;
	static IDXGIAdapter3* s_pAdapter = nullptr;
	static bool s_inited = false;
	static char s_adapterName[128] = "GPU";

	if (!s_inited)
	{
		s_inited = true;
		if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&s_pFactory))))
		{
			IDXGIAdapter* pAdapt = nullptr;
			if (SUCCEEDED(s_pFactory->EnumAdapters(0, &pAdapt)))
			{
				DXGI_ADAPTER_DESC desc;
				if (SUCCEEDED(pAdapt->GetDesc(&desc)))
				{
					WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, s_adapterName, sizeof(s_adapterName), NULL, NULL);
				}
				pAdapt->QueryInterface(IID_PPV_ARGS(&s_pAdapter));
				pAdapt->Release();
			}
		}
	}

	if (outAdapterName && nameBufSize > 0)
	{
		strncpy_s(outAdapterName, nameBufSize, s_adapterName, _TRUNCATE);
	}

	if (s_pAdapter)
	{
		DXGI_QUERY_VIDEO_MEMORY_INFO memInfo = {};
		if (SUCCEEDED(s_pAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memInfo)))
		{
			return (double)memInfo.CurrentUsage / (1024.0 * 1024.0);
		}
	}
	return 0.0;
}

ProcessMetrics GetCurrentMetrics()
{
	ProcessMetrics metrics;
	metrics.cpuPercent = GetCpuUsage();
	metrics.vramMB = GetVramUsageMB(metrics.gpuName, sizeof(metrics.gpuName));

	PROCESS_MEMORY_COUNTERS pmc = { sizeof(pmc) };
	if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
	{
		metrics.ramMB = (double)pmc.WorkingSetSize / (1024.0 * 1024.0);
		metrics.peakRamMB = (double)pmc.PeakWorkingSetSize / (1024.0 * 1024.0);
		metrics.commitMB = (double)pmc.PagefileUsage / (1024.0 * 1024.0);
	}

	metrics.gdiHandles = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
	return metrics;
}

} // namespace SystemMetrics
