//*****************************************************************************
// NtlWindowMac.cpp - the Win32 window system, input and DirectInput of the client on SDL3 (macOS only)
//
// The game is written against a window procedure and a message loop. Here every window is an SDL window and the
// HWND *is* the SDL_Window* (DXVK's native Direct3D 9 takes the SDL window as its HWND). SDL events are turned into
// the Win32 messages the game handles (WM_MOUSEMOVE, WM_KEYDOWN, WM_CHAR, WM_SIZE, WM_ACTIVATE, ...) when the game pumps
// PeekMessage. Coordinates are in pixels: with a Retina display the window is created with high pixel density and every
// size and mouse position is multiplied by the window's pixel density, so the game sees real pixels.
//
// Keyboard: SDL scancodes <-> Windows virtual keys <-> DirectInput (DIK_*) scan codes. Text: SDL text input events become
// WM_CHAR (and WM_IME_COMPOSITION for composition in progress).
//*****************************************************************************
#if defined(__APPLE__)

// SDL first: its headers must not see the Windows type names.
#include <SDL3/SDL.h>

#include "macos_shim/win32_client.h"
#include "macos_shim/dinput.h"
#include "macos_shim/imm.h"
#include "NtlMouseMac.h"

#include <pthread.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace
{
	//-------------------------------------------------------------------------
	// State
	//-------------------------------------------------------------------------
	struct sWindowClass
	{
		WNDPROC		procedure = NULL;
		HCURSOR		cursor = NULL;
		HICON		icon = NULL;
		UINT		style = 0;
	};

	struct sWindow
	{
		SDL_Window*	handle = NULL;
		WNDPROC		procedure = NULL;
		DWORD		style = 0;
		DWORD		exStyle = 0;
		LONG_PTR	userData = 0;
		HCURSOR		cursor = NULL;
		HINSTANCE	instance = NULL;
		std::string	className;
		bool		destroyed = false;
		RECT		restoreRect = {};
		bool		maximized = false;
		bool		minimized = false;
		bool		compositionActive = false;
		float		relativeRemainderX = 0.0f;
		float		relativeRemainderY = 0.0f;
	};

	struct sTimer
	{
		HWND		window;
		UINT_PTR	id;
		UINT		interval;
		void*		procedure;
		std::chrono::steady_clock::time_point next;
	};

	struct sCursor
	{
		SDL_Cursor*	cursor = NULL;
	};

	struct sComposition
	{
		HWND window;
		std::u16string text;
		int caret;
	};

	std::map<std::string, sWindowClass>	g_classes;
	std::map<SDL_Window*, sWindow*>		g_windows;
	std::deque<MSG>						g_queue;
	std::map<WPARAM, sComposition>		g_compositions;
	WPARAM								g_nextComposition = 0;
	const sComposition*				g_dispatchComposition = NULL;
	std::mutex							g_queueLock;
	std::vector<sTimer>					g_timers;
	bool								g_sdlReady = false;
	bool								g_quitPosted = false;
	int									g_quitCode = 0;
	SDL_Window*							g_focus = NULL;
	SDL_Window*							g_capture = NULL;
	SDL_Window*							g_mouseWindow = NULL;
	HCURSOR								g_currentCursor = NULL;
	int									g_cursorVisibleCount = 0;		// like Win32: starts at 0 = visible
	RECT								g_clipRect = {};
	bool								g_clipActive = false;
	DWORD								g_mouseButtons = 0;				// MK_* flags
	std::map<int, sCursor*>				g_systemCursors;
	DWORD								g_lastClickTime = 0;
	int									g_lastClickButton = 0;
	LONG								g_lastClickX = 0, g_lastClickY = 0;
	UINT								g_doubleClickTime = 500;

	bool EnsureSdl()
	{
		if (!g_sdlReady)
		{
			SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
			g_sdlReady = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS);
		}
		return g_sdlReady;
	}

	sWindow* Find(HWND window)
	{
		auto found = g_windows.find(static_cast<SDL_Window*>(window));
		return found == g_windows.end() ? NULL : found->second;
	}

	float DensityOf(SDL_Window* window) { float density = SDL_GetWindowPixelDensity(window); return density > 0 ? density : 1.0f; }

	DWORD TickCount() { return (DWORD)SDL_GetTicks(); }

	//-------------------------------------------------------------------------
	// Key tables
	//-------------------------------------------------------------------------
	struct sKeyPair { int virtualKey; SDL_Scancode scancode; };

	const sKeyPair kKeyTable[] =
	{
		{ VK_BACK, SDL_SCANCODE_BACKSPACE }, { VK_TAB, SDL_SCANCODE_TAB }, { VK_RETURN, SDL_SCANCODE_RETURN }, { VK_RETURN, SDL_SCANCODE_KP_ENTER },
		{ VK_PAUSE, SDL_SCANCODE_PAUSE }, { VK_CAPITAL, SDL_SCANCODE_CAPSLOCK }, { VK_ESCAPE, SDL_SCANCODE_ESCAPE }, { VK_SPACE, SDL_SCANCODE_SPACE },
		{ VK_PRIOR, SDL_SCANCODE_PAGEUP }, { VK_NEXT, SDL_SCANCODE_PAGEDOWN }, { VK_END, SDL_SCANCODE_END }, { VK_HOME, SDL_SCANCODE_HOME },
		{ VK_LEFT, SDL_SCANCODE_LEFT }, { VK_UP, SDL_SCANCODE_UP }, { VK_RIGHT, SDL_SCANCODE_RIGHT }, { VK_DOWN, SDL_SCANCODE_DOWN },
		{ VK_INSERT, SDL_SCANCODE_INSERT }, { VK_DELETE, SDL_SCANCODE_DELETE },
		{ VK_NUMPAD0, SDL_SCANCODE_KP_0 }, { VK_NUMPAD1, SDL_SCANCODE_KP_1 }, { VK_NUMPAD2, SDL_SCANCODE_KP_2 }, { VK_NUMPAD3, SDL_SCANCODE_KP_3 },
		{ VK_NUMPAD4, SDL_SCANCODE_KP_4 }, { VK_NUMPAD5, SDL_SCANCODE_KP_5 }, { VK_NUMPAD6, SDL_SCANCODE_KP_6 }, { VK_NUMPAD7, SDL_SCANCODE_KP_7 },
		{ VK_NUMPAD8, SDL_SCANCODE_KP_8 }, { VK_NUMPAD9, SDL_SCANCODE_KP_9 }, { VK_MULTIPLY, SDL_SCANCODE_KP_MULTIPLY }, { VK_ADD, SDL_SCANCODE_KP_PLUS },
		{ VK_SUBTRACT, SDL_SCANCODE_KP_MINUS }, { VK_DECIMAL, SDL_SCANCODE_KP_PERIOD }, { VK_DIVIDE, SDL_SCANCODE_KP_DIVIDE },
		{ VK_F1, SDL_SCANCODE_F1 }, { VK_F2, SDL_SCANCODE_F2 }, { VK_F3, SDL_SCANCODE_F3 }, { VK_F4, SDL_SCANCODE_F4 }, { VK_F5, SDL_SCANCODE_F5 },
		{ VK_F6, SDL_SCANCODE_F6 }, { VK_F7, SDL_SCANCODE_F7 }, { VK_F8, SDL_SCANCODE_F8 }, { VK_F9, SDL_SCANCODE_F9 }, { VK_F10, SDL_SCANCODE_F10 },
		{ VK_F11, SDL_SCANCODE_F11 }, { VK_F12, SDL_SCANCODE_F12 },
		{ VK_NUMLOCK, SDL_SCANCODE_NUMLOCKCLEAR }, { VK_SCROLL, SDL_SCANCODE_SCROLLLOCK },
		{ VK_LSHIFT, SDL_SCANCODE_LSHIFT }, { VK_RSHIFT, SDL_SCANCODE_RSHIFT }, { VK_LCONTROL, SDL_SCANCODE_LCTRL }, { VK_RCONTROL, SDL_SCANCODE_RCTRL },
		{ VK_LMENU, SDL_SCANCODE_LALT }, { VK_RMENU, SDL_SCANCODE_RALT }, { VK_LWIN, SDL_SCANCODE_LGUI }, { VK_RWIN, SDL_SCANCODE_RGUI },
		{ 0xBA, SDL_SCANCODE_SEMICOLON }, { 0xBB, SDL_SCANCODE_EQUALS }, { 0xBC, SDL_SCANCODE_COMMA }, { 0xBD, SDL_SCANCODE_MINUS },
		{ 0xBE, SDL_SCANCODE_PERIOD }, { 0xBF, SDL_SCANCODE_SLASH }, { 0xC0, SDL_SCANCODE_GRAVE }, { 0xDB, SDL_SCANCODE_LEFTBRACKET },
		{ 0xDC, SDL_SCANCODE_BACKSLASH }, { 0xDD, SDL_SCANCODE_RIGHTBRACKET }, { 0xDE, SDL_SCANCODE_APOSTROPHE },
	};

	int VirtualKeyFromScancode(SDL_Scancode scancode)
	{
		if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z) return 'A' + (scancode - SDL_SCANCODE_A);
		if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_9) return '1' + (scancode - SDL_SCANCODE_1);
		if (scancode == SDL_SCANCODE_0) return '0';
		for (const sKeyPair& pair : kKeyTable)
			if (pair.scancode == scancode) return pair.virtualKey;
		return 0;
	}

	SDL_Scancode ScancodeFromVirtualKey(int virtualKey)
	{
		if (virtualKey >= 'A' && virtualKey <= 'Z') return (SDL_Scancode)(SDL_SCANCODE_A + (virtualKey - 'A'));
		if (virtualKey >= '1' && virtualKey <= '9') return (SDL_Scancode)(SDL_SCANCODE_1 + (virtualKey - '1'));
		if (virtualKey == '0') return SDL_SCANCODE_0;
		for (const sKeyPair& pair : kKeyTable)
			if (pair.virtualKey == virtualKey) return pair.scancode;
		return SDL_SCANCODE_UNKNOWN;
	}

	// DirectInput 8 key code (PS/2 set 1 scan code, extended keys at 0x80+) -> SDL scancode
	SDL_Scancode ScancodeFromDik(int dik)
	{
		static const std::map<int, SDL_Scancode> table = []
		{
			std::map<int, SDL_Scancode> map;
			const SDL_Scancode letters[26] = { SDL_SCANCODE_A, SDL_SCANCODE_B, SDL_SCANCODE_C, SDL_SCANCODE_D, SDL_SCANCODE_E, SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_H,
				SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L, SDL_SCANCODE_M, SDL_SCANCODE_N, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_Q, SDL_SCANCODE_R,
				SDL_SCANCODE_S, SDL_SCANCODE_T, SDL_SCANCODE_U, SDL_SCANCODE_V, SDL_SCANCODE_W, SDL_SCANCODE_X, SDL_SCANCODE_Y, SDL_SCANCODE_Z };
			const int letterDik[26] = { DIK_A, DIK_B, DIK_C, DIK_D, DIK_E, DIK_F, DIK_G, DIK_H, DIK_I, DIK_J, DIK_K, DIK_L, DIK_M, DIK_N, DIK_O, DIK_P, DIK_Q, DIK_R, DIK_S, DIK_T, DIK_U, DIK_V, DIK_W, DIK_X, DIK_Y, DIK_Z };
			for (int index = 0; index < 26; ++index) map[letterDik[index]] = letters[index];
			const int digitDik[10] = { DIK_1, DIK_2, DIK_3, DIK_4, DIK_5, DIK_6, DIK_7, DIK_8, DIK_9, DIK_0 };
			for (int index = 0; index < 10; ++index) map[digitDik[index]] = (SDL_Scancode)(SDL_SCANCODE_1 + index);
			const int functionDik[12] = { DIK_F1, DIK_F2, DIK_F3, DIK_F4, DIK_F5, DIK_F6, DIK_F7, DIK_F8, DIK_F9, DIK_F10, DIK_F11, DIK_F12 };
			for (int index = 0; index < 12; ++index) map[functionDik[index]] = (SDL_Scancode)(SDL_SCANCODE_F1 + index);
			const int padDik[10] = { DIK_NUMPAD0, DIK_NUMPAD1, DIK_NUMPAD2, DIK_NUMPAD3, DIK_NUMPAD4, DIK_NUMPAD5, DIK_NUMPAD6, DIK_NUMPAD7, DIK_NUMPAD8, DIK_NUMPAD9 };
			const SDL_Scancode padSdl[10] = { SDL_SCANCODE_KP_0, SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_5, SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_9 };
			for (int index = 0; index < 10; ++index) map[padDik[index]] = padSdl[index];
			const std::pair<int, SDL_Scancode> others[] =
			{
				{ DIK_ESCAPE, SDL_SCANCODE_ESCAPE }, { DIK_MINUS, SDL_SCANCODE_MINUS }, { DIK_EQUALS, SDL_SCANCODE_EQUALS }, { DIK_BACK, SDL_SCANCODE_BACKSPACE },
				{ DIK_TAB, SDL_SCANCODE_TAB }, { DIK_LBRACKET, SDL_SCANCODE_LEFTBRACKET }, { DIK_RBRACKET, SDL_SCANCODE_RIGHTBRACKET }, { DIK_RETURN, SDL_SCANCODE_RETURN },
				{ DIK_LCONTROL, SDL_SCANCODE_LCTRL }, { DIK_SEMICOLON, SDL_SCANCODE_SEMICOLON }, { DIK_APOSTROPHE, SDL_SCANCODE_APOSTROPHE }, { DIK_GRAVE, SDL_SCANCODE_GRAVE },
				{ DIK_LSHIFT, SDL_SCANCODE_LSHIFT }, { DIK_BACKSLASH, SDL_SCANCODE_BACKSLASH }, { DIK_COMMA, SDL_SCANCODE_COMMA }, { DIK_PERIOD, SDL_SCANCODE_PERIOD },
				{ DIK_SLASH, SDL_SCANCODE_SLASH }, { DIK_RSHIFT, SDL_SCANCODE_RSHIFT }, { DIK_MULTIPLY, SDL_SCANCODE_KP_MULTIPLY }, { DIK_LMENU, SDL_SCANCODE_LALT },
				{ DIK_SPACE, SDL_SCANCODE_SPACE }, { DIK_CAPITAL, SDL_SCANCODE_CAPSLOCK }, { DIK_NUMLOCK, SDL_SCANCODE_NUMLOCKCLEAR }, { DIK_SCROLL, SDL_SCANCODE_SCROLLLOCK },
				{ DIK_SUBTRACT, SDL_SCANCODE_KP_MINUS }, { DIK_ADD, SDL_SCANCODE_KP_PLUS }, { DIK_DECIMAL, SDL_SCANCODE_KP_PERIOD }, { DIK_NUMPADENTER, SDL_SCANCODE_KP_ENTER },
				{ DIK_RCONTROL, SDL_SCANCODE_RCTRL }, { DIK_DIVIDE, SDL_SCANCODE_KP_DIVIDE }, { DIK_SYSRQ, SDL_SCANCODE_PRINTSCREEN }, { DIK_RMENU, SDL_SCANCODE_RALT },
				{ DIK_PAUSE, SDL_SCANCODE_PAUSE }, { DIK_HOME, SDL_SCANCODE_HOME }, { DIK_UP, SDL_SCANCODE_UP }, { DIK_PRIOR, SDL_SCANCODE_PAGEUP }, { DIK_LEFT, SDL_SCANCODE_LEFT },
				{ DIK_RIGHT, SDL_SCANCODE_RIGHT }, { DIK_END, SDL_SCANCODE_END }, { DIK_DOWN, SDL_SCANCODE_DOWN }, { DIK_NEXT, SDL_SCANCODE_PAGEDOWN },
				{ DIK_INSERT, SDL_SCANCODE_INSERT }, { DIK_DELETE, SDL_SCANCODE_DELETE }, { DIK_LWIN, SDL_SCANCODE_LGUI }, { DIK_RWIN, SDL_SCANCODE_RGUI }, { DIK_APPS, SDL_SCANCODE_APPLICATION },
			};
			for (const auto& entry : others) map[entry.first] = entry.second;
			return map;
		}();
		auto found = table.find(dik);
		return found == table.end() ? SDL_SCANCODE_UNKNOWN : found->second;
	}

	//-------------------------------------------------------------------------
	// Messages
	//-------------------------------------------------------------------------
	void Post(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
	{
		MSG entry = {};
		entry.hwnd = window;
		entry.message = message;
		entry.wParam = wparam;
		entry.lParam = lparam;
		entry.time = TickCount();
		std::lock_guard<std::mutex> guard(g_queueLock);
		g_queue.push_back(entry);
	}

	void PostComposition(HWND window, const char* utf8, int start)
	{
		// SDL pumps multiple events before dispatch; each message needs its own snapshot.
		sComposition composition = { window, NtlUtf8ToUtf16(utf8), 0 };
		size_t caret = 0;
		if (start < 0)
			caret = composition.text.size();
		else
		{
			for (int index = 0; index < start && caret < composition.text.size(); ++index)
			{
				char16_t unit = composition.text[caret++];
				if (unit >= 0xD800 && unit <= 0xDBFF && caret < composition.text.size()
					&& composition.text[caret] >= 0xDC00 && composition.text[caret] <= 0xDFFF)
					++caret;
			}
		}
		composition.caret = (int)caret;
		std::lock_guard<std::mutex> guard(g_queueLock);
		WPARAM token;
		do { token = ++g_nextComposition; } while (!token || g_compositions.count(token));
		g_compositions.emplace(token, std::move(composition));
		MSG entry = {};
		entry.hwnd = window;
		entry.message = WM_IME_COMPOSITION;
		entry.wParam = token;
		entry.lParam = GCS_COMPSTR | GCS_CURSORPOS;
		entry.time = TickCount();
		g_queue.push_back(entry);
	}

	LPARAM PackPoint(int x, int y) { return (LPARAM)(((DWORD)(WORD)(short)y << 16) | (WORD)(short)x); }

	void ClientPosition(SDL_Window* window, float sdlX, float sdlY, int* x, int* y)
	{
		float density = DensityOf(window);
		*x = (int)std::lround(sdlX * density);
		*y = (int)std::lround(sdlY * density);
	}

	DWORD ModifierKeys()
	{
		SDL_Keymod modifiers = SDL_GetModState();
		DWORD flags = 0;
		if (modifiers & SDL_KMOD_SHIFT) flags |= MK_SHIFT;
		if (modifiers & SDL_KMOD_CTRL) flags |= MK_CONTROL;
		return flags;
	}

	void TranslateEvent(const SDL_Event& event)
	{
		switch (event.type)
		{
		case SDL_EVENT_QUIT:
			g_quitPosted = true;
			break;

		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			Post(SDL_GetWindowFromID(event.window.windowID), WM_CLOSE, 0, 0);
			break;

		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
		case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.window.windowID);
			sWindow* state = Find(window);
			int width = 0, height = 0;
			SDL_GetWindowSizeInPixels(window, &width, &height);
			WPARAM kind = (state && state->minimized) ? SIZE_MINIMIZED : ((state && state->maximized) ? SIZE_MAXIMIZED : SIZE_RESTORED);
			Post(window, WM_SIZE, kind, PackPoint(width, height));
			break;
		}
		case SDL_EVENT_WINDOW_MOVED:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.window.windowID);
			Post(window, WM_MOVE, 0, PackPoint(event.window.data1, event.window.data2));
			break;
		}
		case SDL_EVENT_WINDOW_MINIMIZED:
		case SDL_EVENT_WINDOW_MAXIMIZED:
		case SDL_EVENT_WINDOW_RESTORED:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.window.windowID);
			if (sWindow* state = Find(window))
			{
				state->minimized = event.type == SDL_EVENT_WINDOW_MINIMIZED;
				state->maximized = event.type == SDL_EVENT_WINDOW_MAXIMIZED;
			}
			int width = 0, height = 0;
			SDL_GetWindowSizeInPixels(window, &width, &height);
			WPARAM kind = event.type == SDL_EVENT_WINDOW_MINIMIZED ? SIZE_MINIMIZED : (event.type == SDL_EVENT_WINDOW_MAXIMIZED ? SIZE_MAXIMIZED : SIZE_RESTORED);
			Post(window, WM_SIZE, kind, PackPoint(width, height));
			break;
		}
		case SDL_EVENT_WINDOW_FOCUS_GAINED:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.window.windowID);
			g_focus = window;
			Post(window, WM_ACTIVATEAPP, TRUE, 0);
			Post(window, WM_ACTIVATE, WA_ACTIVE, 0);
			Post(window, WM_SETFOCUS, 0, 0);
			break;
		}
		case SDL_EVENT_WINDOW_FOCUS_LOST:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.window.windowID);
			if (g_focus == window) g_focus = NULL;
			g_mouseButtons = 0;
			if (sWindow* state = Find(window))
			{
				if (state->compositionActive)
				{
					state->compositionActive = false;
					Post(window, WM_IME_ENDCOMPOSITION, 0, 0);
				}
			}
			Post(window, WM_KILLFOCUS, 0, 0);
			Post(window, WM_ACTIVATE, WA_INACTIVE, 0);
			Post(window, WM_ACTIVATEAPP, FALSE, 0);
			break;
		}
		case SDL_EVENT_WINDOW_MOUSE_ENTER:
			g_mouseWindow = SDL_GetWindowFromID(event.window.windowID);
			break;
		case SDL_EVENT_WINDOW_MOUSE_LEAVE:
			if (g_mouseWindow == SDL_GetWindowFromID(event.window.windowID)) g_mouseWindow = NULL;
			break;

		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.key.windowID);
			int virtualKey = VirtualKeyFromScancode(event.key.scancode);
			if (!virtualKey) break;
			bool down = event.key.down;
			// Cmd+Q: leave the game, as every Mac application does
			if (down && event.key.scancode == SDL_SCANCODE_Q && (event.key.mod & SDL_KMOD_GUI))
			{
				Post(window, WM_CLOSE, 0, 0);
				break;
			}
			if (sWindow* state = Find(window))
			{
				if (state->compositionActive && (virtualKey == VK_BACK || virtualKey == VK_DELETE
					|| virtualKey == VK_RETURN || virtualKey == VK_ESCAPE || virtualKey == VK_SPACE
					|| virtualKey == VK_LEFT || virtualKey == VK_RIGHT || virtualKey == VK_UP || virtualKey == VK_DOWN
					|| virtualKey == VK_HOME || virtualKey == VK_END || virtualKey == VK_PRIOR || virtualKey == VK_NEXT))
					break;
			}
			LPARAM flags = 1 | ((LPARAM)event.key.scancode << 16);
			if (event.key.repeat) flags |= (1 << 30);
			if (!down) flags |= (1 << 30) | ((LPARAM)1 << 31);
			bool alt = (event.key.mod & SDL_KMOD_ALT) != 0;
			UINT message = down ? (alt ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP);
			if (alt) flags |= (1 << 29);
			// Windows reports the generic key (VK_SHIFT / VK_CONTROL / VK_MENU) in messages; the sided one is in GetKeyState
			int generic = virtualKey;
			if (virtualKey == VK_LSHIFT || virtualKey == VK_RSHIFT) generic = VK_SHIFT;
			else if (virtualKey == VK_LCONTROL || virtualKey == VK_RCONTROL) generic = VK_CONTROL;
			else if (virtualKey == VK_LMENU || virtualKey == VK_RMENU) generic = VK_MENU;
			Post(window, message, (WPARAM)generic, flags);
			break;
		}
		case SDL_EVENT_TEXT_INPUT:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.text.windowID);
			sWindow* state = Find(window);
			if (state && state->compositionActive)
			{
				state->compositionActive = false;
				Post(window, WM_IME_ENDCOMPOSITION, 0, 0);
			}
			std::u16string text = NtlUtf8ToUtf16(event.text.text);
			for (char16_t unit : text)
				Post(window, WM_CHAR, (WPARAM)unit, 1);
			break;
		}
		case SDL_EVENT_TEXT_EDITING:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.edit.windowID);
			sWindow* state = Find(window);
			if (!state) break;
			if (!event.edit.text || !event.edit.text[0])
			{
				if (state->compositionActive)
				{
					state->compositionActive = false;
					Post(window, WM_IME_ENDCOMPOSITION, 0, 0);
				}
				break;
			}
			if (!state->compositionActive)
			{
				state->compositionActive = true;
				Post(window, WM_IME_STARTCOMPOSITION, 0, 0);
			}
			PostComposition(window, event.edit.text, event.edit.start);
			break;
		}
		case SDL_EVENT_MOUSE_MOTION:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.motion.windowID);
			sWindow* state = Find(window);
			if (!state) break;
			const float density = DensityOf(window);
			const float motionX = event.motion.xrel * density + state->relativeRemainderX;
			const float motionY = event.motion.yrel * density + state->relativeRemainderY;
			// Retain fractional movement without turning a stationary event into motion.
			const int deltaX = static_cast<int>(motionX);
			const int deltaY = static_cast<int>(motionY);
			state->relativeRemainderX = motionX - deltaX;
			state->relativeRemainderY = motionY - deltaY;
			int x, y;
			ClientPosition(window, event.motion.x, event.motion.y, &x, &y);
			// Snapshot each event's motion before the game dispatches the batch.
			const auto relative = static_cast<uintptr_t>(PackPoint(deltaX, deltaY)) << 32;
			Post(window, WM_MOUSEMOVE, g_mouseButtons | ModifierKeys(), PackPoint(x, y) | static_cast<LPARAM>(relative));
			break;
		}
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_BUTTON_UP:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.button.windowID);
			bool down = event.button.down;
			int x, y;
			ClientPosition(window, event.button.x, event.button.y, &x, &y);
			UINT message = 0;
			DWORD flag = 0;
			switch (event.button.button)
			{
			case SDL_BUTTON_LEFT:	message = down ? WM_LBUTTONDOWN : WM_LBUTTONUP;	flag = MK_LBUTTON; break;
			case SDL_BUTTON_RIGHT:	message = down ? WM_RBUTTONDOWN : WM_RBUTTONUP;	flag = MK_RBUTTON; break;
			case SDL_BUTTON_MIDDLE:	message = down ? WM_MBUTTONDOWN : WM_MBUTTONUP;	flag = MK_MBUTTON; break;
			default: return;
			}
			// A release after focus loss belongs to the drag already cancelled.
			if (!down && !(g_mouseButtons & flag))
				break;
			if (down) g_mouseButtons |= flag; else g_mouseButtons &= ~flag;
			Post(window, message, g_mouseButtons | ModifierKeys(), PackPoint(x, y));

			// WM_xBUTTONDBLCLK: a second press of the same button close in time and place
			if (down)
			{
				DWORD now = TickCount();
				bool doubleClick = g_lastClickButton == event.button.button && (now - g_lastClickTime) <= g_doubleClickTime
					&& std::abs(x - g_lastClickX) < 8 && std::abs(y - g_lastClickY) < 8;
				if (doubleClick)
				{
					UINT doubleMessage = event.button.button == SDL_BUTTON_LEFT ? WM_LBUTTONDBLCLK : (event.button.button == SDL_BUTTON_RIGHT ? WM_RBUTTONDBLCLK : WM_MBUTTONDBLCLK);
					Post(window, doubleMessage, g_mouseButtons | ModifierKeys(), PackPoint(x, y));
					g_lastClickButton = 0;
				}
				else
				{
					g_lastClickButton = event.button.button;
					g_lastClickTime = now;
					g_lastClickX = x; g_lastClickY = y;
				}
			}
			break;
		}
		case SDL_EVENT_MOUSE_WHEEL:
		{
			SDL_Window* window = SDL_GetWindowFromID(event.wheel.windowID);
			int x, y;
			ClientPosition(window, event.wheel.mouse_x, event.wheel.mouse_y, &x, &y);
			int delta = (int)std::lround(event.wheel.y * 120.0f);
			if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) delta = -delta;
			// WM_MOUSEWHEEL carries the position in screen coordinates
			POINT screen = {x, y};
			ClientToScreen(window, &screen);
			Post(window, WM_MOUSEWHEEL, ((WPARAM)(WORD)(short)delta << 16) | g_mouseButtons | ModifierKeys(), PackPoint(screen.x, screen.y));
			break;
		}
		case SDL_EVENT_DROP_FILE:
			break;
		default:
			break;
		}
	}

	// Development aid: OPENDBO_INPUT="<seconds>:click:<x>,<y>;<seconds>:key:<virtual key code>;..." replays mouse clicks and
	// keys the script holds down ("sec:hold:W,3" = W for 3 seconds), seen by DirectInput and GetAsyncKeyState like real ones
	std::map<int, std::chrono::steady_clock::time_point>& ScriptedHolds()
	{
		static std::map<int, std::chrono::steady_clock::time_point> holds;
		return holds;
	}

	bool ScriptedKeyHeld(SDL_Scancode scancode)
	{
		auto& holds = ScriptedHolds();
		auto found = holds.find((int)scancode);
		return found != holds.end() && std::chrono::steady_clock::now() < found->second;
	}

	// key presses (window coordinates in pixels) so a run can be driven without a person. Times are from the first call.
	void ReplayScriptedInput()
	{
		struct sStep { double seconds; std::string kind; int first; int second; bool done; std::string text; };
		static std::vector<sStep> steps;
		static bool parsed = false;
		static const auto start = std::chrono::steady_clock::now();
		if (!parsed)
		{
			parsed = true;
			if (const char* script = getenv("OPENDBO_INPUT"))
			{
				std::string text = script;
				size_t position = 0;
				while (position < text.size())
				{
					size_t end = text.find(';', position);
					if (end == std::string::npos) end = text.size();
					std::string item = text.substr(position, end - position);
					position = end + 1;
					size_t firstColon = item.find(':'), secondColon = item.find(':', firstColon + 1);
					if (firstColon == std::string::npos || secondColon == std::string::npos) continue;
					sStep step = { atof(item.substr(0, firstColon).c_str()), item.substr(firstColon + 1, secondColon - firstColon - 1), 0, 0, false, "" };
					std::string arguments = item.substr(secondColon + 1);
					step.text = arguments;
					step.first = atoi(arguments.c_str());
					size_t comma = arguments.find(',');
					if (comma != std::string::npos) step.second = atoi(arguments.c_str() + comma + 1);
					steps.push_back(step);
				}
			}
		}
		if (steps.empty() || g_windows.empty()) return;

		double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		HWND window = static_cast<HWND>(g_windows.begin()->first);
		SDL_Window* sdlWindow = static_cast<SDL_Window*>(window);

		// "sec:wheel:<clicks>" and "sec:rdrag:<dx>,<dy>" replay SDL events at the middle of the window.
		// The drag sends relative motion in 30 steps; dx and dy are in pixels.
		static int dragStepsLeft = 0;
		static float dragStepX = 0.0f, dragStepY = 0.0f;
		auto pushMouseEvent = [sdlWindow](SDL_EventType type, Uint8 button)
		{
			int width = 0, height = 0;
			SDL_GetWindowSize(sdlWindow, &width, &height);
			SDL_Event event;
			SDL_zero(event);
			event.type = type;
			if (type == SDL_EVENT_MOUSE_MOTION)
			{
				event.motion.windowID = SDL_GetWindowID(sdlWindow);
				event.motion.state = SDL_BUTTON_RMASK;
				event.motion.x = width / 2.0f;
				event.motion.y = height / 2.0f;
				event.motion.xrel = dragStepX;
				event.motion.yrel = dragStepY;
			}
			else
			{
				event.button.windowID = SDL_GetWindowID(sdlWindow);
				event.button.button = button;
				event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
				event.button.clicks = 1;
				event.button.x = width / 2.0f;
				event.button.y = height / 2.0f;
			}
			SDL_PushEvent(&event);
		};
		if (dragStepsLeft > 0)
		{
			pushMouseEvent(SDL_EVENT_MOUSE_MOTION, 0);
			if (--dragStepsLeft == 0)
			{
				pushMouseEvent(SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_RIGHT);
				fprintf(stderr, "[OpenDBO input] t=%.1f rdrag released\n", elapsed);
			}
			return;
		}

		for (sStep& step : steps)
		{
			if (step.done || elapsed < step.seconds) continue;
			step.done = true;
			fprintf(stderr, "[OpenDBO input] t=%.1f %s %d,%d\n", elapsed, step.kind.c_str(), step.first, step.second);
			if (step.kind == "move" || step.kind == "click")
			{
				Post(window, WM_MOUSEMOVE, 0, PackPoint(step.first, step.second));
				if (step.kind == "click")
				{
					Post(window, WM_LBUTTONDOWN, MK_LBUTTON, PackPoint(step.first, step.second));
					// the release comes with the next pump (a frame later), as a real click does
					steps.push_back({ elapsed + 0.12, "release", step.first, step.second, false, "" });
				}
			}
			else if (step.kind == "release")
				Post(window, WM_LBUTTONUP, 0, PackPoint(step.first, step.second));
			else if (step.kind == "hold")		// "sec:hold:W,3": the key (SDL name) is down for that many seconds
			{
				const size_t comma = step.text.find(',');
				SDL_Scancode scancode = SDL_GetScancodeFromName(step.text.substr(0, comma).c_str());
				const double seconds = comma == std::string::npos ? 1.0 : atof(step.text.c_str() + comma + 1);
				if (scancode != SDL_SCANCODE_UNKNOWN)
					ScriptedHolds()[(int)scancode] = std::chrono::steady_clock::now() + std::chrono::milliseconds((int)(seconds * 1000));
				// the game's key handling is message driven: key down now, key up when the time is over (letters and digits)
				const std::string name = step.text.substr(0, comma);
				if (name.size() == 1 && isalnum((unsigned char)name[0]))
				{
					const int virtualKey = toupper((unsigned char)name[0]);
					Post(window, WM_KEYDOWN, (WPARAM)virtualKey, 1);
					steps.push_back({ elapsed + seconds, "keyup", virtualKey, 0, false, "" });
				}
			}
			else if (step.kind == "keyup")
				Post(window, WM_KEYUP, (WPARAM)step.first, 1 | (1u << 30) | (1u << 31));
			else if (step.kind == "text")		// "sec:text:abc": the characters arrive as typed text (WM_CHAR)
			{
				for (char letter : step.text)
					Post(window, WM_CHAR, (WPARAM)(unsigned char)letter, 1);
			}
			else if (step.kind == "key")
			{
				Post(window, WM_KEYDOWN, (WPARAM)step.first, 1);
				Post(window, WM_KEYUP, (WPARAM)step.first, 1 | (1u << 30) | (1u << 31));
			}
			else if (step.kind == "wheel" || step.kind == "rdrag")
			{
				int width = 0, height = 0;
				SDL_GetWindowSize(sdlWindow, &width, &height);
				SDL_WarpMouseInWindow(sdlWindow, width / 2.0f, height / 2.0f);
				if (step.kind == "wheel")
				{
					float globalX = 0.0f, globalY = 0.0f;
					int windowX = 0, windowY = 0;
					SDL_GetGlobalMouseState(&globalX, &globalY);
					SDL_GetWindowPosition(sdlWindow, &windowX, &windowY);
					SDL_Event event;
					SDL_zero(event);
					event.type = SDL_EVENT_MOUSE_WHEEL;
					event.wheel.windowID = SDL_GetWindowID(sdlWindow);
					event.wheel.y = (float)step.first;
					event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
					event.wheel.mouse_x = globalX - windowX;
					event.wheel.mouse_y = globalY - windowY;
					SDL_PushEvent(&event);
				}
				else
				{
					pushMouseEvent(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_RIGHT);
					const float density = DensityOf(sdlWindow);
					dragStepsLeft = 30;
					dragStepX = step.first / density / dragStepsLeft;
					dragStepY = step.second / density / dragStepsLeft;
					fprintf(stderr, "[OpenDBO input] rdrag: focus %s, density %.1f\n", g_focus == sdlWindow ? "yes" : "no", density);
				}
			}
			break;		// one step per pump: steps are in time order and the game needs a frame between them
		}
	}

	void PumpSdl()
	{
		if (!g_sdlReady) return;
		ReplayScriptedInput();
		SDL_PumpEvents();
		SDL_Event event;
		while (SDL_PollEvent(&event))
			TranslateEvent(event);

		// timers
		auto now = std::chrono::steady_clock::now();
		for (sTimer& timer : g_timers)
		{
			if (now >= timer.next)
			{
				timer.next = now + std::chrono::milliseconds(timer.interval ? timer.interval : 1);
				Post(timer.window, WM_TIMER, timer.id, (LPARAM)timer.procedure);
			}
		}
	}

	bool TakeMessage(LPMSG out, HWND window, UINT min, UINT max, bool remove)
	{
		std::lock_guard<std::mutex> guard(g_queueLock);
		for (auto cursor = g_queue.begin(); cursor != g_queue.end(); ++cursor)
		{
			if (window && cursor->hwnd != window) continue;
			if (min != 0 || max != 0)
				if (cursor->message < min || cursor->message > max) continue;
			*out = *cursor;
			if (remove) g_queue.erase(cursor);
			return true;
		}
		return false;
	}

	SDL_Cursor* CursorFromHandle(HCURSOR handle)
	{
		sCursor* wrapper = reinterpret_cast<sCursor*>(handle);
		return wrapper ? wrapper->cursor : NULL;
	}
}

