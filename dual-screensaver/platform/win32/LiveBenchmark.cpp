#include "Benchmark.h"
#include "CpuMeter.h"
#include "HostScreen.h"
#include "Random.h"
#include "ScreensaverRegistry.h"
#include "Settings.h"
#include "SystemMetrics.h"
#include "host/Host.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

// What GetProcessTimes reports, in whole clock ticks: the figure many monitoring tools show.
static double TickCpuMs()
{
	FILETIME created{}, exited{}, kernel{}, user{};
	GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
	auto ticks = [](FILETIME t) {
		return (static_cast<ULONGLONG>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
	};
	return static_cast<double>(ticks(kernel) + ticks(user)) / 10000.0;
}

int RunLiveBenchmark(const std::vector<int>& modes, int seconds)
{
	std::ofstream report("benchmark_report.txt");
	if (!report) return 1;
	HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\DualSaverInstanceMutex");
	if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
		if (mutex) CloseHandle(mutex);
		report << "Cannot start live benchmark while another saver is running.\n";
		return 1;
	}
	report << "LIVE: " << seconds << " s per saver on all monitors, including desktop capture and presentation.\n"
	       << CPU_NOTE << "Live, Others includes what Windows spends on showing the frames. Workers: App without Main.\n"
	       << "Draw times use the slowest monitor each frame. FPS counts host frames.\n"
	       << "At s: when the 200 ms peak ended. Ticks: App again, as GetProcessTimes counts it. Draw to Other split Main: first display, wait for the others,\n"
	       << "hand over changes, copy to windows, watch the desktop, messages and input. Sent: share of the displays copied per frame.\n"
	       << "Mode                  Avg ms   P95 ms     FPS" << CPU_HEADER
	       << "     At s    Ticks     Draw     Wait     Send    Paint  Desktop    Other   Sent %    Rects  Workers   Others   Displays\n";
	auto writeRow = [&](const char* name, const std::vector<double>& values) {
		report << std::left << std::setw(19) << name << std::right << std::fixed << std::setprecision(2);
		for (double value : values) {
			report << std::setw(9);
			if (value < 0.0) report << "-";
			else report << value;
		}
	};
	std::vector<double> sums;
	int finished = 0;
	int result = 0;
	for (const auto& def : ScreensaverRegistry::GetAll()) {
		if (!modes.empty() && std::find(modes.begin(), modes.end(), def.id) == modes.end()) continue;
		g_ModePrimary = g_ModeSecondary = def.id;
		SeedRand(12345);
		CreateMonitorWindows(false);
		if (MonitorWindows().empty()) {
			StopDesktopWatch();
			CloseMonitorWindows();
			report << "No monitor windows opened.\n";
			result = 1;
			break;
		}
		std::vector<double> draws;
		double total = 0.0;
		FrameCosts costs;
		const double startTicks = TickCpuMs();
		CpuMeter cpu;
		bool complete = false;
		RunFrameLoop([&]() {
			double slowest = 0.0;
			for (HWND hwnd : MonitorWindows()) {
				auto* screen = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
				if (screen) slowest = (std::max)(slowest, screen->lastRenderTimeMs);
			}
			draws.push_back(slowest);
			total += slowest;
			cpu.Sample();
			complete = cpu.Elapsed() >= seconds * 1000.0;
			return complete;
		}, &costs);
		const double tickMs = TickCpuMs() - startTicks;
		if (!draws.empty()) {
			std::sort(draws.begin(), draws.end());
			const std::array<double, 5> use = cpu.Values();
			const double others = cpu.Others();
			std::vector<double> row = { total / draws.size(), draws[draws.size() * 95 / 100], draws.size() * 1000.0 / cpu.Elapsed() };
			row.insert(row.end(), use.begin(), use.end());
			row.push_back(cpu.PeakShortAt() / 1000.0);
			row.push_back(cpu.Percent(tickMs));
			for (ULONG64 cycles : costs.cycles) row.push_back(cpu.Percent(SystemMetrics::CyclesToMs(cycles)));
			double pixels = 0.0;
			std::stringstream displays;
			for (HWND hwnd : MonitorWindows()) {
				RECT rect{};
				GetClientRect(hwnd, &rect);
				pixels += static_cast<double>(rect.right) * rect.bottom;
				displays << "  " << rect.right << "x" << rect.bottom;
			}
			row.push_back(costs.sentPixels * 100.0 / (pixels * draws.size()));
			row.push_back(static_cast<double>(costs.sentRects) / draws.size());
			row.push_back(use[0] - use[1]);
			row.push_back(others);
			writeRow(def.codeName, row);
			report << displays.str() << '\n';
			if (complete) {
				sums.resize(row.size());
				for (size_t i = 0; i < row.size(); ++i) sums[i] += row[i];
				++finished;
			}
			report.flush();
		}
		CloseMonitorWindows();
		if (!complete) {
			report << "Stopped early during " << def.codeName << ".\n";
			result = 3;
			break;
		}
	}
	if (finished > 1) {
		for (double& sum : sums) sum /= finished;
		writeRow("AVERAGE", sums);
		report << '\n';
	}
	CloseHandle(mutex);
	return result;
}
