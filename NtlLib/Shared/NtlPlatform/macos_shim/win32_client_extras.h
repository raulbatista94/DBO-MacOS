// More client-only Win32: structured exception handling, registry, console, dynamic libraries, accessibility
// settings, gamma ramp and a few CRT helpers. Included at the end of win32_client.h.
//
// Trivial functions are inline no-ops here (the macOS client has no console window, no SEH, no gamma ramp). The
// ones with real behaviour (registry, dynamic libraries) are declared and implemented in NtlPlatformMac.cpp.
#pragma once

#include <dlfcn.h>

// ---- structured exceptions ------------------------------------------------------------------------------------
// __try { ... } __except (filter) { ... }  ->  if (true) { ... } else { ... }
// A crash inside the guarded block is no longer caught (macOS has no SEH); the code in the block still runs.
#define __try					if (true)
#define __except(filter)		else
#define __finally				
#define EXCEPTION_EXECUTE_HANDLER		1
#define EXCEPTION_CONTINUE_SEARCH		0
#define EXCEPTION_CONTINUE_EXECUTION	(-1)
typedef struct _EXCEPTION_POINTERS { void* ExceptionRecord; void* ContextRecord; } EXCEPTION_POINTERS, *PEXCEPTION_POINTERS;
typedef LONG (WINAPI *PTOP_LEVEL_EXCEPTION_FILTER)(PEXCEPTION_POINTERS exceptionInfo);
typedef PTOP_LEVEL_EXCEPTION_FILTER LPTOP_LEVEL_EXCEPTION_FILTER;
inline LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER) { return nullptr; }
inline BOOL IsDebuggerPresent(void) { return FALSE; }
inline void OutputDebugStringA(LPCSTR text) { fputs(text, stderr); }
#define OutputDebugString	OutputDebugStringA

// ---- registry (implemented on a settings file in ~/Library/Application Support/OpenDBO) -----------------------
typedef DWORD		REGSAM;
typedef HANDLE		PHKEY_DUMMY;
#define HKEY_CLASSES_ROOT		((HKEY)(ULONG_PTR)0x80000000)
#define HKEY_CURRENT_USER		((HKEY)(ULONG_PTR)0x80000001)
#define HKEY_LOCAL_MACHINE		((HKEY)(ULONG_PTR)0x80000002)
#define KEY_QUERY_VALUE			0x0001
#define KEY_SET_VALUE			0x0002
#define KEY_READ				0x20019
#define KEY_WRITE				0x20006
#define KEY_ALL_ACCESS			0xF003F
#define REG_NONE				0
#define REG_SZ					1
#define REG_BINARY				3
#define REG_DWORD				4
#define REG_OPTION_NON_VOLATILE	0
#define ERROR_SUCCESS			0L
typedef HKEY *PHKEY;
LONG RegOpenKeyExA(HKEY key, LPCSTR subKey, DWORD options, REGSAM access, PHKEY result);
LONG RegCreateKeyExA(HKEY key, LPCSTR subKey, DWORD reserved, LPSTR keyClass, DWORD options, REGSAM access,
					 LPSECURITY_ATTRIBUTES attributes, PHKEY result, LPDWORD disposition);
LONG RegQueryValueExA(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size);
LONG RegSetValueExA(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data, DWORD size);
LONG RegDeleteValueA(HKEY key, LPCSTR name);
LONG RegDeleteKeyA(HKEY key, LPCSTR subKey);
LONG RegCloseKey(HKEY key);
#define RegOpenKeyEx		RegOpenKeyExA
#define RegCreateKeyEx		RegCreateKeyExA
#define RegQueryValueEx		RegQueryValueExA
#define RegSetValueEx		RegSetValueExA
#define RegDeleteValue		RegDeleteValueA
#define RegDeleteKey		RegDeleteKeyA