LONG NtlMacGetCompositionString(HWND window, DWORD index, LPVOID buffer, DWORD size)
{
	const sComposition* composition = g_dispatchComposition;
	if (!composition || composition->window != window) return IMM_ERROR_NODATA;
	if (index == GCS_CURSORPOS) return composition->caret;
	if (index != GCS_COMPSTR) return IMM_ERROR_NODATA;
	size_t bytes = composition->text.size() * sizeof(char16_t);
	if (!buffer || !size) return (LONG)bytes;
	bytes = std::min(bytes, (size_t)size - size % sizeof(char16_t));
	memcpy(buffer, composition->text.data(), bytes);
	return (LONG)bytes;
}

float NtlMacWindowPixelDensity(HWND window)
{
	const sWindow* state = Find(window);
	return state ? DensityOf(state->handle) : 1.0f;
}

bool NtlMacBeginRelativeMouse(HWND window)
{
	sWindow* state = Find(window);
	if (!state || !SDL_SetWindowRelativeMouseMode(state->handle, true))
		return false;

	state->relativeRemainderX = state->relativeRemainderY = 0.0f;
	return true;
}

void NtlMacEndRelativeMouse(HWND window, const POINT& pressPosition)
{
	sWindow* state = Find(window);
	if (!state) return;

	if (state->handle == g_focus && !state->minimized)
	{
		const float density = DensityOf(state->handle);
		SDL_WarpMouseInWindow(state->handle, pressPosition.x / density, pressPosition.y / density);
	}
	SDL_SetWindowRelativeMouseMode(state->handle, false);
	state->relativeRemainderX = state->relativeRemainderY = 0.0f;
}

