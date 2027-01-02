# Task runner for DualSaver. Recipes marked [windows] use MSBuild and PowerShell; [unix] ones use the
# CMake preset for this OS (linux-release or macos-release). linux-test and linux-package need only Docker.
set windows-shell := ["powershell.exe", "-NoLogo", "-Command"]

# Detect MSBuild automatically using vswhere (Windows only)
msbuild := if os() == "windows" { `powershell.exe -NoLogo -Command "(& '${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe' -prerelease -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\\**\\Bin\\MSBuild.exe | Select-Object -First 1)"` } else { "" }
solution := "dual-screensaver.slnx"
bin := ".\\dual-screensaver\\x64\\Release\\DualScreenSaver.exe"
scr := ".\\dual-screensaver\\x64\\Release\\DualScreenSaver.scr"

# Linux and macOS: CMake preset, its build folder and the app inside it
preset := if os() == "macos" { "macos-release" } else { "linux-release" }
app := if os() == "macos" { "build/macos-release/DualSaver.app/Contents/MacOS/DualSaver" } else { "build/linux-release/dualsaver" }

# Emscripten release for the browser version; keep in step with .github/workflows/pages.yml
emsdk_version := "7.0.5"

# Ubuntu packages for the Docker recipes: compiler, SDL3's X11/Wayland headers (found through
# pkg-config; without it SDL silently drops Wayland) and rpm for cpack
linux_deps := "g++ cmake ninja-build pkg-config git ca-certificates rpm libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev libxss-dev libxfixes-dev libxtst-dev libwayland-dev libxkbcommon-dev wayland-protocols libegl1-mesa-dev libdecor-0-dev"
docker_build := "apt-get update -qq >/dev/null && apt-get install -y -qq " + linux_deps + " >/dev/null 2>&1 && cmake -S /src -B /tmp/b -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/b"

# Show all available commands
default:
    @just --list

# Build Release (x64) and generate DualScreenSaver.scr
[windows]
build:
    @Write-Host "==> Building Release (x64)..." -ForegroundColor Cyan
    & "{{msbuild}}" {{solution}} /p:Configuration=Release /p:Platform=x64 /v:minimal /nologo

# Build the app (and on macOS the .saver) with this OS's CMake preset
[unix]
build:
    cmake --preset {{preset}}
    cmake --build --preset {{preset}}

# Alias for build
release: build

# Build Release with CMake (same flags and output as the Visual Studio project) into build/windows-release
[windows]
cmake-build:
    @Write-Host "==> Building Release with CMake..." -ForegroundColor Cyan
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath; cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && cmake --preset windows-release && cmake --build --preset windows-release"

# CMake build plus tests: Rubik solver and golden frames
[windows]
cmake-test: cmake-build
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath; cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && ctest --preset windows-release"

# Build the Linux app and run all its tests in an Ubuntu container (needs Docker)
linux-test:
    docker run --rm -v "{{justfile_directory()}}:/src:ro" ubuntu:24.04 bash -c "{{docker_build}} && ctest --test-dir /tmp/b --output-on-failure"

# Build the Linux .deb, .rpm and .tar.gz in an Ubuntu container into dist/ (needs Docker)
linux-package:
    docker run --rm -v "{{justfile_directory()}}:/src:ro" -v "{{justfile_directory()}}/dist:/out" ubuntu:24.04 bash -c "{{docker_build}} && cd /tmp/b && cpack -G 'DEB;RPM;TGZ' >/dev/null && cp *.deb *.rpm *.tar.gz /out/ && chown --reference=/src /out/* && ls -l /out"

