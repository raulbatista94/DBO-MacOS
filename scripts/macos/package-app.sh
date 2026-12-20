#!/bin/bash
# Build "OpenDBO.app" (native macOS client) from build/macos/OpenDBO.
#
#   scripts/macos/package-app.sh [--binary <OpenDBO executable>] [--game-dir <folder>] [--output <folder>] [--sign <identity>]
#
# The bundle is self-contained: the game binary, SDL3, the Vulkan loader, MoltenVK and DXVK's Direct3D 9 are copied into
# Contents/Frameworks (install names rewritten to @rpath) and signed ad hoc, or with --sign <identity> (hardened runtime,
# secure timestamp) for a Developer ID; notarizing that build is described in docs/MACOS-NATIVE-PORT.md.
# The game data (11 GB) is NOT copied: --game-dir records its absolute path for local builds; without it the app looks in
# ~/Library/Application Support/OpenDBO/game (see NtlMainMac.cpp). Output defaults to build/macos/.
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
output="$repo/build/macos"
game_dir=""
identity="-"
binary="$repo/build/macos/OpenDBO"
while [ $# -gt 0 ]; do
    case "$1" in
        --game-dir) game_dir="$2"; shift 2 ;;
        --output)   output="$2"; shift 2 ;;
        --sign)     identity="$2"; shift 2 ;;
        --binary)   binary="$2"; shift 2 ;;
        *) echo "unknown option $1" >&2; exit 1 ;;
    esac
done

[ -x "$binary" ] || { echo "Build the client first (scripts/macos/build-client.sh OpenDBO)." >&2; exit 1; }
if [ -n "$game_dir" ]; then
    [ -d "$game_dir/pack" ] || { echo "Missing game data: $game_dir/pack" >&2; exit 1; }
    game_dir="$(cd "$game_dir" && pwd -P)"
fi
mkdir -p "$output"
stage="$(mktemp -d "$output/.package.XXXXXXXX")"
trap 'rm -rf "$stage"' EXIT
app="$stage/OpenDBO.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Frameworks" "$app/Contents/Resources/vulkan/icd.d"

cp "$binary" "$app/Contents/MacOS/OpenDBO"
copy_lib() { cp -L "$1" "$app/Contents/Frameworks/$2"; chmod u+w "$app/Contents/Frameworks/$2"; install_name_tool -id "@rpath/$2" "$app/Contents/Frameworks/$2"; }
copy_lib /opt/homebrew/opt/sdl3/lib/libSDL3.0.dylib libSDL3.0.dylib
copy_lib /opt/homebrew/opt/vulkan-loader/lib/libvulkan.1.dylib libvulkan.1.dylib
copy_lib /opt/homebrew/opt/molten-vk/lib/libMoltenVK.dylib libMoltenVK.dylib
copy_lib "$repo/build/dxvk/src/d3d9/libdxvk_d3d9.0.dylib" libdxvk_d3d9.0.dylib
copy_lib "$repo/build/dxvk/src/dxgi/libdxvk_dxgi.0.dylib" libdxvk_dxgi.0.dylib

# the game binary: use the bundled libraries, drop the build tree and Homebrew search paths
executable="$app/Contents/MacOS/OpenDBO"
for rpath in "$repo/build/dxvk/src/d3d9" "$repo/build/dxvk/src/dxgi" /opt/homebrew/lib; do
    install_name_tool -delete_rpath "$rpath" "$executable" 2>/dev/null || true
done
install_name_tool -add_rpath "@executable_path/../Frameworks" "$executable"
install_name_tool -change /opt/homebrew/opt/sdl3/lib/libSDL3.0.dylib @rpath/libSDL3.0.dylib "$executable"
# The opt-in GFx renderer uses libjpeg to decode embedded SWF images.
jpeg=/opt/homebrew/opt/jpeg-turbo/lib/libjpeg.8.dylib
if otool -L "$executable" | grep -F "$jpeg" >/dev/null; then
    copy_lib "$jpeg" libjpeg.8.dylib
    install_name_tool -change "$jpeg" @rpath/libjpeg.8.dylib "$executable"