// ---- console (no console window on macOS: output goes to stdout) ----------------------------------------------
typedef struct _COORD { SHORT X; SHORT Y; } COORD, *PCOORD;
typedef struct _SMALL_RECT { SHORT Left; SHORT Top; SHORT Right; SHORT Bottom; } SMALL_RECT;
typedef struct _CONSOLE_SCREEN_BUFFER_INFO
{
	COORD dwSize; COORD dwCursorPosition; WORD wAttributes; SMALL_RECT srWindow; COORD dwMaximumWindowSize;
} CONSOLE_SCREEN_BUFFER_INFO, *PCONSOLE_SCREEN_BUFFER_INFO;
#define ENABLE_PROCESSED_OUTPUT		0x0001
#define ENABLE_WRAP_AT_EOL_OUTPUT	0x0002
#define FOREGROUND_BLUE				0x0001
#define FOREGROUND_GREEN			0x0002
#define FOREGROUND_RED				0x0004
#define FOREGROUND_INTENSITY		0x0008
#define BACKGROUND_BLUE				0x0010
#define BACKGROUND_GREEN			0x0020
#define BACKGROUND_RED				0x0040
#define STD_OUTPUT_HANDLE			((DWORD)-11)
inline BOOL		AllocConsole(void) { return TRUE; }
inline BOOL		FreeConsole(void) { return TRUE; }
inline HANDLE	GetStdHandle(DWORD) { return (HANDLE)(intptr_t)1; }
inline BOOL		SetConsoleMode(HANDLE, DWORD) { return TRUE; }
inline BOOL		SetConsoleTitleA(LPCSTR) { return TRUE; }
inline DWORD	GetConsoleTitleA(LPSTR, DWORD) { return 0; }
inline BOOL		SetConsoleTextAttribute(HANDLE, WORD) { return TRUE; }
inline BOOL		SetConsoleCursorPosition(HANDLE, COORD) { return TRUE; }
inline BOOL		GetConsoleScreenBufferInfo(HANDLE, PCONSOLE_SCREEN_BUFFER_INFO) { return FALSE; }
inline BOOL		FillConsoleOutputCharacterA(HANDLE, CHAR, DWORD, COORD, LPDWORD) { return TRUE; }
inline BOOL		FillConsoleOutputAttribute(HANDLE, WORD, DWORD, COORD, LPDWORD) { return TRUE; }
inline BOOL		WriteConsoleA(HANDLE, const void* buffer, DWORD length, LPDWORD written, LPVOID)
{
	fwrite(buffer, 1, length, stdout);
	if (written) *written = length;
	return TRUE;
}
#define SetConsoleTitle		SetConsoleTitleA
#define GetConsoleTitle		GetConsoleTitleA
#define WriteConsole		WriteConsoleA
#define FillConsoleOutputCharacter FillConsoleOutputCharacterA
inline HWND		FindWindowA(LPCSTR, LPCSTR) { return nullptr; }
#define FindWindow			FindWindowA
inline HMENU	GetSystemMenu(HWND, BOOL) { return nullptr; }
inline BOOL		DeleteMenu(HMENU, UINT, UINT) { return TRUE; }
inline BOOL		DrawMenuBar(HWND) { return TRUE; }
#define MF_BYCOMMAND	0x00000000L
#define MF_BYPOSITION	0x00000400L

// ---- dynamic libraries -----------------------------------------------------------------------------------------
HMODULE	LoadLibraryA(LPCSTR name);
BOOL	FreeLibrary(HMODULE module);
void*	GetProcAddress(HMODULE module, LPCSTR name);
HMODULE	LoadLibraryW(LPCWSTR name);
#ifdef UNICODE
#	define LoadLibrary	LoadLibraryW
#else
#	define LoadLibrary	LoadLibraryA
#endif
typedef void *FARPROC_DUMMY;