# Install the pinned Emscripten SDK into build/emsdk (about 2 GB, needed once by the web recipes)
[windows]
web-setup:
    if (-not (Test-Path build/emsdk)) { git clone --depth 1 https://github.com/emscripten-core/emsdk.git build/emsdk }
    build/emsdk/emsdk.bat install {{emsdk_version}}; if ($LASTEXITCODE -eq 0) { build/emsdk/emsdk.bat activate {{emsdk_version}} }; exit $LASTEXITCODE

[unix]
web-setup:
    [ -d build/emsdk ] || git clone --depth 1 https://github.com/emscripten-core/emsdk.git build/emsdk
    build/emsdk/emsdk install {{emsdk_version}} && build/emsdk/emsdk activate {{emsdk_version}}

# Build the browser version into build/web-release/site and smoke-test it (run web-setup first)
[windows]
web:
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath; cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && cmake --preset web-release && cmake --build --preset web-release && ctest --preset web-release"; exit $LASTEXITCODE

[unix]
web:
    cmake --preset web-release
    cmake --build --preset web-release
    ctest --preset web-release

# Serve the browser version at http://localhost:8080
[windows]
web-serve: web
    build/emsdk/upstream/emscripten/emrun.exe --no-browser --port 8080 build/web-release/site

[unix]
web-serve: web
    build/emsdk/upstream/emscripten/emrun --no-browser --port 8080 build/web-release/site

# Find copy-pasted code with jscpd (needs Node; settings in .jscpd.json, HTML report in jscpd-report/)
dupes:
    npx -y jscpd@5.4.3

# Static analysis in an Ubuntu container (needs Docker): cppcheck and clang-tidy, see tools/lint.sh
lint:
    docker run --rm -v "{{justfile_directory()}}:/src:ro" ubuntu:24.04 bash -c "apt-get update -qq >/dev/null && apt-get install -y -qq {{linux_deps}} cppcheck clang-tidy python3 >/dev/null 2>&1 && bash /src/tools/lint.sh"

# Static analysis of the Win32-only code with Visual Studio's clang-tidy, see tools/lint-windows.ps1
[windows]
lint-windows:
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\lint-windows.ps1"; exit $LASTEXITCODE

# Build Debug (x64)
[windows]
debug:
    @Write-Host "==> Building Debug (x64)..." -ForegroundColor Cyan
    & "{{msbuild}}" {{solution}} /p:Configuration=Debug /p:Platform=x64 /v:minimal /nologo

# Recipes that pass {{args}} to a script in tools/ end it with a space, or PowerShell would drop it when it is empty.

# Run headless performance benchmark & GDI leak tests: all savers, or any you name (e.g. 'just bench', 'just bench 4k', 'just bench blood', 'just bench 4k perlin,curl,12')
[windows]
bench *args: build
    @Write-Host "`n==> Running Headless Benchmark Suite..." -ForegroundColor Yellow
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\bench-run.ps1" -Exe "{{bin}}" -Kind headless -Options "{{args}} "; exit $LASTEXITCODE

# Run the headless benchmark: all savers, or any you name (e.g. 'just bench', 'just bench 4k', 'just bench blood', 'just bench 4k perlin,curl,12')
[unix]
bench *args: build
    {{app}} --benchmark {{args}}
    @cat benchmark_report.txt

# Compare the savers' frames (fixed seed and clock) with tests/golden/windows.txt: all, or any you name (e.g. 'just golden perlin,curl,12')
[windows]
golden *args: build
    @Write-Host "`n==> Checking golden frames..." -ForegroundColor Yellow
    $p = Start-Process -FilePath "{{bin}}" -ArgumentList ("--golden tests/golden/windows.txt " + "{{args}}").Trim() -Wait -NoNewWindow -PassThru; if ($p.ExitCode -eq 2) { Write-Host "Unknown saver, or one without golden frames: {{args}}" -ForegroundColor Red; exit 2 } elseif ($p.ExitCode -ne 0) { Write-Host "Golden frames differ; see golden_diff/" -ForegroundColor Red; exit 1 } else { Write-Host "Golden frames match" -ForegroundColor Green }

# Compare the savers' frames (fixed seed and clock) with tests/golden/linux.txt: all, or any you name (e.g. 'just golden perlin,12')
[linux]
golden *args: build
    {{app}} --golden tests/golden/linux.txt {{args}}

# Check that this build draws the same pixels as an older commit or .exe: 600 frames at two sizes, all savers or any you name (e.g. 'just golden-compare HEAD~1 blood,melt', add '4k' for a third size)
[windows]
golden-compare before *args: build
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\golden-compare.ps1" -Before "{{before}}" -After "{{bin}}" -Options "{{args}} "; exit $LASTEXITCODE

# Regenerate tests/golden/windows.txt after an intended visual change: all savers, or only those you name
[windows]
golden-update *args: build
    $p = Start-Process -FilePath "{{bin}}" -ArgumentList ("--golden tests/golden/windows.txt --update " + "{{args}}").Trim() -Wait -NoNewWindow -PassThru; if ($p.ExitCode -ne 0) { Write-Host "Unknown saver, or one without golden frames: {{args}}" -ForegroundColor Red; exit 1 }

# Regenerate tests/golden/linux.txt after an intended visual change: all savers, or only those you name
[linux]
golden-update *args: build
    {{app}} --golden tests/golden/linux.txt --update {{args}}

# Run 4K benchmark (3840x2160)
bench-4k *args: (bench "4k" args)

# Run on-screen visual benchmark showcase (e.g. 'just bench-visual' or 'just bench-visual 4k blood')
[windows]
bench-visual *args: build
    @Write-Host "`n==> Launching Visual Benchmark Showcase..." -ForegroundColor Yellow
    Start-Process -FilePath "{{bin}}" -ArgumentList ("--benchmark visual " + "{{args}}").Trim() -Wait -NoNewWindow
    @Get-Content benchmark_report.txt

# Measure this build on screen: CPU of the whole app, its main thread and the rest of the PC, fullscreen on every monitor, 10 seconds per saver (50 with long): all, or any you name (e.g. 'just bench-live blood,stars'). Input stops it.
[windows]
bench-live *args: build
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\bench-run.ps1" -Exe "{{bin}}" -Kind live -Options "{{args}} "; exit $LASTEXITCODE

# Compare the CPU use of this build with an older commit or .exe, builds taking turns; saved in build/bench/results/ (e.g. 'just bench-compare HEAD~1 blood,stars', add 'headless' to open no windows, 'once' for a quicker run)
[windows]
bench-compare before *args: build
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\bench-compare.ps1" -Before "{{before}}" -After "{{bin}}" -Options "{{args}} "; exit $LASTEXITCODE

# Measure what copying pixels to a window costs, for the two limits in host/FrameLoop.cpp (opens only invisible windows)
[windows]
bench-copy:
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath; cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && cmake --preset windows-release >nul && cmake --build --preset windows-release --target copy_cost && build\windows-release\copy_cost.exe"; exit $LASTEXITCODE

[unix]
bench-visual *args: build
    {{app}} --benchmark visual {{args}}
    @cat benchmark_report.txt

# Alias for bench
[windows]
test *args: (bench args)

# Build and run every CTest test
[unix]
test: build
    ctest --preset {{preset}}

# Pack the release files into dist/: DualSaver-Setup.exe, DualSaver-Windows-portable.zip, and for developers DualScreenSaver.scr and .exe
[windows]
package: build
    New-Item -ItemType Directory -Force dist | Out-Null
    Copy-Item "{{scr}}", "{{bin}}" dist/
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\make-portable.ps1"; if ($LASTEXITCODE) { exit $LASTEXITCODE }
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\make-installer.ps1"; exit $LASTEXITCODE

# Pack the .deb, .tar.gz and .AppImage (and .rpm when rpmbuild is installed) into dist/
[linux]
package: build
    cd build/{{preset}} && cpack -G "DEB;TGZ$(command -v rpmbuild >/dev/null && echo ';RPM')"
    mkdir -p dist
    for f in build/{{preset}}/*.deb build/{{preset}}/*.rpm build/{{preset}}/*.tar.gz; do [ ! -e "$f" ] || cp "$f" dist/; done
    sh tools/make-appimage.sh build/{{preset}}
    @ls -l dist

# Pack DualSaver.app and DualSaver.saver, ad-hoc signed, into dist/: the installer DualSaver-macOS.pkg and DualSaver-macOS.dmg
[macos]
package: build
    sh tools/make-macos-pkg.sh build/{{preset}}
    rm -rf dist/DualSaver && mkdir -p dist/DualSaver
    cp -R build/{{preset}}/DualSaver.app build/{{preset}}/DualSaver.saver README.md dist/DualSaver/
    codesign --force --deep --sign - dist/DualSaver/DualSaver.app
    codesign --force --deep --sign - dist/DualSaver/DualSaver.saver
    hdiutil create -volname DualSaver -srcfolder dist/DualSaver -ov -format UDZO dist/DualSaver-macOS.dmg
    rm -rf dist/DualSaver

# Install DualSaver.saver for this user (pick it in System Settings > Screen Saver)
[macos]
install: build
    rm -rf ~/Library/Screen\ Savers/DualSaver.saver
    cp -R build/{{preset}}/DualSaver.saver ~/Library/Screen\ Savers/

# Install into /usr like the packages (XScreenSaver looks for modules there): app, module, menu entries
[linux]
install: build
    sudo cmake --install build/{{preset}} --prefix /usr

# Launch screensaver configuration dialog (/c)
[windows]
config: build
    & "{{bin}}" /c

# Open the settings screen
[unix]
config: build
    {{app}} --config

# Launch screensaver in fullscreen (/s) or custom resolution/mode (e.g. 'just run', 'just run 4k', 'just run matrix')
[windows]
run *args: build
    & "{{bin}}" $(if ("{{args}}" -eq "4k") { "/s /4k" } elseif ("{{args}}" -ne "") { "{{args}}" } else { "/s" })

# Run fullscreen on every monitor, or with arguments (e.g. 'just run matrix', 'just run --window tetris')
[unix]
run *args: build
    {{app}} {{args}}

# Launch screensaver in 4K resolution
[windows]
run-4k: (run "4k")

# List all available animation modes for 'just run <mode>'
modes:
    @echo ""
    @echo "Available screensaver modes for 'just run <mode>':"
    @echo "  Simulations     : matrix, gol, ant, brain, perlin, fire, sand, pendulum (chaos)"
    @echo "  Geometry & Math : donut, julia, mandelbrot, clifford, curl, harmonograph (harmo), grid, pipes"
    @echo "  Retro & Visuals : tetris (blocks), pacman (pac), invaders (space/galaga), invaders-legacy (space-legacy), arkanoid (breakout), asteroids (rocks), dungeon (stone), snake, nyancat (nyan), asciiquarium (aquarium/fish), cbonsai (tree/bonsai), badapple (apple), stars, dvd, pong, pong-legacy, maze, maze-legacy, sort, sort-legacy, graph (graphs), rubik (cube), memory, source (code), monitor (top), glitch (artifacts/crt), pcb (router/circuit), walkers (walk/pet/shimeji), shells (hacker/term), melt (drip/melting), snow (snowfall/winter), fifteen (puzzle/slide), blood (fluid/ink/liquid), blackhole (hole/gargantua), clock, earth, blank"
    @echo ""

# Clean build output and intermediate folders
[windows]
clean:
    @Write-Host "==> Cleaning build artifacts..." -ForegroundColor Red
    -& "{{msbuild}}" {{solution}} /t:Clean /p:Configuration=Release /p:Platform=x64 /v:minimal /nologo
    -& "{{msbuild}}" {{solution}} /t:Clean /p:Configuration=Debug /p:Platform=x64 /v:minimal /nologo
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue x64, dual-screensaver\x64, .vs, dist, benchmark_report.txt
    @Write-Host "Clean complete." -ForegroundColor Green

# Remove this OS's CMake build, dist/ and test output
[unix]
clean:
    rm -rf build/{{preset}} dist golden_diff benchmark_report.txt

# Print detected toolchain paths
[windows]
info:
    @Write-Host "MSBuild : {{msbuild}}" -ForegroundColor Cyan
    @Write-Host "Solution: {{solution}}" -ForegroundColor Cyan
    @Write-Host "Binary  : {{bin}}" -ForegroundColor Cyan
    @Write-Host "Scr     : {{scr}}" -ForegroundColor Cyan

# Print the preset, app path and tool versions
[unix]
info:
    @echo "Preset: {{preset}}"
    @echo "App   : {{app}}"
    @cmake --version | head -n 1
    @c++ --version | head -n 1
