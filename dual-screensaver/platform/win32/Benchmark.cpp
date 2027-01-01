#include "Benchmark.h"
#include "host/Host.h"
#include "Settings.h"
#include "HostScreen.h"
#include "dual-screensaver.h"
#include "SystemMetrics.h"
#include "BackBuffer.h"
#include "DamageCheck.h"
#include "PixelCanvas.h"

#include <iostream>
#include <deque>
#include <chrono>
#include <thread>
#include <fstream>
#include <sstream>
#include <vector>
#include <algorithm>
#include <iomanip>
#include <stdio.h>
#include <psapi.h>
#include "Clock.h"
#include "Random.h"
#include <map>
#include <string>

#pragma comment(lib, "psapi.lib")

struct BenchResult {
	int index;
	const wchar_t* name;
	double avgMs;
	double minMs;
	double maxMs;
	double p95Ms;
	double maxFps;
	double ramMB;
	double cpuPercent;
	int gdiLeaks;
	double changedPct;
	bool passed;
	std::string status;
};

static bool s_abortVisual = false;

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

namespace {

struct CpuSample {
	double wall;
	double process;
	double main;
};

// Sample on the UI thread. The process includes that thread and all render and capture workers.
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
	void Report(std::ostream& out) const {
		out << std::fixed << std::setprecision(2)
		    << std::setw(9) << Percent(ProcessTime()) << std::setw(9) << Percent(recent.back().main - first.main);
		if (Elapsed() >= 1000.0) out << std::setw(9) << peakProcess << std::setw(9) << peakMain;
		else out << std::setw(9) << "-" << std::setw(9) << "-";
		if (Elapsed() >= 200.0) out << std::setw(9) << peakShort;
		else out << std::setw(9) << "-";
	}

private:
	CpuSample Read() const {
		const double process = SystemMetrics::ProcessCpuMs();
		const double main = SystemMetrics::ThreadCpuMs();
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		return { now.QuadPart * msPerTick, process, main };
	}
	double msPerTick, percent;
	double peakProcess = 0, peakMain = 0, peakShort = 0, peakShortAt = 0;
	size_t shortStart = 0;
	CpuSample first{};
	std::deque<CpuSample> recent;
};

constexpr const char* CPU_HEADER = "  Process     Main  Proc 1s  Main 1s Proc .2s";
constexpr const char* CPU_NOTE = "Measured CPU % of machine: process (includes main), main thread, rolling peaks over 1 s and 200 ms (- if shorter).\n";

} // namespace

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
	       << CPU_NOTE << "Draw times use the slowest monitor each frame. FPS counts host frames.\n"
	       << "At s: when the 200 ms peak ended. Ticks: the process again, as GetProcessTimes counts it. Draw to Other split Main: first display, wait for the others,\n"
	       << "hand over changes, copy to windows, watch the desktop, messages and input. Sent: share of the displays copied per frame.\n"
	       << "Mode                  Avg ms   P95 ms     FPS" << CPU_HEADER
	       << "     At s    Ticks     Draw     Wait     Send    Paint  Desktop    Other   Sent %    Rects   Displays\n";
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
			report << std::left << std::setw(20) << def.codeName << std::right << std::fixed << std::setprecision(2)
			       << std::setw(8) << total / draws.size() << std::setw(9) << draws[draws.size() * 95 / 100]
			       << std::setw(8) << draws.size() * 1000.0 / cpu.Elapsed();
			cpu.Report(report);
			double pixels = 0.0;
			std::stringstream displays;
			for (HWND hwnd : MonitorWindows()) {
				RECT rect{};
				GetClientRect(hwnd, &rect);
				pixels += static_cast<double>(rect.right) * rect.bottom;
				displays << "  " << rect.right << "x" << rect.bottom;
			}
			report << std::setw(9) << cpu.PeakShortAt() / 1000.0 << std::setw(9) << cpu.Percent(tickMs);
			for (ULONG64 cycles : costs.cycles) report << std::setw(9) << cpu.Percent(SystemMetrics::CyclesToMs(cycles));
			report << std::setw(9) << costs.sentPixels * 100.0 / (pixels * draws.size())
			       << std::setw(9) << static_cast<double>(costs.sentRects) / draws.size() << displays.str() << '\n';
			report.flush();
		}
		CloseMonitorWindows();
		if (!complete) {
			report << "Stopped early during " << def.codeName << ".\n";
			result = 3;
			break;
		}
	}
	CloseHandle(mutex);
	return result;
}