// ---- file access flags, accessibility, display, window sizing --------------------------------------------------
#ifndef FILE_APPEND_DATA
#define FILE_APPEND_DATA	0x0004
#endif
typedef struct tagSTICKYKEYS { UINT cbSize; DWORD dwFlags; } STICKYKEYS, *LPSTICKYKEYS;
typedef struct tagTOGGLEKEYS { UINT cbSize; DWORD dwFlags; } TOGGLEKEYS, *LPTOGGLEKEYS;
typedef struct tagFILTERKEYS { UINT cbSize; DWORD dwFlags; DWORD iWaitMSec; DWORD iDelayMSec; DWORD iRepeatMSec; DWORD iBounceMSec; } FILTERKEYS, *LPFILTERKEYS;
#define SPI_SETFILTERKEYS	0x0033
#define SPI_SETTOGGLEKEYS	0x0035
#define SPI_SETSTICKYKEYS	0x003B
#define SPI_GETSTICKYKEYS	0x003A
#define SPI_GETTOGGLEKEYS	0x0034
#define SPI_GETFILTERKEYS	0x0032
#define SKF_STICKYKEYSON	0x00000001
#define SKF_HOTKEYACTIVE	0x00000004
#define SKF_CONFIRMHOTKEY	0x00000008
#define SKF_AVAILABLE		0x00000002
#define TKF_TOGGLEKEYSON	0x00000001
#define TKF_HOTKEYACTIVE	0x00000004
#define TKF_CONFIRMHOTKEY	0x00000008
#define FKF_FILTERKEYSON	0x00000001
#define FKF_HOTKEYACTIVE	0x00000004
#define FKF_CONFIRMHOTKEY	0x00000008
#define CS_BYTEALIGNWINDOW	0x2000
#define GA_ROOT				2
#define VK_JUNJA			0x17
inline BOOL SetDeviceGammaRamp(HDC, LPVOID) { return FALSE; }
inline BOOL GetDeviceGammaRamp(HDC, LPVOID) { return FALSE; }
UINT	GetDoubleClickTime(void);
BOOL	SetDoubleClickTime(UINT milliseconds);
#define WSA_MAXIMUM_WAIT_EVENTS	64

// ---- CRT helpers ------------------------------------------------------------------------------------------------
inline LPSTR lstrcpynA(LPSTR dest, LPCSTR source, int maxLength)
{
	if (maxLength <= 0) return dest;
	strncpy(dest, source, (size_t)maxLength - 1);
	dest[maxLength - 1] = 0;
	return dest;
}
#define lstrcpyn		lstrcpynA
inline LPSTR CharNextExA(WORD, LPCSTR current, DWORD) { return (LPSTR)(*current ? current + 1 : current); }
inline LPSTR CharNextA(LPCSTR current) { return (LPSTR)(*current ? current + 1 : current); }
#define CharNext		CharNextA
inline errno_t _ultoa_s(unsigned long value, char* buffer, size_t size, int radix)
{
	if (radix == 16) snprintf(buffer, size, "%lx", value);
	else if (radix == 8) snprintf(buffer, size, "%lo", value);
	else snprintf(buffer, size, "%lu", value);
	return 0;
}
template <size_t Size> inline errno_t _ultoa_s(unsigned long value, char (&buffer)[Size], int radix) { return _ultoa_s(value, buffer, Size, radix); }
#if defined(__aarch64__) || defined(__arm64__)
inline unsigned long long __rdtsc(void)		// ARM's virtual counter: a steady tick counter, like the TSC
{
	unsigned long long ticks;
	__asm__ volatile("mrs %0, cntvct_el0" : "=r"(ticks));
	return ticks;
}
#else
#	include <x86intrin.h>
#endif

// The MSXML DOM types (IXMLDOMNode, IXMLDOMElement, _variant_t, ...). On Windows the SDK headers
// declare them for every client file; here they are the pugixml-backed classes of the XML loader.
#include "../../NtlXMLLoader/NtlXMLDomLinux.h"

// GDI text on CoreText (NtlGdiMac.cpp). Uniscribe is declared by <usp10.h>.
#include "win32_gdi.h"

// Wide Win32 string functions; the Unicode projects (NtlGui, NtlFlasher) get them as lstrlen / lstrcpy / ...
inline int lstrlenW(LPCWSTR text)							{ int length = 0; if (text) while (text[length]) ++length; return length; }
inline LPWSTR lstrcpyW(LPWSTR dest, LPCWSTR source)			{ LPWSTR start = dest; while ((*dest++ = *source++) != 0) {} return start; }
inline LPWSTR lstrcatW(LPWSTR dest, LPCWSTR source)			{ lstrcpyW(dest + lstrlenW(dest), source); return dest; }
inline int lstrcmpW(LPCWSTR first, LPCWSTR second)			{ while (*first && *first == *second) { ++first; ++second; } return (int)*first - (int)*second; }
inline LPWSTR lstrcpynW(LPWSTR dest, LPCWSTR source, int maxLength)
{
	if (maxLength <= 0) return dest;
	int index = 0;
	for (; index < maxLength - 1 && source[index]; ++index) dest[index] = source[index];
	dest[index] = 0;
	return dest;
}
#ifdef UNICODE
#	undef lstrlen
#	undef lstrcpy
#	undef lstrcat
#	undef lstrcmp
#	undef lstrcpyn
#	define lstrlen		lstrlenW
#	define lstrcpy		lstrcpyW
#	define lstrcat		lstrcatW
#	define lstrcmp		lstrcmpW
#	define lstrcpyn		lstrcpynW
#endif