void NtlMacCancelComposition(HWND window)
{
	if (sWindow* state = Find(window))
	{
		{
			std::lock_guard<std::mutex> guard(g_queueLock);
			for (auto cursor = g_queue.begin(); cursor != g_queue.end(); )
			{
				if (cursor->hwnd == window && (cursor->message == WM_IME_STARTCOMPOSITION
					|| cursor->message == WM_IME_COMPOSITION || cursor->message == WM_IME_ENDCOMPOSITION))
				{
					if (cursor->message == WM_IME_COMPOSITION) g_compositions.erase(cursor->wParam);
					cursor = g_queue.erase(cursor);
				}
				else ++cursor;
			}
		}
		if (state->compositionActive)
		{
			state->compositionActive = false;
			SDL_ClearComposition(state->handle);
		}
	}
}

void NtlMacSetTextInputArea(HWND window, int x, int y, int width, int height)
{
	static SDL_Window* lastWindow = NULL;
	static SDL_Rect lastArea = {};
	if (!Find(window)) return;
	SDL_Window* sdl = static_cast<SDL_Window*>(window);
	const float density = DensityOf(sdl);
	SDL_Rect area = { (int)std::lround(x / density), (int)std::lround(y / density),
		std::max(1, (int)std::lround(width / density)), std::max(1, (int)std::lround(height / density)) };
	if (sdl == lastWindow && area.x == lastArea.x && area.y == lastArea.y && area.w == lastArea.w && area.h == lastArea.h) return;
	lastWindow = sdl;
	lastArea = area;
	SDL_SetTextInputArea(sdl, &area, 0);
	static const bool trace = getenv("OPENDBO_TRACE") != NULL;
	if (trace) fprintf(stderr, "[OpenDBO ime] text input area %d,%d %dx%d (points)\n", area.x, area.y, area.w, area.h);
}

