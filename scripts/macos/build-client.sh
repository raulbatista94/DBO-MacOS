#!/bin/bash
# Configure and build the native macOS client libraries with Ninja (see cmake/macos/CMakeLists.txt).
#   scripts/macos/build-client.sh [--with-gfx | --without-gfx] [target ...]
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
build="$repo/build/macos"
gfx_options=()
case "${1:-}" in
    --with-gfx)
        gfx_options=(-DDBO_GFX_NATIVE=ON -DDBO_GFX_D3D9=ON)
        shift
        ;;
    --without-gfx)
        gfx_options=(-DDBO_GFX_NATIVE=OFF -DDBO_GFX_D3D9=OFF)
        shift
        ;;
esac
if [ -n "${GFXSDK_DIR:-}" ]; then
    gfx_options+=("-DGFXSDK_DIR=$GFXSDK_DIR")
fi
python3 "$repo/scripts/deps/fetch-deps.py" --only pugixml
python3 "$repo/scripts/macos/gen-client-cmake.py" > /dev/null
cmake -S "$repo/cmake/macos" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
    ${gfx_options[@]+"${gfx_options[@]}"}
ninja -C "$build" -k 0 "$@"