static LRESULT CALLBACK BenchWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
		s_abortVisual = true;
		DestroyWindow(hWnd);
		return 0;
	}
	if (msg == WM_CLOSE || msg == WM_DESTROY) {
		s_abortVisual = true;
		return 0;
	}
	return DefWindowProc(hWnd, msg, wParam, lParam);
}

int RunBenchmark(int width, int height, int warmupFrames, int benchFrames, bool visual, bool transparent, const std::vector<int>& modes, bool paced)
{
	AllocConsole();
	FILE* fDummy;
	freopen_s(&fDummy, "CONOUT$", "w", stdout);
	freopen_s(&fDummy, "CONOUT$", "w", stderr);

	std::ofstream outFile("benchmark_report.txt", std::ios::out | std::ios::trunc);

	SYSTEM_INFO sysInfo;
	GetSystemInfo(&sysInfo);
	DWORD numCores = sysInfo.dwNumberOfProcessors ? sysInfo.dwNumberOfProcessors : 1;

	// Headless runs draw as fast as they can, but the savers see the 30 fps clock of real use:
	// without it one that starts slowly would be measured before it shows anything.
	constexpr uint64_t clockStart = 100000;
	auto setFrameClock = [&](int frame) {
		if (!visual) SetTestClock(true, clockStart + static_cast<uint64_t>(frame) * 33);
	};

	auto logBoth = [&](const std::string& text) {
		std::cout << text;
		if (outFile.is_open()) {
			outFile << text;
			outFile.flush();
		}
		OutputDebugStringA(text.c_str());
	};

	std::stringstream header;
	header << "\n"
	       << "==========================================================================================================\n"
	       << "                         DUAL SCREENSAVER " << (visual ? "VISUAL SHOWCASE &" : (paced ? "PACED HEADLESS" : "HEADLESS")) << " BENCHMARK\n"
	       << "                Resolution: " << width << "x" << height 
	       << " | Frames: " << benchFrames << " (" << warmupFrames << " warmup) | Engine: Win32 GDI (0% GPU)\n"
	       << (transparent ? "                Transparent: savers with the option, keying out black included in the time\n" : "")
	       << "==========================================================================================================\n"
	       << CPU_NOTE << "30fps and Peak30 estimate one display at 30 FPS, average and busiest 30 consecutive frames.\n"
	       << " #   Renderer Name                 Avg (ms)   P95 (ms)   Max FPS   30fps   Peak30    RAM (MB)   GDI Leaks  Status    "
	       << CPU_HEADER
	       << (transparent ? " Changed" : "") << "\n"
	       << "----------------------------------------------------------------------------------------------------------\n";
	logBoth(header.str());

	HWND benchWnd = NULL;
	HDC winHdc = NULL;
	s_abortVisual = false;

	if (visual) {
		WNDCLASSEXW wc = { sizeof(wc) };
		wc.lpfnWndProc = BenchWndProc;
		wc.hInstance = GetModuleHandle(NULL);
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = L"DualSaverVisualBench";
		RegisterClassExW(&wc);

		int screenW = GetSystemMetrics(SM_CXSCREEN);
		int screenH = GetSystemMetrics(SM_CYSCREEN);
		int dispW = (width <= screenW) ? width : screenW;
		int dispH = (height <= screenH) ? height : screenH;

		benchWnd = CreateWindowExW(WS_EX_APPWINDOW, L"DualSaverVisualBench",
			L"Dual Screensaver - Visual Benchmark Showcase (Press ESC to Exit)",
			WS_POPUP | WS_VISIBLE,
			(screenW - dispW) / 2, (screenH - dispH) / 2, dispW, dispH,
			NULL, NULL, GetModuleHandle(NULL), NULL);
		if (benchWnd) {
			winHdc = GetDC(benchWnd);
			ShowWindow(benchWnd, SW_SHOW);
			UpdateWindow(benchWnd);
		}
	}

	HDC screenDC = GetDC(NULL);
	DibSurface surface;
	surface.Ensure(screenDC, width, height);
	ReleaseDC(NULL, screenDC);
	HDC memDC = surface.dc;

	RECT rect = { 0, 0, width, height };

	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);

	std::vector<BenchResult> results;
	int totalFails = 0;
	LARGE_INTEGER totalStart, totalEnd;
	QueryPerformanceCounter(&totalStart);

	const double sessionStartMs = SystemMetrics::ProcessCpuMs();
	DWORD initialGdiHandles = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
	DWORD peakGdiHandles = initialGdiHandles;

	double peakCpuPercent = 0.0;
	double sumCpuPercent = 0.0;
	int screensaverCount = 0;

	for (int mode = 0; mode < g_numScreensavers; ++mode)
	{
		if (s_abortVisual) break;
		if (!modes.empty() && std::find(modes.begin(), modes.end(), mode) == modes.end()) continue;
		const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
		if (transparent && (!def || !def->transparentOption)) continue;
		DWORD gdiInitial = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

		if (!visual) SeedRand(12345);
		setFrameClock(0);
		HostScreen* data = new HostScreen();
		data->isPrimary = true;
		data->isPreview = false;
		data->SetTerminalFont(TerminalFont(g_TextSize));
		data->startTime = NowMs();

		RenderContext ctx;
		ctx.data = data;
		ctx.width = width;
		ctx.height = height;
		ctx.frame = FrameFromDC(memDC);
		int cellW = 0, cellH = 0;
		if (GdiCellSize(memDC, data->hFont, cellW, cellH)) ctx.SetCell(cellW, cellH);
		ctx.deltaTime = 0.033f;
		ctx.totalTime = 0.0;
		ctx.frameIndex = 0;

		// Like the window loop, savers that keep their previous frame get an uncleared buffer.
		const bool clearsFrame = !def || !def->skipsClear;

		// 1. Warmup iterations (settles simulation and initial GDI subsystem cache)
		for (int w = 0; w < warmupFrames; ++w) {
			if (s_abortVisual) break;
			ctx.frameIndex = w;
			setFrameClock(w);
			ctx.totalTime = w * 0.033;
			GdiFlush();
			if (clearsFrame) ClearFrame(ctx.frame, ctx.frame.Bounds());
			data->BeginFrameDamage();
			ScreensaverRegistry::Execute(mode, ctx);
			data->fullRedraw = false;
			if (visual && winHdc) {
				BitBlt(winHdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);
				MSG msg;
				while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
					TranslateMessage(&msg);
					DispatchMessage(&msg);
				}
			}
		}

		// 2. Timed benchmark iterations
		std::vector<double> frameTimes;
		frameTimes.reserve(benchFrames);
		double totalMs = 0.0;
		double changedPixels = 0.0;
		double minMs = 1e9;
		double maxMs = 0.0;

		DWORD gdiMidPoint = 0;
		int halfFrames = benchFrames / 2;

		constexpr int fps = 30;
		double samples[fps] = {};
		CpuMeter cpu;
		double peakMs = 0.0;
		const auto start = std::chrono::steady_clock::now();

		for (int f = 0; f < benchFrames; ++f) {
			if (s_abortVisual) break;
			if (f == halfFrames) {
				gdiMidPoint = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
			}

			ctx.frameIndex = warmupFrames + f;
			setFrameClock(warmupFrames + f);
			ctx.totalTime = (warmupFrames + f) * 0.033;

			// Same frame the window loop hands to renderers; not part of the timing.
			GdiFlush();
			if (clearsFrame) ClearFrame(ctx.frame, ctx.frame.Bounds());
			data->BeginFrameDamage();
			GdiFlush();

			LARGE_INTEGER t0, t1;
			QueryPerformanceCounter(&t0);
			ScreensaverRegistry::Execute(mode, ctx);
			if (transparent) ScreensaverRegistry::KeyChangedArea(def->overlayKey, ctx.frame, *data);
			QueryPerformanceCounter(&t1);
			if (data->dirtyAll || data->fullRedraw) {
				changedPixels += static_cast<double>(width) * height;
			} else {
				for (const IRect& r : data->dirtyRects) {
					const IRect c = IntersectRects(r, ctx.frame.Bounds());
					changedPixels += static_cast<double>(c.right - c.left) * (c.bottom - c.top);
				}
			}
			data->fullRedraw = false;

			double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;
			frameTimes.push_back(ms);
			totalMs += ms;
			if (ms < minMs) minMs = ms;
			if (ms > maxMs) maxMs = ms;

			if (visual && winHdc) {
				char hudBuf[128];
				sprintf_s(hudBuf, " [%02d/%02d] %ls | Frame: %.2f ms | ESC to exit ", mode, g_numScreensavers - 1, g_modeNames[mode], ms);
				RECT card = { 20, 20, 460, 52 };
				HBRUSH bg = CreateSolidBrush(RGB(15, 22, 32));
				FillRect(memDC, &card, bg);
				DeleteObject(bg);
				SetBkMode(memDC, TRANSPARENT);
				SetTextColor(memDC, RGB(100, 230, 140));
				DrawTextA(memDC, hudBuf, -1, &card, DT_SINGLELINE | DT_VCENTER | DT_CENTER);

				BitBlt(winHdc, 0, 0, width, height, memDC, 0, 0, SRCCOPY);
				MSG msg;
				while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
					TranslateMessage(&msg);
					DispatchMessage(&msg);
				}
			}
			if (paced) std::this_thread::sleep_until(start + std::chrono::microseconds((f + 1) * 1000000LL / fps));
			cpu.Sample();
			const double now = cpu.ProcessTime();
			double& previous = samples[frameTimes.size() % fps];
			if (frameTimes.size() >= fps) peakMs = (std::max)(peakMs, now - previous);
			previous = now;
		}

		if (s_abortVisual || frameTimes.empty()) {
			delete data;
			break;
		}
		const double procMs = cpu.ProcessTime();
		DWORD gdiAfterBench = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

		// Compute RAM
		PROCESS_MEMORY_COUNTERS pmc = { sizeof(pmc) };
		GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
		double ramMB = (double)pmc.WorkingSetSize / (1024.0 * 1024.0);

		const double cpuPercent = procMs * fps / (10.0 * numCores * benchFrames);
		const double peak = benchFrames >= fps ? peakMs / (10.0 * numCores) : cpuPercent;
		peakCpuPercent = (std::max)(peakCpuPercent, peak);
		sumCpuPercent += cpuPercent;
		screensaverCount++;

		DWORD curGdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
		if (curGdi > peakGdiHandles) peakGdiHandles = curGdi;

		// 3. Cleanup HostScreen
		SetTestClock(false);
		delete data;

		// Compute metrics
		double avgMs = totalMs / benchFrames;
		std::sort(frameTimes.begin(), frameTimes.end());
		const size_t p95Index = static_cast<size_t>(benchFrames * 0.95);
		double p95Ms = frameTimes[p95Index];
		double maxFps = (avgMs > 0.0001) ? (1000.0 / avgMs) : 99999.0;

		// A real leak accumulates every frame across the second half of execution
		int sustainedLeak = (int)(gdiAfterBench - gdiMidPoint);
		if (sustainedLeak < 0) sustainedLeak = 0;

		BenchResult res;
		res.index = mode;
		res.name = g_modeNames[mode];
		res.avgMs = avgMs;
		res.minMs = minMs;
		res.maxMs = maxMs;
		res.p95Ms = p95Ms;
		res.maxFps = maxFps;
		res.ramMB = ramMB;
		res.cpuPercent = cpuPercent;
		res.gdiLeaks = sustainedLeak;
		res.changedPct = changedPixels * 100.0 / (static_cast<double>(width) * height * benchFrames);

		if (sustainedLeak > 0) {
			res.passed = false;
			res.status = "FAIL (Leak)";
			totalFails++;
		} else if (avgMs > 16.67) {
			res.passed = true;
			res.status = "WARN (>60fps)";
		} else {
			res.passed = true;
			res.status = "PASS";
		}

		results.push_back(res);

		// Convert wide name for output
		char narrowName[64];
		WideCharToMultiByte(CP_UTF8, 0, res.name, -1, narrowName, sizeof(narrowName), NULL, NULL);

		std::stringstream line;
		line << " " << std::setw(2) << std::setfill('0') << mode << "  "
		     << std::setfill(' ') << std::left << std::setw(28) << narrowName
		     << std::right << std::fixed << std::setprecision(2)
		     << std::setw(7) << avgMs << " ms"
		     << std::setw(8) << p95Ms << " ms"
		     << std::setw(9) << (int)maxFps
		     << std::setw(7) << cpuPercent << " %"
		     << std::setw(7) << peak << " %"
		     << std::setw(8) << std::setprecision(1) << ramMB << " MB"
		     << std::setw(11) << res.gdiLeaks << "  "
		     << std::left << std::setw(10) << res.status;
		line << std::right;
		cpu.Report(line);
		if (transparent) line << std::setw(6) << std::setprecision(1) << res.changedPct << " %";
		line << "\n";
		logBoth(line.str());
	}

	QueryPerformanceCounter(&totalEnd);
	double totalDurationSec = (double)(totalEnd.QuadPart - totalStart.QuadPart) / (double)freq.QuadPart;

	surface.Release();

	if (benchWnd) {
		if (winHdc) ReleaseDC(benchWnd, winHdc);
		DestroyWindow(benchWnd);
	}

	const double totalProcCpuMs = SystemMetrics::ProcessCpuMs() - sessionStartMs;
	ProcessMetrics finalMetrics = SystemMetrics::GetCurrentMetrics();
	if (finalMetrics.gdiHandles > peakGdiHandles) peakGdiHandles = finalMetrics.gdiHandles;

	double overallAppCpuAvg = (totalDurationSec > 0.0) ? ((totalProcCpuMs / (totalDurationSec * 1000.0)) * 100.0 / (double)numCores) : 0.0;
	double perModeAvgCpu = (screensaverCount > 0) ? (sumCpuPercent / (double)screensaverCount) : 0.0;
	int totalScreensaverLeaks = 0;
	for (const auto& r : results) totalScreensaverLeaks += r.gdiLeaks;

	// Summary
	std::stringstream summary;
	summary << "----------------------------------------------------------------------------------------------------------\n"
	        << " Summary: " << static_cast<int>(results.size()) << " screensavers tested | "
	        << (static_cast<int>(results.size()) - totalFails) << " Passed | "
	        << totalFails << " Failed | Duration: "
	        << std::fixed << std::setprecision(2) << totalDurationSec << "s\n"
	        << "==========================================================================================================\n"
	        << "                         OVERALL APPLICATION RESOURCE UTILIZATION\n"
	        << "==========================================================================================================\n"
	        << " Process CPU Usage   : Session avg (includes warmup): " << std::setprecision(1) << overallAppCpuAvg
	        << "% (30 FPS estimate, mode avg: " << perModeAvgCpu << "%, peak: " << peakCpuPercent << "%)\n"
	        << "                       Total Process CPU Time: " << (int)totalProcCpuMs << " ms (" << numCores << " CPU cores detected)\n"
	        << " Memory / RAM        : Working Set: " << std::setprecision(1) << finalMetrics.ramMB
	        << " MB | Peak Working Set: " << finalMetrics.peakRamMB 
	        << " MB | Private Commit: " << finalMetrics.commitMB << " MB\n"
	        << " GPU & Video Memory  : " << (finalMetrics.gpuName[0] ? finalMetrics.gpuName : "GPU")
	        << " | Process VRAM: " << std::setprecision(1) << finalMetrics.vramMB << " MB | Engine: GDI Software (~0% GPU)\n"
	        << " GDI Resource Totals : Initial: " << initialGdiHandles << " | Peak: " << peakGdiHandles 
	        << " | Final: " << finalMetrics.gdiHandles << " | Screensaver Leaks: " << totalScreensaverLeaks << " objects\n"
	        << "==========================================================================================================\n\n";
	logBoth(summary.str());

	return (totalFails == 0) ? 0 : 1;
}