extern "C" {

//=============================================================================
// Classes and windows
//=============================================================================
ATOM RegisterClassA(const WNDCLASSA* windowClass)
{
	if (!windowClass || !windowClass->lpszClassName) return 0;
	sWindowClass entry;
	entry.procedure = windowClass->lpfnWndProc;
	entry.cursor = windowClass->hCursor;
	entry.icon = windowClass->hIcon;
	entry.style = windowClass->style;
	g_classes[windowClass->lpszClassName] = entry;
	return (ATOM)(g_classes.size() + 0xC000);
}

ATOM RegisterClassExA(const WNDCLASSEXA* windowClass)
{
	if (!windowClass || !windowClass->lpszClassName) return 0;
	WNDCLASSA plain = {};
	plain.style = windowClass->style;
	plain.lpfnWndProc = windowClass->lpfnWndProc;
	plain.hInstance = windowClass->hInstance;
	plain.hIcon = windowClass->hIcon;
	plain.hCursor = windowClass->hCursor;
	plain.lpszClassName = windowClass->lpszClassName;
	return RegisterClassA(&plain);
}

BOOL UnregisterClassA(LPCSTR className, HINSTANCE)
{
	return className && g_classes.erase(className) > 0;
}

HWND CreateWindowExA(DWORD exStyle, LPCSTR className, LPCSTR title, DWORD style, int x, int y, int width, int height,
	HWND parent, HMENU menu, HINSTANCE instance, LPVOID param)
{
	if (!EnsureSdl()) return NULL;

	SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN;
	if (style & WS_THICKFRAME) flags |= SDL_WINDOW_RESIZABLE;
	if (!(style & (WS_CAPTION | WS_POPUP)) || ((style & WS_POPUP) && !(style & WS_CAPTION))) flags |= SDL_WINDOW_BORDERLESS;
	if (style & WS_POPUP) flags |= SDL_WINDOW_BORDERLESS;

	// The size passed to CreateWindow includes the frame on Windows (AdjustWindowRect); here a frame is not counted.
	RECT frame = { 0, 0, 0, 0 };
	AdjustWindowRectEx(&frame, style, FALSE, exStyle);
	int clientWidth = width - (frame.right - frame.left);
	int clientHeight = height - (frame.bottom - frame.top);
	if (clientWidth <= 0) clientWidth = width > 0 ? width : 640;
	if (clientHeight <= 0) clientHeight = height > 0 ? height : 480;

	// Window sizes are in pixels for the game; SDL wants points. The density is known only after creation.
	SDL_Window* sdl = SDL_CreateWindow(title ? title : "", clientWidth, clientHeight, flags);
	if (!sdl) return NULL;
	float density = DensityOf(sdl);
	if (density != 1.0f) SDL_SetWindowSize(sdl, (int)std::lround(clientWidth / density), (int)std::lround(clientHeight / density));

	if (x != CW_USEDEFAULT && y != CW_USEDEFAULT)
		SDL_SetWindowPosition(sdl, (int)std::lround(x / density), (int)std::lround(y / density));
	else
		SDL_SetWindowPosition(sdl, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

	sWindow* state = new sWindow;
	state->handle = sdl;
	state->style = style;
	state->exStyle = exStyle;
	state->instance = instance;
	state->className = className ? className : "";
	auto registered = g_classes.find(state->className);
	if (registered != g_classes.end())
	{
		state->procedure = registered->second.procedure;
		state->cursor = registered->second.cursor;
	}
	g_windows[sdl] = state;

	CREATESTRUCTA create = {};
	create.lpCreateParams = param;
	create.hInstance = instance;
	create.style = style;
	create.lpszName = title;
	create.lpszClass = className;
	create.x = x; create.y = y; create.cx = width; create.cy = height;
	HWND handle = static_cast<HWND>(sdl);
	if (state->procedure)
	{
		if (state->procedure(handle, WM_NCCREATE, 0, (LPARAM)&create) == 0) { DestroyWindow(handle); return NULL; }
		if (state->procedure(handle, WM_CREATE, 0, (LPARAM)&create) == -1) { DestroyWindow(handle); return NULL; }
	}
	if (style & WS_VISIBLE) ShowWindow(handle, SW_SHOW);
	SDL_StartTextInput(sdl);
	return handle;
}

BOOL DestroyWindow(HWND window)
{
	sWindow* state = Find(window);
	if (!state) return FALSE;
	if (state->procedure)
	{
		state->procedure(window, WM_DESTROY, 0, 0);
		state->procedure(window, WM_NCDESTROY, 0, 0);
	}
	if (g_focus == window) g_focus = NULL;
	if (g_capture == window) g_capture = NULL;
	{
		std::lock_guard<std::mutex> guard(g_queueLock);
		for (auto cursor = g_compositions.begin(); cursor != g_compositions.end(); )
			if (cursor->second.window == window) cursor = g_compositions.erase(cursor);
			else ++cursor;
	}
	g_windows.erase(static_cast<SDL_Window*>(window));
	SDL_DestroyWindow(static_cast<SDL_Window*>(window));
	delete state;
	return TRUE;
}

BOOL IsWindow(HWND window) { return Find(window) != NULL; }
BOOL IsIconic(HWND window) { sWindow* state = Find(window); return state && state->minimized; }

BOOL ShowWindow(HWND window, int command)
{
	sWindow* state = Find(window);
	if (!state) return FALSE;
	SDL_Window* sdl = static_cast<SDL_Window*>(window);
	switch (command)
	{
	case SW_HIDE:		SDL_HideWindow(sdl); break;
	case SW_MINIMIZE:
	case SW_SHOWMINIMIZED:	SDL_MinimizeWindow(sdl); break;
	case SW_MAXIMIZE:	SDL_MaximizeWindow(sdl); break;
	case SW_RESTORE:	SDL_RestoreWindow(sdl); break;
	default:			SDL_ShowWindow(sdl); SDL_RaiseWindow(sdl); break;
	}
	return TRUE;
}

BOOL UpdateWindow(HWND) { return TRUE; }

BOOL SetWindowTextA(HWND window, LPCSTR text) { return SDL_SetWindowTitle(static_cast<SDL_Window*>(window), text ? text : ""); }

BOOL GetClientRect(HWND window, LPRECT rect)
{
	if (!rect) return FALSE;
	if (!Find(window)) { memset(rect, 0, sizeof(*rect)); return FALSE; }
	int width = 0, height = 0;
	SDL_GetWindowSizeInPixels(static_cast<SDL_Window*>(window), &width, &height);
	rect->left = 0; rect->top = 0; rect->right = width; rect->bottom = height;
	return TRUE;
}

BOOL GetWindowRect(HWND window, LPRECT rect)
{
	if (!rect) return FALSE;
	if (!Find(window)) { memset(rect, 0, sizeof(*rect)); return FALSE; }
	SDL_Window* sdl = static_cast<SDL_Window*>(window);
	float density = DensityOf(sdl);
	int x = 0, y = 0, width = 0, height = 0;
	SDL_GetWindowPosition(sdl, &x, &y);
	SDL_GetWindowSizeInPixels(sdl, &width, &height);
	rect->left = (LONG)std::lround(x * density); rect->top = (LONG)std::lround(y * density);
	rect->right = rect->left + width; rect->bottom = rect->top + height;
	return TRUE;
}

BOOL ClientToScreen(HWND window, LPPOINT point)
{
	RECT rect;
	if (!point || !GetWindowRect(window, &rect)) return FALSE;
	point->x += rect.left; point->y += rect.top;
	return TRUE;
}

BOOL ScreenToClient(HWND window, LPPOINT point)
{
	RECT rect;
	if (!point || !GetWindowRect(window, &rect)) return FALSE;
	point->x -= rect.left; point->y -= rect.top;
	return TRUE;
}

BOOL MoveWindow(HWND window, int x, int y, int width, int height, BOOL)
{
	return SetWindowPos(window, NULL, x, y, width, height, 0);
}

BOOL SetWindowPos(HWND window, HWND, int x, int y, int width, int height, UINT flags)
{
	sWindow* state = Find(window);
	if (!state) return FALSE;
	SDL_Window* sdl = static_cast<SDL_Window*>(window);
	float density = DensityOf(sdl);
	if (!(flags & SWP_NOSIZE))
	{
		// width/height are of the whole window including the frame, which does not count here
		RECT frame = { 0, 0, 0, 0 };
		AdjustWindowRectEx(&frame, state->style, FALSE, state->exStyle);
		int clientWidth = std::max(1, width - (int)(frame.right - frame.left));
		int clientHeight = std::max(1, height - (int)(frame.bottom - frame.top));
		SDL_SetWindowSize(sdl, (int)std::lround(clientWidth / density), (int)std::lround(clientHeight / density));
	}
	if (!(flags & SWP_NOMOVE))
		SDL_SetWindowPosition(sdl, (int)std::lround(x / density), (int)std::lround(y / density));
	if (flags & SWP_SHOWWINDOW) SDL_ShowWindow(sdl);
	if (flags & SWP_HIDEWINDOW) SDL_HideWindow(sdl);
	return TRUE;
}

BOOL AdjustWindowRect(LPRECT rect, DWORD style, BOOL menu) { return AdjustWindowRectEx(rect, style, menu, 0); }

BOOL AdjustWindowRectEx(LPRECT rect, DWORD style, BOOL, DWORD)
{
	if (!rect) return FALSE;
	// macOS draws the title bar outside the content area: the client area is the window, nothing is added.
	(void)style;
	return TRUE;
}

LONG_PTR GetWindowLongPtrA(HWND window, int index)
{
	sWindow* state = Find(window);
	if (!state) return 0;
	switch (index)
	{
	case GWL_STYLE:		return (LONG_PTR)state->style;
	case GWL_EXSTYLE:	return (LONG_PTR)state->exStyle;
	case GWL_WNDPROC:	return (LONG_PTR)state->procedure;
	case GWL_USERDATA:	return state->userData;
	case GWL_HINSTANCE:	return (LONG_PTR)state->instance;
	default:			return 0;
	}
}

LONG_PTR SetWindowLongPtrA(HWND window, int index, LONG_PTR value)
{
	sWindow* state = Find(window);
	if (!state) return 0;
	LONG_PTR previous = GetWindowLongPtrA(window, index);
	switch (index)
	{
	case GWL_STYLE:
		state->style = (DWORD)value;
		SDL_SetWindowBordered(static_cast<SDL_Window*>(window), (value & WS_CAPTION) != 0 && !(value & WS_POPUP));
		SDL_SetWindowResizable(static_cast<SDL_Window*>(window), (value & WS_THICKFRAME) != 0);
		break;
	case GWL_EXSTYLE:	state->exStyle = (DWORD)value; break;
	case GWL_WNDPROC:	state->procedure = (WNDPROC)value; break;
	case GWL_USERDATA:	state->userData = value; break;
	default: break;
	}
	return previous;
}

LONG GetWindowLongA(HWND window, int index) { return (LONG)GetWindowLongPtrA(window, index); }
LONG SetWindowLongA(HWND window, int index, LONG value) { return (LONG)SetWindowLongPtrA(window, index, value); }

//=============================================================================
// Messages
//=============================================================================
LRESULT DefWindowProcA(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	switch (message)
	{
	case WM_NCCREATE:	return TRUE;
	case WM_CLOSE:		DestroyWindow(window); return 0;
	case WM_DESTROY:	if (g_windows.size() <= 1) PostQuitMessage(0); return 0;
	case WM_SETCURSOR:
		if (sWindow* state = Find(window))
			if (state->cursor) SetCursor(state->cursor);
		return TRUE;
	default:			return 0;
	}
}

LRESULT CallWindowProcA(WNDPROC procedure, HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	return procedure ? procedure(window, message, wparam, lparam) : DefWindowProcA(window, message, wparam, lparam);
}

LRESULT SendMessageA(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	sWindow* state = Find(window);
	if (!state) return 0;
	return state->procedure ? state->procedure(window, message, wparam, lparam) : DefWindowProcA(window, message, wparam, lparam);
}

BOOL PostMessageA(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
	Post(window, message, wparam, lparam);
	return TRUE;
}

void PostQuitMessage(int exitCode) { g_quitPosted = true; g_quitCode = exitCode; }

BOOL PeekMessageA(LPMSG message, HWND window, UINT min, UINT max, UINT remove)
{
	PumpSdl();

	// OPENDBO_TRACE=1: print how often the game loop asks for messages (about once per frame when nothing is pending).
	static const bool trace = getenv("OPENDBO_TRACE") != NULL;
	if (trace)
	{
		static auto last = std::chrono::steady_clock::now();
		static int calls = 0, delivered = 0;
		++calls;
		auto now = std::chrono::steady_clock::now();
		if (now - last >= std::chrono::seconds(2))
		{
			fprintf(stderr, "[OpenDBO] message pump: %d peeks / 2 s, windows=%zu focus=%p\n", calls, g_windows.size(), (void*)g_focus);
			calls = 0; last = now;
		}
	}
	if (g_quitPosted && (window == NULL))
	{
		bool pending = false;
		{
			std::lock_guard<std::mutex> guard(g_queueLock);
			pending = !g_queue.empty();
		}
		if (!pending)
		{
			memset(message, 0, sizeof(*message));
			message->message = WM_QUIT;
			message->wParam = (WPARAM)g_quitCode;
			if (remove & PM_REMOVE) g_quitPosted = false;
			return TRUE;
		}
	}
	return TakeMessage(message, window, min, max, (remove & PM_REMOVE) != 0);
}

BOOL GetMessageA(LPMSG message, HWND window, UINT min, UINT max)
{
	for (;;)
	{
		if (PeekMessageA(message, window, min, max, PM_REMOVE))
			return message->message != WM_QUIT;
		SDL_WaitEventTimeout(NULL, 5);
	}
}

BOOL TranslateMessage(const MSG*) { return TRUE; }	// WM_CHAR comes straight from SDL text input

LRESULT DispatchMessageA(const MSG* message)
{
	if (!message) return 0;
	if (message->message == WM_TIMER && message->lParam)
	{
		typedef void (CALLBACK *TIMERPROC_C)(HWND, UINT, UINT_PTR, DWORD);
		((TIMERPROC_C)message->lParam)(message->hwnd, WM_TIMER, message->wParam, TickCount());
		return 0;
	}
	sWindow* state = Find(message->hwnd);
	if (!state) return 0;
	sComposition composition = {};
	bool hasComposition = false;
	if (message->message == WM_IME_COMPOSITION)
	{
		std::lock_guard<std::mutex> guard(g_queueLock);
		auto found = g_compositions.find(message->wParam);
		if (found != g_compositions.end() && found->second.window == message->hwnd)
		{
			composition = std::move(found->second);
			g_compositions.erase(found);
			hasComposition = true;
		}
	}
	const sComposition* previous = g_dispatchComposition;
	if (hasComposition) g_dispatchComposition = &composition;
	LRESULT result = state->procedure ? state->procedure(message->hwnd, message->message, message->wParam, message->lParam)
									 : DefWindowProcA(message->hwnd, message->message, message->wParam, message->lParam);
	g_dispatchComposition = previous;
	return result;
}

UINT_PTR SetTimer(HWND window, UINT_PTR id, UINT elapse, void* procedure)
{
	for (sTimer& timer : g_timers)
		if (timer.window == window && timer.id == id)
		{
			timer.interval = elapse; timer.procedure = procedure;
			timer.next = std::chrono::steady_clock::now() + std::chrono::milliseconds(elapse);
			return id;
		}
	static UINT_PTR nextId = 1;
	if (!window) id = nextId++;
	g_timers.push_back({ window, id, elapse, procedure, std::chrono::steady_clock::now() + std::chrono::milliseconds(elapse) });
	return id;
}

BOOL KillTimer(HWND window, UINT_PTR id)
{
	for (size_t index = 0; index < g_timers.size(); ++index)
		if (g_timers[index].window == window && g_timers[index].id == id) { g_timers.erase(g_timers.begin() + index); return TRUE; }
	return FALSE;
}

//=============================================================================
// Focus, capture, cursor
//=============================================================================
HWND GetFocus(void) { return g_focus; }
HWND SetFocus(HWND window) { HWND previous = g_focus; if (Find(window)) { SDL_RaiseWindow(static_cast<SDL_Window*>(window)); g_focus = static_cast<SDL_Window*>(window); } return previous; }
HWND GetActiveWindow(void) { return g_focus; }
HWND GetForegroundWindow(void) { return g_focus; }
BOOL SetForegroundWindow(HWND window) { if (!Find(window)) return FALSE; SDL_RaiseWindow(static_cast<SDL_Window*>(window)); return TRUE; }
HWND GetDesktopWindow(void) { return NULL; }

HWND SetCapture(HWND window)
{
	HWND previous = g_capture;
	if (Find(window)) { g_capture = static_cast<SDL_Window*>(window); SDL_CaptureMouse(true); }
	return previous;
}

BOOL ReleaseCapture(void) { g_capture = NULL; SDL_CaptureMouse(false); return TRUE; }

BOOL GetCursorPos(LPPOINT point)
{
	if (!point || !g_sdlReady) return FALSE;
	float x = 0, y = 0;
	SDL_GetGlobalMouseState(&x, &y);
	float density = 1.0f;
	if (g_focus) density = DensityOf(g_focus);
	point->x = (LONG)std::lround(x * density);
	point->y = (LONG)std::lround(y * density);
	return TRUE;
}

BOOL SetCursorPos(int x, int y)
{
	if (!g_sdlReady) return FALSE;
	SDL_Window* window = g_focus ? g_focus : g_mouseWindow;
	float density = window ? DensityOf(window) : 1.0f;
	SDL_WarpMouseGlobal(x / density, y / density);
	return TRUE;
}

int ShowCursor(BOOL show)
{
	g_cursorVisibleCount += show ? 1 : -1;
	if (g_cursorVisibleCount >= 0) SDL_ShowCursor(); else SDL_HideCursor();
	return g_cursorVisibleCount;
}

BOOL ClipCursor(const RECT* rect)
{
	g_clipActive = rect != NULL;
	if (rect) g_clipRect = *rect;
	if (g_focus)
	{
		if (rect)
		{
			float density = DensityOf(g_focus);
			int windowX = 0, windowY = 0;
			SDL_GetWindowPosition(g_focus, &windowX, &windowY);
			SDL_Rect area = { (int)std::lround(rect->left / density) - windowX, (int)std::lround(rect->top / density) - windowY,
				(int)std::lround((rect->right - rect->left) / density), (int)std::lround((rect->bottom - rect->top) / density) };
			SDL_SetWindowMouseRect(g_focus, &area);
		}
		else
			SDL_SetWindowMouseRect(g_focus, NULL);
	}
	return TRUE;
}

HCURSOR SetCursor(HCURSOR cursor)
{
	HCURSOR previous = g_currentCursor;
	g_currentCursor = cursor;
	if (SDL_Cursor* native = CursorFromHandle(cursor)) SDL_SetCursor(native);
	return previous;
}

HCURSOR LoadCursorA(HINSTANCE, LPCSTR name)
{
	if (!EnsureSdl()) return NULL;
	int id = (int)(uintptr_t)name;
	if (id > 0xFFFF) return NULL;		// a named resource: none in the game
	auto found = g_systemCursors.find(id);
	if (found != g_systemCursors.end()) return reinterpret_cast<HCURSOR>(found->second);
	SDL_SystemCursor system = SDL_SYSTEM_CURSOR_DEFAULT;
	switch (id)
	{
	case 32513: system = SDL_SYSTEM_CURSOR_TEXT; break;
	case 32514: system = SDL_SYSTEM_CURSOR_WAIT; break;
	case 32515: system = SDL_SYSTEM_CURSOR_CROSSHAIR; break;
	case 32642: system = SDL_SYSTEM_CURSOR_NWSE_RESIZE; break;
	case 32643: system = SDL_SYSTEM_CURSOR_NESW_RESIZE; break;
	case 32644: system = SDL_SYSTEM_CURSOR_EW_RESIZE; break;
	case 32645: system = SDL_SYSTEM_CURSOR_NS_RESIZE; break;
	case 32646: system = SDL_SYSTEM_CURSOR_MOVE; break;
	case 32648: system = SDL_SYSTEM_CURSOR_NOT_ALLOWED; break;
	case 32649:
	case 32651: system = SDL_SYSTEM_CURSOR_POINTER; break;
	default: break;
	}
	sCursor* wrapper = new sCursor;
	wrapper->cursor = SDL_CreateSystemCursor(system);
	g_systemCursors[id] = wrapper;
	return reinterpret_cast<HCURSOR>(wrapper);
}

extern "C++" {
// .cur: an icon directory whose images are DIBs (or PNGs) with an AND mask; the hot spot is in the directory entry.
HCURSOR LoadCursorFromFileA(LPCSTR fileName)
{
	if (!EnsureSdl() || !fileName) return NULL;
	std::string path = fileName;
	for (char& character : path) if (character == '\\') character = '/';
	size_t size = 0;
	void* data = SDL_LoadFile(path.c_str(), &size);
	if (!data)
	{
		// the game's folders are not always spelled the way the files are
		return NULL;
	}
	const uint8_t* bytes = static_cast<const uint8_t*>(data);
	auto read16 = [&](size_t offset) { return (uint32_t)(bytes[offset] | (bytes[offset + 1] << 8)); };
	auto read32 = [&](size_t offset) { return (uint32_t)(bytes[offset] | (bytes[offset + 1] << 8) | (bytes[offset + 2] << 16) | ((uint32_t)bytes[offset + 3] << 24)); };

	HCURSOR result = NULL;
	if (size >= 22 && read16(2) == 2 && read16(4) >= 1)
	{
		int hotX = (int)read16(10), hotY = (int)read16(12);
		uint32_t imageSize = read32(14), imageOffset = read32(18);
		if (imageOffset + imageSize <= size && imageOffset + 40 <= size)
		{
			const uint8_t* image = bytes + imageOffset;
			uint32_t headerSize = read32(imageOffset);
			int width = (int)read32(imageOffset + 4);
			int height = (int)read32(imageOffset + 8) / 2;			// the DIB height covers the colour image and the mask
			int bits = (int)read16(imageOffset + 14);
			if (headerSize >= 40 && bits == 32 && width > 0 && height > 0)
			{
				SDL_Surface* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_BGRA32);
				if (surface)
				{
					for (int row = 0; row < height; ++row)
						memcpy(static_cast<uint8_t*>(surface->pixels) + (size_t)row * surface->pitch, image + headerSize + (size_t)(height - 1 - row) * width * 4, (size_t)width * 4);
					sCursor* wrapper = new sCursor;
					wrapper->cursor = SDL_CreateColorCursor(surface, hotX, hotY);
					SDL_DestroySurface(surface);
					if (wrapper->cursor) result = reinterpret_cast<HCURSOR>(wrapper); else delete wrapper;
				}
			}
			else if (headerSize >= 40 && (bits == 8 || bits == 24 || bits == 4 || bits == 1) && width > 0 && height > 0)
			{
				// palette / 24-bit image with an AND mask: expand to BGRA
				uint32_t paletteCount = bits <= 8 ? (read32(imageOffset + 32) ? read32(imageOffset + 32) : (1u << bits)) : 0;
				const uint8_t* palette = image + headerSize;
				const uint8_t* pixels = palette + paletteCount * 4;
				size_t rowBytes = (((size_t)width * bits + 31) / 32) * 4;
				const uint8_t* mask = pixels + rowBytes * height;
				size_t maskRowBytes = (((size_t)width + 31) / 32) * 4;
				SDL_Surface* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_BGRA32);
				if (surface)
				{
					for (int row = 0; row < height; ++row)
					{
						int sourceRow = height - 1 - row;
						uint8_t* out = static_cast<uint8_t*>(surface->pixels) + (size_t)row * surface->pitch;
						for (int column = 0; column < width; ++column)
						{
							uint8_t blue, green, red;
							if (bits == 24) { const uint8_t* source = pixels + rowBytes * sourceRow + column * 3; blue = source[0]; green = source[1]; red = source[2]; }
							else
							{
								uint32_t index = bits == 8 ? pixels[rowBytes * sourceRow + column]
									: (bits == 4 ? ((pixels[rowBytes * sourceRow + column / 2] >> ((column & 1) ? 0 : 4)) & 0xF) : ((pixels[rowBytes * sourceRow + column / 8] >> (7 - (column & 7))) & 1));
								blue = palette[index * 4]; green = palette[index * 4 + 1]; red = palette[index * 4 + 2];
							}
							bool transparent = (mask[maskRowBytes * sourceRow + column / 8] >> (7 - (column & 7))) & 1;
							out[column * 4] = blue; out[column * 4 + 1] = green; out[column * 4 + 2] = red; out[column * 4 + 3] = transparent ? 0 : 255;
						}
					}
					sCursor* wrapper = new sCursor;
					wrapper->cursor = SDL_CreateColorCursor(surface, hotX, hotY);
					SDL_DestroySurface(surface);
					if (wrapper->cursor) result = reinterpret_cast<HCURSOR>(wrapper); else delete wrapper;
				}
			}
		}
	}
	SDL_free(data);
	if (!result)
		return LoadCursorA(NULL, MAKEINTRESOURCE(32512));		// an animated cursor (.ani) or an unknown format: the arrow
	return result;
}

} // extern "C++"

