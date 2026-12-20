#!/bin/bash
# Build DXVK's native Direct3D 9 for macOS (arm64) on MoltenVK. DXVK is the renderer: the game's Direct3D 9 calls become
# Vulkan, which MoltenVK turns into Metal. Result: build/dxvk/src/d3d9/libdxvk_d3d9.dylib (+ libdxvk_dxgi.dylib).
#
#   brew install meson glslang molten-vk vulkan-loader sdl3
#   scripts/macos/build-dxvk.sh
#
# DXVK is cloned into third_party/dxvk (not committed) at the commit the patch was made against, then
# scripts/macos/dxvk-macos.patch is applied: macOS guards, the Vulkan portability extension MoltenVK needs, and the
# Vulkan features Metal cannot offer (geometry shaders, cull distance, ... are only used by Direct3D 10/11) made optional.
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
dxvk="$repo/third_party/dxvk"
commit=882df4655e72c71a1a3da22405c86104b0357878
patch="$repo/scripts/macos/dxvk-macos.patch"

if [ ! -d "$dxvk/.git" ]; then
	git clone https://github.com/doitsujin/dxvk "$dxvk"
	git -C "$dxvk" checkout "$commit"
fi
if [ "$(git -C "$dxvk" rev-parse HEAD)" != "$commit" ]; then
	echo "Expected DXVK $commit; leaving existing checkout unchanged." >&2
	exit 1
fi
if git -C "$dxvk" apply --reverse --check "$patch" 2>/dev/null; then
	echo "DXVK macOS patch already applied"
elif git -C "$dxvk" diff --quiet --ignore-submodules=all HEAD -- src meson.build; then
	git -C "$dxvk" apply "$patch"
else
	echo "DXVK changes do not match the macOS patch. Review the local diff before rebuilding." >&2
	exit 1
fi
git -C "$dxvk" submodule update --init include/native/directx include/vulkan include/spirv subprojects/dxbc-spirv
# Older builds linked this submodule to DXVK's headers. Leave those checkouts intact.
if [ ! -L "$dxvk/subprojects/dxbc-spirv/submodules/spirv_headers" ]; then
	git -C "$dxvk/subprojects/dxbc-spirv" submodule update --init submodules/spirv_headers
fi

meson setup "$repo/build/dxvk" "$dxvk" --buildtype release -Dnative_sdl3=enabled -Dnative_sdl2=disabled -Dnative_glfw=disabled \
	-Dnative_xcb=disabled -Dnative_wayland=disabled -Denable_d3d8=false -Denable_d3d10=false -Denable_d3d11=false -Denable_d3d9=true -Denable_dxgi=true 2>/dev/null \
	|| meson setup --reconfigure "$repo/build/dxvk" "$dxvk" > /dev/null
ninja -C "$repo/build/dxvk"
