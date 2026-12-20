// DXVK's native Windows base types (COM, GUID, geometry), adapted to sit next to the NtlPlatform layer:
//  - WCHAR is UTF-16 (char16_t), as on Windows, so DXVK's wchar_t is read as char16_t;
//  - the few types NtlPlatform already defines with the same meaning are renamed on DXVK's side.
#pragma once
#ifdef __cplusplus
#include <cstdint>
#include <cstring>
#include <cwchar>
#else
#include <stdint.h>
#include <string.h>
#include <wchar.h>
typedef uint_least16_t char16_t;	// C has no char16_t keyword and macOS has no <uchar.h>
#endif

#define wchar_t				char16_t
#define INT_PTR				NTL_DXVK_INT_PTR
#define UINT_PTR			NTL_DXVK_UINT_PTR
#define LARGE_INTEGER		NTL_DXVK_LARGE_INTEGER
#define SECURITY_ATTRIBUTES	NTL_DXVK_SECURITY_ATTRIBUTES
#define MEMORYSTATUS		NTL_DXVK_MEMORYSTATUS
#include_next <windows_base.h>
#undef wchar_t
#undef INT_PTR
#undef UINT_PTR
#undef LARGE_INTEGER
#undef SECURITY_ATTRIBUTES
#undef MEMORYSTATUS
