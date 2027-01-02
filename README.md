# DualSaver

A multi-monitor screensaver in C++20 with 53 procedural, ASCII-art, transparent desktop and self-playing retro arcade modes. It runs natively on
**Windows** (a Win32 `.scr`), **Linux** (an SDL3 app and XScreenSaver module, packaged as `.deb`, `.rpm` and `.tar.gz`) and
**macOS** (a `.saver` bundle plus an app). Every display can show a different mode, and all drawing is done in software,
so it needs no GPU.

**[Try every mode in your browser](https://quo-len.github.io/cpp-dual-screensaver/)**: the same C++ code, compiled to WebAssembly.

> 📚 **Navigation**: [Features](#features) • [Visual Modes](#visual-modes-53-built-in) • [Windows](#installation-windows) • [Linux](#installation-linux) • [macOS](#installation-macos) • [Settings](#configuration--settings) • [Command Line](#command-line) • [Building](#building-from-source) • [🎬 Video Converter Guide](scripts/README.md)

---

## Features

- **Multi-Monitor Support**: Covers every connected monitor, at any resolution and aspect ratio.
- **Per-Monitor Mode Selection**: Assign different animations and seasonal themes to the primary and the other displays.
- **Randomizer with Custom Pool**: Pick random modes on every launch from a checklist of your favorite animations.
- **Cross-Platform**: The same renderers run on Windows, Linux (X11 and Wayland) and macOS (Apple Silicon and Intel).
- **Zero GPU Overhead & 4K Ready**: A software rasterizer draws each frame in under 10 ms at 1080p, with 4K support.
- **Light**: Instant startup, typically < 25 MB of RAM, no runtime dependencies to install.

---

## Visual Modes (53 Built-in)

| #   | Mode                     | Description                                                                |
| --- | ------------------------ | -------------------------------------------------------------------------- |
| 0   | **Donut**                | Rotating 3D ASCII torus rendered with real-time mathematical illumination  |
| 1   | **Game of Life**         | Conway's Cellular Automata with customizable cell sizes and speed          |
| 2   | **Matrix**               | Iconic digital rain with glowing green glyphs and fading trails            |
| 3   | **Earth**                | Real-time rotating ASCII globe rendered with true spherical projection     |
| 4   | **Blank (Away)**         | Black screen with an away timer told by a random ASCII scene (cow, dragon vs cow, sleepy cat); when transparent the scene stands on the taskbar, with a dark outline so it reads on any wallpaper |
| 5   | **Julia Spirals**        | Smooth, dynamic fractal exploration rendered in real-time                  |
| 6   | **3D Starfield**         | Warp-speed retro space travel with depth-projected stars                   |
| 7   | **Bouncing DVD Logo**    | Classic bouncing logo that changes color on every wall collision           |
| 8   | **Grid**                 | Retro synthwave/cyberpunk perspective grid with flowing horizon            |
| 9   | **Pong**                 | Autonomous retro ping pong match with ball physics and paddle AI           |
| 10  | **Maze Generator**       | Procedural labyrinth that generates in real-time and solves itself         |
| 11  | **Odometer Clock**       | Minimalist mechanical flip/odometer-style digital clock                    |
| 12  | **Perlin Flow Field**    | Fluid particle trajectories driven by 2D Perlin noise gradients            |
| 13  | **ASCII Fire**           | Classic Doom-style fire simulation rendered with ASCII density glyphs      |
| 14  | **Hex Memory Dump**      | Cyberpunk-style animated memory buffer scanner                             |
| 15  | **Sorting Algorithms**   | Real-time step-by-step visualizations of classic sorting routines          |
| 16  | **Langton's Ant**        | Multi-agent cellular automata creating intricate tapestries                |
| 17  | **Pipes**                | Classic pipes screensaver with Unicode box-drawing chars and vivid colors  |
| 18  | **Brian's Brain**        | 3-state CA with gliders that never stabilise — white sparks on black       |
| 19  | **Mandelbrot Zoom**      | Infinite zoom into 8 curated targets with smooth coloring palette          |
| 20  | **Clifford Attractor**   | 2D strange attractor orbit density field with dynamic coefficient morphing |
| 21  | **Curl Noise Particles** | Incompressible fluid-like particle flow field with smooth fading trails    |
| 22  | **Harmonograph**         | Triple-pendulum rotary harmonograph with interlaced strands and bloom glow |
| 23  | **Bad Apple (ASCII)**    | High-framerate looped ASCII art video player with RLE compression          |
| 24  | **ASCIIQuarium**         | Vibrant underwater ecosystem with swimming fish, jellyfish, crabs & kelp   |
| 25  | **cbonsai**              | Procedural generative bonsai trees with L-systems and seasonal themes      |
| 26  | **Nyan Cat (ASCII)**     | Animated classic meme cat flying through space with rainbow trail & stars  |
| 27  | **Self-Playing Snake**   | Autonomous snake with spanning-tree Hamiltonian pathing, shortcuts & glow  |
| 28  | **Space Invaders**       | Autonomous arcade space defense with marching alien armada, bunkers & UFO  |
| 29  | **Pac-Man**              | Autonomous arcade maze with authentic ghost AI personalities, fruit & energizer chase |
| 30  | **Tetris**               | Self-playing arcade Tetris with Pierre Dellacherie heuristic AI & retro UI |
| 31  | **Space Invaders (Legacy)** | Original retro raster alien defense with bunkers and flying saucer      |
| 32  | **Pong (Legacy)**           | Minimalist classic 2-player arcade table tennis                         |
| 33  | **Sorting Algorithms (Legacy)** | Traditional vertical bar-chart comparison of sorting algorithms     |
| 34  | **Maze Generator (Legacy)** | Classic depth-first search labyrinth generation & traversal             |
| 35  | **Arkanoid (Breakout Neon)** | Autonomous cyber breakout arcade with physics, neon glows & brick effects |
| 36  | **Asteroids (Vector Arcade)** | Authentic 1979 vector arcade with autonomous ship AI, rock splitting, saucer & thruster particles |
| 37  | **Stone Dungeon Walk**      | First-person procedural 3D stone dungeon crawler with torchlight & minimap  |
| 38  | **Graph Algorithms** | Random graphs animate BFS, DFS, bidirectional BFS, Dijkstra, A*, and Kruskal in shuffled order |
| 39  | **Falling Sand** | Sand, water and fire pour from drifting emitters, pile up on stone ledges and slide off slopes |
| 40  | **Scrolling Source Code** | Types out the screensaver's own C++ renderers with syntax colors, line numbers and the odd typo |
| 41  | **System Monitor** | Live htop-style screen with real per-core CPU, memory, GPU, a history graph and the busiest processes (GPU load on Windows, and on Linux for AMD, NVIDIA and Intel GPUs) |
| 42  | **Double Pendulum Chaos** | Pendulums start almost identical, then chaos splits them apart into glowing trails |
| 43  | **Rubik's Cube Solver** | 3D cube scrambles itself, then solves layer by layer (cross, corners, middle, last layer) with the moves shown |
| 44  | **Monitor Glitch** | Transparent monitor signal artifacts, RGB tears, dead pixels and VRAM glitches over your live desktop |
| 45  | **PCB Auto-Router** | Transparent 45-degree circuit traces, vias and signal pulses routed through empty desktop zones |
| 46  | **Window Walkers** | Transparent ASCII creatures that walk along real window titlebars and toolbars, climb window sides and panel edges, slide down them, peek over edges, nap and wave, open doors cut out of the desktop and carry pieces of the screen around; they ride along when windows move and react when screen content changes |
| 47  | **Pop-up Shells** | Transparent hacker terminals popping open, rapidly scrolling logs, hex dumps and packets, then closing |
| 48  | **Melting Screen** | Transparent melting columns and bright pixel-sorting streaks dripping downward from desktop windows |
| 49  | **Snowfall & Drift** | Transparent snowfall of big unique 6-fold ice crystals that pile up on desktop windows and the taskbar and spill off corners |
| 50  | **Sliding Tile Puzzle** | Transparent 3x3 or 4x4 sliding puzzle that splits your live screen (or a floating region) into tiles, shuffles and solves itself, then fades back seamlessly |
| 51  | **Blood** | Transparent glossy liquid that flows over your live desktop, gathers in pools and splashes by itself; color, amount, speed, flow, gloss, grain and opacity are adjustable, and it can flow around open windows |
| 52  | **Black Hole** | Transparent black hole with a glowing disk that drifts over your live desktop and bends it, then swallows the whole screen until only stars are left and brings it back; size, drift speed, disk color and how often it swallows are adjustable |

---

## Downloads

What is new in each version is in the [changelog](CHANGELOG.md).
Every [GitHub Release](https://github.com/Quo-len/cpp-dual-screensaver/releases) carries the files below
(Linux and macOS from v1.3.0 on). Builds of the latest commit are also attached to each run of the
[*Portable build & tests*](https://github.com/Quo-len/cpp-dual-screensaver/actions/workflows/portable.yml) workflow
(artifacts **DualSaver-Linux** and **DualSaver-macOS**).

| OS | File | Contents |
| --- | --- | --- |
| Windows 10/11 (x64) | `DualSaver-Setup.exe` | the installer |
| Windows, portable | `DualSaver-Windows-portable.zip` | one app that needs no installation and keeps its settings in `DualSaver.ini` next to it |
| Windows, for developers | `DualScreenSaver.scr`, `DualScreenSaver.exe` | the program without an installer |
| Debian, Ubuntu, Mint | `dualsaver_<version>_amd64.deb` | app, XScreenSaver module, menu entries |
| Fedora, openSUSE, RHEL | `dualsaver-<version>-1.x86_64.rpm` | same as the `.deb` |
| Other Linux (x86_64) | `dualsaver-<version>-Linux.tar.gz` | same files under `usr/` |
| Linux, portable (x86_64) | `DualSaver-x86_64.AppImage` | one file that runs without installation |
| macOS 12+ (universal) | `DualSaver-macOS.pkg` | the installer |
| macOS, without installer | `DualSaver-macOS.dmg` | `DualSaver.saver` and `DualSaver.app` |

---

## Installation (Windows)

1. Run `DualSaver-Setup.exe`. It needs no administrator rights and installs for your user only. Windows may warn about an
   unknown publisher, because the file is not signed: click **More info** → **Run anyway**.
   PCs with **Smart App Control** turned on block unsigned programs with no such button, so DualSaver cannot run there.
2. Choose after how many minutes DualSaver starts, and whether transparent savers should show over your open windows.
3. **DualSaver** in the Start menu opens the settings.

To update, run the newer Setup; your settings stay. To uninstall, use Windows **Settings** → **Apps**.
For unattended installs: `DualSaver-Setup.exe /VERYSILENT /START=task|screensaver|off /MINUTES=10`.

### When DualSaver starts

Choose this under **When to start** in the settings. Nothing of DualSaver runs in the background either way.

| | Windows screensaver | Scheduled task |
| --- | --- | --- |
| Started by | Windows, like any other screensaver | Windows Task Scheduler, when the PC is idle |
| Transparent savers | on black, because Windows runs screensavers on an empty desktop | over your open windows |
| Start time | exactly the chosen minutes | the chosen minutes, or later when Windows needs longer to notice that the PC is idle |

Turning one on turns the other off. With the task, DualSaver does not start during videos, games and presentations.
Turning it off, or uninstalling, selects the screensaver you had before.

### Portable version

Unpack `DualSaver-Windows-portable.zip` anywhere and open `DualSaver.exe`. It starts only when you open it; starting after
some idle minutes needs the installed version.

### For developers

`DualScreenSaver.exe` and `DualScreenSaver.scr` are the same program without an installer, for testing. Without
arguments they open the settings; `/s` starts the saver.

---

## Installation (Linux)

### 1. Install the package

```bash
sudo apt install ./dualsaver_*_amd64.deb        # Debian, Ubuntu, Mint
sudo dnf install ./dualsaver-*.x86_64.rpm       # Fedora, RHEL
sudo zypper install ./dualsaver-*.x86_64.rpm    # openSUSE
```

On other distributions, unpack the tarball over `/usr` (or run `usr/bin/dualsaver` straight from the unpacked folder):

```bash
tar -xzf dualsaver-*-Linux.tar.gz
sudo cp -r dualsaver-*-Linux/usr/. /usr/
```

The package installs:

| Path | Purpose |
| --- | --- |
| `/usr/bin/dualsaver` | the app (X11 and Wayland) |
| `/usr/libexec/xscreensaver/dualsaver` | link to the app, so XScreenSaver finds it as a module |
| `/usr/share/xscreensaver/config/dualsaver.xml` | the module's options page in XScreenSaver |
| `/usr/share/applications/dualsaver.desktop` | menu entry *DualSaver*: opens the settings; right-click it for *Start Now* and *Random Screensaver* |

### 2. Try it

```bash
dualsaver                  # fullscreen on every monitor; any key or mouse move exits
dualsaver matrix fire      # matrix on the primary display, fire on the others
dualsaver --window tetris  # in a window; Esc closes it
dualsaver --config         # settings window (also in the application menu)
```

The AppImage needs no installation: make it executable (`chmod +x DualSaver-x86_64.AppImage`) and open it. Without
arguments it shows the settings; `--start` and the other options work as above.

### 3. Use it as the screensaver

- **XScreenSaver (X11):** open DualSaver, click **When to start** → **Add to XScreenSaver**, then pick **DualSaver** in
  `xscreensaver-settings`. The button needs a `~/.xscreensaver`, which XScreenSaver writes when its settings are saved.
  By hand, add the line below to the `programs:` list in that file. Its options page chooses between your saved settings, a random mode or one fixed mode.

  ```text
  "DualSaver"  dualsaver --xscreensaver \n\
  ```

- **Wayland (sway, Hyprland, river...):** start it from your idle daemon, e.g. with swayidle:

  ```bash
  swayidle -w timeout 300 'dualsaver' timeout 600 'swaylock -f'
  ```

- **GNOME and KDE** have no screensaver hooks for third-party programs; run `dualsaver` from a shortcut or an idle
  tool instead.

Settings are stored in `~/.config/dualsaver/settings.ini` (or `$XDG_CONFIG_HOME/dualsaver/settings.ini`).
To uninstall: `sudo apt remove dualsaver` or `sudo dnf remove dualsaver`.

---

## Installation (macOS)

Requires macOS 12 Monterey or later; one universal build runs on Apple Silicon and Intel Macs.

1. Open `DualSaver-macOS.pkg` and follow the installer. Installing only for yourself needs no password.
2. Open **System Settings → Screen Saver** and select **DualSaver**. **Options...** picks the saver for the main
   display and for the other displays.
3. **DualSaver** in Applications has the full settings window (speeds, sizes, themes, random pool), which the screen
   saver shares, and **Save and start now** under **When to start**. `open -a DualSaver --args --start` starts a saver directly.

Without the installer: open `DualSaver-macOS.dmg`, double-click **DualSaver.saver** and drag **DualSaver.app** to **Applications**.

> [!NOTE]
> The builds are ad-hoc signed but not notarized, so Gatekeeper blocks them the first time. Right-click the app and
> choose **Open**, or click **Open Anyway** in **System Settings → Privacy & Security**. For the screen saver, run
> `xattr -dr com.apple.quarantine ~/Library/Screen\ Savers/DualSaver.saver` if macOS refuses to load it.

Settings are stored in `~/Library/Application Support/DualSaver/settings.ini`. To uninstall, open
**DualSaver** and click **When to start** → **Uninstall DualSaver...**.

---

## Configuration & Settings

| | Windows | Linux | macOS |
| --- | --- | --- | --- |
| Open settings | **DualSaver** in the Start menu, or **Settings...** in the screensaver dialog | *DualSaver* in the menu, or `dualsaver --config` | **All Settings...** in the screen saver's **Options...**, or **DualSaver** in Applications |
| Stored in | `HKEY_CURRENT_USER\Software\DualSaver`, portable: `DualSaver.ini` | `~/.config/dualsaver/settings.ini` | `~/Library/Application Support/DualSaver/settings.ini` |

The settings window looks and works the same on every OS: pick a saver on the left to see its live preview,
tick the savers the random pool may pick, assign the saver to the primary or secondary display, and adjust its
settings with sliders, switches or by typing a value. **Start now** shows that saver on every display at once and
saves nothing. Keyboard: **↑/↓** select a saver, **Space** toggles it in
the random pool, **←/→** move the last-used slider (hold **Shift** for ten steps), **Enter** saves and closes,
**Esc** closes without saving. It follows the system light or dark theme.

### Configurable Options

- **Per-Animation Parameters**, for example:
  - Donut: A rotation speed, B rotation speed, torus radius, distance, text size
  - Game of Life: Cell size (px), tick interval (ms)
  - Earth: Spin velocity
  - Pong & DVD: Velocity multipliers
  - Maze: Generation speed, solver step speed
  - Perlin: Scale, particle velocity
  - Langton's Ant: Ant set count, simulation speed (ops/frame)
  - Tetris: Initial falling speed (with auto-scaling progression rate and maximum speed cap)
- **Display Routing**: Assign any mode independently to the **Primary** and **Secondary** monitors.
- **Randomizer & Pool**:
  - Toggle **"Randomize every launch"** for spontaneous variety.
  - On Windows, **"Random Pool..."** (or `/pool`) chooses exactly which animations may appear, with **Select All** and
    **Deselect All** buttons.

---

## Command Line

### Windows (`DualScreenSaver.exe` / `.scr`)

| Flag                      | Purpose                                                            | Example                                     |
| ------------------------- | ------------------------------------------------------------------ | ------------------------------------------- |
| (none)                    | Opens the settings                                                 | `DualScreenSaver.exe`                       |
| `/s`                      | Runs fullscreen screensaver on all monitors                        | `DualScreenSaver.exe /s`                    |
| `/4k`                     | Renders screensaver in full 4K (3840x2160) canvas                  | `DualScreenSaver.exe /s /4k`                |
| `/c`                      | Opens the graphical Settings configuration dialog                  | `DualScreenSaver.exe /c`                    |
| `/pool`                   | Opens the Randomizer Pool checklist dialog directly                | `DualScreenSaver.exe /pool`                 |
| `/p <HWND>`               | Renders preview inside parent window handle                        | `DualScreenSaver.exe /p 123456`             |
| `/activate task\|screensaver\|off [minutes]` | Changes how Windows starts the saver, like **When to start** in the settings | `DualScreenSaver.exe /activate task 12` |
| `/idle`                   | What the scheduled task runs: waits until the chosen time without input is over, then starts the saver | `DualScreenSaver.exe /idle` |
| `/debug`                  | Launches with live Performance HUD overlay enabled by default      | `DualScreenSaver.exe /debug`                |
| `--benchmark [4k]`        | Runs headless benchmark & GDI leak test on all modes (1080p or 4K) | `DualScreenSaver.exe --benchmark 4k`        |
| `--benchmark live [long] [modes]` | Runs the normal 30 FPS host on every monitor for 10 seconds per mode, or 50 with `long`. Input stops the suite. | `DualScreenSaver.exe --benchmark live blood,blackhole,snow` |
| `--benchmark paced [long] [modes]` | Limits headless drawing to 30 FPS for 300 frames, or 1,500 with `long`. | `DualScreenSaver.exe --benchmark paced blood,blackhole,snow` |
| `--benchmark [4k] <modes>` | Benchmarks only the modes you name, as many as you like: names or numbers, separated by commas or spaces | `DualScreenSaver.exe --benchmark blood,melt,12` |
| `--benchmark visual [4k]` | Runs on-screen visual benchmark showcase (1080p or 4K)             | `DualScreenSaver.exe --benchmark visual 4k` |
| `--benchmark transparent [4k]` | Benchmarks the savers with a Transparent option, see-through mode on | `DualScreenSaver.exe --benchmark transparent` |
| `<mode1> [mode2]`         | Launch immediately with specific modes by name                     | `DualScreenSaver.exe matrix earth`          |

Windows benchmarks replace `benchmark_report.txt` on each run. Keep the same settings and displays when comparing builds.
Use `just bench long` for 1,500 measured frames per saver after 25 warmup frames. Headless runs use a fixed seed and simulated clock.
`App@30` and `Peak@30` are the CPU use of the whole app for one display at 30 FPS: the average and the busiest 30 consecutive frames.
`App` and `Main` (the whole app and its main thread) reflect the uncapped loop, so use them with `paced`. `Others` is everything else
running on the PC; a high value means that the run was disturbed. CPU time is
measured in processor cycles. Live runs also show it in clock ticks (`Ticks`), the coarser figure other tools may report.

Compare `just bench paced blood,blackhole,snow` with `just bench-live blood,blackhole,snow` for a fullscreen test at the same target rate.
Use `just bench-live long` to include the slower phases of every saver. Without names it runs all savers, about 9 minutes.
`just bench` and `just bench-live` also keep each report under its own name in `build/bench/results/`.
`just bench-compare <commit or .exe> [modes] [headless] [once]` runs an older build and this one in turns, continues after an
interruption and saves the before/after table as text and CSV in `build/bench/results/`. Live, the older commit must have the same report columns.
`just golden-compare <commit or .exe> [modes] [4k]` checks that two builds draw the same pixels for 600 frames, and `just bench-copy`
measures what copying to a window costs.
Live reports give the CPU use of the whole app, its main thread, its other threads (`Workers`) and the rest of the PC (`Others`), and an
average of all savers. They split the main thread into drawing, waiting for the other displays, handing over and copying the changes, watching
the desktop, and the rest, and give the share of the displays copied per frame.
Each mode runs on all displays at their current sizes. Draw times show the slowest display per frame. Process CPU includes the
main thread, other displays, desktop capture and presentation work in DualSaver. Windows compositor work in other processes is in `Others`.
Both reports give rolling one-second peaks and a shorter process peak near the F5 HUD's 200 ms sampling interval.

> [!TIP]
> **Live Diagnostics HUD**: Press **`F5`** while the screensaver runs to toggle the Performance HUD (frame time,
> FPS capacity, CPU and memory usage; on Windows also the GDI handle count). On Linux and macOS it is in the
> `dualsaver` app, not in the macOS screen saver.

### Linux and macOS (`dualsaver`; on macOS `DualSaver.app/Contents/MacOS/DualSaver`)

| Flag | Purpose | Example |
| --- | --- | --- |
| *(none)* | Fullscreen on every monitor with the saved modes; exits on input | `dualsaver` |
| `<mode1> [mode2]` | Primary display mode, other displays mode | `dualsaver matrix earth` |
| `--random` | Random modes from the pool | `dualsaver --random` |
| `--window` | Run in a resizable window instead of fullscreen | `dualsaver --window donut` |
| `--config` | Settings window | `dualsaver --config` |
| `--xscreensaver` | Draw into XScreenSaver's window (used by the module) | `dualsaver --xscreensaver` |
| `--xscreensaver-config [FILE]` | Write the XScreenSaver options page | `dualsaver --xscreensaver-config dualsaver.xml` |
| `--benchmark [4k]` | Headless benchmark of every mode (1080p or 4K), writes `benchmark_report.txt` | `dualsaver --benchmark 4k` |
| `--benchmark [4k] <modes>` | Benchmarks only the modes you name, as many as you like: names or numbers, separated by commas or spaces | `dualsaver --benchmark blood,melt,12` |
| `--benchmark visual [4k]` | The same benchmark with every frame shown in a window; Esc stops it | `dualsaver --benchmark visual` |
| `--smoke [--shots DIR]` | Render a few frames of every mode, optionally saving PNGs | `dualsaver --smoke --shots shots` |

### Mode Names

`donut`, `gol`, `matrix`, `earth`, `blank`, `julia`, `stars`, `dvd`, `grid`, `pong`, `maze`, `clock`, `perlin`, `fire`,
`memory`, `sort`, `ant`, `pipes`, `brain`, `mandelbrot`, `clifford`, `curl`, `harmonograph`, `badapple`, `asciiquarium`,
`cbonsai`, `nyancat`, `snake`, `invaders`, `pacman`, `tetris`, `invaders-legacy`, `pong-legacy`, `sort-legacy`,
`maze-legacy`, `arkanoid`, `asteroids`, `dungeon`, `graph`, `sand`, `source`, `monitor`, `pendulum`, `rubik`, `glitch`, `pcb`, `walkers`, `shells`, `melt`, `snow`, `fifteen`, `blood`, `blackhole`.

Aliases also work, e.g. `bonsai`, `tree`, `aquarium`, `fish`, `nyan`, `pac`, `blocks`, `space`, `breakout`, `rocks`,
`cube`, `chaos`, `code`, `top`. `just modes` lists them all.

---

## Building from Source

The renderers are shared by every OS; only the hosts differ. CMake fetches SDL3 and stb automatically when they
are not installed.

### Windows

Requires Visual Studio 2022 / 2026 with **Desktop development with C++**.

1. Open `dual-screensaver.slnx` in Visual Studio, select `Release` / `x64` and press **Ctrl + Shift + B**.
   `DualScreenSaver.exe` and `DualScreenSaver.scr` are written to `dual-screensaver\x64\Release\`.
2. Or use [`just`](https://github.com/casey/just):

```powershell
just build               # Build Release (x64) and create DualScreenSaver.scr
just debug               # Build Debug (x64)
just run                 # Launch screensaver in fullscreen (/s)
just run 4k              # Launch screensaver in 4K resolution (/s /4k)
just run <mode>          # Launch specific mode (e.g., just run matrix)
just run 4k <mode>       # Launch specific mode in 4K (e.g., just run 4k bonsai)
just modes               # List all available animation modes
just bench               # Run headless benchmark at 1080p
just bench long          # Windows, 1,500 frames per mode
just bench-live blood    # Windows, fullscreen on all monitors for 10 seconds
just bench-compare HEAD~1 blood,stars           # Windows, this build against an older commit, fullscreen
just bench-compare HEAD~1 blood,stars headless  # The same without windows
just golden-compare HEAD~1 blood,stars          # Windows, does this build still draw the same pixels
just bench-copy          # Windows, what copying pixels to a window costs
just bench 4k            # Run headless benchmark in 4K (3840x2160)
just bench <modes>       # Benchmark any modes you name, one or many (e.g., just bench blood or just bench perlin,curl,12)
just bench 4k <modes>    # The same in 4K
just bench-visual        # Run visual on-screen showcase benchmark (1080p)
just config              # Launch configuration settings dialog (/c)
just golden              # Check every mode against the golden frame hashes
just golden <modes>      # Check only the modes you name (e.g., just golden perlin,curl,12)
just golden-update       # Accept intended visual changes; name modes to update only those
just package             # DualSaver-Setup.exe (needs Inno Setup 6), the portable zip, .scr and .exe into dist/
just cmake-test          # CMake build + CTest
just linux-test          # Linux build + tests in Docker
just linux-package       # Linux .deb, .rpm and .tar.gz into dist/, built in Docker
just clean               # Clean intermediate build files
```

### Linux

Requires CMake 3.21+, a C++20 compiler (GCC or Clang), Ninja, pkg-config and the X11/Wayland development
headers SDL3 needs (without pkg-config, SDL3 is built without Wayland). On Debian/Ubuntu:

```bash
sudo apt install g++ cmake ninja-build pkg-config libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev \
  libxss-dev libxfixes-dev libxtst-dev libwayland-dev libxkbcommon-dev wayland-protocols \
  libegl1-mesa-dev libdecor-0-dev
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release
sudo cmake --install build/linux-release --prefix /usr   # or: cd build/linux-release && cpack -G DEB
```

With [`just`](https://github.com/casey/just) installed, the same steps are `just build`, `just test`, `just package`
(`.deb`, `.tar.gz` and, if `rpmbuild` is installed, `.rpm` into `dist/`) and `just install`. From Windows or macOS,
`just linux-package` builds the three Linux packages in an Ubuntu container (needs Docker).

### macOS

Requires Xcode Command Line Tools (`xcode-select --install`), CMake 3.21+ and Ninja (`brew install cmake ninja`).

```bash
cmake --preset macos-release
cmake --build --preset macos-release
ctest --preset macos-release
cp -R build/macos-release/DualSaver.saver ~/Library/Screen\ Savers/
```

The build produces `DualSaver.app` and `DualSaver.saver` in `build/macos-release/`, both universal (arm64 + x86_64).
With `just`: `just build`, `just test`, `just install` (the `.saver` for this user) and `just package`
(`dist/DualSaver-macOS.dmg`).

### Web

The [browser version](https://quo-len.github.io/cpp-dual-screensaver/) compiles the same renderers to WebAssembly with
Emscripten; the page in `web/` is plain HTML, CSS and JavaScript. It needs CMake 3.21+, Ninja, Git, Python and `just`:

```bash
just web-setup   # once: installs Emscripten into build/emsdk (about 2 GB)
just web         # builds and smoke-tests build/web-release/site
just web-serve   # the same, then serves it at http://localhost:8080
```

Pushes to `main` publish it to GitHub Pages (`.github/workflows/pages.yml`). Modes that draw over the desktop run over a
screenshot of a Windows desktop there, and System Monitor shows simulated figures.

### Testing & Golden Hashes

- **Unit & build checks:** `just cmake-test` (Windows), `ctest --preset linux-release` / `macos-release`, or `just linux-test` (Ubuntu Docker container). This compiles `dualsaver_core_check` (proving renderers do not depend on `<windows.h>`) and runs `rubik_solver`, `fluid_solver`, `settings_store`, `retro_canvas`, `overlay`, `cell_damage`, `settings_model`, `platform_services`, `sdl_smoke`, and `golden_frames` / `sdl_golden`.
- **Golden frame hashes:** `just golden` renders frames 1, 30, and 90 at 1280x720 for every mode and compares their hashes against `tests/golden/windows.txt` (or `tests/golden/linux.txt` on Linux). Mismatches are saved to `golden_diff/`. When a renderer change intentionally alters pixels (or a new mode is added), update the hashes with `just golden-update` (and on Windows with Docker, run `dualsaver --golden /src/tests/golden/linux.txt --update` inside the Ubuntu container to refresh `tests/golden/linux.txt`). Both recipes take the names or numbers of any modes to check or update only those, e.g. `just golden perlin,curl,12`.
- **Lint & copy-paste checks:** `just lint` (Docker `cppcheck` + `clang-tidy`), `just lint-windows` (Visual Studio `clang-tidy` on `platform/win32/`), and `just dupes` (`jscpd`).

Contributors: see [AGENTS.md](AGENTS.md) for the architecture, coding rules and how to verify a change.

---

## Documentation & Related Guides

- 🤖 **[AGENTS.md](AGENTS.md)** — Architecture, hard rules, adding a screensaver, build and test commands.
- 🎬 **[ASCII Video Converter Pipeline](scripts/README.md)** — Step-by-step guide to convert any video into an ASCII screensaver binary stream (`.bin`).

---

## Acknowledgments & Credits

- 🐮 **[cowsay](https://github.com/tnalpgge/rank-amateur-cowsay)** by Tony Monroe — The cow and the `dragon-and-cow` artwork in the `Blank` screensaver.
- 🌳 **[PyBonsai](https://github.com/Ben-Edwards44/PyBonsai)** by [Ben Edwards](https://github.com/Ben-Edwards44) — Procedural fractal bonsai generation algorithms and tree branching models (Classic, Fibonacci, Offset Fibonacci, and Random Offset Fibonacci) in the `cbonsai` screensaver.
- 🩸 **[Blood](https://github.com/anomalyco/blood)** by Anomaly (MIT License) — The fluid simulation and its look in the `Blood` screensaver ([license](dual-screensaver/assets/LICENSE-blood.txt)).
- 🔤 **[DejaVu Fonts](https://dejavu-fonts.github.io/)** — Terminal font (Sans Mono) and settings window font (Sans) embedded in the Linux and macOS builds.
- 🈂️ **[M PLUS 1 Code](https://github.com/coz-m/MPLUS_FONTS)** by the M+ FONTS Project (SIL Open Font License) — Katakana subset for the Matrix rain in the Linux and macOS builds.
- 🧩 **[SDL3](https://libsdl.org/)** and **[stb_truetype](https://github.com/nothings/stb)** — Windowing, input and font rasterizing on Linux and macOS.
