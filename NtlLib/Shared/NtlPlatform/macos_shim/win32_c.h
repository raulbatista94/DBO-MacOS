// The part of the Win32 surface that plain C code needs on macOS (the RenderWare libraries, which are C).
// The full client layer (win32_client.h) is C++: it sits on the NtlPlatform emulation. C gets DXVK's Windows base
// types (GUID, COM, RECT, POINT, ...) plus the handful of names RenderWare's Windows driver code uses.
#pragma once

#define NTL_LINUX_GUID_DEFINED 1
#include <windows_base.h>
#include <unknwn.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

#ifndef WINAPI
#define WINAPI
#endif
#ifndef CALLBACK
#define CALLBACK
#endif
#ifndef APIENTRY
#define APIENTRY
#endif
#ifndef _cdecl
#define _cdecl
#endif
#ifndef __cdecl
#define __cdecl
#endif
#ifndef __stdcall
#define __stdcall
#endif
#ifndef __fastcall
#define __fastcall
#endif
#ifndef __forceinline
#define __forceinline	static inline
#endif
#ifndef __int64
#define __int64			long long
#endif

// Scalar types the C++ layer gets from NtlPlatform (names not in DXVK's windows_base.h).
typedef intptr_t			LONG_PTR;
typedef uintptr_t			ULONG_PTR;
typedef uintptr_t			WPARAM;
typedef intptr_t			LPARAM;
typedef intptr_t			LRESULT;
typedef void*				HMODULE;
typedef uint32_t			COLORREF_C;
#define MAX_PATH			260
#define _MAX_PATH			260
#define ERROR_SUCCESS		0L
#define ERROR_FILE_NOT_FOUND	2L
#define ERROR_IO_PENDING	997L
#define ERROR_IO_INCOMPLETE	996L

// C COM: the vtable entries carry the interface pointer (DXVK's header leaves THIS_ empty, which is right for C++ only).
#undef THIS_
#undef THIS
#define THIS_	INTERFACE *This,
#define THIS	INTERFACE *This
#define COBJMACROS

// windows_base.h renamed these to NTL_DXVK_* (the C++ layer has its own); in C the DXVK ones are the only ones.
typedef NTL_DXVK_LARGE_INTEGER LARGE_INTEGER;
typedef NTL_DXVK_INT_PTR INT_PTR;
typedef NTL_DXVK_UINT_PTR UINT_PTR;



#include "win32_window.h"

// ---- synchronisation and files for C (same layout as NtlPlatform's C++ versions, which the client sees) ---------
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>

typedef struct _CRITICAL_SECTION { pthread_mutex_t mutex; } CRITICAL_SECTION, *LPCRITICAL_SECTION, *PCRITICAL_SECTION;

static inline void InitializeCriticalSection(LPCRITICAL_SECTION section)
{
	pthread_mutexattr_t attributes;
	pthread_mutexattr_init(&attributes);
	pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_init(&section->mutex, &attributes);
	pthread_mutexattr_destroy(&attributes);
}
static inline void DeleteCriticalSection(LPCRITICAL_SECTION section)	{ pthread_mutex_destroy(&section->mutex); }
static inline void EnterCriticalSection(LPCRITICAL_SECTION section)		{ pthread_mutex_lock(&section->mutex); }
static inline void LeaveCriticalSection(LPCRITICAL_SECTION section)		{ pthread_mutex_unlock(&section->mutex); }
static inline BOOL TryEnterCriticalSection(LPCRITICAL_SECTION section)	{ return pthread_mutex_trylock(&section->mutex) == 0; }

typedef struct _OVERLAPPED
{
	ULONG_PTR Internal;
	ULONG_PTR InternalHigh;
	union { struct { DWORD Offset; DWORD OffsetHigh; }; void* Pointer; };
	HANDLE hEvent;
} OVERLAPPED, *LPOVERLAPPED;

