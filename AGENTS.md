# AGENTS.md — Guide for AI Agents and Developers Working on DualSaver

DualSaver is a multi-monitor screensaver with 53 modes. It runs on Windows (Win32 app) and on
Linux and macOS (SDL3 app, XScreenSaver module, macOS `.saver`), and in the browser (WebAssembly). This file says
where code goes, which rules it must follow, and how to prove a change works.

---

## 1. Hard Rules

Break any of these and the change is wrong, even if it builds.

1. **Renderers are portable.** Nothing under `renderers/`, `settings/`, `core/`, `gfx/` or `utils/`
   files may include `<windows.h>` or call Win32, GDI, GDI+ or D3D. The CMake target
   `dualsaver_core_check` enforces this: on Windows it force-includes `tests/no_windows.h`,
   which empties `<windows.h>`, and on Linux/macOS it simply has no Windows headers.
2. **Windows output must stay pixel-identical.** The golden test hashes frames for every mode.
   Change hashes only for an intended visual change, and say so in the commit.
3. **Randomness and time go through the project helpers:** `Rand()` / `SeedRand()`
   (`utils/Random.h`), `NowMs()` and `NowLocal()` (`utils/Clock.h`). Never `rand()`,
   `std::random_device`, `GetTickCount` or `time()`; they break golden determinism.
4. **Never put two `Rand()` calls in one function call's arguments**, e.g.
   `Make(Rand() % 4, Rand() % 4)`. Argument evaluation order is unspecified (MSVC goes
   right to left, GCC/Clang may differ), so frames change by compiler. Draw into named
   locals first, or use a helper that draws in a fixed order (like `RandomRef` in
   `RenderBonsai.cpp`).
5. **No mutable global state in renderers.** Keep per-monitor state in a struct fetched with
   `data->GetCustomState<T>(ID)` (see §3.2).
6. **Aspect-ratio independence.** Compute layout from the runtime `width` / `height`; never
   assume 1920x1080 or 16:9.
7. **Performance:** benchmark avg frame time < 10 ms at 1080p, 0 GDI leaks, RAM typically < 25 MB.
8. **No dead code:** no unused includes, commented-out blocks or debug prints.
9. **Never commit `temp/`** (local previews) or build output (`x64/`, `build/`, `golden_diff/`,
   `benchmark_report.txt`).

---

## 2. Repository Layout

```text
dual-screensaver/                 # app sources
├── renderers/Render*.cpp         # one file per screensaver (portable)
├── settings/*Settings.h/.cpp     # per-saver settings tables (portable)
├── core/                         # portable core: ScreenData, ScreensaverRegistry, Settings, SettingsModel
├── gfx/                          # portable drawing helpers (Frame, Color, PixelCanvas, RetroCanvas, GlyphAtlas, Overlay)
├── utils/                        # portable shared helpers (math, clock, OS interfaces)
├── assets/                       # embedded data (bad_apple.bin, headers, icons)
├── platform/win32/               # Win32 entry point, WindowsStart, IdleStart, Benchmark, HostScreen, backends, host/, config/
├── platform/posix/               # Linux/macOS backend implementations
├── platform/sdl/                 # SDL3 host & config UI (Linux/macOS app `dualsaver`)
├── platform/macos/               # macOS `.saver` bundle wrapper
├── platform/web/                 # browser host: the ds_* functions the page calls, web backends
├── Version.h                     # the app version, read by the .rc file and CMakeLists.txt
├── dual-screensaver.rc           # Win32 resources (UTF-16 LE!): dialogs, icons, RCDATA
└── dual-screensaver.vcxproj      # MSBuild project, wildcard includes
web/                              # the web page: plain HTML/CSS/JS, no build step or npm
packaging/                        # icon drawings (icons/*.svg), Windows installer script, Linux and macOS package files
tools/make_icons.py               # makes every icon file and the web sharing image from packaging/icons
cmake/EmbedAssets.cmake           # non-Windows asset embedding (.incbin)
cmake/WebApp.cmake                # Emscripten target, included by the web-release preset
tests/                            # CTest tests, golden hashes, no_windows.h
.github/workflows/build.yml       # Windows app build, benchmark, release artifacts
.github/workflows/portable.yml    # CMake build + CTest on Windows, Linux, macOS
.github/workflows/pages.yml       # browser build, published to GitHub Pages
CMakeLists.txt, CMakePresets.json # CMake build (Windows app + portable targets + tests)
justfile                          # task runner (PowerShell)
```