namespace {

constexpr int GOLDEN_W = 1280;
constexpr int GOLDEN_H = 720;
constexpr int GOLDEN_FRAMES[] = { 1, 30, 90 };
constexpr uint64_t GOLDEN_CLOCK_START = 1000000;

// Savers that show live data (wall clock, system load) cannot have fixed frames.
bool GoldenSkips(int mode) { return mode == 11 || mode == 41; }

uint64_t HashPixels(const uint32_t* px, size_t count) {
	uint64_t h = 1469598103934665603ull;
	for (size_t i = 0; i < count; ++i) {
		h ^= px[i] & 0x00FFFFFFu;
		h *= 1099511628211ull;
	}
	return h;
}

void WriteBmp(const std::string& path, const uint32_t* px, int w, int h) {
	BITMAPFILEHEADER fh = {};
	BITMAPINFOHEADER ih = {};
	ih.biSize = sizeof(ih);
	ih.biWidth = w;
	ih.biHeight = -h;
	ih.biPlanes = 1;
	ih.biBitCount = 32;
	ih.biCompression = BI_RGB;
	fh.bfType = 0x4D42;
	fh.bfOffBits = sizeof(fh) + sizeof(ih);
	fh.bfSize = fh.bfOffBits + static_cast<DWORD>(w) * h * 4;
	std::ofstream f(path, std::ios::binary);
	f.write(reinterpret_cast<const char*>(&fh), sizeof(fh));
	f.write(reinterpret_cast<const char*>(&ih), sizeof(ih));
	f.write(reinterpret_cast<const char*>(px), static_cast<std::streamsize>(w) * h * 4);
}

}  // namespace

