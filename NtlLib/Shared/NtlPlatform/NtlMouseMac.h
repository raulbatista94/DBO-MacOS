#pragma once

#include "macos_shim/win32_client.h"

bool NtlMacBeginRelativeMouse(HWND window);
void NtlMacEndRelativeMouse(HWND window, const POINT& pressPosition);

// The low 32 bits still contain the usual Win32 client coordinates.
inline POINT NtlMacRelativeMouseDelta(LPARAM motion)
{
	const auto packed = static_cast<uintptr_t>(motion) >> 32;
	return {static_cast<short>(packed), static_cast<short>(packed >> 16)};
}