#ifndef __min
#	define __min(first, second)	(((first) < (second)) ? (first) : (second))
#	define __max(first, second)	(((first) > (second)) ? (first) : (second))
#endif
// No system directory of DLLs here (the Uniscribe / IME libraries are not loaded): an empty path.
inline UINT GetSystemDirectoryA(LPSTR buffer, UINT size)	{ if (buffer && size) buffer[0] = 0; return 0; }
inline UINT GetSystemDirectoryW(LPWSTR buffer, UINT size)	{ if (buffer && size) buffer[0] = 0; return 0; }
#ifdef UNICODE
#	define GetSystemDirectory	GetSystemDirectoryW
#else
#	define GetSystemDirectory	GetSystemDirectoryA
#endif

// Synthesised key presses are a Windows IME workaround in the input box; SDL delivers text input directly.
#define KEYEVENTF_KEYUP		0x0002
inline void keybd_event(BYTE, BYTE, DWORD, ULONG_PTR) {}
#define VK_F13	0x7C
#define VK_F14	0x7D
#define VK_F15	0x7E
#define VK_F16	0x7F
#define VK_F17	0x80
#define VK_F18	0x81
#define VK_F19	0x82
#define VK_F20	0x83
#define VK_F21	0x84
#define VK_F22	0x85
#define VK_F23	0x86
#define VK_F24	0x87

// ---- CRT / Win32 odds and ends used by the client (implemented in NtlPlatformMac.cpp unless inline) -----------------
#define GetExceptionCode()	0		// SEH is mapped to a plain branch: there is never an exception code

inline WCHAR* wcsupr(WCHAR* text)
{
	for (WCHAR* cursor = text; *cursor; ++cursor)
		if (*cursor >= u'a' && *cursor <= u'z') *cursor = (WCHAR)(*cursor - u'a' + u'A');
	return text;
}
inline size_t wcstombs(char* destination, const WCHAR* source, size_t count)
{
	std::string utf8 = NtlUtf16ToUtf8(source);
	if (!destination) return utf8.size();
	size_t length = utf8.size() < count ? utf8.size() : count;
	memcpy(destination, utf8.data(), length);
	if (length < count) destination[length] = 0;
	return length;
}
inline const WCHAR* wcspbrk(const WCHAR* text, const WCHAR* set)
{
	for (; *text; ++text)
		for (const WCHAR* candidate = set; *candidate; ++candidate)
			if (*text == *candidate) return text;
	return NULL;
}
inline WCHAR* wcspbrk(WCHAR* text, const WCHAR* set) { return const_cast<WCHAR*>(wcspbrk(static_cast<const WCHAR*>(text), set)); }
int swscanf_s(const WCHAR* text, const WCHAR* format, ...);		// numeric conversions only (%d %u %x %f ...)

#define _A_NORMAL	0x00
#define _A_RDONLY	0x01
#define _A_HIDDEN	0x02
#define _A_SYSTEM	0x04
#define _A_SUBDIR	0x10
#define _A_ARCH		0x20
struct _finddata_t
{
	unsigned	attrib;
	time_t		time_create;
	time_t		time_access;
	time_t		time_write;
	unsigned long size;
	char		name[260];
};
intptr_t	_findfirst(const char* pattern, struct _finddata_t* data);
int			_findnext(intptr_t handle, struct _finddata_t* data);
int			_findclose(intptr_t handle);

HANDLE		CreateMutexA(void* security, BOOL initialOwner, LPCSTR name);	// named: one per name on this machine (flock)
#define CreateMutex		CreateMutexA
DWORD		SuspendThread(HANDLE thread);
UINT		RegisterWindowMessageA(LPCSTR name);
#define RegisterWindowMessage	RegisterWindowMessageA

#define GA_PARENT	1
#define GA_ROOT		2
#define GA_ROOTOWNER 3
HWND		GetAncestor(HWND window, UINT flags);
BOOL		GetKeyboardState(PBYTE keys);

