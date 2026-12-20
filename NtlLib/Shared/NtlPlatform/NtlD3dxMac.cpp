//*****************************************************************************
// NtlD3dxMac.cpp - the D3DX functions the client links against (macOS only)
//
// Microsoft's d3dx9 is not available here, and DXVK does not provide it. What the game uses:
//   math        matrix multiply / transpose, vector transform       NtlD3dxMathMac.c (plain C)
//   textures    D3DXFilterTexture, D3DXLoadSurfaceFromSurface        implemented below (32-bit formats, box filter)
//   shaders     D3DXCompileShader / effects                          NtlD3dxEffectMac.cpp (precompiled byte code, see build-shaders.py)
//               D3DXAssembleShader                                   NOT AVAILABLE: it returns D3DERR_NOTAVAILABLE (RenderWare's generated
//                                                                    vertex shaders; never called in a run).
//*****************************************************************************
#if defined(__APPLE__)

#include "macos_shim/win32_client.h"
#include "../../../DboClient/Renderware/Include/d3dx9.h"

#include <cmath>
#include <cstring>
#include <vector>

//=============================================================================
// Math: the C entry points (RenderWare) are in NtlD3dxMathMac.c; C++ uses the inline versions of d3dx9math.h
//=============================================================================

//=============================================================================
// Textures
//=============================================================================
namespace
{
	bool Is32Bit(D3DFORMAT format) { return format == D3DFMT_A8R8G8B8 || format == D3DFMT_X8R8G8B8; }

	// Box filter of one 32-bit level into the next (half width and height, at least one texel)
	void BoxDownsample(const uint8_t* source, int sourcePitch, int sourceWidth, int sourceHeight, uint8_t* target, int targetPitch, int targetWidth, int targetHeight)
	{
		for (int row = 0; row < targetHeight; ++row)
		{
			int sourceRow0 = std::min(row * 2, sourceHeight - 1), sourceRow1 = std::min(row * 2 + 1, sourceHeight - 1);
			for (int column = 0; column < targetWidth; ++column)
			{
				int sourceColumn0 = std::min(column * 2, sourceWidth - 1), sourceColumn1 = std::min(column * 2 + 1, sourceWidth - 1);
				const uint8_t* texels[4] = { source + sourceRow0 * sourcePitch + sourceColumn0 * 4, source + sourceRow0 * sourcePitch + sourceColumn1 * 4,
					source + sourceRow1 * sourcePitch + sourceColumn0 * 4, source + sourceRow1 * sourcePitch + sourceColumn1 * 4 };
				for (int channel = 0; channel < 4; ++channel)
					target[row * targetPitch + column * 4 + channel] = (uint8_t)((texels[0][channel] + texels[1][channel] + texels[2][channel] + texels[3][channel] + 2) / 4);
			}
		}
	}
}

HRESULT WINAPI D3DXFilterTexture(LPDIRECT3DBASETEXTURE9 baseTexture, CONST PALETTEENTRY*, UINT sourceLevel, DWORD)
{
	if (!baseTexture || baseTexture->GetType() != D3DRTYPE_TEXTURE)
		return D3DERR_INVALIDCALL;				// cube and volume textures are not filtered here
	IDirect3DTexture9* texture = static_cast<IDirect3DTexture9*>(baseTexture);

	DWORD levels = texture->GetLevelCount();
	D3DSURFACE_DESC description;
	if (FAILED(texture->GetLevelDesc(sourceLevel, &description)) || !Is32Bit(description.Format))
		return D3DERR_INVALIDCALL;

	for (DWORD level = sourceLevel; level + 1 < levels; ++level)
	{
		D3DSURFACE_DESC from, to;
		texture->GetLevelDesc(level, &from);
		texture->GetLevelDesc(level + 1, &to);
		D3DLOCKED_RECT lockedFrom, lockedTo;
		if (FAILED(texture->LockRect(level, &lockedFrom, NULL, D3DLOCK_READONLY)))
			return D3DERR_INVALIDCALL;
		if (FAILED(texture->LockRect(level + 1, &lockedTo, NULL, 0)))
		{
			texture->UnlockRect(level);
			return D3DERR_INVALIDCALL;
		}
		BoxDownsample(static_cast<const uint8_t*>(lockedFrom.pBits), lockedFrom.Pitch, from.Width, from.Height,
			static_cast<uint8_t*>(lockedTo.pBits), lockedTo.Pitch, to.Width, to.Height);
		texture->UnlockRect(level + 1);
		texture->UnlockRect(level);
	}
	return D3D_OK;
}

HRESULT WINAPI D3DXLoadSurfaceFromSurface(LPDIRECT3DSURFACE9 destination, CONST PALETTEENTRY*, CONST RECT* destinationRect,
	LPDIRECT3DSURFACE9 source, CONST PALETTEENTRY*, CONST RECT* sourceRect, DWORD, D3DCOLOR)
{
	if (!destination || !source)
		return D3DERR_INVALIDCALL;

	D3DSURFACE_DESC destinationDescription, sourceDescription;
	destination->GetDesc(&destinationDescription);
	source->GetDesc(&sourceDescription);

	RECT from = sourceRect ? *sourceRect : RECT{ 0, 0, (LONG)sourceDescription.Width, (LONG)sourceDescription.Height };
	RECT to = destinationRect ? *destinationRect : RECT{ 0, 0, (LONG)destinationDescription.Width, (LONG)destinationDescription.Height };
	int width = from.right - from.left, height = from.bottom - from.top;

	// Same format and size: a row copy through locks (works for system memory and managed surfaces).
	if (destinationDescription.Format == sourceDescription.Format && Is32Bit(sourceDescription.Format) && width == to.right - to.left && height == to.bottom - to.top)
	{
		D3DLOCKED_RECT lockedFrom, lockedTo;
		if (SUCCEEDED(source->LockRect(&lockedFrom, &from, D3DLOCK_READONLY)))
		{
			if (SUCCEEDED(destination->LockRect(&lockedTo, &to, 0)))
			{
				for (int row = 0; row < height; ++row)
					memcpy(static_cast<uint8_t*>(lockedTo.pBits) + (size_t)row * lockedTo.Pitch, static_cast<uint8_t*>(lockedFrom.pBits) + (size_t)row * lockedFrom.Pitch, (size_t)width * 4);
				destination->UnlockRect();
				source->UnlockRect();
				return D3D_OK;
			}
			source->UnlockRect();
		}
	}

	// Otherwise let the device convert / scale (render targets, mismatched sizes)
	IDirect3DDevice9* device = NULL;
	if (FAILED(destination->GetDevice(&device)) || !device)
		return D3DERR_INVALIDCALL;
	HRESULT result = device->StretchRect(source, &from, destination, &to, D3DTEXF_LINEAR);
	device->Release();
	return result;
}

//=============================================================================
// Shader assembly: not available
//=============================================================================
HRESULT WINAPI D3DXAssembleShader(LPCSTR source, UINT length, CONST D3DXMACRO*, ID3DXInclude*, DWORD, ID3DXBuffer** shader, ID3DXBuffer** errors)
{
	if (getenv("OPENDBO_TRACE_SHADER"))
		fprintf(stderr, "[OpenDBO shader] D3DXAssembleShader (%u bytes):\n%.*s\n[end]\n", length, (int)length, source);
	if (shader) *shader = NULL;
	if (errors) *errors = NULL;
	return D3DERR_NOTAVAILABLE;
}

// D3DXCompileShader, D3DXCreateEffect and the effect object are in NtlD3dxEffectMac.cpp

#endif // __APPLE__
