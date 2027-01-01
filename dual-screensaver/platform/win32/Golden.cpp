#include "Benchmark.h"
#include "BackBuffer.h"
#include "Clock.h"
#include "DamageCheck.h"
#include "HostScreen.h"
#include "PixelCanvas.h"
#include "Random.h"
#include "ScreensaverRegistry.h"
#include "Settings.h"
#include "dual-screensaver.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdio.h>
#include <string>
#include <vector>

namespace {

constexpr uint64_t GOLDEN_CLOCK_START = 1000000;

// Savers that show live data (wall clock, system load) cannot have fixed frames.
bool GoldenSkips(int mode) { return mode == 11 || mode == 41; }

uint64_t HashPixels(const uint32_t* px, size_t count, uint32_t mask) {
	uint64_t h = 1469598103934665603ull;
	for (size_t i = 0; i < count; ++i) {
		h ^= px[i] & mask;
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

int RunGolden(const std::wstring& file, bool update, const std::vector<int>& modes, const GoldenRun& run)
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

	std::vector<int> hashed = { 1, 30, 90 };
	uint32_t hashMask = 0x00FFFFFFu;
	if (run.frames > 0) {
		hashed = { 1 };
		for (int f = 30; f <= run.frames; f += 30) hashed.push_back(f);
		hashMask = 0xFFFFFFFFu;
	}

	HDC screenDC = GetDC(NULL);
	DibSurface surface;
	surface.Ensure(screenDC, run.width, run.height);
	ReleaseDC(NULL, screenDC);
	HDC memDC = surface.dc;

	std::stringstream out;
	out << "# Golden frame hashes: mode frame1 frame30 " << (run.frames > 0 ? "... frame" : "frame") << hashed.back()
	    << " at " << run.width << "x" << run.height << ", seed 1, 33 ms per frame. Regenerate with --golden <file> --update.\n";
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
		ctx.width = run.width;
		ctx.height = run.height;
		ctx.frame = FrameFromDC(memDC);
		int cellW = 0, cellH = 0;
		if (GdiCellSize(memDC, data->hFont, cellW, cellH)) ctx.SetCell(cellW, cellH);
		ctx.deltaTime = 0.033f;

		ClearFrame(ctx.frame, ctx.frame.Bounds());
		std::string hashes;
		DamageCheck damage;
		int unreported = 0; // the first frame with changes that the saver did not report
		for (int f = 1; f <= hashed.back(); ++f) {
			SetTestClock(true, GOLDEN_CLOCK_START + static_cast<uint64_t>(f) * 33);
			ctx.frameIndex = f - 1;
			ctx.totalTime = (f - 1) * 0.033;
			GdiFlush();
			if (!def->skipsClear) ClearFrame(ctx.frame, ctx.frame.Bounds());
			data->BeginFrameDamage();
			ScreensaverRegistry::Execute(mode, ctx);
			data->fullRedraw = false;
			if (!update && !damage.Present(ctx.frame, *data, def->transparent) && unreported == 0) unreported = f;

			if (std::find(hashed.begin(), hashed.end(), f) == hashed.end()) continue;
			int w = 0, h = 0;
			const uint32_t* px = GetBackBufferPixels(memDC, w, h);
			char buf[24];
			sprintf_s(buf, "%016llx", static_cast<unsigned long long>(HashPixels(px, static_cast<size_t>(w) * h, hashMask)));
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