#define INVALID_HANDLE_VALUE	((HANDLE)(intptr_t)-1)
#define ERROR_HANDLE_EOF		38L
#define GENERIC_READ			0x80000000UL
#define GENERIC_WRITE			0x40000000UL
#define FILE_SHARE_READ			0x00000001
#define FILE_SHARE_WRITE		0x00000002
#define CREATE_NEW				1
#define CREATE_ALWAYS			2
#define OPEN_EXISTING			3
#define OPEN_ALWAYS				4
#define FILE_ATTRIBUTE_READONLY	0x00000001
#define FILE_ATTRIBUTE_NORMAL	0x00000080
#define FILE_FLAG_OVERLAPPED	0x40000000
#define FILE_FLAG_NO_BUFFERING	0x20000000
#define FILE_BEGIN				0
#define FILE_CURRENT			1
#define FILE_END				2
#define INVALID_FILE_ATTRIBUTES	((DWORD)-1)

// A HANDLE for a file is the descriptor plus one (so that descriptor 0 is not NULL); events are inert.
static inline DWORD* NtlCLastError(void) { static __thread DWORD value; return &value; }
#define GetLastError()			(*NtlCLastError())
static inline void SetLastError(DWORD value) { *NtlCLastError() = value; }

static inline void FixWindowsPath(char* path)
{
	for (; *path; ++path) if (*path == '\\') *path = '/';
}

static inline HANDLE CreateFileA(const char* name, DWORD access, DWORD share, void* security, DWORD creation, DWORD attributes, HANDLE templateFile)
{
	char path[1024];
	int flags = 0;
	int descriptor;
	strncpy(path, name, sizeof(path) - 1);
	path[sizeof(path) - 1] = 0;
	FixWindowsPath(path);
	if ((access & GENERIC_READ) && (access & GENERIC_WRITE)) flags = O_RDWR;
	else if (access & GENERIC_WRITE) flags = O_WRONLY;
	else flags = O_RDONLY;
	switch (creation)
	{
	case CREATE_NEW:		flags |= O_CREAT | O_EXCL; break;
	case CREATE_ALWAYS:		flags |= O_CREAT | O_TRUNC; break;
	case OPEN_ALWAYS:		flags |= O_CREAT; break;
	default:				break;
	}
	descriptor = open(path, flags, 0644);
	if (descriptor < 0) { SetLastError(ERROR_FILE_NOT_FOUND); return INVALID_HANDLE_VALUE; }
	SetLastError(ERROR_SUCCESS);
	return (HANDLE)(intptr_t)(descriptor + 1);
}
#define CreateFile CreateFileA