The vcxproj compiles `renderers\*.cpp`, `settings\*.cpp`, `gfx\*.cpp`, `utils\*.cpp`,
`core\*.cpp`, `platform\win32\*.cpp`, `platform\win32\config\*.cpp` and
`platform\win32\host\*.cpp` by wildcard, so new files there need no project edit.

---

## 3. Architecture

### 3.1 Registration
Savers register themselves at static-init time; nothing else needs editing to dispatch them:

```cpp
REGISTER_SCREENSAVER(
    53,                              // unique ID, 0..63
    L"Display Name",                 // shown in the config UI
    "codename",                      // primary CLI name
    { "alias1", "alias2" },          // extra CLI aliases
    WRAP_FRAME(RenderMySaver),       // void RenderMySaver(const Frame&, ScreenData*)
    GetMySaverSettings()             // std::vector<SettingItem>, or {}
);
```

A saver that draws on black can also offer to run over the desktop: add
`TransparentSetting(L"MySaverTransparent", &g_MySaverTransparent)` (`core/TransparentSetting.h`)
to its settings and pass `false, false, &g_MySaverTransparent` after them, plus
`OverlayKey::Solid` for solid shapes or `OverlayKey::Outline` for colored text that must read on
any wallpaper (opaque colors with a dark 1 px halo; the default `Glow` suits glowing text). The hosts then open
a see-through window and key out black after each frame; the renderer needs no changes.
Savers that are always transparent pass `skipsClear, true` and draw premultiplied colors
with `gfx/Overlay.h`.

### 3.2 Per-monitor state
The same saver can run on several monitors at once. Keep all state in a struct:

```cpp
auto& s = data->GetCustomState<MySaverState>(53);  // same ID as the registration
```

It is created on first use, reset on mode switch and separate per monitor.
`ScreenData` is portable (flags, `startTime`, grids, `termFont`, damage rects, `frameCounter`).
Win32 handles live only in `HostScreen` (`HostScreen.h`) and are never visible to renderers.

### 3.3 Drawing
A renderer receives a `Frame` (`gfx/Frame.h`): top-down `0xAARRGGBB` pixels with
`width`, `height` and `stride`. The host clears it to black before each call unless the saver
registers with `skipsClear`. Two patterns cover every saver:

1. **Pixel buffers** (simulations, 3D, retro games): keep `std::vector<uint32_t> fb` at a low
   virtual resolution that follows the aspect ratio (`vH = 270; vW = 270 * width / height`),
   draw into it, then `PresentScaledPixels(frame, 0, 0, width, height, fb.data(), vW, vH)`
   (`gfx/PixelCanvas.h`). Examples: `RenderMaze.cpp`, `RenderTetris.cpp`, `RenderSand.cpp`.
2. **Text grids** (ASCII art): describe the font with `FontSpec` (`utils/Font.h`; the shared
   terminal font is `data->termFont`), get cell size with `MeasureFont(spec)`, build a
   `GlyphAtlas` once with `atlas.Build(spec, L' ', 95)`, and draw with `atlas.Draw` /
   `atlas.DrawString` into a `PixelCanvas` opened with `canvas.Begin(frame, 0, 0, width, height)`.
   Examples: `RenderMatrix.cpp`, `RenderASCIIQuarium.cpp`, `RenderFire.cpp`.

A saver that changes little per frame registers with `skipsClear`, draws everything when `data->fullRedraw` is set
and otherwise only what changed. Helpers: `ScaledPresenter` (pixel buffers), `CellDamage` (text grids), `OverlayDamage`
(a few shapes), `TileDamage` (many scattered changes).

