# Changelog

What changed for users in each release. Downloads are on the [releases page](https://github.com/Quo-len/cpp-dual-screensaver/releases).

## 1.6.0 (2027-01-02)

Start any screensaver from its page in the settings.

### New

- **Start now** on every screensaver's page shows that screensaver on all monitors at once, with the settings as they are on the page. Nothing is saved, and you are back in the settings afterwards.

### Fixed

- The small mouse movement right after starting a screensaver no longer closes it.

## 1.5.1 (2027-01-02)

A small update that fixes unplugging a monitor on Windows.

### Fixed

- On Windows, the screensaver no longer closes when a monitor is unplugged or plugged in. It goes on with the monitors that are there.

## 1.5.0 (2027-01-02)

Installers for Windows and macOS, portable versions, and much lower CPU use in the heaviest screensavers.

### Installing and starting

- **Windows installer** (`DualSaver-Setup.exe`): installs without administrator rights, updates over an older version and uninstalls from Windows Settings.
- **When to start**, a new page in the settings: on Windows, choose between the normal screensaver and a scheduled task, which shows transparent screensavers over your open windows, and set the minutes. Nothing runs in the background.
- **macOS installer** (`DualSaver-macOS.pkg`), next to the `.dmg`. The settings can also uninstall DualSaver.
- **Portable versions**: a Windows `.zip` that keeps its settings in a file next to the app, and a Linux `.AppImage`.
- **Linux**: a button in the settings adds DualSaver to XScreenSaver.

### Lower CPU use

- Blood, Matrix and Stone Dungeon are now shown through the graphics card on Windows. On a laptop with two 1080p monitors they use 36 to 66 % less CPU than without it, and some of the graphics card instead: about 14 % for Blood, 12 % for Matrix and 3 % for Stone Dungeon.
- Black Hole, Snowfall, Sliding Tile Puzzle, Melting Screen and Clifford Attractor draw faster.
- On Windows, all screensavers copy less to the screen, and System Monitor no longer causes a CPU spike when it starts.

### Changed

- Blood looks different every time it starts.
- Opening DualSaver without arguments now shows the settings on Windows, and so does opening it from the menu on Linux or from Applications on macOS. On Windows, `/s` starts the screensaver.
- `DualSaver-Windows-portable.zip` replaces `DualScreenSaver-x64.zip`.

## 1.4.0 (2027-01-01)

Two new screensavers that play over your desktop, lower CPU use in more than 20 existing ones, and a new icon. DualSaver now has 53 screensavers, and you can [try them all in your browser](https://quo-len.github.io/cpp-dual-screensaver/).

### New screensavers

- **Blood** (`blood`): glossy liquid that flows over your desktop, gathers in pools and splashes by itself. It comes in seven colors, and it can flow around your open windows. Based on [Blood](https://github.com/anomalyco/blood) by Anomaly.
- **Black Hole** (`blackhole`): a black hole with a glowing disk drifts over your desktop and bends it. From time to time it swallows the whole screen until only stars are left, then brings it back. You can change its size, speed and disk color, or turn the swallowing off.

### Lower CPU use

- Many screensavers now redraw only the parts of the picture that changed, including Matrix, Pipes, Starfield, ASCIIQuarium, Falling Sand, Fire and Earth.
- Stone Dungeon, Perlin noise, curl noise and Game of Life draw faster.

### Also new

- A new app icon on Windows, Linux, macOS and the website: two monitors side by side.
- The Windows files now show their version and description in Properties.
- In the browser version, the controls and settings hide when the pointer rests.

## 1.3.0 (2026-12-30)

DualSaver now runs on Linux and macOS as well as Windows, and [in your browser](https://quo-len.github.io/cpp-dual-screensaver/). This release adds 13 screensavers, for a total of 51, and seven of them play over your live desktop.

### New screensavers over your desktop

- **Monitor Glitch**: signal errors, color tears and dead pixels.
- **PCB Auto-Router**: circuit traces that find their way through the empty parts of the desktop.
- **Window Walkers**: small ASCII creatures that walk on your windows, climb them and carry pieces of the screen around.
- **Pop-up Shells**: hacker terminals that pop open, scroll and close.
- **Melting Screen**: the desktop melts and drips down.
- **Snowfall & Drift**: snow that piles up on your windows and the taskbar.
- **Sliding Tile Puzzle**: cuts the screen into tiles, shuffles them and solves the puzzle.

Blank, Matrix, Fire, Langton's Ant, Pipes, cbonsai and Falling Sand can also run over the desktop, with their new **Transparent** setting.

### More new screensavers

- **Graph Algorithms**: search and path-finding algorithms at work on random graphs.
- **Falling Sand**: sand, water and fire pour down and pile up.
- **Scrolling Source Code**: types out DualSaver's own code.
- **System Monitor**: live processor, memory and graphics card readings.
- **Double Pendulum Chaos**: pendulums that start almost the same and drift apart.
- **Rubik's Cube Solver**: scrambles a cube and solves it step by step.

### Improved

- Matrix, Fire, Starfield, Julia Spirals, ASCIIQuarium and others have new settings, including color themes.
- The Odometer Clock has a new design, and Blank shows a random ASCII scene.
- Many screensavers redraw only what changed, which lowers CPU use.
- The arcade games run at an even speed on Windows.
- On Windows, the screensaver now closes on Alt+Tab or when another app takes the keyboard.

## 1.2.0 (2026-11-26)

A walk through a stone dungeon, a redesigned settings window and faster drawing. DualSaver now has 38 screensavers.

### New screensaver

- **Stone Dungeon Walk**: a first-person walk through an endless, randomly built dungeon lit by torches. You can change the walking speed and the theme, and show or hide the minimap.

### New settings window

- Screensavers are grouped by category, each with a short description and a live preview.
- The random pool and the choice of monitor are in the same window.
- It follows the light or dark mode and accent color of Windows.

### Faster

- Matrix, Earth, Julia Spirals, ASCII Fire and Donut draw their text faster.
- Curl Noise, Clifford Attractor, Perlin Flow Field and Harmonograph draw their fading trails faster.
- Hex Memory Dump, Nyan Cat and Pac-Man do less work in each frame.

## 1.1.1 (2026-09-26)

A small update that fixes two of the arcade games.

### Fixed

- **Tetris**: the count of placed pieces now goes up correctly.
- **Snake**: the corners of the snake's body now point the right way.

The README now also lists the screensavers added in v1.1.0.

## 1.1.0 (2026-09-25)

Five new arcade games that play themselves, and a new look for several older screensavers. DualSaver now has 37 screensavers.

### New screensavers

- **Space Invaders**: defends against a marching alien fleet, with bunkers and a flying saucer.
- **Pac-Man**: a maze chase where each ghost has its own personality.
- **Tetris**: plays itself and decides where each piece fits best.
- **Arkanoid**: a neon brick breaker.
- **Asteroids**: a vector-style asteroid field with a ship that flies itself.

### Improved

- Snake is now a pixel-art arcade game.
- Pong has a retro neon style and a more realistic opponent.
- Sorting Algorithms and Maze Generator have a new arcade style.
- ASCIIQuarium has layered waves, a castle on the seabed and a better sense of depth.
- The bonsai tree screensaver is improved.
- Settings now have descriptions that appear when you point at them.

Prefer the originals? The earlier Space Invaders, Pong, Sorting Algorithms and Maze Generator are still there, marked **Legacy**.

## 1.0.0 (2026-09-22)

The first release of DualSaver: a Windows screensaver with 28 animations and support for several monitors.

### Screensavers

- **Simulations:** Game of Life, Matrix, Perlin Flow Field, ASCII Fire, Langton's Ant, Brian's Brain, Curl Noise Particles
- **Math and algorithms:** Donut, Earth, Julia Spirals, Mandelbrot Zoom, Clifford Attractor, Harmonograph, Grid, Sorting Algorithms, Maze Generator
- **Games that play themselves:** Pong, Snake
- **Retro and fun:** Blank with a cowsay message, 3D Starfield, Bouncing DVD Logo, Odometer Clock, Hex Memory Dump, Pipes, Bad Apple, ASCIIQuarium, cbonsai, Nyan Cat

### Features

- Choose one screensaver for the primary monitor and another for the secondary one.
- Get a random screensaver on every launch, picked from the ones you tick.
- Change the speed, size and other options of many screensavers in the settings window.
- Start any screensaver by name, for example `DualScreenSaver.exe matrix earth`.
- Press F5 while it runs to see frame time and memory use.
