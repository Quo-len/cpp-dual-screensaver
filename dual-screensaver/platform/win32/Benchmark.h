#pragma once

#include <windows.h>
#include <string>
#include <vector>

int RunLiveBenchmark(const std::vector<int>& modes, int seconds);

// `transparent` runs only the savers with a Transparent setting, timing each frame together with
// the keying a see-through window adds, and reports the share of the screen each frame changes.
// `modes` holds the IDs of the savers to run; empty runs all of them.
int RunBenchmark(int width = 1920, int height = 1080, int warmupFrames = 25, int benchFrames = 75, bool visual = false,
	bool transparent = false, const std::vector<int>& modes = {}, bool paced = false);

// The size and number of frames of a golden run. The standard run has 90 frames and hashes three of
// them without alpha; with `frames` set, every 30th one is hashed, alpha included.
struct GoldenRun {
	int width = 1280;
	int height = 720;
	int frames = 0;
};

// Renders the savers with a fixed seed and clock and compares frame hashes with `file` (writes them
// instead when `update`). `modes` holds the IDs of the savers to check or update; empty takes all of
// them. Returns 0 when everything matches, 1 when not and 2 when one of `modes` has no golden frames.
int RunGolden(const std::wstring& file, bool update, const std::vector<int>& modes = {}, const GoldenRun& run = {});
