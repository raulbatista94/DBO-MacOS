// macOS stand-in for <strsafe.h>: the bounded string functions the client calls (copy, concatenate, printf).
// They return S_OK or STRSAFE_E_INSUFFICIENT_BUFFER and always NUL-terminate, like the originals.
#pragma once
#include "win32_client.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>

#ifdef __cplusplus
extern "C++" {

#ifndef STRSAFE_E_INSUFFICIENT_BUFFER
#define STRSAFE_E_INSUFFICIENT_BUFFER	((HRESULT)0x8007007A)
#define STRSAFE_E_INVALID_PARAMETER		((HRESULT)0x80070057)
#endif

inline HRESULT StringCchCopyW(LPWSTR dest, size_t destSize, LPCWSTR source)
{
	if (!dest || destSize == 0) return STRSAFE_E_INVALID_PARAMETER;
	size_t index = 0;
	for (; index < destSize - 1 && source && source[index]; ++index) dest[index] = source[index];
	dest[index] = 0;
	return (source && source[index]) ? STRSAFE_E_INSUFFICIENT_BUFFER : S_OK;
}

inline HRESULT StringCchCopyA(LPSTR dest, size_t destSize, LPCSTR source)
{
	if (!dest || destSize == 0) return STRSAFE_E_INVALID_PARAMETER;
	size_t index = 0;
	for (; index < destSize - 1 && source && source[index]; ++index) dest[index] = source[index];
	dest[index] = 0;
	return (source && source[index]) ? STRSAFE_E_INSUFFICIENT_BUFFER : S_OK;
}

inline HRESULT StringCchCatW(LPWSTR dest, size_t destSize, LPCWSTR source)
{
	if (!dest || destSize == 0) return STRSAFE_E_INVALID_PARAMETER;
	size_t used = 0;
	while (used < destSize && dest[used]) ++used;
	if (used == destSize) return STRSAFE_E_INVALID_PARAMETER;
	return StringCchCopyW(dest + used, destSize - used, source);
}

inline HRESULT StringCchCatA(LPSTR dest, size_t destSize, LPCSTR source)
{
	if (!dest || destSize == 0) return STRSAFE_E_INVALID_PARAMETER;
	size_t used = strnlen(dest, destSize);
	if (used == destSize) return STRSAFE_E_INVALID_PARAMETER;
	return StringCchCopyA(dest + used, destSize - used, source);
}

inline HRESULT StringCchVPrintfA(LPSTR dest, size_t destSize, const char* format, va_list arguments)
{
	if (!dest || destSize == 0) return STRSAFE_E_INVALID_PARAMETER;
	int written = vsnprintf(dest, destSize, format, arguments);
	return (written < 0 || (size_t)written >= destSize) ? STRSAFE_E_INSUFFICIENT_BUFFER : S_OK;
}

inline HRESULT StringCchPrintfA(LPSTR dest, size_t destSize, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	HRESULT result = StringCchVPrintfA(dest, destSize, format, arguments);
	va_end(arguments);
	return result;
}

inline HRESULT StringCchVPrintfW(LPWSTR dest, size_t destSize, LPCWSTR format, va_list arguments)
{
	if (!dest || destSize == 0) return STRSAFE_E_INVALID_PARAMETER;
	int written = vswprintf_s(dest, destSize, format, arguments);	// the server layer's UTF-16 printf
	return (written < 0 || (size_t)written >= destSize) ? STRSAFE_E_INSUFFICIENT_BUFFER : S_OK;
}

inline HRESULT StringCchPrintfW(LPWSTR dest, size_t destSize, LPCWSTR format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	HRESULT result = StringCchVPrintfW(dest, destSize, format, arguments);
	va_end(arguments);
	return result;
}

#ifdef UNICODE
#	define StringCchCopy	StringCchCopyW
#	define StringCchCat		StringCchCatW
#	define StringCchPrintf	StringCchPrintfW
#	define StringCchVPrintf	StringCchVPrintfW
#else
#	define StringCchCopy	StringCchCopyA
#	define StringCchCat		StringCchCatA
#	define StringCchPrintf	StringCchPrintfA
#	define StringCchVPrintf	StringCchVPrintfA
#endif

} // extern "C++"
#endif
