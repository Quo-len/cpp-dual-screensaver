// Measures what it costs to copy pixels to a window, for COPY_COST and LAYERED_COPY_COST in
// platform/win32/host/FrameLoop.cpp: how many pixels could be copied in the time it takes to start
// one more copy. The windows are cloaked, so nothing appears on the screen. Run by `just bench-copy`.
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <cstdio>
#include <functional>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {

constexpr int WIDTH = 1920;
constexpr int HEIGHT = 1080;
constexpr int COPIES = 16;

HWND OpenCloaked(DWORD style)
{
	HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | style, L"DualSaverCopyCost", L"",
		WS_POPUP, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
	BOOL cloak = TRUE;
	if (!hwnd || FAILED(DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak)))) return nullptr;
	return hwnd;
}

// Milliseconds per call, the best of several rounds.
double Time(const std::function<void()>& copy)
{
	constexpr int calls = 30;
	LARGE_INTEGER frequency, start, end;
	QueryPerformanceFrequency(&frequency);
	double best = 1e9;
	copy();
	for (int round = 0; round < 20; ++round) {
		QueryPerformanceCounter(&start);
		for (int i = 0; i < calls; ++i) copy();
		GdiFlush();
		QueryPerformanceCounter(&end);
		best = (std::min)(best, (end.QuadPart - start.QuadPart) * 1000.0 / frequency.QuadPart / calls);
		Sleep(20);
	}
	return best;
}

// Copies the same pixels at once and in strips; the difference is the cost of starting copies.
void Report(const char* name, const std::function<void(const RECT&)>& copy)
{
	const double whole = Time([&]() { copy({ 0, 0, WIDTH, HEIGHT }); });
	const double strips = Time([&]() {
		for (int i = 0; i < COPIES; ++i) copy({ 0, HEIGHT * i / COPIES, WIDTH, HEIGHT * (i + 1) / COPIES });
	});
	const double extra = (std::max)(0.0, strips - whole) / (COPIES - 1);
	std::printf("%-12s whole screen %.3f ms, in %d strips %.3f ms: one more copy costs %.4f ms or %.0f pixels\n",
		name, whole, COPIES, strips, extra, extra * WIDTH * HEIGHT / whole);
}

} // namespace

int main()
{
	WNDCLASSW windowClass{};
	windowClass.lpfnWndProc = DefWindowProcW;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.lpszClassName = L"DualSaverCopyCost";
	RegisterClassW(&windowClass);

	HWND opaque = OpenCloaked(0);
	HWND layered = OpenCloaked(WS_EX_LAYERED);
	if (!opaque || !layered) {
		std::printf("Cannot open hidden windows.\n");
		return 1;
	}

	BITMAPINFO info{};
	info.bmiHeader = { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB };
	void* pixels = nullptr;
	HDC screen = GetDC(nullptr);
	HDC source = CreateCompatibleDC(screen);
	HBITMAP bitmap = CreateDIBSection(source, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
	if (!bitmap) return 1;
	std::fill_n(static_cast<DWORD*>(pixels), WIDTH * HEIGHT, 0x40404040);
	HGDIOBJ previous = SelectObject(source, bitmap);

	ShowWindow(opaque, SW_SHOWNOACTIVATE);
	HDC target = GetDC(opaque);
	Report("Opaque:", [&](const RECT& r) {
		BitBlt(target, r.left, r.top, r.right - r.left, r.bottom - r.top, source, r.left, r.top, SRCCOPY);
	});
	ReleaseDC(opaque, target);

	POINT origin{};
	SIZE size{ WIDTH, HEIGHT };
	BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
	bool updated = true;
	auto update = [&](const RECT& r) {
		UPDATELAYEREDWINDOWINFO change{ sizeof(change), screen, &origin, &size, source, &origin, 0, &blend, ULW_ALPHA, &r };
		updated = UpdateLayeredWindowIndirect(layered, &change) && updated;
	};
	update({ 0, 0, WIDTH, HEIGHT });
	ShowWindow(layered, SW_SHOWNOACTIVATE);
	Report("Transparent:", update);

	SelectObject(source, previous);
	DeleteObject(bitmap);
	DeleteDC(source);
	ReleaseDC(nullptr, screen);
	DestroyWindow(layered);
	DestroyWindow(opaque);
	if (!updated) std::printf("Updating the transparent window failed.\n");
	return updated ? 0 : 1;
}
