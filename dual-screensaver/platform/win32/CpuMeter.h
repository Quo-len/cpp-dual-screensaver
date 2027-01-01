#pragma once
#include "SystemMetrics.h"
#include <algorithm>
#include <array>
#include <deque>
#include <iomanip>
#include <ostream>

// CPU use of the whole app, its main thread and the rest of the PC during a benchmark, in percent of
// the machine. Sample on the UI thread. The app includes that thread and all render and capture workers.
class CpuMeter {
public:
	CpuMeter() {
		LARGE_INTEGER frequency;
		QueryPerformanceFrequency(&frequency);
		msPerTick = 1000.0 / frequency.QuadPart;
		SYSTEM_INFO info;
		GetSystemInfo(&info);
		percent = 100.0 / (std::max)(1ul, info.dwNumberOfProcessors);
		first = Read();
		firstIdle = SystemMetrics::IdleCpuMs();
		recent.push_back(first);
	}

	void Sample() {
		const CpuSample now = Read();
		recent.push_back(now);
		// The F5 HUD samples at about 200 ms. Keep that peak as well as the one-second peaks.
		while (now.wall - recent[shortStart + 1].wall >= 200.0) ++shortStart;
		const CpuSample& shortFrom = recent[shortStart];
		const double shortSpan = now.wall - shortFrom.wall;
		const double shortCpu = (now.process - shortFrom.process) * percent / shortSpan;
		if (shortSpan >= 200.0 && shortCpu > peakShort) {
			peakShort = shortCpu;
			peakShortAt = now.wall - first.wall;
		}
		while (now.wall - recent[1].wall >= 1000.0) {
			recent.pop_front();
			--shortStart;
		}
		const CpuSample& from = recent.front();
		const double span = now.wall - from.wall;
		if (span >= 1000.0) {
			peakProcess = (std::max)(peakProcess, (now.process - from.process) * percent / span);
			peakMain = (std::max)(peakMain, (now.main - from.main) * percent / span);
		}
	}

	double Elapsed() const { return recent.back().wall - first.wall; }
	double PeakShortAt() const { return peakShortAt; }
	double ProcessTime() const { return recent.back().process - first.process; }
	double Percent(double cpuMs) const { return cpuMs * percent / (std::max)(0.001, Elapsed()); }
	// Call right after the last Sample().
	double Others() const {
		const double idle = Percent(SystemMetrics::IdleCpuMs() - firstIdle);
		return (std::max)(0.0, 100.0 - idle - Percent(ProcessTime()));
	}
	// In the order of CPU_HEADER; a peak is negative when the run was too short for it.
	std::array<double, 5> Values() const {
		return { Percent(ProcessTime()), Percent(recent.back().main - first.main), peakProcess, peakMain, peakShort };
	}
	void Report(std::ostream& out) const {
		out << std::fixed << std::setprecision(2);
		for (double value : Values()) {
			out << std::setw(9);
			if (value < 0.0) out << "-";
			else out << value;
		}
	}

private:
	struct CpuSample {
		double wall;
		double process;
		double main;
	};

	CpuSample Read() const {
		const double process = SystemMetrics::ProcessCpuMs();
		const double main = SystemMetrics::ThreadCpuMs();
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		return { now.QuadPart * msPerTick, process, main };
	}
	double msPerTick, percent;
	double peakProcess = -1, peakMain = -1, peakShort = -1, peakShortAt = 0;
	double firstIdle = 0;
	size_t shortStart = 0;
	CpuSample first{};
	std::deque<CpuSample> recent;
};

inline constexpr const char* CPU_HEADER = "      App     Main   App 1s  Main 1s  App .2s";
inline constexpr const char* CPU_NOTE =
	"CPU % of the whole PC. App: everything DualSaver does. Main: its main thread. 1s, .2s: busiest second and 200 ms (- if shorter).\n"
	"Others: everything else on the PC, so a high value means that the run was disturbed.\n";
