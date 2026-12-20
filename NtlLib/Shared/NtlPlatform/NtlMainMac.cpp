//*****************************************************************************
// NtlMainMac.cpp - process entry of the native macOS client (macOS only)
//
// The game's entry point is WinMain. Here main() sets the working directory the game expects (the folder with the
// game data: font/, cursor/, pack/, ...) and calls WinMain with the command line joined into one string.
//
// Where the data is, in this order:
//   1. $OPENDBO_HOME
//   2. The directory recorded by package-app.sh --game-dir
//   3. ~/Library/Application Support/OpenDBO/game
//   4. the current directory
//*****************************************************************************
#if defined(__APPLE__)

#include "macos_shim/win32_client.h"

#include <mach-o/dyld.h>
#include <unistd.h>
#include <libgen.h>
#include <limits.h>
#include <string>
#include <fstream>
#include <signal.h>
#include <execinfo.h>

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow);

// Development aid: `kill -USR2 <pid>` prints the stack of the main thread (lldb and sample cannot attach here).
static void PrintMainThreadStack(int)
{
	void* frames[48];
	int count = backtrace(frames, 48);
	backtrace_symbols_fd(frames, count, 2);
}

int main(int argc, char** argv)
{
	signal(SIGUSR2, PrintMainThreadStack);
	// DXVK picks its window system integration from this variable and MoltenVK is the Vulkan driver.
	setenv("DXVK_WSI_DRIVER", "SDL3", 0);
	// MoltenVK 1.4.2: use submission completion callbacks to avoid retiring in-flight textures.
	setenv("MVK_CONFIG_VK_SEMAPHORE_SUPPORT_STYLE", "3", 0);

	std::string bundleFolder;		// .../OpenDBO.app/Contents/MacOS, empty when the path is unknown
	{
		char executable[PATH_MAX];
		uint32_t size = sizeof(executable);
		if (_NSGetExecutablePath(executable, &size) == 0)
			bundleFolder = dirname(executable);
	}

	// The Vulkan driver (MoltenVK): the one inside the app bundle, else Homebrew's.
	{
		std::string bundled = bundleFolder + "/../Resources/vulkan/icd.d/MoltenVK_icd.json";
		if (!bundleFolder.empty() && access(bundled.c_str(), 4 /* R_OK */) == 0)
			setenv("VK_ICD_FILENAMES", bundled.c_str(), 0);
		else if (access("/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json", 4 /* R_OK */) == 0)
			setenv("VK_ICD_FILENAMES", "/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json", 0);
	}

	// SDL must create the window surface through the same Vulkan loader DXVK uses (otherwise it loads MoltenVK on its own
	// and the instance handles do not match).
	{
		std::string loader = bundleFolder + "/../Frameworks/libvulkan.1.dylib";
		if (!bundleFolder.empty() && access(loader.c_str(), 4 /* R_OK */) == 0)
			setenv("SDL_VULKAN_LIBRARY", loader.c_str(), 0);
		else if (access("/opt/homebrew/lib/libvulkan.1.dylib", 4 /* R_OK */) == 0)
			setenv("SDL_VULKAN_LIBRARY", "/opt/homebrew/lib/libvulkan.1.dylib", 0);
	}

	if (const char* home = getenv("OPENDBO_HOME"))
	{
		if (chdir(home) != 0)
			fprintf(stderr, "OpenDBO: cannot enter OPENDBO_HOME=%s\n", home);
	}
	else
	{
		std::string candidates[2];
		if (!bundleFolder.empty())
		{
			std::ifstream gamePath(bundleFolder + "/../Resources/game.path");
			std::getline(gamePath, candidates[0], '\0');
		}
		if (const char* userHome = getenv("HOME"))
			candidates[1] = std::string(userHome) + "/Library/Application Support/OpenDBO/game";
		for (const std::string& candidate : candidates)
			if (!candidate.empty() && access((candidate + "/pack").c_str(), 4 /* R_OK */) == 0 && chdir(candidate.c_str()) == 0)
				break;
	}

	std::string commandLine;
	for (int index = 1; index < argc; ++index)
	{
		if (index > 1) commandLine += ' ';
		commandLine += argv[index];
	}
	std::vector<char> buffer(commandLine.begin(), commandLine.end());
	buffer.push_back('\0');
	return WinMain((HINSTANCE)(intptr_t)1, NULL, buffer.data(), SW_SHOWDEFAULT);
}

#endif // __APPLE__