HICON LoadIconA(HINSTANCE, LPCSTR) { return NULL; }
HMENU GetMenu(HWND) { return NULL; }
BOOL IsWindowVisible(HWND window) { return Find(window) && !(SDL_GetWindowFlags(static_cast<SDL_Window*>(window)) & SDL_WINDOW_HIDDEN) && !IsIconic(window); }
HACCEL LoadAcceleratorsA(HINSTANCE, LPCSTR) { return (HACCEL)(intptr_t)1; }
HINSTANCE GetModuleHandleA(LPCSTR) { return (HINSTANCE)(intptr_t)1; }
HDC GetDC(HWND) { return CreateCompatibleDC(NULL); }
int ReleaseDC(HWND, HDC context) { DeleteDC(context); return 1; }

//=============================================================================
// Keyboard state
//=============================================================================
SHORT GetKeyState(int virtualKey)
{
	if (!g_sdlReady) return 0;
	SHORT state = GetAsyncKeyState(virtualKey) & 0x8000;
	switch (virtualKey)
	{
	case VK_CAPITAL: if (SDL_GetModState() & SDL_KMOD_CAPS) state |= 1; break;
	case VK_NUMLOCK: if (SDL_GetModState() & SDL_KMOD_NUM) state |= 1; break;
	case VK_SCROLL: if (SDL_GetModState() & SDL_KMOD_SCROLL) state |= 1; break;
	}
	return state;
}

