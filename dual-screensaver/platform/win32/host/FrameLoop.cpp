#include "Host.h"
#include "HostScreen.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "PixelCanvas.h"
#include "DamageMerge.h"
#include "Clock.h"
#include "Random.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <ctime>
#include <utility>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace {

// Watches the keyboard while another app has it: a saver that could not take the keyboard
// (Windows refused to bring it forward) still quits on the first key pressed after it started.
// While the saver has the keyboard its window gets the keys, so the sweep is skipped. Keys
// already down at start (the Enter that launched it) count only once released and pressed
// again; F5 is left to the window, which toggles the HUD with it.
class KeyWatch {
public:
	KeyWatch()
	{
		for (int vk = FIRST_KEY; vk < 256; ++vk) held_[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
	}

	bool AnyNewPress()
	{
		DWORD owner = 0;
		if (HWND fg = GetForegroundWindow()) GetWindowThreadProcessId(fg, &owner);
		if (owner == GetCurrentProcessId()) return false;
		for (int vk = FIRST_KEY; vk < 256; ++vk) {
			const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
			if (down && !held_[vk] && vk != VK_F5) return true;
			held_[vk] = down;
		}
		return false;
	}

private:
	static constexpr int FIRST_KEY = VK_BACK; // below it are the mouse buttons
	std::array<bool, 256> held_ = {};
};

// Tells when the user moves the mouse. Windows moves the pointer too, right after a monitor is
// plugged in or unplugged, and that must not end the saver. Neither must the hand that just started it.
class MouseWatch {
public:
	MouseWatch() { GetCursorPos(&start_); }

	bool Moved()
	{
		POINT pointer;
		if (!GetCursorPos(&pointer)) return false;
		const Layout layout = CurrentLayout();
		if (layout != layout_) {
			layout_ = layout;
			settledMs_ = NowMs() + SETTLE_MS;
		}
		if (NowMs() < settledMs_) {
			start_ = pointer;
			return false;
		}
		return abs(pointer.x - start_.x) > 5 || abs(pointer.y - start_.y) > 5;
	}

private:
	static constexpr uint64_t START_MS = 500;
	static constexpr uint64_t SETTLE_MS = 2000;
	using Layout = std::array<int, 5>;

	static Layout CurrentLayout()
	{
		return { GetSystemMetrics(SM_CMONITORS), GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
			GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN) };
	}

	Layout layout_ = CurrentLayout();
	uint64_t settledMs_ = NowMs() + START_MS;
	POINT start_ = {};
};

LONGLONG GetQpf()
{
	static LONGLONG s_qpf = []() {
		LARGE_INTEGER f;
		QueryPerformanceFrequency(&f);
		return f.QuadPart > 0 ? f.QuadPart : 1;
	}();
	return s_qpf;
}

LONGLONG QpcNow()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

FrameCosts* s_costs = nullptr;
FramePhase s_phase = FramePhase::Other;
ULONG64 s_phaseStart = 0;

// Charges the main thread's cycles so far to the running phase and starts `next`.
FramePhase SwitchPhase(FramePhase next)
{
	if (s_costs) {
		ULONG64 now = 0;
		QueryThreadCycleTime(GetCurrentThread(), &now);
		s_costs->cycles[static_cast<size_t>(s_phase)] += now - s_phaseStart;
		s_phaseStart = now;
	}
	return std::exchange(s_phase, next);
}

class PhaseScope {
public:
	explicit PhaseScope(FramePhase phase) : outer_(SwitchPhase(phase)) {}
	~PhaseScope() { SwitchPhase(outer_); }
	PhaseScope(const PhaseScope&) = delete;
	PhaseScope& operator=(const PhaseScope&) = delete;

private:
	FramePhase outer_;
};

void CountSent(LONG width, LONG height)
{
	if (!s_costs) return;
	s_costs->sentPixels += static_cast<double>(width) * height;
	++s_costs->sentRects;
}