static inline int NtlCDescriptor(HANDLE handle) { return (int)((intptr_t)handle - 1); }
static inline BOOL CloseHandle(HANDLE handle)
{
	if (!handle || handle == INVALID_HANDLE_VALUE) return FALSE;
	if ((intptr_t)handle >= 1 && (intptr_t)handle < 0x10000) return close(NtlCDescriptor(handle)) == 0;	// a file; events are not closed
	return TRUE;
}
// Overlapped requests complete at once: the data is read at the offset in the structure and the call reports success.
static inline BOOL ReadFile(HANDLE handle, void* buffer, DWORD bytes, DWORD* bytesRead, OVERLAPPED* overlapped)
{
	ssize_t result;
	if (overlapped) result = pread(NtlCDescriptor(handle), buffer, bytes, (off_t)(((uint64_t)overlapped->OffsetHigh << 32) | overlapped->Offset));
	else result = read(NtlCDescriptor(handle), buffer, bytes);
	if (result < 0) { SetLastError(ERROR_HANDLE_EOF); if (bytesRead) *bytesRead = 0; return FALSE; }
	if (bytesRead) *bytesRead = (DWORD)result;
	if (overlapped) overlapped->InternalHigh = (ULONG_PTR)result;
	SetLastError(ERROR_SUCCESS);
	return TRUE;
}
static inline BOOL WriteFile(HANDLE handle, const void* buffer, DWORD bytes, DWORD* written, OVERLAPPED* overlapped)
{
	ssize_t result;
	if (overlapped) result = pwrite(NtlCDescriptor(handle), buffer, bytes, (off_t)(((uint64_t)overlapped->OffsetHigh << 32) | overlapped->Offset));
	else result = write(NtlCDescriptor(handle), buffer, bytes);
	if (result < 0) { if (written) *written = 0; return FALSE; }
	if (written) *written = (DWORD)result;
	if (overlapped) overlapped->InternalHigh = (ULONG_PTR)result;
	return TRUE;
}
static inline BOOL GetOverlappedResult(HANDLE handle, OVERLAPPED* overlapped, DWORD* transferred, BOOL wait)
{
	if (transferred) *transferred = (DWORD)overlapped->InternalHigh;
	return TRUE;
}
static inline DWORD SetFilePointer(HANDLE handle, LONG distance, LONG* distanceHigh, DWORD method)
{
	int whence = method == FILE_BEGIN ? SEEK_SET : (method == FILE_CURRENT ? SEEK_CUR : SEEK_END);
	off_t position = lseek(NtlCDescriptor(handle), distance, whence);
	return position < 0 ? 0xFFFFFFFFu : (DWORD)position;
}
static inline DWORD GetFileSize(HANDLE handle, DWORD* sizeHigh)
{
	struct stat info;
	if (fstat(NtlCDescriptor(handle), &info) != 0) return 0xFFFFFFFFu;
	if (sizeHigh) *sizeHigh = (DWORD)((uint64_t)info.st_size >> 32);
	return (DWORD)((uint64_t)info.st_size & 0xFFFFFFFFu);
}
static inline DWORD GetFileAttributesA(const char* name)
{
	char path[1024];
	struct stat info;
	strncpy(path, name, sizeof(path) - 1);
	path[sizeof(path) - 1] = 0;
	FixWindowsPath(path);
	return stat(path, &info) == 0 ? FILE_ATTRIBUTE_NORMAL : INVALID_FILE_ATTRIBUTES;
}
#define GetFileAttributes GetFileAttributesA
static inline HANDLE CreateEventA(void* security, BOOL manualReset, BOOL initial, const char* name) { return (HANDLE)(intptr_t)0x10001; }
#define CreateEvent CreateEventA
static inline BOOL GetDiskFreeSpaceA(const char* root, DWORD* sectorsPerCluster, DWORD* bytesPerSector, DWORD* freeClusters, DWORD* totalClusters)
{
	if (sectorsPerCluster) *sectorsPerCluster = 8;
	if (bytesPerSector) *bytesPerSector = 512;
	if (freeClusters) *freeClusters = 1;
	if (totalClusters) *totalClusters = 1;
	return TRUE;
}
#define GetDiskFreeSpace GetDiskFreeSpaceA

#ifndef min
#define min(first, second)	(((first) < (second)) ? (first) : (second))
#define max(first, second)	(((first) > (second)) ? (first) : (second))
#endif

#include <stdarg.h>
// ---- secure CRT functions the C sources call (the C++ layer has its own, with array overloads) --------------------
static inline int fopen_s(FILE** file, const char* name, const char* mode)
{
	char path[1024];
	strncpy(path, name, sizeof(path) - 1);
	path[sizeof(path) - 1] = 0;
	FixWindowsPath(path);
	*file = fopen(path, mode);
	return *file ? 0 : errno;
}
static inline int strcpy_s(char* destination, size_t size, const char* source)
{
	size_t length = strlen(source);
	if (length + 1 > size) { if (size) destination[0] = 0; return ERANGE; }
	memcpy(destination, source, length + 1);
	return 0;
}
#define fscanf_s	fscanf
// sprintf_s(buffer, "format", ...) with an array buffer and no size: the size is the array's
#define sprintf_s(buffer, ...)	NtlCSprintfS(buffer, sizeof(buffer), __VA_ARGS__)
static inline int NtlCSprintfS(char* buffer, size_t size, const char* format, ...)
{
	va_list arguments;
	int written;
	va_start(arguments, format);
	written = vsnprintf(buffer, size, format, arguments);
	va_end(arguments);
	return written;
}