// Locale: the IME code asks for language names; there is no Windows locale database here.
typedef DWORD LCID;
typedef WORD LANGID;
#define MAKELANGID(primary, sub)	((WORD)(((WORD)(sub) << 10) | (WORD)(primary)))
#define MAKELCID(languageId, sortId) ((DWORD)((((DWORD)((WORD)(sortId))) << 16) | ((DWORD)((WORD)(languageId)))))
#define LANG_ENGLISH			0x09
#define SUBLANG_ENGLISH_US		0x01
#define SORT_DEFAULT			0x0
#define LOCALE_SABBREVLANGNAME	0x00000003
#define LOCALE_SLANGUAGE		0x00000002
#define LOCALE_SENGLANGUAGE		0x00001001
inline int GetLocaleInfoW(LCID, DWORD, LPWSTR buffer, int size) { if (buffer && size > 0) buffer[0] = 0; return 0; }
inline LANGID GetUserDefaultLangID(void) { return MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); }

// ShellExecute / dxdiag style launches map to /usr/bin/open.
typedef struct _SHELLEXECUTEINFOA
{
	DWORD		cbSize;
	ULONG		fMask;
	HWND		hwnd;
	LPCSTR		lpVerb;
	LPCSTR		lpFile;
	LPCSTR		lpParameters;
	LPCSTR		lpDirectory;
	int			nShow;
	HINSTANCE	hInstApp;
	void*		lpIDList;
	LPCSTR		lpClass;
	HANDLE		hkeyClass;
	DWORD		dwHotKey;
	HANDLE		hIcon;
	HANDLE		hProcess;
} SHELLEXECUTEINFOA, *LPSHELLEXECUTEINFOA;
typedef SHELLEXECUTEINFOA SHELLEXECUTEINFO;
#define SEE_MASK_NOCLOSEPROCESS	0x00000040
#define SEE_MASK_FLAG_DDEWAIT	0x00000100
BOOL		ShellExecuteExA(LPSHELLEXECUTEINFOA info);
HINSTANCE	ShellExecuteA(HWND window, LPCSTR operation, LPCSTR file, LPCSTR parameters, LPCSTR directory, int show);
#define ShellExecuteEx	ShellExecuteExA
#define ShellExecute	ShellExecuteA

typedef struct tagCOPYDATASTRUCT { ULONG_PTR dwData; DWORD cbData; PVOID lpData; } COPYDATASTRUCT, *PCOPYDATASTRUCT;
#ifndef WM_COPYDATA
#define WM_COPYDATA 0x004A
#endif

// ---- Winsock events (the client's network thread waits on WSAEVENTs): emulated on poll() -----------------------------
typedef void* WSAEVENT;
typedef struct _WSANETWORKEVENTS { long lNetworkEvents; int iErrorCode[10]; } WSANETWORKEVENTS, *LPWSANETWORKEVENTS;
#ifndef FD_READ
#define FD_READ		0x01
#define FD_WRITE	0x02
#define FD_OOB		0x04
#define FD_ACCEPT	0x08
#define FD_CONNECT	0x10
#define FD_CLOSE	0x20
#define FD_READ_BIT		0
#define FD_WRITE_BIT	1
#define FD_ACCEPT_BIT	3
#define FD_CONNECT_BIT	4
#define FD_CLOSE_BIT	5
#endif
#ifndef WSA_WAIT_EVENT_0
#define WSA_WAIT_EVENT_0	0
#define WSA_WAIT_TIMEOUT	258L
#define WSA_WAIT_FAILED		((DWORD)-1)
#define WSA_INVALID_EVENT	((WSAEVENT)NULL)
#endif
WSAEVENT	WSACreateEvent(void);
BOOL		WSACloseEvent(WSAEVENT event);
BOOL		WSASetEvent(WSAEVENT event);
BOOL		WSAResetEvent(WSAEVENT event);
int			WSAEventSelect(SOCKET socket, WSAEVENT event, long networkEvents);
int			WSAEnumNetworkEvents(SOCKET socket, WSAEVENT event, LPWSANETWORKEVENTS networkEvents);
DWORD		WSAWaitForMultipleEvents(DWORD count, const WSAEVENT* events, BOOL waitAll, DWORD timeoutMilliseconds, BOOL alertable);
int			WSAAsyncSelect(SOCKET socket, HWND window, UINT message, long networkEvents);