struct FrameJob {
	HWND hwnd = NULL;
	HostScreen* data = nullptr;
	const ScreensaverDef* def = nullptr;
	int mode = 0;
	RECT rect = { 0, 0, 0, 0 };
	Frame frame;
	bool showHud = false;
};

// The frame loop opens the windows again once this frame is over.
bool s_gpuLost = false;

bool LoseGpu()
{
	s_gpuLost = true;
	return false;
}

// Main thread: makes sure the window has a back buffer of the right size and fills in the job.
bool PrepareFrame(HWND hwnd, FrameJob& job)
{
	auto* data = reinterpret_cast<HostScreen*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
	if (!data) return false;

	RECT rect;
	GetClientRect(hwnd, &rect);
	const int width = rect.right - rect.left;
	const int height = rect.bottom - rect.top;
	if (width <= 0 || height <= 0) return false;

	job.showHud = g_ShowDebugHUD && !data->isPreview;
	if (data->gpu) {
		// The HUD needs the full resolution.
		data->takesSmallPicture = !job.showHud;
		const ScreenData::SmallPicture& small = data->smallPicture;
		if (job.showHud || !small.px) {
			bool isNew = false;
			job.frame = data->gpu->Begin(width, height, width, height, isNew);
			if (!job.frame.px) return LoseGpu();
			if (isNew) data->fullRedraw = true;
		} else {
			job.frame = { nullptr, width, height, width };
		}
	} else if (!data->back.Matches(width, height)) {
		HDC hdc = GetDC(hwnd);
		data->back.Ensure(hdc, width, height);
		ReleaseDC(hwnd, hdc);
		data->fullRedraw = true;
	}

	job.hwnd = hwnd;
	job.data = data;
	job.mode = data->isPreview ? 0 : (data->isPrimary ? g_ModePrimary : g_ModeSecondary);
	job.def = ScreensaverRegistry::GetById(job.mode);
	job.rect = rect;
	if (!data->gpu) job.frame = FrameFromDC(data->back.dc);
	if (data->hudShown && !job.showHud) data->fullRedraw = true;
	return true;
}

// Any thread: renders one frame into the window's back buffer. Touches only the job's HostScreen.
void RenderFrame(const FrameJob& job)
{
	HostScreen* data = job.data;
	const Frame& frame = job.frame;

	if (!job.def || !job.def->skipsClear) {
		ClearFrame(frame, ToIRect(job.rect));
	}

	RenderContext ctx;
	ctx.data = data;
	ctx.width = job.rect.right - job.rect.left;
	ctx.height = job.rect.bottom - job.rect.top;
	ctx.frame = frame;
	ctx.SetCell(data->cachedCharWidth, data->cachedCharHeight);

	const LONGLONG qpf = GetQpf();
	const LONGLONG start = QpcNow();
	ctx.deltaTime = data->lastFrameQpc != 0 ? FrameDelta(static_cast<double>(start - data->lastFrameQpc) / qpf) : 0.033f;
	data->lastFrameQpc = start;
	ctx.totalTime = (double)(NowMs() - data->startTime) / 1000.0;
	ctx.frameIndex = data->frameCounter;

	data->BeginFrameDamage();
	if (job.def && job.def->render) {
		job.def->render(ctx);
	}
	if (!data->isPreview) ScreensaverRegistry::KeyOptionalTransparency(job.def, frame, *data);

	double frameMs = (double)(QpcNow() - start) * 1000.0 / (double)qpf;
	data->lastRenderTimeMs = frameMs;
	if (data->avgRenderTimeMs <= 0.0) data->avgRenderTimeMs = frameMs;
	else data->avgRenderTimeMs = data->avgRenderTimeMs * 0.9 + frameMs * 0.1;

	data->frameCounter++;
	DWORD now = NowMs32();
	if (now - data->lastFpsUpdateTick >= 500) {
		data->currentFps = (data->frameCounter * 1000.0) / (double)(now - data->lastFpsUpdateTick);
		data->frameCounter = 0;
		data->lastFpsUpdateTick = now;
	}

}

