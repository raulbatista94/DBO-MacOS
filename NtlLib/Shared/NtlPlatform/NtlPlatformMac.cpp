//*****************************************************************************
// NtlPlatformMac.cpp - the small Win32 / CRT pieces of the client that have no counterpart in the server's
// portable layer (macOS only). The window system is in NtlWindowMac.cpp, GDI text in NtlGdiMac.cpp, Winsock
// events in NtlNetEventsMac.cpp.
//*****************************************************************************
#if defined(__APPLE__)

#include "macos_shim/win32_client.h"

#include <dirent.h>
#include <fnmatch.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <spawn.h>
#include <unistd.h>
#include <cstdarg>
#include <string>
#include <vector>
#include <atomic>

extern char** environ;

//-----------------------------------------------------------------------------
// swscanf_s: the callers only convert numbers ("T:%uI:%uZ:%u", "%d x %d"): scan the UTF-8 form.
//-----------------------------------------------------------------------------
int swscanf_s(const WCHAR* text, const WCHAR* format, ...)
{
	std::string utf8Text = NtlUtf16ToUtf8(text);
	std::string utf8Format = NtlUtf16ToUtf8(format);
	va_list arguments;
	va_start(arguments, format);
	int converted = vsscanf(utf8Text.c_str(), utf8Format.c_str(), arguments);
	va_end(arguments);
	return converted;
}

//-----------------------------------------------------------------------------
// _findfirst / _findnext / _findclose (CRT directory enumeration with a wildcard pattern)
//-----------------------------------------------------------------------------
namespace
{
	struct sFindState
	{
		DIR*		directory = NULL;
		std::string	folder;
		std::string	pattern;
	};

	bool FillFindData(sFindState* state, struct dirent* entry, struct _finddata_t* data)
	{
		if (fnmatch(state->pattern.c_str(), entry->d_name, FNM_CASEFOLD) != 0)
			return false;
		struct stat info;
		std::string path = state->folder + "/" + entry->d_name;
		memset(data, 0, sizeof(*data));
		if (stat(path.c_str(), &info) == 0)
		{
			data->attrib = S_ISDIR(info.st_mode) ? _A_SUBDIR : _A_NORMAL;
			data->size = (unsigned long)info.st_size;
			data->time_write = info.st_mtime;
			data->time_access = info.st_atime;
			data->time_create = info.st_ctime;
		}
		strncpy(data->name, entry->d_name, sizeof(data->name) - 1);
		return true;
	}

	std::string FixSlashes(const char* path)
	{
		std::string fixed = path;
		for (char& character : fixed) if (character == '\\') character = '/';
		return fixed;
	}
}

intptr_t _findfirst(const char* specification, struct _finddata_t* data)
{
	std::string path = FixSlashes(specification);
	size_t slash = path.find_last_of('/');
	sFindState* state = new sFindState;
	state->folder = slash == std::string::npos ? "." : path.substr(0, slash);
	state->pattern = slash == std::string::npos ? path : path.substr(slash + 1);
	state->directory = opendir(state->folder.c_str());
	if (!state->directory) { delete state; return -1; }

	while (struct dirent* entry = readdir(state->directory))
		if (FillFindData(state, entry, data))
			return (intptr_t)state;
	closedir(state->directory);
	delete state;
	return -1;
}

int _findnext(intptr_t handle, struct _finddata_t* data)
{
	sFindState* state = reinterpret_cast<sFindState*>(handle);
	while (struct dirent* entry = readdir(state->directory))
		if (FillFindData(state, entry, data))
			return 0;
	return -1;
}

int _findclose(intptr_t handle)
{
	sFindState* state = reinterpret_cast<sFindState*>(handle);
	if (!state) return -1;
	closedir(state->directory);
	delete state;
	return 0;
}

//-----------------------------------------------------------------------------
// Named mutex (single instance check): an exclusive flock on a file in the temp folder.
//-----------------------------------------------------------------------------
HANDLE CreateMutexA(void*, BOOL, LPCSTR name)
{
	std::string path = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp/") + "ntl-mutex-";
	for (const char* cursor = name ? name : "default"; *cursor; ++cursor)
		path += (isalnum((unsigned char)*cursor) ? *cursor : '_');

	int descriptor = open(path.c_str(), O_CREAT | O_RDWR, 0600);
	if (descriptor < 0)
		return NULL;
	if (flock(descriptor, LOCK_EX | LOCK_NB) != 0)
	{
		close(descriptor);
		SetLastError(ERROR_ALREADY_EXISTS);
		return (HANDLE)(intptr_t)0x7FFF0001;		// the name exists: the caller only checks GetLastError()
	}
	SetLastError(0);
	return (HANDLE)(intptr_t)(descriptor + 0x10000);
}

DWORD SuspendThread(HANDLE)
{
	return (DWORD)-1;		// not supported (threads are not suspended from outside on macOS)
}

UINT RegisterWindowMessageA(LPCSTR name)
{
	static std::vector<std::string> registered;
	for (size_t index = 0; index < registered.size(); ++index)
		if (registered[index] == name)
			return 0xC000 + (UINT)index;
	registered.push_back(name);
	return 0xC000 + (UINT)registered.size() - 1;
}

HWND GetAncestor(HWND window, UINT)
{
	return window;		// every window is top level
}

//-----------------------------------------------------------------------------
// ShellExecute: open a document or URL with the default application.
//-----------------------------------------------------------------------------
HINSTANCE ShellExecuteA(HWND, LPCSTR, LPCSTR file, LPCSTR parameters, LPCSTR, int)
{
	if (!file)
		return (HINSTANCE)(intptr_t)2;
	std::string target = file;
	if (parameters && *parameters && target.find("://") == std::string::npos)
		target += std::string(" ") + parameters;
	pid_t child = 0;
	const char* arguments[] = { "/usr/bin/open", target.c_str(), NULL };
	if (posix_spawn(&child, "/usr/bin/open", NULL, NULL, (char* const*)arguments, environ) != 0)
		return (HINSTANCE)(intptr_t)31;
	return (HINSTANCE)(intptr_t)33;				// > 32 means success
}

BOOL ShellExecuteExA(LPSHELLEXECUTEINFOA info)
{
	if (!info)
		return FALSE;
	info->hInstApp = ShellExecuteA(info->hwnd, info->lpVerb, info->lpFile, info->lpParameters, info->lpDirectory, info->nShow);
	info->hProcess = NULL;
	return (intptr_t)info->hInstApp > 32;
}


//-----------------------------------------------------------------------------
// Dynamic libraries: dlopen. The game asks for Windows DLLs (usp10, imm32, ...): those are simply not found.
//-----------------------------------------------------------------------------
#include <dlfcn.h>

HMODULE LoadLibraryA(LPCSTR name)
{
	if (!name) return NULL;
	std::string path = name;
	for (char& character : path) if (character == '\\') character = '/';
	size_t slash = path.find_last_of('/');
	std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
	if (file.size() > 4 && strcasecmp(file.c_str() + file.size() - 4, ".dll") == 0)
		return NULL;							// a Windows library
	return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
}

HMODULE LoadLibraryW(LPCWSTR name) { return name ? LoadLibraryA(NtlUtf16ToUtf8(name).c_str()) : NULL; }
BOOL FreeLibrary(HMODULE module) { return module && dlclose(module) == 0; }
void* GetProcAddress(HMODULE module, LPCSTR name) { return module && name ? dlsym(module, name) : NULL; }

// The network layer of the server cancels pending operations when a socket closes; the client has none.
void NtlNetOnSocketClose(int) {}

#endif // __APPLE__