// ---- more CRT / user32 names --------------------------------------------------------------------------------------
#include <sys/stat.h>
#include <ctime>
#define _stat64			stat			// struct _stat64 / _stat64(path, &info)
inline FILE* _fsopen(const char* path, const char* mode, int) { return fopen(path, mode); }
inline errno_t localtime_s(struct tm* result, const long long* time) { time_t value = (time_t)*time; return localtime_r(&value, result) ? 0 : errno; }
template <size_t DriveSize, size_t DirSize, size_t NameSize, size_t ExtSize>
inline errno_t _splitpath_s(const char* path, char (&drive)[DriveSize], char (&dir)[DirSize], char (&name)[NameSize], char (&extension)[ExtSize])
{
	return _splitpath_s(path, drive, DriveSize, dir, DirSize, name, NameSize, extension, ExtSize);
}
inline LPSTR CharUpperA(LPSTR text)
{
	for (LPSTR cursor = text; *cursor; ++cursor) *cursor = (char)toupper((unsigned char)*cursor);
	return text;
}
inline LPWSTR CharUpperW(LPWSTR text) { return wcsupr(text); }
#ifdef UNICODE
#	define CharUpper	CharUpperW
#else
#	define CharUpper	CharUpperA
#endif
inline int ToAscii(UINT, UINT, const BYTE*, LPWORD, UINT) { return 0; }		// keyboard layout translation: text comes from SDL
inline void DragAcceptFiles(HWND, BOOL) {}									// file drops come from SDL_EVENT_DROP_FILE
#define WM_DROPFILES 0x0233
#define NORM_IGNORECASE	0x00000001
#define CSTR_LESS_THAN	1
#define CSTR_EQUAL		2
#define CSTR_GREATER_THAN 3
inline int CompareStringA(LCID, DWORD flags, LPCSTR first, int firstLength, LPCSTR second, int secondLength)
{
	std::string left(first, firstLength < 0 ? strlen(first) : (size_t)firstLength);
	std::string right(second, secondLength < 0 ? strlen(second) : (size_t)secondLength);
	int result = (flags & NORM_IGNORECASE) ? strcasecmp(left.c_str(), right.c_str()) : strcmp(left.c_str(), right.c_str());
	return result < 0 ? CSTR_LESS_THAN : (result > 0 ? CSTR_GREATER_THAN : CSTR_EQUAL);
}
HCURSOR LoadCursorFromFileA(LPCSTR fileName);		// .cur / .ani cursor files (NtlWindowMac.cpp)
#define LoadCursorFromFile	LoadCursorFromFileA

// ---- drives, heap, temp folder, window classes ------------------------------------------------------------------
inline DWORD GetLogicalDrives(void) { return 0; }			// no drive letters: the RenderWare "unc" file system is enough
inline HANDLE GetProcessHeap(void) { return (HANDLE)(intptr_t)1; }
inline LPVOID HeapAlloc(HANDLE, DWORD flags, size_t bytes) { return (flags & 0x00000008) ? calloc(1, bytes) : malloc(bytes); }	// HEAP_ZERO_MEMORY = 8
inline BOOL HeapFree(HANDLE, DWORD, LPVOID memory) { free(memory); return TRUE; }
inline DWORD GetTempPathA(DWORD size, LPSTR buffer)
{
	const char* folder = getenv("TMPDIR");
	std::string path = folder && *folder ? folder : "/tmp/";
	if (path.back() != '/') path += '/';
	if (path.size() + 1 > size) return (DWORD)path.size() + 1;
	memcpy(buffer, path.c_str(), path.size() + 1);
	return (DWORD)path.size();
}
#define GCL_HCURSOR		(-12)
#define GCLP_HCURSOR	(-12)
#define GCL_HICON		(-14)
#ifdef __cplusplus
extern "C" {
#endif
ULONG_PTR	SetClassLongPtrA(HWND window, int index, LONG_PTR value);
#ifdef __cplusplus
}
#endif
#define SetClassLongPtr	SetClassLongPtrA

