#pragma once
#include "Frame.h"
#include <windows.h>
#include <cstdint>
#include <memory>
#include <vector>

struct ScreensaverDef;

// Shows a window's picture through Direct3D 11 and DirectComposition. The saver draws into memory the
// graphics card reads, so the processor copies nothing. Use it on the main thread only; any thread may
// draw into the frame between Begin() and End().
class GpuPresenter {
public:
	// Whether windows of this saver are shown this way: only some savers, and only with a usable graphics card.
	static bool Shows(const ScreensaverDef* def);
	// Goes back to GDI for good, after the graphics card failed. Windows have to be opened again.
	static void GiveUp();

	// Returns null when it cannot show a picture in this window.
	static std::unique_ptr<GpuPresenter> Create(HWND hwnd, bool transparent);
	~GpuPresenter();
	GpuPresenter(const GpuPresenter&) = delete;
	GpuPresenter& operator=(const GpuPresenter&) = delete;

	// The pixels for the next picture, `width` x `height`, which fill the window of windowW x windowH. They
	// still hold the last picture unless `isNew` is set. The frame is empty when the graphics card failed.
	Frame Begin(int width, int height, int windowW, int windowH, bool& isNew);
	// Shows the picture, in which only `changed` is new. False when the graphics card failed.
	bool End(const std::vector<IRect>& changed);

private:
	GpuPresenter();
	struct Parts;
	std::unique_ptr<Parts> parts;
};
