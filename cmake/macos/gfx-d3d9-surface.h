#pragma once
#include <d3d9.h>
#include <cstring>

// Match the existing macOS platform implementation without pulling in the
// unrelated Windows COM declarations in the umbrella d3dx9 header.
extern "C" HRESULT WINAPI D3DXLoadSurfaceFromSurface(IDirect3DSurface9*, const PALETTEENTRY*, const RECT*,
    IDirect3DSurface9*, const PALETTEENTRY*, const RECT*, DWORD, D3DCOLOR);
constexpr DWORD D3DX_DEFAULT = ~DWORD(0);

// GFx uploads complete mip levels. Support its native alpha, RGBA and DXT
// formats without exporting a general-purpose D3DX replacement.
static HRESULT GfxUploadSurface(IDirect3DSurface9* surface, const PALETTEENTRY*, const RECT*,
    const void* data, D3DFORMAT format, UINT pitch, const PALETTEENTRY*, const RECT* source, DWORD, D3DCOLOR) {
    D3DSURFACE_DESC desc{};
    if (FAILED(surface->GetDesc(&desc)) || !source || !data || source->left || source->top ||
        source->right != LONG(desc.Width) || source->bottom != LONG(desc.Height)) return D3DERR_INVALIDCALL;
    const bool swizzle = format == D3DFMT_A8B8G8R8 && desc.Format == D3DFMT_A8R8G8B8;
    UINT rows = desc.Height;
    UINT bytes = desc.Width;
    if (swizzle || (format == desc.Format && (format == D3DFMT_A8R8G8B8 || format == D3DFMT_A8B8G8R8))) bytes *= 4;
    else if (format == desc.Format && (format == D3DFMT_DXT1 || format == D3DFMT_DXT3 || format == D3DFMT_DXT5)) {
        rows = (rows + 3) / 4;
        bytes = ((bytes + 3) / 4) * (format == D3DFMT_DXT1 ? 8 : 16);
    } else if (format != D3DFMT_A8 || desc.Format != D3DFMT_A8) return D3DERR_NOTAVAILABLE;
    D3DLOCKED_RECT locked{};
    if (pitch < bytes || FAILED(surface->LockRect(&locked, nullptr, 0))) return D3DERR_INVALIDCALL;
    if (locked.Pitch < 0 || UINT(locked.Pitch) < bytes) {
        surface->UnlockRect();
        return D3DERR_INVALIDCALL;
    }
    for (UINT row = 0; row < rows; ++row) {
        const auto* from = static_cast<const unsigned char*>(data) + size_t(row) * pitch;
        auto* to = static_cast<unsigned char*>(locked.pBits) + size_t(row) * locked.Pitch;
        if (!swizzle) std::memcpy(to, from, bytes);
        else for (UINT offset = 0; offset < bytes; offset += 4) {
            to[offset] = from[offset + 2];
            to[offset + 1] = from[offset + 1];
            to[offset + 2] = from[offset];
            to[offset + 3] = from[offset + 3];
        }
    }
    return surface->UnlockRect();
}