On Windows the savers listed in `SHOWN_BY_GPU` (`platform/win32/host/GpuPresenter.cpp`) draw straight into memory that the
graphics card reads, which saves the copy to the window; without a usable graphics card they go through GDI like the others.
Always use `frame.stride`, which is then not the width. A saver with a low-resolution picture can hand it over as
`data->smallPicture` when `data->takesSmallPicture` is set, and the graphics card enlarges it (`RenderDungeon.cpp`).

Colors in settings and themes use the COLORREF layout `0x00BBGGRR`; build them with `RgbRef` from
`gfx/Color.h`, never the Win32 `RGB()` macro.

### 3.4 Platform services
Portable code calls an interface header; each OS provides its own `.cpp`:

| Interface | Purpose | Windows | Linux / macOS |
|---|---|---|---|
| `utils/Assets.h` | built-in data, exe folder | `platform/win32/AssetsWin32.cpp` (RCDATA) | `platform/posix/AssetsPosix.cpp` + generated `AssetsEmbedded.cpp` |
| `utils/SettingsStore.h` | key/value settings | `platform/win32/SettingsStoreWin32.cpp` (HKCU registry, or `DualSaver.ini` next to the portable app) | `platform/posix/SettingsStorePosix.cpp` → `utils/SettingsStoreIni.cpp` |
| `utils/SysInfo.h` | CPU, memory, GPU, processes | `platform/win32/SysInfoWin32.cpp` | `platform/posix/SysInfoLinux.cpp`, `SysInfoMac.cpp` |
| `utils/Font.h` | font metrics, atlas build | `platform/win32/FontGdi.cpp` (GDI) | `platform/posix/FontPosix.cpp` (stb_truetype, system font) |

The browser uses `platform/web/` for the first three (assets with `bad_apple.bin` downloaded on demand, no
settings store because the page keeps settings in `localStorage`, simulated system readings) and `FontPosix.cpp` for fonts.

`platform/win32/WindowsStart.*` is the only code that changes how Windows starts the saver (the selected screensaver or the
scheduled task). The settings window, Setup and the uninstaller all go through it, the last two with `/activate`, `/status`
and `/quit`. The task runs `/idle`, and `IdleStart.*` decides whether the saver shows, waits or leaves.

Win32-only helpers live in `platform/win32/`: `BackBuffer.*`, `FontGdi.*`, `SystemMetrics.*`.
When adding a new OS dependency, add an interface header in `utils/` plus backends under
`platform/win32/` and `platform/posix/`.

### 3.5 Browser version
`platform/web/HostWeb.cpp` runs one saver at a time. `ds_catalog()` gives the page every registered saver with its
category, description and settings, so a new saver needs no change in `web/`. Only what the page must
know beyond that (a file to download first, a note) goes in `kWebExtras`. `web/player.js` uploads each frame with
WebGL; `web/settings.js` builds the controls. Savers drawn over the desktop get a screenshot, `web/desktop.webp`
(taken in Windows Sandbox so it shows nothing personal); `web/desktop.js` lists where its windows are and
`DesktopWeb.cpp` fills the `ScreenData` desktop fields from it, so change the image and the list together. Don't list savers or settings in JavaScript.

---

## 4. Adding a Screensaver

1. **Pick an ID:** search `REGISTER_SCREENSAVER` and take the next unused one (< 64).
2. **Write `dual-screensaver/renderers/Render<Name>.cpp`:**

   ```cpp
   #include "ScreensaverRegistry.h"
   #include "ScreenData.h"
   #include "PixelCanvas.h"
   #include "Clock.h"
   #include "Random.h"
   #include <cstdint>
   #include <vector>

   struct MySaverState {
       int vW = 0, vH = 0;
       std::vector<uint32_t> fb;
       uint64_t lastTick = 0;
   };

   void RenderMySaver(const Frame& frame, ScreenData* data) {
       if (frame.width <= 0 || frame.height <= 0) return;
       auto& s = data->GetCustomState<MySaverState>(53);

       const int vH = 270;
       const int vW = (270 * frame.width / frame.height + 1) & ~1;
       if (s.vW != vW || s.vH != vH) {
           s.vW = vW;
           s.vH = vH;
           s.fb.assign(static_cast<size_t>(vW) * vH, 0xFF000000);
           s.lastTick = NowMs();
       }

       const uint64_t now = NowMs();
       const float dt = static_cast<float>(std::min<uint64_t>(now - s.lastTick, 200)) / 1000.0f;
       s.lastTick = now;

       // update the simulation with dt, draw into s.fb

       PresentScaledPixels(frame, 0, 0, frame.width, frame.height, s.fb.data(), s.vW, s.vH);
   }

   REGISTER_SCREENSAVER(53, L"My Saver", "mysaver", { "alias" }, WRAP_FRAME(RenderMySaver), {});
   ```