// ---- drives, file version (IME detection), wide number conversion, file flags --------------------------------------
#define DRIVE_UNKNOWN		0
#define DRIVE_NO_ROOT_DIR	1
#define DRIVE_REMOVABLE		2
#define DRIVE_FIXED			3
#define DRIVE_REMOTE		4
#define DRIVE_CDROM			5
inline UINT GetDriveTypeA(LPCSTR) { return DRIVE_FIXED; }
inline UINT GetDriveTypeW(LPCWSTR) { return DRIVE_FIXED; }
#ifdef UNICODE
#	define GetDriveType	GetDriveTypeW
#else
#	define GetDriveType	GetDriveTypeA
#endif
typedef struct tagVS_FIXEDFILEINFO
{
	DWORD dwSignature, dwStrucVersion, dwFileVersionMS, dwFileVersionLS, dwProductVersionMS, dwProductVersionLS;
	DWORD dwFileFlagsMask, dwFileFlags, dwFileOS, dwFileType, dwFileSubtype, dwFileDateMS, dwFileDateLS;
} VS_FIXEDFILEINFO;
#define FILE_FLAG_DELETE_ON_CLOSE	0x04000000
#define FILE_FLAG_SEQUENTIAL_SCAN	0x08000000
#define FILE_FLAG_RANDOM_ACCESS		0x10000000
#define FILE_ATTRIBUTE_TEMPORARY_FLAG 0x00000100
inline errno_t _ultow_s(unsigned long value, WCHAR* buffer, size_t size, int radix)
{
	char text[72];
	errno_t result = _ultoa_s(value, text, sizeof(text), radix);
	if (result != 0) return result;
	size_t length = strlen(text);
	if (length + 1 > size) return ERANGE;
	for (size_t index = 0; index <= length; ++index) buffer[index] = (WCHAR)(unsigned char)text[index];
	return 0;
}
template <size_t Size> inline errno_t _ultow_s(unsigned long value, WCHAR (&buffer)[Size], int radix) { return _ultow_s(value, buffer, Size, radix); }

// ---- painting and keyboard layout (WM_PAINT is ignored by the game; the layout is only read for IME detection) -------
typedef struct tagPAINTSTRUCT { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore; BOOL fIncUpdate; BYTE rgbReserved[32]; } PAINTSTRUCT, *LPPAINTSTRUCT;
inline HDC BeginPaint(HWND, LPPAINTSTRUCT paint) { if (paint) memset(paint, 0, sizeof(*paint)); return NULL; }
inline BOOL EndPaint(HWND, const PAINTSTRUCT*) { return TRUE; }
inline HKL GetKeyboardLayout(DWORD) { return (HKL)(intptr_t)0x04090409; }	// US English

// ---- frame limiter, accelerators, sizing edges -------------------------------------------------------------------
#ifndef TIMER_ALL_ACCESS
#define TIMER_ALL_ACCESS	0x1F0003
#endif
#ifndef PM_NOYIELD
#define PM_NOYIELD			0x0002
#endif
// A high-resolution waitable timer does not exist here: the frame limiter then sleeps (usleep) and spins the rest.
inline BOOL SetWaitableTimer(HANDLE, const LARGE_INTEGER*, LONG, void*, LPVOID, BOOL) { return FALSE; }
inline int TranslateAcceleratorA(HWND, HACCEL, LPMSG) { return 0; }
#define TranslateAccelerator	TranslateAcceleratorA
inline BOOL DestroyAcceleratorTable(HACCEL) { return TRUE; }
#define WMSZ_LEFT		1
#define WMSZ_RIGHT		2
#define WMSZ_TOP		3
#define WMSZ_TOPLEFT	4
#define WMSZ_TOPRIGHT	5
#define WMSZ_BOTTOM		6
#define WMSZ_BOTTOMLEFT	7
#define WMSZ_BOTTOMRIGHT 8

// ---- Unicode window-message / registry names, clipboard, global memory (chat input box) -----------------------------
#define SendMessageW	SendMessageA		// no message of the game carries a string
#define PostMessageW	PostMessageA
#ifdef UNICODE
#	undef SendMessage
#	undef PostMessage
#	define SendMessage	SendMessageA
#	define PostMessage	PostMessageA
#endif
inline LONG RegOpenKeyExW(HKEY, LPCWSTR, DWORD, DWORD, HKEY*) { return 2; /* ERROR_FILE_NOT_FOUND: no Windows registry */ }
inline LONG RegQueryValueExW(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD) { return 2; }
#ifdef UNICODE
#	undef RegOpenKeyEx
#	undef RegQueryValueEx
#	define RegOpenKeyEx		RegOpenKeyExW
#	define RegQueryValueEx	RegQueryValueExW
#endif
typedef struct _OSVERSIONINFOW { DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; WCHAR szCSDVersion[128]; } OSVERSIONINFOW;
inline BOOL GetVersionExW(OSVERSIONINFOW* info) { if (info) { info->dwMajorVersion = 10; info->dwMinorVersion = 0; info->dwBuildNumber = 19045; info->dwPlatformId = 2; } return TRUE; }
inline UINT GetKeyboardLayoutList(int, HKL*) { return 0; }
#define LOCALE_IDEFAULTANSICODEPAGE 0x00001004

