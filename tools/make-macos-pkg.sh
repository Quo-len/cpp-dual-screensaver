#!/bin/sh
# Packs DualSaver.app and DualSaver.saver from the folder $1 into dist/DualSaver-macOS.pkg, which opens the macOS
# Installer. "Install for me only" puts them into ~/Applications and ~/Library/Screen Savers.
set -e
from=$(cd "$1" && pwd)
root=$(cd "$(dirname "$0")/.." && pwd)
version=$(sed -n 's/^#define DUALSAVER_VERSION "\(.*\)"/\1/p' "$root/dual-screensaver/Version.h")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

mkdir -p "$work/files/Applications" "$work/files/Library/Screen Savers" "$root/dist"
cp -R "$from/DualSaver.app" "$work/files/Applications/"
cp -R "$from/DualSaver.saver" "$work/files/Library/Screen Savers/"
codesign --force --deep --sign - "$work/files/Applications/DualSaver.app"
codesign --force --deep --sign - "$work/files/Library/Screen Savers/DualSaver.saver"

# Without this the Installer would update a copy of the app that lies somewhere else, such as a build folder.
pkgbuild --analyze --root "$work/files" "$work/components.plist"
plutil -replace 0.BundleIsRelocatable -bool NO "$work/components.plist"
plutil -replace 1.BundleIsRelocatable -bool NO "$work/components.plist"

pkgbuild --root "$work/files" --component-plist "$work/components.plist" --identifier io.github.dualsaver.pkg \
    --version "$version" --install-location / "$work/DualSaver-parts.pkg"
sed "s/@VERSION@/$version/" "$root/packaging/macos/installer/Distribution.xml.in" > "$work/Distribution.xml"
productbuild --distribution "$work/Distribution.xml" --resources "$root/packaging/macos/installer" \
    --package-path "$work" "$root/dist/DualSaver-macOS.pkg"