fi
# the libraries refer to each other by their old names
for library in "$app"/Contents/Frameworks/*.dylib; do
    install_name_tool -add_rpath "@loader_path" "$library" 2>/dev/null || true
    install_name_tool -change /opt/homebrew/opt/sdl3/lib/libSDL3.0.dylib @rpath/libSDL3.0.dylib "$library" 2>/dev/null || true
    install_name_tool -change /opt/homebrew/opt/molten-vk/lib/libMoltenVK.dylib @rpath/libMoltenVK.dylib "$library" 2>/dev/null || true
    install_name_tool -change /opt/homebrew/opt/vulkan-loader/lib/libvulkan.1.dylib @rpath/libvulkan.1.dylib "$library" 2>/dev/null || true
done

# the precompiled HLSL (scripts/macos/build-shaders.py): NtlD3dxEffectMac.cpp looks in Contents/Resources/shaders
mkdir -p "$app/Contents/Resources/shaders"
cp "$repo"/DboClient/macos_shaders/*.bin "$app/Contents/Resources/shaders/"

cat > "$app/Contents/Resources/vulkan/icd.d/MoltenVK_icd.json" <<JSON
{
    "file_format_version" : "1.0.0",
    "ICD": {
        "library_path": "../../../Frameworks/libMoltenVK.dylib",
        "api_version" : "1.4.0",
        "is_portability_driver" : true
    }
}
JSON

# icon: the game's .ico -> .icns
icon_source="$repo/DboClient/DragonBall/OpenDBOClient.ico"
if [ -f "$icon_source" ]; then
    work="$(mktemp -d)"
    if sips -s format png "$icon_source" --out "$work/icon.png" > /dev/null 2>&1; then
        mkdir "$work/OpenDBO.iconset"
        for size in 16 32 64 128 256 512; do
            sips -z $size $size "$work/icon.png" --out "$work/OpenDBO.iconset/icon_${size}x${size}.png" > /dev/null 2>&1 || true
        done
        iconutil -c icns "$work/OpenDBO.iconset" -o "$app/Contents/Resources/OpenDBO.icns" 2>/dev/null || true
    fi
    rm -rf "$work"
fi

cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>OpenDBO</string>
    <key>CFBundleDisplayName</key><string>OpenDBO</string>
    <key>CFBundleIdentifier</key><string>org.opendbo.client</string>
    <key>CFBundleExecutable</key><string>OpenDBO</string>
    <key>CFBundleIconFile</key><string>OpenDBO</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>1.0</string>
    <key>CFBundleVersion</key><string>1</string>
    <key>LSMinimumSystemVersion</key><string>13.0</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
    <key>LSSupportsGameMode</key><true/>
</dict>
</plist>
PLIST

if [ -n "$game_dir" ]; then
    # External symlinks invalidate strict bundle signature verification.
    printf '%s' "$game_dir" > "$app/Contents/Resources/game.path"
fi

# A real identity gets what notarization requires: the hardened runtime and a secure timestamp (asks Apple's
# timestamp server). The bundled libraries carry the same Team ID, so library validation accepts them.
sign_options=()
[ "$identity" = "-" ] || sign_options=(--options runtime --timestamp)
for library in "$app"/Contents/Frameworks/*.dylib; do
    codesign --force --sign "$identity" ${sign_options[@]+"${sign_options[@]}"} "$library"
done
codesign --force --sign "$identity" ${sign_options[@]+"${sign_options[@]}"} "$app"
codesign --verify --deep --strict "$app"
rm -rf "$output/OpenDBO.app"
mv "$app" "$output/OpenDBO.app"
echo "Built $output/OpenDBO.app"
[ -n "$game_dir" ] || echo "Game data: put it in ~/Library/Application Support/OpenDBO/game (or rebuild with --game-dir)."
