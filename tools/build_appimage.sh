#!/usr/bin/env sh
# Build a Linux AppImage for the Evihcra GUI.
#
# Usage:
#   ./tools/build_appimage.sh
#   cmake --build build/linux-x64-release --target appimage
#
# Environment:
#   APPIMAGETOOL=/path/to/appimagetool   use an existing appimagetool AppImage
#   EVIHCRA_BUILD_DIR=/path/to/build    reuse an existing CMake build directory
#   EVIHCRA_APPIMAGE_OUTPUT=/path       override the output .AppImage path
#
# The first run downloads appimagetool into .cache/ unless it is already on
# PATH or APPIMAGETOOL is set.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
version=$(tr -d '[:space:]' < "$root/VERSION")
machine=$(uname -m)

case "$machine" in
x86_64 | amd64)
    appimage_arch=x86_64
    tool_arch=x86_64
    ;;
aarch64 | arm64)
    appimage_arch=aarch64
    tool_arch=aarch64
    ;;
armv7l | armhf)
    appimage_arch=armhf
    tool_arch=armhf
    ;;
*)
    printf 'Unsupported AppImage architecture: %s\n' "$machine" >&2
    exit 2
    ;;
esac

build=${EVIHCRA_BUILD_DIR:-"$root/build/linux-${machine}-Release"}
appdir="$root/dist/Evihcra.AppDir"
output=${EVIHCRA_APPIMAGE_OUTPUT:-"$root/dist/Evihcra-${version}-${appimage_arch}.AppImage"}

if [ "${EVIHCRA_SKIP_BUILD:-0}" != "1" ]; then
    cmake -S "$root" -B "$build" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DEVIHCRA_GUI=ON
    cmake --build "$build" --parallel 4
fi

if [ ! -x "$build/Evihcra" ]; then
    printf 'GUI executable not found: %s/Evihcra\n' "$build" >&2
    printf 'Build the GUI first or run without EVIHCRA_SKIP_BUILD.\n' >&2
    exit 1
fi

rm -rf "$appdir"
mkdir -p "$appdir/usr/bin" \
    "$appdir/usr/share/applications" \
    "$appdir/usr/share/icons/hicolor/256x256/apps"

install -m 755 "$build/Evihcra" "$appdir/usr/bin/Evihcra"
if [ -x "$build/evihcra-cli" ]; then
    install -m 755 "$build/evihcra-cli" "$appdir/usr/bin/evihcra-cli"
fi
if [ -d "$build/assets" ]; then
    cp -a "$build/assets" "$appdir/usr/bin/assets"
fi

icon="$root/docs/images/icon.png"
if [ ! -f "$icon" ]; then
    icon="$root/src/gui/assets/app_settings/icon.png"
fi
install -m 644 "$icon" "$appdir/usr/share/icons/hicolor/256x256/apps/evihcra.png"
install -m 644 "$icon" "$appdir/evihcra.png"
install -m 644 "$icon" "$appdir/.DirIcon"

cat > "$appdir/evihcra.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Evihcra
GenericName=Archive Tool
Comment=Create standard archives larger than the source files
Exec=Evihcra
Icon=evihcra
Terminal=false
Categories=Utility;
StartupWMClass=Evihcra
X-AppImage-Version=${version}
EOF
install -m 644 "$appdir/evihcra.desktop" "$appdir/usr/share/applications/evihcra.desktop"

cat > "$appdir/AppRun" <<'EOF'
#!/bin/sh
here=$(dirname "$(readlink -f "$0")")
exec "$here/usr/bin/Evihcra" "$@"
EOF
chmod 755 "$appdir/AppRun"

tool=${APPIMAGETOOL:-}
if [ -z "$tool" ]; then
    tool=$(command -v appimagetool || true)
fi
if [ -z "$tool" ]; then
    cache="$root/.cache/appimagetool-${tool_arch}.AppImage"
    if [ ! -x "$cache" ]; then
        mkdir -p "$(dirname "$cache")"
        url="https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-${tool_arch}.AppImage"
        printf 'Downloading appimagetool: %s\n' "$url"
        curl -fL --retry 3 --connect-timeout 20 -o "$cache.tmp" "$url"
        chmod 755 "$cache.tmp"
        mv "$cache.tmp" "$cache"
    fi
    tool="$cache"
fi

mkdir -p "$(dirname "$output")"
rm -f "$output"
printf 'Building AppImage: %s\n' "$output"
APPIMAGE_EXTRACT_AND_RUN=1 ARCH="$appimage_arch" \
    "$tool" --no-appstream "$appdir" "$output"
printf 'AppImage: %s\n' "$output"
