#pragma once
// The Win32 screensaver host: one topmost window per monitor (or a child of the Control Panel
// preview), each rendering its saver at 30 fps into a back buffer.
#include "framework.h"
#include <array>
#include <functional>
#include <vector>

struct HostScreen;

extern HINSTANCE hInst;
extern bool g_ShowDebugHUD;

// ScreenWindow.cpp: the saver window class and its window procedure.
void RegisterScreenWindowClass(HINSTANCE instance);
// A topmost popup covering `rect`, or a child window filling `parent` when one is given.
HWND CreateScreenWindow(const RECT& rect, bool isPrimary, HWND parent = nullptr);

// Monitors.cpp: the set of fullscreen windows, one per monitor.
// Opens a window on every monitor, or one 3840x2160 window when force4K is set.
void CreateMonitorWindows(bool force4K);
void CloseMonitorWindows();
const std::vector<HWND>& MonitorWindows();
// Asks the frame loop to match the windows to the monitors again (after WM_DISPLAYCHANGE).
void RequestMonitorReconcile();
// Opens all windows again, when they can no longer be shown the way they were.
void ReopenMonitorWindows();
void ReconcileMonitorsIfRequested();
// Drops a destroyed window; returns false while windows are being removed on purpose.
bool ForgetMonitorWindow(HWND hwnd);
// Destroys a window that is not in use yet, without ending the saver.
void DiscardWindow(HWND hwnd);
// Window Walkers over the desktop: finds the surfaces again after windows move or screen
// content changes (polled by the frame loop between frames), and stops listening at exit.
void RefreshDesktopPlatforms();
void StopDesktopWatch();

// Main-thread work of the frame loop, timed for the live benchmark.
enum class FramePhase { Draw, Wait, Send, Paint, Desktop, Other, Count };
struct FrameCosts {
	std::array<ULONG64, static_cast<size_t>(FramePhase::Count)> cycles = {};
	double sentPixels = 0.0; // copied to the windows
	ULONG64 sentRects = 0;
};

// FrameLoop.cpp: rendering and presenting.
void RenderFrames(const std::vector<HWND>& windows);
// Copies the invalid parts of the window from its back buffer.
void PresentWindow(HWND hwnd, HostScreen* data);
// Pumps messages and renders every monitor window at 30 fps until WM_QUIT; returns its code.
// Adds up what each phase costs in `costs` when given.
int RunFrameLoop(const std::function<bool()>& stopAfterFrame = {}, FrameCosts* costs = nullptr);
// Shows the saver on every monitor until the user is back; returns at once when another
// DualSaver does so already. Can lock the PC before the desktop is visible again.
int RunSaver(bool force4K, bool lockAfterwards);

// DebugHud.cpp: the F5 performance overlay.
void DrawDebugHUD(HDC hdc, HostScreen* data, int width, int height, int mode);