// Sets the alpha byte to 0xFF in the F5 HUD box so GDI text/shapes stay visible on layered windows.
void OpaqueHudAlpha(const Frame& frame, int width)
{
	if (!frame.px) return;
	const int x0 = (std::max)(0, width - 330);
	const int x1 = (std::min)(frame.width, width - 20);
	const int y0 = (std::max)(0, 20);
	const int y1 = (std::min)(frame.height, 178);
	for (int y = y0; y < y1; ++y) {
		uint32_t* row = frame.Row(y);
		for (int x = x0; x < x1; ++x) {
			row[x] |= 0xFF000000u;
		}
	}
}

// Main thread: GDI cannot draw into the graphics card's memory, so the HUD takes a detour.
void DrawHudIntoFrame(const FrameJob& job, int width, int height)
{
	HostScreen* data = job.data;
	const IRect box = IntersectRects({ width - 330, 20, width - 20, 178 }, job.frame.Bounds());
	if (box.Empty()) return;
	data->hud.Ensure(NULL, box.right - box.left, box.bottom - box.top);
	const Frame hud = FrameFromDC(data->hud.dc);
	for (int y = 0; y < hud.height; ++y) std::copy_n(job.frame.Row(box.top + y) + box.left, hud.width, hud.Row(y));

	const int savedDC = SaveDC(data->hud.dc);
	SetViewportOrgEx(data->hud.dc, -box.left, -box.top, nullptr);
	DrawDebugHUD(data->hud.dc, data, width, height, job.mode);
	RestoreDC(data->hud.dc, savedDC);
	GdiFlush();
	for (int y = 0; y < hud.height; ++y) {
		std::transform(hud.Row(y), hud.Row(y) + hud.width, job.frame.Row(box.top + y) + box.left,
			[](uint32_t c) { return c | 0xFF000000u; });
	}
}

// Main thread: the graphics card enlarges the picture that the saver handed over.
void ShowSmallPicture(const FrameJob& job, int width, int height)
{
	const PhaseScope phase(FramePhase::Paint);
	const ScreenData::SmallPicture& small = job.data->smallPicture;
	bool isNew = false;
	const Frame frame = job.data->gpu->Begin(small.width, small.height, width, height, isNew);
	if (!frame.px) {
		LoseGpu();
		return;
	}
	for (int y = 0; y < small.height; ++y) std::copy_n(small.px + static_cast<size_t>(y) * small.width, small.width, frame.Row(y));
	CountSent(small.width, small.height);
	if (!job.data->gpu->End({ frame.Bounds() })) LoseGpu();
}

// What starting a copy to a window costs, in pixels that could be copied in that time.
constexpr int64_t COPY_COST = 20000;
constexpr int64_t LAYERED_COPY_COST = 180000;

