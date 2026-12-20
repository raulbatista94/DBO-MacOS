// Win32 pieces that only the game CLIENT needs (windowing, input, GDI types), for the native macOS build.
// The server-side surface (types, threads, files, sockets) comes from ../NtlPlatform.h.
//
// Nothing here talks to the window system: the types exist so the client's code compiles, and the functions that
// matter at run time (window, input, cursor, timers) are implemented on SDL3 in the platform layer (see
// docs/MACOS-NATIVE-PORT.md). A function that is only declared here and has no implementation yet fails at link time,
// which is how the remaining work is found.
#pragma once

#ifndef __cplusplus
#include "win32_c.h"	// plain C (RenderWare): the C-safe subset
#else

// GUID and the COM base types come from DXVK's native Windows layer (third_party/dxvk/include/native/windows),
// because the Direct3D 9 headers are written against it. The server layer's own GUID is switched off.
#define NTL_LINUX_GUID_DEFINED 1
#include <windows_base.h>	// GUID, IID, POINT, RECT, SIZE, HDC, HMONITOR, DEFINE_GUID, __uuidof ... (first: NtlPlatform uses GUID)
#include "../NtlPlatform.h"
#include <unknwn.h>			// IUnknown

#ifdef __cplusplus
extern "C++" {
#endif

#include "win32_window.h"

#include "win32_client_extras.h"

#ifdef __cplusplus
}
#endif

#endif // __cplusplus