#define CF_TEXT			1
#define CF_UNICODETEXT	13
#define GMEM_FIXED		0x0000
#define GMEM_MOVEABLE	0x0002
#define GMEM_ZEROINIT	0x0040
BOOL		OpenClipboard(HWND window);
BOOL		CloseClipboard(void);
BOOL		EmptyClipboard(void);
HANDLE		GetClipboardData(UINT format);
HANDLE		SetClipboardData(UINT format, HANDLE memory);
BOOL		IsClipboardFormatAvailable(UINT format);
HGLOBAL		GlobalAlloc(UINT flags, size_t bytes);
LPVOID		GlobalLock(HGLOBAL memory);
BOOL		GlobalUnlock(HGLOBAL memory);
HGLOBAL		GlobalFree(HGLOBAL memory);
size_t		GlobalSize(HGLOBAL memory);
HANDLE		CreateWaitableTimerExW(void*, LPCWSTR, DWORD, DWORD);		// not available: the frame limiter sleeps instead
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002

// ---- waveOut (the movie player's audio output): implemented on an SDL3 audio stream in NtlWaveOutMac.cpp ----------------
#define mmioFOURCC(ch0, ch1, ch2, ch3) ((DWORD)(BYTE)(ch0) | ((DWORD)(BYTE)(ch1) << 8) | ((DWORD)(BYTE)(ch2) << 16) | ((DWORD)(BYTE)(ch3) << 24))
typedef struct waveout_handle_tag* HWAVEOUT;
typedef struct tWAVEFORMATEX
{
	WORD wFormatTag, nChannels;
	DWORD nSamplesPerSec, nAvgBytesPerSec;
	WORD nBlockAlign, wBitsPerSample, cbSize;
} WAVEFORMATEX;
typedef struct wavehdr_tag
{
	LPSTR lpData;
	DWORD dwBufferLength, dwBytesRecorded;
	DWORD_PTR dwUser;
	DWORD dwFlags, dwLoops;
	struct wavehdr_tag* lpNext;
	DWORD_PTR reserved;
} WAVEHDR;
typedef struct mmtime_tag
{
	UINT wType;
	union { DWORD ms; DWORD sample; DWORD cb; DWORD ticks; } u;
} MMTIME, *LPMMTIME;
#define WAVE_FORMAT_PCM	1
#define WAVE_MAPPER		((UINT)-1)
#define CALLBACK_NULL	0
#define MMSYSERR_NOERROR 0
#define MMSYSERR_ERROR	1
#define WHDR_DONE		0x00000001
#define WHDR_PREPARED	0x00000002
#define WHDR_INQUEUE	0x00000010
#define TIME_MS			0x0001
#define TIME_SAMPLES	0x0002
#define TIME_BYTES		0x0004
typedef UINT MMRESULT;
MMRESULT waveOutOpen(HWAVEOUT* handle, UINT device, const WAVEFORMATEX* format, DWORD_PTR callback, DWORD_PTR instance, DWORD flags);
MMRESULT waveOutClose(HWAVEOUT handle);
MMRESULT waveOutPause(HWAVEOUT handle);
MMRESULT waveOutRestart(HWAVEOUT handle);
MMRESULT waveOutReset(HWAVEOUT handle);
MMRESULT waveOutPrepareHeader(HWAVEOUT handle, WAVEHDR* header, UINT size);
MMRESULT waveOutUnprepareHeader(HWAVEOUT handle, WAVEHDR* header, UINT size);
MMRESULT waveOutWrite(HWAVEOUT handle, WAVEHDR* header, UINT size);
MMRESULT waveOutGetPosition(HWAVEOUT handle, LPMMTIME time, UINT size);

inline int _fseeki64(FILE* file, long long offset, int origin) { return fseeko(file, (off_t)offset, origin); }
inline long long _ftelli64(FILE* file) { return (long long)ftello(file); }