// Main thread: draws the HUD and copies the parts of the back buffer that changed to the window.
void FinishFrame(const FrameJob& job)
{
	HostScreen* data = job.data;
	if (data->fullRedraw) data->dirtyAll = true;
	data->fullRedraw = false;

	const int width = job.rect.right - job.rect.left;
	const int height = job.rect.bottom - job.rect.top;
	const bool isLayered = job.def && job.def->IsTransparent() && !data->isPreview;

	if (job.showHud && data->gpu) {
		DrawHudIntoFrame(job, width, height);
		data->dirtyAll = true;
	} else if (job.showHud) {
		int savedDC = SaveDC(data->back.dc);
		DrawDebugHUD(data->back.dc, data, width, height, job.mode);
		RestoreDC(data->back.dc, savedDC);
		GdiFlush();
		if (isLayered) {
			OpaqueHudAlpha(FrameFromDC(data->back.dc), width);
		}
		data->dirtyAll = true;
	}
	data->hudShown = job.showHud;

	std::vector<IRect>& changed = data->dirtyRects;
	const IRect window = { 0, 0, width, height };
	if (data->gpu && data->takesSmallPicture && data->smallPicture.px) {
		if (job.frame.px) data->gpu->End({}); // its first one; no full-size frame is needed from now on
		ShowSmallPicture(job, width, height);
		return;
	}
	if (data->dirtyAll) changed.assign(1, window);
	for (IRect& r : changed) r = IntersectRects(r, window);
	std::erase_if(changed, [](const IRect& r) { return r.Empty(); });
	MergeDamage(changed, isLayered ? LAYERED_COPY_COST : COPY_COST);
	if (data->gpu) {
		const PhaseScope phase(FramePhase::Paint);
		for (const IRect& r : changed) CountSent(r.right - r.left, r.bottom - r.top);
		if (!data->gpu->End(changed)) LoseGpu();
		return;
	}
	if (changed.empty()) return;

	const PhaseScope phase(FramePhase::Paint);
	if (isLayered) {
		// The system keeps the layered window's last image, so only the changed parts are sent.
		RECT wndRect;
		GetWindowRect(job.hwnd, &wndRect);
		POINT ptDst = { wndRect.left, wndRect.top };
		SIZE size = { width, height };
		POINT ptSrc = { 0, 0 };
		BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
		HDC hdcScreen = GetDC(NULL);
		for (const IRect& r : changed) {
			const RECT dirty = ToRECT(r);
			CountSent(dirty.right - dirty.left, dirty.bottom - dirty.top);
			UPDATELAYEREDWINDOWINFO info = { sizeof(info), hdcScreen, &ptDst, &size, data->back.dc, &ptSrc, 0, &blend,
				ULW_ALPHA, &dirty };
			UpdateLayeredWindowIndirect(job.hwnd, &info);
		}
		ReleaseDC(NULL, hdcScreen);
		return;
	}

	// Copied right away: going through WM_PAINT adds a slow clip region to every copy.
	HDC hdc = GetDC(job.hwnd);
	for (const IRect& r : changed) {
		CountSent(r.right - r.left, r.bottom - r.top);
		BitBlt(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, data->back.dc, r.left, r.top, SRCCOPY);
	}
	ReleaseDC(job.hwnd, hdc);
}

void CALLBACK RenderFrameWork(PTP_CALLBACK_INSTANCE, PVOID context, PTP_WORK)
{
	// Rand() keeps its state per thread; seed each pool thread so monitors don't share a sequence.
	thread_local bool seeded = false;
	if (!seeded) {
		SeedRand(static_cast<unsigned int>(time(NULL)) ^ (GetCurrentThreadId() * 2654435761u));
		seeded = true;
	}
	RenderFrame(*static_cast<const FrameJob*>(context));
}

} // namespace

// Renders a frame for every window. With several monitors each one renders on its own
// thread-pool thread while the main thread renders the first, so a slow saver on one screen
// doesn't hold back the others. A single window renders inline with no threading at all.
void RenderFrames(const std::vector<HWND>& windows)
{
	std::vector<FrameJob> jobs;
	jobs.reserve(windows.size());
	for (HWND hwnd : windows) {
		FrameJob job;
		if (PrepareFrame(hwnd, job)) jobs.push_back(job);
	}
	if (jobs.empty()) return;

	std::vector<PTP_WORK> works;
	for (size_t i = 1; i < jobs.size(); ++i) {
		PTP_WORK work = CreateThreadpoolWork(RenderFrameWork, &jobs[i], nullptr);
		if (work) {
			SubmitThreadpoolWork(work);
			works.push_back(work);
		} else {
			RenderFrame(jobs[i]);
		}
	}
	{
		const PhaseScope phase(FramePhase::Draw);
		RenderFrame(jobs[0]);
	}
	{
		const PhaseScope phase(FramePhase::Wait);
		for (PTP_WORK work : works) {
			WaitForThreadpoolWorkCallbacks(work, FALSE);
			CloseThreadpoolWork(work);
		}
	}

	const PhaseScope phase(FramePhase::Send);
	for (const FrameJob& job : jobs) FinishFrame(job);
}