SHORT GetAsyncKeyState(int virtualKey)
{
	if (!g_sdlReady) return 0;
	switch (virtualKey)
	{
	case VK_LBUTTON:	return (g_mouseButtons & MK_LBUTTON) ? (SHORT)0x8000 : 0;
	case VK_RBUTTON:	return (g_mouseButtons & MK_RBUTTON) ? (SHORT)0x8000 : 0;
	case VK_MBUTTON:	return (g_mouseButtons & MK_MBUTTON) ? (SHORT)0x8000 : 0;
	default: break;
	}
	const bool* keys = SDL_GetKeyboardState(NULL);
	auto down = [&](SDL_Scancode scancode) { return keys[scancode]; };
	if (virtualKey == VK_SHIFT)		return (down(SDL_SCANCODE_LSHIFT) || down(SDL_SCANCODE_RSHIFT)) ? (SHORT)0x8000 : 0;
	if (virtualKey == VK_CONTROL)	return (down(SDL_SCANCODE_LCTRL) || down(SDL_SCANCODE_RCTRL)) ? (SHORT)0x8000 : 0;
	if (virtualKey == VK_MENU)		return (down(SDL_SCANCODE_LALT) || down(SDL_SCANCODE_RALT)) ? (SHORT)0x8000 : 0;
	SDL_Scancode scancode = ScancodeFromVirtualKey(virtualKey);
	return (scancode != SDL_SCANCODE_UNKNOWN && (keys[scancode] || ScriptedKeyHeld(scancode))) ? (SHORT)0x8000 : 0;
}

