#!/bin/sh
# Installs dist/DualSaver-macOS.pkg for the current user, twice as an update does, runs the installed app and removes it.
# It changes the system it runs on, so it is meant for CI.
set -e
[ -n "$CI" ] || { echo "This test installs DualSaver. Run it in CI."; exit 2; }
pkg=$1
app="$HOME/Applications/DualSaver.app"
saver="$HOME/Library/Screen Savers/DualSaver.saver"

for run in first update; do
    echo "== $run install"
    installer -pkg "$pkg" -target CurrentUserHomeDirectory
    test -d "$app"
    test -d "$saver"
    codesign --verify --deep "$app" "$saver"
done
SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software "$app/Contents/MacOS/DualSaver" --smoke
rm -rf "$app" "$saver"
echo "macOS installer checks passed"
