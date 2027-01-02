#!/bin/sh
# Packs the Linux build in the folder $1 into dist/DualSaver-x86_64.AppImage: one file that runs without installation.
set -e
build=$(cd "$1" && pwd)
root=$(cd "$(dirname "$0")/.." && pwd)
tool_url=https://github.com/AppImage/appimagetool/releases/download/1.9.0/appimagetool-x86_64.AppImage
tool_sha256=46fdd785094c7f6e545b61afcfb0f3d98d8eab243f644b4b17698c01d06083d1
tool=$build/appimagetool-1.9.0
version=$(sed -n 's/^#define DUALSAVER_VERSION "\(.*\)"/\1/p' "$root/dual-screensaver/Version.h")

[ -f "$tool" ] || curl -fsSL -o "$tool" "$tool_url"
echo "$tool_sha256  $tool" | sha256sum -c -
chmod +x "$tool"

dir=$build/AppDir
rm -rf "$dir"
DESTDIR=$dir cmake --install "$build" --prefix /usr
install -m 755 "$root/packaging/linux/AppRun" "$dir/AppRun"
cp "$root/packaging/linux/dualsaver.desktop" "$dir/"
cp "$root/packaging/icons/dualsaver-256.png" "$dir/dualsaver.png"

mkdir -p "$root/dist"
# APPIMAGE_EXTRACT_AND_RUN: containers and CI have no FUSE.
ARCH=x86_64 VERSION=$version APPIMAGE_EXTRACT_AND_RUN=1 "$tool" "$dir" "$root/dist/DualSaver-x86_64.AppImage"