extern "C++" BOOL GetKeyboardState(PBYTE keys)
{
	if (!keys) return FALSE;
	for (int virtualKey = 0; virtualKey < 256; ++virtualKey)
	{
		const WORD state = GetKeyState(virtualKey);
		keys[virtualKey] = ((state >> 8) & 0x80) | (state & 1);
	}
	return TRUE;
}

UINT MapVirtualKeyA(UINT code, UINT mapType)
{
	if (mapType == 2) return code;									// MAPVK_VSC_TO_VK_EX: not needed
	if (mapType == 0)												// MAPVK_VK_TO_VSC
	{
		SDL_Scancode scancode = ScancodeFromVirtualKey((int)code);
		return scancode == SDL_SCANCODE_UNKNOWN ? 0 : (UINT)scancode;
	}
	return 0;
}

//=============================================================================
// System information and display modes
//=============================================================================
int GetSystemMetrics(int index)
{
	if (EnsureSdl())
	{
		SDL_DisplayID display = SDL_GetPrimaryDisplay();
		const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display);
		float scale = SDL_GetDisplayContentScale(display);
		if (scale <= 0) scale = 1.0f;
		switch (index)
		{
		case SM_CXSCREEN:	return mode ? (int)std::lround(mode->w * mode->pixel_density) : 1920;
		case SM_CYSCREEN:	return mode ? (int)std::lround(mode->h * mode->pixel_density) : 1080;
		case SM_CMONITORS:	{ int count = 0; SDL_free(SDL_GetDisplays(&count)); return count > 0 ? count : 1; }
		default: break;
		}
	}
	switch (index)
	{
	case SM_CXSCREEN:	return 1920;
	case SM_CYSCREEN:	return 1080;
	case SM_CMONITORS:	return 1;
	default:			return 0;
	}
}

BOOL SystemParametersInfoA(UINT, UINT, PVOID, UINT) { return TRUE; }		// accessibility key settings: nothing to change

extern "C++" UINT GetDoubleClickTime(void) { return g_doubleClickTime; }
extern "C++" BOOL SetDoubleClickTime(UINT milliseconds) { g_doubleClickTime = milliseconds; return TRUE; }

BOOL EnumDisplaySettingsA(LPCSTR, DWORD modeNumber, DEVMODEA* devMode)
{
	if (!devMode || !EnsureSdl()) return FALSE;
	SDL_DisplayID display = SDL_GetPrimaryDisplay();
	memset(devMode, 0, sizeof(*devMode));
	devMode->dmSize = sizeof(*devMode);
	if (modeNumber == ENUM_CURRENT_SETTINGS)
	{
		const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display);
		if (!mode) return FALSE;
		devMode->dmPelsWidth = (DWORD)std::lround(mode->w * mode->pixel_density);
		devMode->dmPelsHeight = (DWORD)std::lround(mode->h * mode->pixel_density);
		devMode->dmBitsPerPel = 32;
		devMode->dmDisplayFrequency = (DWORD)std::lround(mode->refresh_rate);
		devMode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
		return TRUE;
	}
	int count = 0;
	SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &count);
	BOOL found = FALSE;
	if (modes && (int)modeNumber < count)
	{
		const SDL_DisplayMode* mode = modes[modeNumber];
		devMode->dmPelsWidth = (DWORD)std::lround(mode->w * mode->pixel_density);
		devMode->dmPelsHeight = (DWORD)std::lround(mode->h * mode->pixel_density);
		devMode->dmBitsPerPel = 32;
		devMode->dmDisplayFrequency = (DWORD)std::lround(mode->refresh_rate);
		devMode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
		found = TRUE;
	}
	SDL_free(modes);
	return found;
}