void PresentWindow(HWND hWnd, HostScreen* data)
{
	const PhaseScope phase(FramePhase::Paint);
	PAINTSTRUCT ps;
	HDC hdc = BeginPaint(hWnd, &ps);
	if (data && data->back.dc) {
		const RECT& r = ps.rcPaint;
		CountSent(r.right - r.left, r.bottom - r.top);
		BitBlt(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, data->back.dc, r.left, r.top, SRCCOPY);
	}
	EndPaint(hWnd, &ps);
}

int RunFrameLoop(const std::function<bool()>& stopAfterFrame, FrameCosts* costs)
{
	s_costs = costs;
	if (costs) QueryThreadCycleTime(GetCurrentThread(), &s_phaseStart);

	HANDLE hTimer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	if (!hTimer) {
		hTimer = CreateWaitableTimerW(NULL, FALSE, NULL);
	}

	const LONGLONG qpf = GetQpf();
	const LONGLONG frameTicks = qpf / 30;
	LONGLONG nextTickQpc = QpcNow() + frameTicks;

	// Layered transparent windows let clicks pass through alpha==0 pixels, so poll the buttons
	// globally when any monitor window is layered.
	auto isAnyLayered = []() {
		return std::any_of(MonitorWindows().begin(), MonitorWindows().end(),
			[](HWND hwnd) { return (GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) != 0; });
	};
	bool hasLayered = isAnyLayered();

	KeyWatch keys;
	MouseWatch mouse;
	MSG msg = {};
	bool running = true;
	while (running)
	{
		while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
		{
			if (msg.message == WM_QUIT) {
				running = false;
				break;
			}
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		}
		if (!running) break;

		if (hasLayered && ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000))) {
			PostQuitMessage(0);
			continue;
		}

		if (mouse.Moved() || keys.AnyNewPress()) {
			PostQuitMessage(0);
			continue;
		}

		ReconcileMonitorsIfRequested();

		LONGLONG now = QpcNow();
		if (now >= nextTickQpc) {
			// After a long stall, start counting again instead of rendering a burst of frames.
			nextTickQpc = (now - nextTickQpc > frameTicks * 3) ? now + frameTicks : nextTickQpc + frameTicks;
			{
				const PhaseScope phase(FramePhase::Desktop);
				RefreshDesktopPlatforms();
			}
			RenderFrames(MonitorWindows());
			if (s_gpuLost) {
				s_gpuLost = false;
				GpuPresenter::GiveUp();
				ReopenMonitorWindows();
				hasLayered = isAnyLayered();
			}
			if (stopAfterFrame && stopAfterFrame()) break;
		}

		LONGLONG remainingQpc = nextTickQpc - QpcNow();
		if (remainingQpc > 0 && hTimer) {
			LONGLONG wait100ns = (remainingQpc * 10000000LL) / qpf;
			if (wait100ns < 1000) wait100ns = 1000;
			LARGE_INTEGER dueTime;
			dueTime.QuadPart = -wait100ns;
			SetWaitableTimer(hTimer, &dueTime, 0, NULL, NULL, FALSE);
			MsgWaitForMultipleObjects(1, &hTimer, FALSE, INFINITE, QS_ALLINPUT);
		} else if (!hTimer) {
			Sleep(1);
		}
	}

	SwitchPhase(FramePhase::Other);
	s_costs = nullptr;
	StopDesktopWatch();
	if (hTimer) CloseHandle(hTimer);
	return (int)msg.wParam;
}

int RunSaver(bool force4K, bool lockAfterwards)
{
	// Prevent Task Scheduler idle re-triggers from stacking a second fullscreen instance.
	HANDLE instanceMutex = CreateMutexW(NULL, FALSE, L"Local\\DualSaverInstanceMutex");
	if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
		CloseHandle(instanceMutex);
		return 0;
	}

	RegisterScreenWindowClass(hInst);
	CreateMonitorWindows(force4K);
	const int exitCode = RunFrameLoop();
	if (lockAfterwards) LockWorkStation();
	CloseMonitorWindows();
	if (instanceMutex) CloseHandle(instanceMutex);
	return exitCode;
}
