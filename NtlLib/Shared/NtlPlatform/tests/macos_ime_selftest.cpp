// Lightweight SDL event/Win32 message bridge test; no game or real window required.
#include "../NtlWindowMac.cpp"
#include <cassert>

namespace
{
	std::vector<std::u16string> observedText;
	std::vector<LONG> observedCarets;
	std::vector<UINT> observedMessages;
	std::u16string committedText;

	LRESULT CALLBACK TestWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM)
	{
		observedMessages.push_back(message);
		if (message == WM_CHAR) committedText.push_back((char16_t)wparam);
		if (message == WM_IME_COMPOSITION)
		{
			WCHAR buffer[32] = {};
			LONG bytes = NtlMacGetCompositionString(window, GCS_COMPSTR, buffer, sizeof(buffer) - sizeof(WCHAR));
			assert(bytes >= 0);
			observedText.emplace_back(buffer, bytes / sizeof(WCHAR));
			observedCarets.push_back(NtlMacGetCompositionString(window, GCS_CURSORPOS, NULL, 0));
		}
		return 0;
	}
}

int main()
{
	SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
	assert(EnsureSdl());
	SDL_Window* handle = SDL_CreateWindow("IME test", 32, 32, SDL_WINDOW_HIDDEN);
	assert(handle);
	sWindow state;
	state.handle = handle;
	state.procedure = TestWindowProc;
	g_windows[handle] = &state;

	PostComposition(handle, "A\xF0\x9F\x98\x80Z", 2);
	PostComposition(handle, "\xED\x95\x9C", -1);
	MSG first, second;
	assert(TakeMessage(&first, NULL, 0, 0, false));
	assert(TakeMessage(&first, NULL, 0, 0, true));
	assert(TakeMessage(&second, NULL, 0, 0, true));
	DispatchMessageA(&first);
	DispatchMessageA(&second);
	assert(observedText.size() == 2);
	assert(observedText[0] == u"A\U0001F600Z" && observedCarets[0] == 3);
	assert(observedText[1] == u"\uD55C" && observedCarets[1] == 1);
	assert(NtlMacGetCompositionString(handle, GCS_COMPSTR, NULL, 0) == IMM_ERROR_NODATA);

	Post(handle, WM_IME_STARTCOMPOSITION, 0, 0);
	PostComposition(handle, "preedit", 1);
	Post(handle, WM_IME_ENDCOMPOSITION, 0, 0);
	Post(handle, WM_CHAR, 'X', 1);
	NtlMacCancelComposition(handle);
	assert(g_compositions.empty());
	assert(TakeMessage(&first, NULL, 0, 0, true) && first.message == WM_CHAR && first.wParam == 'X');
	assert(!TakeMessage(&first, NULL, 0, 0, true));

	observedMessages.clear();
	SDL_Event event = {};
	event.type = SDL_EVENT_TEXT_EDITING;
	event.edit.windowID = SDL_GetWindowID(handle);
	event.edit.text = "\xE3\x81\x82";
	event.edit.start = 1;
	TranslateEvent(event);
	event = {};
	event.type = SDL_EVENT_KEY_DOWN;
	event.key.windowID = SDL_GetWindowID(handle);
	event.key.down = true;
	event.key.scancode = SDL_SCANCODE_RETURN;
	TranslateEvent(event);
	event = {};
	event.type = SDL_EVENT_TEXT_INPUT;
	event.text.windowID = SDL_GetWindowID(handle);
	event.text.text = "\xE3\x81\x82!";
	TranslateEvent(event);
	while (TakeMessage(&first, NULL, 0, 0, true)) DispatchMessageA(&first);
	assert((observedMessages == std::vector<UINT>{ WM_IME_STARTCOMPOSITION, WM_IME_COMPOSITION,
		WM_IME_ENDCOMPOSITION, WM_CHAR, WM_CHAR }));
	assert(committedText == u"\u3042!");
	assert(observedText.back() == u"\u3042" && observedCarets.back() == 1);

	observedMessages.clear();
	event = {};
	event.type = SDL_EVENT_TEXT_EDITING;
	event.edit.windowID = SDL_GetWindowID(handle);
	event.edit.text = "pending";
	TranslateEvent(event);
	event.edit.text = "";
	TranslateEvent(event);
	TranslateEvent(event);
	while (TakeMessage(&first, NULL, 0, 0, true)) DispatchMessageA(&first);
	assert((observedMessages == std::vector<UINT>{ WM_IME_STARTCOMPOSITION, WM_IME_COMPOSITION, WM_IME_ENDCOMPOSITION }));
	assert(committedText == u"\u3042!" && !state.compositionActive);

	observedMessages.clear();
	event.edit.text = "pending";
	TranslateEvent(event);
	event = {};
	event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
	event.window.windowID = SDL_GetWindowID(handle);
	TranslateEvent(event);
	while (TakeMessage(&first, NULL, 0, 0, true)) DispatchMessageA(&first);
	assert((observedMessages == std::vector<UINT>{ WM_IME_STARTCOMPOSITION, WM_IME_COMPOSITION,
		WM_IME_ENDCOMPOSITION, WM_KILLFOCUS, WM_ACTIVATE, WM_ACTIVATEAPP }));
	assert(committedText == u"\u3042!" && !state.compositionActive);

	// the candidate window follows the caret of the focused input box (client pixels -> window points)
	const float density = DensityOf(handle);
	NtlMacSetTextInputArea(handle, 100, 40, 2, 13);
	SDL_Rect area = {};
	int cursor = -1;
	assert(SDL_GetTextInputArea(handle, &area, &cursor));
	assert(area.x == (int)std::lround(100 / density) && area.y == (int)std::lround(40 / density));
	assert(area.w >= 1 && area.h == (int)std::lround(13 / density) && cursor == 0);

	g_windows.clear();
	SDL_DestroyWindow(handle);
	SDL_Quit();
}