3. **Settings (optional):** add `settings/<Name>Settings.h/.cpp` returning a
   `std::vector<SettingItem>`, e.g.
   `{ L"MySaverSpeed", L"Speed:", SettingType::Float, &g_MySaverSpeed, DEFAULT_SPEED, 0.5, 5.0, 1 }`,
   and pass `GetMySaverSettings()` to the registration. The key is the stored value name on every OS.
4. **Source saver:** the Source saver displays the renderer sources. To include the new file:
   - append its name to the list in `renderers/RenderSource.cpp` (index = position);
   - add `IDR_SOURCE_<n>` to `Resource.h` and a matching `RCDATA` line to
     `dual-screensaver.rc`. **The .rc file is UTF-16 LE with CRLF**; keep that encoding.
   - Non-Windows builds read the list from `RenderSource.cpp` automatically.
   This changes the Source saver's golden hash (mode 40); update it.
5. **Settings window:** add the code name, category and one-line description to `kSaverInfo` in
   `core/SettingsModel.cpp`; both settings windows read it.
6. **Docs:** add the alias to `modes:` in `justfile` and a row to the table in `README.md`.
7. **Golden:** run `just golden-update` to add hashes for the new mode, then `just golden`.

---

## 5. Build and Test

| Task | Command |
|---|---|
| Build: MSBuild on Windows, the OS's CMake preset on Linux/macOS | `just build` |
| CTest on Linux/macOS | `just test` |
| CMake build / CMake build + CTest on Windows | `just cmake-build` / `just cmake-test` |
| Golden-frame check / accept intended changes (Windows, Linux) | `just golden` / `just golden-update` |
| The same for only some savers, any number, by name or ID | `just golden perlin,curl,12` / `just golden-update perlin` |
| Release files into `dist/` for this OS (.scr + zip, deb/rpm/tgz, dmg) | `just package` |
| Build the Windows installer of the last build, needs Inno Setup 6 | `just package` or `tools/make-installer.ps1` |
| Test the installer; changes the system, so only in Windows Sandbox or CI | `tests/installer_test.ps1` |
| Linux app build + tests / Linux packages, in Docker from any OS | `just linux-test` / `just linux-package` |
| Copy-paste check (jscpd via npx, settings in `.jscpd.json`) / static analysis in Docker (cppcheck, clang-tidy) | `just dupes` / `just lint` |
| Static analysis of the Win32-only code (Visual Studio's clang-tidy, MSVC compile database) | `just lint-windows` |
| Linux/macOS: run one mode in a window | `dualsaver <alias> --window` |
| Linux/macOS: render every mode, save PNGs | `dualsaver --smoke --shots DIR` |
| Benchmark 1080p / 4K / on screen | `DualScreenSaver.exe --benchmark` / `--benchmark 4k` / `--benchmark visual` (same flags for `dualsaver`) |
| Benchmark only some savers, any number, by name or ID (fast check of one change) | `just bench blood,melt` / `DualScreenSaver.exe --benchmark [4k] blood,melt,12` |
| Real CPU use on screen (Windows, takes over every monitor): whole app, main thread by phase, other threads, rest of the PC, peaks; all savers without names | `just bench-live blood,stars` |
| The same or headless, an older commit against this build in turns, table and CSV in `build/bench/results/` | `just bench-compare HEAD~1 blood,stars [headless]` |
| Same pixels as an older commit, 600 frames at two sizes (run it for every speedup) | `just golden-compare HEAD~1 [blood,melt] [4k]` |
| Cost of copying pixels to a window, for `COPY_COST` and `LAYERED_COPY_COST` in `host/FrameLoop.cpp` | `just bench-copy` |
| Benchmark the Transparent option (Windows): time with keying, share of the screen changed | `DualScreenSaver.exe --benchmark transparent [4k]` |
| Windows: run one mode, fullscreen on every monitor | `DualScreenSaver.exe <alias>` |
| Install Emscripten into `build/emsdk` (once) / build and smoke-test the browser version / serve it locally | `just web-setup` / `just web` / `just web-serve` |
| Frame times of the browser version in Node | `node tests/web_smoke.mjs build/web-release/site --bench` |

MSBuild directly:

```powershell
$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -prerelease -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe | Select-Object -First 1
& $msbuild dual-screensaver.slnx /p:Configuration=Release /p:Platform=x64 /v:minimal /nologo > msb.log
```

Redirect MSBuild output to a file. Piping it into `Select-Object -First N` can hang the build
and leave `cl.exe` holding file locks.

CMake presets: `windows-release`, `windows-debug`, `linux-release`, `macos-release`, `web-release`. On Windows,
run CMake from a `vcvars64.bat` environment, as the `just cmake-*` recipes do.

CTest tests:
- `rubik_solver`: the Rubik saver's solver returns a solved cube for many scrambles.
- `fluid_solver`: the Blood saver's fluid stays on the screen and out of windows, at any aspect ratio and amount.
- `black_hole`: the Black Hole saver's whole cycle: partial redraws equal full ones, every change is reported, few desktop copies.
- `settings_store`: INI settings round trip.
- `retro_canvas`: arcade drawing helpers (clipping, glyphs, neon border, sparkles, popups) and `CatchUpSteps`.
- `xscreensaver_file`: adding DualSaver to the text of `~/.xscreensaver` and removing it.
- `overlay`: transparent saver helpers (keying out black in all three looks, premultiplied blending, `OverlayDamage`).
- `cell_damage`: partial redraws (`CellDamage`, `TileDamage`) equal full ones and report every change; `MergeDamage` keeps all of it.
- `settings_model`: settings window model (value clamp and rounding, labels, Cancel snapshot, sidebar rows).
- `platform_services` (Linux/macOS): assets, settings path, system readings.
- `sdl_smoke` (Linux/macOS): every mode renders 8 frames in a hidden SDL window.
- `web_smoke` (`web-release` only): every mode draws in Node, before and after a resize.
- `idle_start` (Windows): when the saver that the scheduled task starts shows, waits or leaves.
- `golden_frames` (Windows): renders 1280x720, 90 frames per mode, compares hashes of frames
  1, 30 and 90 with `tests/golden/windows.txt`; mismatching frames are dumped to `golden_diff/`. In every
  frame it also checks that the saver reported all it changed (`gfx/DamageCheck.h`).

### Verifying a change
Run these before calling anything done:

1. Windows build succeeds without new warnings.
2. `just golden` passes, or the hash changes are intended and explained.
3. `--benchmark`: every mode `PASS`, 0 GDI leaks; check `benchmark_report.txt`.
4. If portable code changed: `just cmake-test`, plus `just linux-test` when Docker is available.
5. If Win32 code changed (`platform/win32/`): `just lint-windows`.
6. If `platform/web/`, `web/` or a portable service changed: `just web`, then check the page with `just web-serve`.

Don't take over the user's screens to test (no `/s` fullscreen runs) unless asked; use the
headless benchmark and golden checks.

---

## 6. Commits

- Conventional commits, no scope: `feat: add falling sand screensaver`, not `feat(sand): ...`.
  Types: `feat`, `fix`, `docs`, `refactor`, `perf`, `test`, `ci`, `chore`.
- Short imperative subject, lower case.
- Commit straight to `main`, one verified step per commit.
- Don't add AI co-author trailers.
- Don't push unless asked.
- For a release: set the version in `dual-screensaver/Version.h` (both lines), add it to `releases` in
  `packaging/linux/io.github.quo_len.DualSaver.metainfo.xml` and describe it in `CHANGELOG.md`, then tag `v<version>`.
- Text files are stored with LF in git, except `dual-screensaver.rc` (UTF-16 LE, CRLF).
