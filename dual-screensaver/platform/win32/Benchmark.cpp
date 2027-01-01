#include "Benchmark.h"
#include "Settings.h"
#include "HostScreen.h"
#include "dual-screensaver.h"
#include "SystemMetrics.h"
#include "CpuMeter.h"
#include "BackBuffer.h"
#include "PixelCanvas.h"

#include <iostream>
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
	       << "App@30 and Peak@30: the whole app drawing one display at 30 FPS, average and busiest 30 consecutive frames.\n"
	       << CPU_NOTE
	       << " #   Renderer Name                 Avg (ms)   P95 (ms)   Max FPS  App@30  Peak@30    RAM (MB)   GDI Leaks  Status    "
	       << CPU_HEADER << "   Others"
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
		line << std::setw(9) << cpu.Others();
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