LONG ChangeDisplaySettingsA(DEVMODEA*, DWORD) { return DISP_CHANGE_SUCCESSFUL; }		// modes are chosen by the Vulkan swap chain / SDL fullscreen

HMONITOR MonitorFromWindow(HWND, DWORD) { return (HMONITOR)(intptr_t)1; }

BOOL GetMonitorInfoA(HMONITOR, LPMONITORINFO info)
{
	if (!info || !EnsureSdl()) return FALSE;
	SDL_Rect bounds = {}, usable = {};
	SDL_DisplayID display = SDL_GetPrimaryDisplay();
	SDL_GetDisplayBounds(display, &bounds);
	SDL_GetDisplayUsableBounds(display, &usable);
	float density = 1.0f;
	if (const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display)) density = mode->pixel_density;
	info->rcMonitor = { (LONG)std::lround(bounds.x * density), (LONG)std::lround(bounds.y * density), (LONG)std::lround((bounds.x + bounds.w) * density), (LONG)std::lround((bounds.y + bounds.h) * density) };
	info->rcWork = { (LONG)std::lround(usable.x * density), (LONG)std::lround(usable.y * density), (LONG)std::lround((usable.x + usable.w) * density), (LONG)std::lround((usable.y + usable.h) * density) };
	info->dwFlags = 1;
	return TRUE;
}

//=============================================================================
// RECT helpers
//=============================================================================
BOOL PtInRect(const RECT* rect, POINT point) { return rect && point.x >= rect->left && point.x < rect->right && point.y >= rect->top && point.y < rect->bottom; }
BOOL SetRect(LPRECT rect, int left, int top, int right, int bottom) { if (!rect) return FALSE; rect->left = left; rect->top = top; rect->right = right; rect->bottom = bottom; return TRUE; }
BOOL OffsetRect(LPRECT rect, int dx, int dy) { if (!rect) return FALSE; rect->left += dx; rect->right += dx; rect->top += dy; rect->bottom += dy; return TRUE; }
BOOL InflateRect(LPRECT rect, int dx, int dy) { if (!rect) return FALSE; rect->left -= dx; rect->right += dx; rect->top -= dy; rect->bottom += dy; return TRUE; }
BOOL IsRectEmpty(const RECT* rect) { return !rect || rect->right <= rect->left || rect->bottom <= rect->top; }
BOOL EqualRect(const RECT* first, const RECT* second) { return first && second && first->left == second->left && first->top == second->top && first->right == second->right && first->bottom == second->bottom; }
BOOL CopyRect(LPRECT destination, const RECT* source) { if (!destination || !source) return FALSE; *destination = *source; return TRUE; }
BOOL SetRectEmpty(LPRECT rect) { if (!rect) return FALSE; memset(rect, 0, sizeof(*rect)); return TRUE; }
BOOL IntersectRect(LPRECT destination, const RECT* first, const RECT* second)
{
	RECT result = { std::max(first->left, second->left), std::max(first->top, second->top), std::min(first->right, second->right), std::min(first->bottom, second->bottom) };
	if (result.right <= result.left || result.bottom <= result.top) { memset(destination, 0, sizeof(*destination)); return FALSE; }
	*destination = result;
	return TRUE;
}
BOOL UnionRect(LPRECT destination, const RECT* first, const RECT* second)
{
	if (IsRectEmpty(first)) { *destination = *second; return !IsRectEmpty(second); }
	if (IsRectEmpty(second)) { *destination = *first; return TRUE; }
	RECT result = { std::min(first->left, second->left), std::min(first->top, second->top), std::max(first->right, second->right), std::max(first->bottom, second->bottom) };
	*destination = result;
	return TRUE;
}

} // extern "C"

//=============================================================================
// DirectInput 8: one keyboard that fills the 256-entry "key down" array from SDL
//=============================================================================
const DIDATAFORMAT c_dfDIKeyboard = { sizeof(DIDATAFORMAT) };

namespace
{
	class CKeyboardDevice : public IDirectInputDevice8
	{
	public:
		HRESULT SetDataFormat(LPCDIDATAFORMAT) override { return S_OK; }
		HRESULT SetCooperativeLevel(HWND, DWORD) override { return S_OK; }
		HRESULT Acquire() override { return S_OK; }
		HRESULT Unacquire() override { return S_OK; }
		HRESULT GetDeviceState(DWORD size, LPVOID data) override
		{
			if (!data || size < 256) return E_INVALIDARG;
			memset(data, 0, size);
			if (!g_sdlReady) return S_OK;
			PumpSdl();
			const bool* keys = SDL_GetKeyboardState(NULL);
			BYTE* state = static_cast<BYTE*>(data);
			for (int dik = 1; dik < 256; ++dik)
			{
				SDL_Scancode scancode = ScancodeFromDik(dik);
				if (scancode != SDL_SCANCODE_UNKNOWN && (keys[scancode] || ScriptedKeyHeld(scancode))) state[dik] = 0x80;
			}
			return S_OK;
		}
		ULONG Release() override { delete this; return 0; }
	};

	class CDirectInput : public IDirectInput8
	{
	public:
		HRESULT CreateDevice(const GUID&, LPDIRECTINPUTDEVICE8* result, void*) override
		{
			if (!result) return E_POINTER;
			*result = new CKeyboardDevice;
			return S_OK;
		}
		ULONG Release() override { delete this; return 0; }
	};
}

HRESULT DirectInput8Create(HINSTANCE, DWORD, const GUID&, LPVOID* result, void*)
{
	if (!result) return E_POINTER;
	*result = new CDirectInput;
	return S_OK;
}

#endif // __APPLE__

extern "C" ULONG_PTR SetClassLongPtrA(HWND window, int index, LONG_PTR value)
{
	sWindow* state = Find(window);
	if (!state) return 0;
	ULONG_PTR previous = (ULONG_PTR)state->cursor;
	if (index == GCL_HCURSOR)
	{
		state->cursor = reinterpret_cast<HCURSOR>(value);
		if (state->cursor) SetCursor(state->cursor);
	}
	return previous;
}

//=============================================================================
// Global memory and the clipboard (text only): the chat box copies and pastes UTF-16 text
//=============================================================================
namespace
{
	struct sGlobalHeader { size_t size; size_t padding; };		// 16 bytes in front of the user data keep it aligned
	HGLOBAL g_pasteBlock = NULL;
}

HGLOBAL GlobalAlloc(UINT flags, size_t bytes)
{
	void* block = (flags & GMEM_ZEROINIT) ? calloc(1, sizeof(sGlobalHeader) + bytes) : malloc(sizeof(sGlobalHeader) + bytes);
	if (!block) return NULL;
	static_cast<sGlobalHeader*>(block)->size = bytes;
	return block;
}
LPVOID GlobalLock(HGLOBAL memory) { return memory ? static_cast<char*>(memory) + sizeof(sGlobalHeader) : NULL; }
BOOL GlobalUnlock(HGLOBAL) { return TRUE; }
HGLOBAL GlobalFree(HGLOBAL memory) { free(memory); return NULL; }
size_t GlobalSize(HGLOBAL memory) { return memory ? static_cast<sGlobalHeader*>(memory)->size : 0; }
HANDLE CreateWaitableTimerExW(void*, LPCWSTR, DWORD, DWORD) { return NULL; }

BOOL OpenClipboard(HWND) { return EnsureSdl(); }

BOOL CloseClipboard(void)
{
	if (g_pasteBlock) { GlobalFree(g_pasteBlock); g_pasteBlock = NULL; }
	return TRUE;
}

BOOL EmptyClipboard(void) { return TRUE; }

BOOL IsClipboardFormatAvailable(UINT format) { return (format == CF_UNICODETEXT || format == CF_TEXT) && g_sdlReady && SDL_HasClipboardText(); }

HANDLE SetClipboardData(UINT format, HANDLE memory)
{
	if (format != CF_UNICODETEXT || !memory) return NULL;
	const char16_t* text = static_cast<const char16_t*>(GlobalLock(memory));
	size_t capacity = GlobalSize(memory) / sizeof(char16_t);
	size_t length = 0;
	while (length < capacity && text[length]) ++length;
	SDL_SetClipboardText(NtlUtf16ToUtf8(text, length).c_str());
	return memory;				// the text is copied: the caller still owns (and frees) the block

}

HANDLE GetClipboardData(UINT format)
{
	if (format != CF_UNICODETEXT || !g_sdlReady) return NULL;
	char* utf8 = SDL_GetClipboardText();
	if (!utf8) return NULL;
	std::u16string text = NtlUtf8ToUtf16(utf8);
	SDL_free(utf8);
	if (g_pasteBlock) GlobalFree(g_pasteBlock);
	g_pasteBlock = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(char16_t));
	if (!g_pasteBlock) return NULL;
	memcpy(GlobalLock(g_pasteBlock), text.c_str(), (text.size() + 1) * sizeof(char16_t));
	return g_pasteBlock;
}

//=============================================================================
// MessageBox: the client reports fatal start-up errors with MB_OK boxes (game folder path too long, input device);
// a quiet line on stderr would leave a launched app vanishing without a word
//=============================================================================
int MessageBoxA(HWND, LPCSTR text, LPCSTR caption, UINT type)
{
	const char* title = caption ? caption : "OpenDBO";
	const char* message = text ? text : "";
	fprintf(stderr, "[%s] %s\n", title, message);

	// SDL hands an alert from another thread to the main thread, which may be the one waiting for the caller
	if (!pthread_main_np())
		return IDOK;

	SDL_MessageBoxFlags flags = SDL_MESSAGEBOX_INFORMATION;
	switch (type & 0xF0)
	{
	case MB_ICONERROR:		flags = SDL_MESSAGEBOX_ERROR;	break;
	case MB_ICONWARNING:	flags = SDL_MESSAGEBOX_WARNING;	break;
	}
	if (!SDL_ShowSimpleMessageBox(flags, title, message, NULL))
		fprintf(stderr, "MessageBox: %s\n", SDL_GetError());
	return IDOK;
}