int RunGolden(const std::wstring& file, bool update, const std::vector<int>& modes)
{
	AllocConsole();
	FILE* fDummy;
	freopen_s(&fDummy, "CONOUT$", "w", stdout);

	for (int mode : modes) {
		if (!GoldenSkips(mode)) continue;
		std::wcout << g_modeNames[mode] << L" has no golden frames.\n";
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
		std::cout << "No golden data in the given file; run with --update first.\n";
		return 1;
	}

	HDC screenDC = GetDC(NULL);
	DibSurface surface;
	surface.Ensure(screenDC, GOLDEN_W, GOLDEN_H);
	ReleaseDC(NULL, screenDC);
	HDC memDC = surface.dc;
	const RECT rect = { 0, 0, GOLDEN_W, GOLDEN_H };

	std::stringstream out;
	out << "# Golden frame hashes: mode frame1 frame30 frame90 at " << GOLDEN_W << "x" << GOLDEN_H
	    << ", seed 1, 33 ms per frame. Regenerate with --golden <file> --update.\n";
	int fails = 0;
	int checked = 0;

	for (int mode = 0; mode < g_numScreensavers; ++mode) {
		if (GoldenSkips(mode)) continue;
		const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
		if (!def) continue;
		if (!modes.empty() && std::find(modes.begin(), modes.end(), mode) == modes.end()) {
			// Updating some savers keeps the hashes of the others.
			const auto kept = expected.find(std::to_string(mode));
			if (kept != expected.end()) out << mode << " " << kept->second << "\n";
			continue;
		}

		SetTestClock(true, GOLDEN_CLOCK_START);
		SeedRand(1);
		HostScreen* data = new HostScreen();
		data->isPrimary = true;
		data->SetTerminalFont(TerminalFont(g_TextSize));
		data->startTime = NowMs();

		RenderContext ctx;
		ctx.data = data;
		ctx.width = GOLDEN_W;
		ctx.height = GOLDEN_H;
		ctx.frame = FrameFromDC(memDC);
		int cellW = 0, cellH = 0;
		if (GdiCellSize(memDC, data->hFont, cellW, cellH)) ctx.SetCell(cellW, cellH);
		ctx.deltaTime = 0.033f;

		ClearFrame(ctx.frame, ctx.frame.Bounds());
		std::string hashes;
		DamageCheck damage;
		int unreported = 0; // the first frame with changes that the saver did not report
		const int lastFrame = GOLDEN_FRAMES[std::size(GOLDEN_FRAMES) - 1];
		for (int f = 1; f <= lastFrame; ++f) {
			SetTestClock(true, GOLDEN_CLOCK_START + static_cast<uint64_t>(f) * 33);
			ctx.frameIndex = f - 1;
			ctx.totalTime = (f - 1) * 0.033;
			GdiFlush();
			if (!def->skipsClear) ClearFrame(ctx.frame, ctx.frame.Bounds());
			data->BeginFrameDamage();
			ScreensaverRegistry::Execute(mode, ctx);
			data->fullRedraw = false;
			if (!damage.Present(ctx.frame, *data, def->transparent) && unreported == 0) unreported = f;

			if (std::find(std::begin(GOLDEN_FRAMES), std::end(GOLDEN_FRAMES), f) == std::end(GOLDEN_FRAMES)) continue;
			int w = 0, h = 0;
			const uint32_t* px = GetBackBufferPixels(memDC, w, h);
			char buf[24];
			sprintf_s(buf, "%016llx", static_cast<unsigned long long>(HashPixels(px, static_cast<size_t>(w) * h)));
			const size_t slot = (hashes.size() + 1) / 17;
			hashes += (hashes.empty() ? "" : " ") + std::string(buf);

			if (!update) {
				const std::string& want = expected[std::to_string(mode)];
				if (want.size() < (slot + 1) * 17 - 1 || want.compare(slot * 17, 16, buf) != 0) {
					CreateDirectoryA("golden_diff", NULL);
					WriteBmp("golden_diff/" + std::to_string(mode) + "_" + std::to_string(f) + ".bmp", px, w, h);
				}
			}
		}
		delete data;

		++checked;
		out << mode << " " << hashes << "\n";
		if (!update) {
			const bool ok = expected[std::to_string(mode)] == hashes && unreported == 0;
			if (!ok) ++fails;
			std::cout << (ok ? "  ok    " : "  FAIL  ") << mode << "  ";
			std::wcout << g_modeNames[mode];
			if (unreported > 0) std::cout << ": unreported change in frame " << unreported;
			std::cout << "\n";
		}
	}
	SetTestClock(false);

	surface.Release();

	if (update) {
		std::ofstream f(file, std::ios::trunc);
		f << out.str();
		std::cout << "Wrote golden hashes for " << checked << " savers.\n";
		return 0;
	}
	std::cout << checked - fails << " / " << checked << " savers match their golden frames"
	          << (fails ? "; mismatching frames are in golden_diff\\" : "") << "\n";
	return fails == 0 ? 0 : 1;
}
