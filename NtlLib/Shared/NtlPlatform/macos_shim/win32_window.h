// The window-system surface of the macOS client port: handle types, window messages, virtual keys, window and input
// calls. Shared by C (RenderWare's Direct3D driver sets window styles and sizes) and C++ (the client). The calls
// have C linkage and are implemented once, on SDL3, in the platform layer (NtlWindowMac.cpp).
#pragma once

// ---- handles --------------------------------------------------------------------------------------------------
#define NTL_DECLARE_HANDLE(name)	struct name##__ { int unused; }; typedef struct name##__ *name
#ifndef HDC
NTL_DECLARE_HANDLE(HGLRC);
NTL_DECLARE_HANDLE(HBITMAP);
NTL_DECLARE_HANDLE(HBRUSH);
NTL_DECLARE_HANDLE(HPEN);
NTL_DECLARE_HANDLE(HFONT);
NTL_DECLARE_HANDLE(HICON);
NTL_DECLARE_HANDLE(HMENU);
NTL_DECLARE_HANDLE(HRGN);
NTL_DECLARE_HANDLE(HPALETTE);
NTL_DECLARE_HANDLE(HKL);
NTL_DECLARE_HANDLE(HIMC);
NTL_DECLARE_HANDLE(HACCEL);
typedef HICON		HCURSOR;
typedef void*		HGDIOBJ;
typedef void*		HGLOBAL;
#endif
typedef HANDLE		HEVENT;
typedef WORD		ATOM;

// ---- geometry -------------------------------------------------------------------------------------------------
// POINT, RECT and SIZE are DXVK's; only the aliases it leaves out are added here.
typedef POINT *PPOINT;
typedef struct tagPOINTS { SHORT x; SHORT y; } POINTS, *PPOINTS, *LPPOINTS;
typedef SIZE SIZEL;
typedef const RECT *LPCRECT;

// ---- messages -------------------------------------------------------------------------------------------------
typedef struct tagMSG
{
	HWND	hwnd;
	UINT	message;
	WPARAM	wParam;
	LPARAM	lParam;
	DWORD	time;
	POINT	pt;
} MSG, *PMSG, *LPMSG;

typedef LRESULT (CALLBACK *WNDPROC)(HWND, UINT, WPARAM, LPARAM);

typedef struct tagWNDCLASSA
{
	UINT		style;
	WNDPROC		lpfnWndProc;
	int			cbClsExtra;
	int			cbWndExtra;
	HINSTANCE	hInstance;
	HICON		hIcon;
	HCURSOR		hCursor;
	HBRUSH		hbrBackground;
	LPCSTR		lpszMenuName;
	LPCSTR		lpszClassName;
} WNDCLASSA, *PWNDCLASSA, *LPWNDCLASSA;
typedef WNDCLASSA WNDCLASS, *PWNDCLASS, *LPWNDCLASS;

typedef struct tagWNDCLASSEXA
{
	UINT		cbSize;
	UINT		style;
	WNDPROC		lpfnWndProc;
	int			cbClsExtra;
	int			cbWndExtra;
	HINSTANCE	hInstance;
	HICON		hIcon;
	HCURSOR		hCursor;
	HBRUSH		hbrBackground;
	LPCSTR		lpszMenuName;
	LPCSTR		lpszClassName;
	HICON		hIconSm;
} WNDCLASSEXA, *PWNDCLASSEXA, *LPWNDCLASSEXA;
typedef WNDCLASSEXA WNDCLASSEX, *PWNDCLASSEX, *LPWNDCLASSEX;

typedef struct tagMINMAXINFO
{
	POINT ptReserved;
	POINT ptMaxSize;
	POINT ptMaxPosition;
	POINT ptMinTrackSize;
	POINT ptMaxTrackSize;
} MINMAXINFO, *PMINMAXINFO, *LPMINMAXINFO;

typedef struct tagWINDOWPLACEMENT
{
	UINT	length;
	UINT	flags;
	UINT	showCmd;
	POINT	ptMinPosition;
	POINT	ptMaxPosition;
	RECT	rcNormalPosition;
} WINDOWPLACEMENT, *PWINDOWPLACEMENT, *LPWINDOWPLACEMENT;

typedef struct tagMONITORINFO
{
	DWORD cbSize;
	RECT rcMonitor;
	RECT rcWork;
	DWORD dwFlags;
} MONITORINFO, *LPMONITORINFO;

typedef struct _devicemodeA
{
	BYTE	dmDeviceName[32];
	WORD	dmSpecVersion;
	WORD	dmDriverVersion;
	WORD	dmSize;
	WORD	dmDriverExtra;
	DWORD	dmFields;
	int		dmPositionX;
	int		dmPositionY;
	DWORD	dmDisplayOrientation;
	DWORD	dmDisplayFixedOutput;
	short	dmColor;
	short	dmDuplex;
	short	dmYResolution;
	short	dmTTOption;
	short	dmCollate;
	BYTE	dmFormName[32];
	WORD	dmLogPixels;
	DWORD	dmBitsPerPel;
	DWORD	dmPelsWidth;
	DWORD	dmPelsHeight;
	DWORD	dmDisplayFlags;
	DWORD	dmDisplayFrequency;
} DEVMODEA, *PDEVMODEA, *LPDEVMODEA;
typedef DEVMODEA DEVMODE, *PDEVMODE, *LPDEVMODE;

// ---- window messages ------------------------------------------------------------------------------------------
#define WM_NULL				0x0000
#define WM_CREATE			0x0001
#define WM_DESTROY			0x0002
#define WM_MOVE				0x0003
#define WM_SIZE				0x0005
#define WM_ACTIVATE			0x0006
#define WM_SETFOCUS			0x0007
#define WM_KILLFOCUS		0x0008
#define WM_ENABLE			0x000A
#define WM_PAINT			0x000F
#define WM_CLOSE			0x0010
#define WM_QUIT				0x0012
#define WM_ERASEBKGND		0x0014
#define WM_SHOWWINDOW		0x0018
#define WM_ACTIVATEAPP		0x001C
#define WM_SETCURSOR		0x0020
#define WM_MOUSEACTIVATE	0x0021
#define WM_GETMINMAXINFO	0x0024
#define WM_COPYDATA			0x004A
#define WM_NCCREATE			0x0081
#define WM_NCDESTROY		0x0082
#define WM_NCHITTEST		0x0084
#define WM_NCACTIVATE		0x0086
#define WM_GETDLGCODE		0x0087
#define WM_NCLBUTTONDOWN	0x00A1
#define WM_INPUT			0x00FF
#define WM_KEYFIRST			0x0100
#define WM_KEYDOWN			0x0100
#define WM_KEYUP			0x0101
#define WM_CHAR				0x0102
#define WM_DEADCHAR			0x0103
#define WM_SYSKEYDOWN		0x0104
#define WM_SYSKEYUP			0x0105
#define WM_SYSCHAR			0x0106
#define WM_KEYLAST			0x0108
#define WM_IME_STARTCOMPOSITION	0x010D
#define WM_IME_ENDCOMPOSITION	0x010E
#define WM_IME_COMPOSITION	0x010F
#define WM_INITDIALOG		0x0110
#define WM_COMMAND			0x0111
#define WM_SYSCOMMAND		0x0112
#define WM_TIMER			0x0113
#define WM_HSCROLL			0x0114
#define WM_VSCROLL			0x0115
#define WM_MOUSEFIRST		0x0200
#define WM_MOUSEMOVE		0x0200
#define WM_LBUTTONDOWN		0x0201
#define WM_LBUTTONUP		0x0202
#define WM_LBUTTONDBLCLK	0x0203
#define WM_RBUTTONDOWN		0x0204
#define WM_RBUTTONUP		0x0205
#define WM_RBUTTONDBLCLK	0x0206
#define WM_MBUTTONDOWN		0x0207
#define WM_MBUTTONUP		0x0208
#define WM_MBUTTONDBLCLK	0x0209
#define WM_MOUSEWHEEL		0x020A
#define WM_XBUTTONDOWN		0x020B
#define WM_XBUTTONUP		0x020C
#define WM_MOUSELAST		0x020D
#define WM_SIZING			0x0214
#define WM_CAPTURECHANGED	0x0215
#define WM_MOVING			0x0216
#define WM_ENTERSIZEMOVE	0x0231
#define WM_EXITSIZEMOVE		0x0232
#define WM_MOUSEHOVER		0x02A1
#define WM_MOUSELEAVE		0x02A3
#define WM_IME_SETCONTEXT	0x0281
#define WM_IME_NOTIFY		0x0282
#define WM_IME_CHAR			0x0286
#define WM_USER				0x0400
#define WM_APP				0x8000
#define WM_DISPLAYCHANGE	0x007E
#define WM_POWERBROADCAST	0x0218
#define WM_DEVICECHANGE		0x0219
#define WM_SETTINGCHANGE	0x001A

#define WA_INACTIVE			0
#define WA_ACTIVE			1
#define WA_CLICKACTIVE		2
#define SIZE_RESTORED		0
#define SIZE_MINIMIZED		1
#define SIZE_MAXIMIZED		2
#define SC_SCREENSAVE		0xF140
#define SC_MONITORPOWER		0xF170
#define SC_KEYMENU			0xF100
#define SC_CLOSE			0xF060
#define HTCLIENT			1
#define PM_NOREMOVE			0x0000
#define PM_REMOVE			0x0001
#define MK_LBUTTON			0x0001
#define MK_RBUTTON			0x0002
#define MK_SHIFT			0x0004
#define MK_CONTROL			0x0008
#define MK_MBUTTON			0x0010
#define WHEEL_DELTA			120
#define SW_HIDE				0
#define SW_SHOWNORMAL		1
#define SW_SHOW				5
#define SW_MINIMIZE			6
#define SW_RESTORE			9
#define SW_SHOWDEFAULT		10
#define CS_VREDRAW			0x0001
#define CS_HREDRAW			0x0002
#define CS_DBLCLKS			0x0008
#define CW_USEDEFAULT		((int)0x80000000)
#define GWL_STYLE			(-16)
#define GWL_EXSTYLE			(-20)
#define GWL_WNDPROC			(-4)
#define GWLP_USERDATA		(-21)
#define GWL_USERDATA		(-21)
#define GWLP_WNDPROC		(-4)
#define GWLP_HINSTANCE		(-6)
#define GWL_HINSTANCE		(-6)

// window styles
#define WS_OVERLAPPED		0x00000000L
#define WS_POPUP			0x80000000L
#define WS_CHILD			0x40000000L
#define WS_MINIMIZE			0x20000000L
#define WS_VISIBLE			0x10000000L
#define WS_CLIPSIBLINGS		0x04000000L
#define WS_CLIPCHILDREN		0x02000000L
#define WS_MAXIMIZE			0x01000000L
#define WS_CAPTION			0x00C00000L
#define WS_BORDER			0x00800000L
#define WS_SYSMENU			0x00080000L
#define WS_THICKFRAME		0x00040000L
#define WS_MINIMIZEBOX		0x00020000L
#define WS_MAXIMIZEBOX		0x00010000L
#define WS_OVERLAPPEDWINDOW	(WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
#define WS_EX_TOPMOST		0x00000008L
#define WS_EX_TOOLWINDOW	0x00000080L
#define WS_EX_APPWINDOW		0x00040000L

// ---- virtual keys ---------------------------------------------------------------------------------------------
#define VK_LBUTTON		0x01
#define VK_RBUTTON		0x02
#define VK_CANCEL		0x03
#define VK_MBUTTON		0x04
#define VK_BACK			0x08
#define VK_TAB			0x09
#define VK_CLEAR		0x0C
#define VK_RETURN		0x0D
#define VK_SHIFT		0x10
#define VK_CONTROL		0x11
#define VK_MENU			0x12
#define VK_PAUSE		0x13
#define VK_CAPITAL		0x14
#define VK_KANA			0x15
#define VK_HANGUL		0x15
#define VK_HANJA		0x19
#define VK_KANJI		0x19
#define VK_ESCAPE		0x1B
#define VK_CONVERT		0x1C
#define VK_NONCONVERT	0x1D
#define VK_SPACE		0x20
#define VK_PRIOR		0x21
#define VK_NEXT			0x22
#define VK_END			0x23
#define VK_HOME			0x24
#define VK_LEFT			0x25
#define VK_UP			0x26
#define VK_RIGHT		0x27
#define VK_DOWN			0x28
#define VK_SELECT		0x29
#define VK_SNAPSHOT		0x2C
#define VK_INSERT		0x2D
#define VK_DELETE		0x2E
#define VK_LWIN			0x5B
#define VK_RWIN			0x5C
#define VK_NUMPAD0		0x60
#define VK_NUMPAD1		0x61
#define VK_NUMPAD2		0x62
#define VK_NUMPAD3		0x63
#define VK_NUMPAD4		0x64
#define VK_NUMPAD5		0x65
#define VK_NUMPAD6		0x66
#define VK_NUMPAD7		0x67
#define VK_NUMPAD8		0x68
#define VK_NUMPAD9		0x69
#define VK_MULTIPLY		0x6A
#define VK_ADD			0x6B
#define VK_SEPARATOR	0x6C
#define VK_SUBTRACT		0x6D
#define VK_DECIMAL		0x6E
#define VK_DIVIDE		0x6F
#define VK_F1			0x70
#define VK_F2			0x71
#define VK_F3			0x72
#define VK_F4			0x73
#define VK_F5			0x74
#define VK_F6			0x75
#define VK_F7			0x76
#define VK_F8			0x77
#define VK_F9			0x78
#define VK_F10			0x79
#define VK_F11			0x7A
#define VK_F12			0x7B
#define VK_NUMLOCK		0x90
#define VK_SCROLL		0x91
#define VK_LSHIFT		0xA0
#define VK_RSHIFT		0xA1
#define VK_LCONTROL		0xA2
#define VK_RCONTROL		0xA3
#define VK_LMENU		0xA4
#define VK_RMENU		0xA5
#define VK_PROCESSKEY	0xE5

// ---- windowsx.h helpers ---------------------------------------------------------------------------------------
#define GET_X_LPARAM(lp)			((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp)			((int)(short)HIWORD(lp))
#define GET_WHEEL_DELTA_WPARAM(wp)	((short)HIWORD(wp))
#define GET_KEYSTATE_WPARAM(wp)		(LOWORD(wp))
#define GET_XBUTTON_WPARAM(wp)		(HIWORD(wp))
#define MAKELPARAM(low, high)		((LPARAM)(DWORD)MAKELONG(low, high))
#define MAKEWPARAM(low, high)		((WPARAM)(DWORD)MAKELONG(low, high))
#define MAKELRESULT(low, high)		((LRESULT)(DWORD)MAKELONG(low, high))
#define GET_WM_COMMAND_ID(wp, lp)	LOWORD(wp)
#define MAKEINTRESOURCEA(i)			((LPSTR)((ULONG_PTR)((WORD)(i))))
#define MAKEINTRESOURCE				MAKEINTRESOURCEA
#define IDC_ARROW					MAKEINTRESOURCE(32512)
#define IDC_WAIT					MAKEINTRESOURCE(32514)
#define IDI_APPLICATION				MAKEINTRESOURCE(32512)
#define RGB(r, g, b)				((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(rgb)				((BYTE)(rgb))
#define GetGValue(rgb)				((BYTE)(((WORD)(rgb)) >> 8))
#define GetBValue(rgb)				((BYTE)((rgb) >> 16))

#define MB_OK				0x00000000L
#define MB_OKCANCEL			0x00000001L
#define MB_YESNO			0x00000004L
#define MB_ICONERROR		0x00000010L
#define MB_ICONQUESTION		0x00000020L
#define MB_ICONWARNING		0x00000030L
#define MB_ICONINFORMATION	0x00000040L
#define MB_TOPMOST			0x00040000L
#define IDOK				1
#define IDCANCEL			2
#define IDYES				6
#define IDNO				7

#ifdef __cplusplus
extern "C" {
#endif
// ---- window system calls (implemented on SDL3 in the platform layer) ------------------------------------------
BOOL		GetClientRect(HWND window, LPRECT rect);
BOOL		GetWindowRect(HWND window, LPRECT rect);
BOOL		ClientToScreen(HWND window, LPPOINT point);
BOOL		ScreenToClient(HWND window, LPPOINT point);
BOOL		GetCursorPos(LPPOINT point);
BOOL		SetCursorPos(int x, int y);
int			ShowCursor(BOOL show);
HCURSOR		SetCursor(HCURSOR cursor);
HCURSOR		LoadCursorA(HINSTANCE instance, LPCSTR name);
HICON		LoadIconA(HINSTANCE instance, LPCSTR name);
HWND		GetFocus(void);
HWND		SetFocus(HWND window);
HWND		GetActiveWindow(void);
HWND		GetForegroundWindow(void);
BOOL		SetForegroundWindow(HWND window);
HWND		GetDesktopWindow(void);
HWND		SetCapture(HWND window);
BOOL		ReleaseCapture(void);
BOOL		ClipCursor(const RECT* rect);
BOOL		ShowWindow(HWND window, int command);
BOOL		UpdateWindow(HWND window);
BOOL		DestroyWindow(HWND window);
BOOL		IsWindow(HWND window);
BOOL		IsIconic(HWND window);
BOOL		MoveWindow(HWND window, int x, int y, int width, int height, BOOL repaint);
BOOL		SetWindowPos(HWND window, HWND after, int x, int y, int width, int height, UINT flags);
BOOL		SetWindowTextA(HWND window, LPCSTR text);
BOOL		AdjustWindowRect(LPRECT rect, DWORD style, BOOL menu);
BOOL		AdjustWindowRectEx(LPRECT rect, DWORD style, BOOL menu, DWORD exStyle);
LONG_PTR	GetWindowLongPtrA(HWND window, int index);
LONG_PTR	SetWindowLongPtrA(HWND window, int index, LONG_PTR value);
LONG		GetWindowLongA(HWND window, int index);
LONG		SetWindowLongA(HWND window, int index, LONG value);
LRESULT		DefWindowProcA(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
LRESULT		CallWindowProcA(WNDPROC proc, HWND window, UINT message, WPARAM wparam, LPARAM lparam);
LRESULT		SendMessageA(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
BOOL		PostMessageA(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
void		PostQuitMessage(int exitCode);
BOOL		PeekMessageA(LPMSG message, HWND window, UINT min, UINT max, UINT remove);
BOOL		GetMessageA(LPMSG message, HWND window, UINT min, UINT max);
BOOL		TranslateMessage(const MSG* message);
LRESULT		DispatchMessageA(const MSG* message);
ATOM		RegisterClassA(const WNDCLASSA* windowClass);
ATOM		RegisterClassExA(const WNDCLASSEXA* windowClass);
BOOL		UnregisterClassA(LPCSTR className, HINSTANCE instance);
HWND		CreateWindowExA(DWORD exStyle, LPCSTR className, LPCSTR title, DWORD style, int x, int y, int width, int height,
							HWND parent, HMENU menu, HINSTANCE instance, LPVOID param);
#define CreateWindowA(className, title, style, x, y, width, height, parent, menu, instance, param) \
	CreateWindowExA(0, className, title, style, x, y, width, height, parent, menu, instance, param)
#ifndef __cplusplus
int			MessageBoxA(HWND window, LPCSTR text, LPCSTR caption, UINT type);	// C++ gets it from NtlPlatform
#endif
BOOL		SystemParametersInfoA(UINT action, UINT param, PVOID data, UINT flags);
int			GetSystemMetrics(int index);
SHORT		GetKeyState(int virtualKey);
SHORT		GetAsyncKeyState(int virtualKey);
UINT		MapVirtualKeyA(UINT code, UINT mapType);
UINT_PTR	SetTimer(HWND window, UINT_PTR id, UINT elapse, void* proc);
BOOL		KillTimer(HWND window, UINT_PTR id);
BOOL		EnumDisplaySettingsA(LPCSTR device, DWORD mode, DEVMODEA* devMode);
LONG		ChangeDisplaySettingsA(DEVMODEA* devMode, DWORD flags);
HMONITOR	MonitorFromWindow(HWND window, DWORD flags);
BOOL		GetMonitorInfoA(HMONITOR monitor, LPMONITORINFO info);
BOOL		PtInRect(const RECT* rect, POINT point);
BOOL		SetRect(LPRECT rect, int left, int top, int right, int bottom);
BOOL		OffsetRect(LPRECT rect, int dx, int dy);
BOOL		InflateRect(LPRECT rect, int dx, int dy);
BOOL		IntersectRect(LPRECT dest, const RECT* a, const RECT* b);
BOOL		UnionRect(LPRECT dest, const RECT* a, const RECT* b);
BOOL		IsRectEmpty(const RECT* rect);
BOOL		EqualRect(const RECT* a, const RECT* b);
BOOL		CopyRect(LPRECT dest, const RECT* source);
BOOL		SetRectEmpty(LPRECT rect);
HDC			GetDC(HWND window);
int			ReleaseDC(HWND window, HDC context);
int			GetDeviceCaps(HDC context, int index);
HINSTANCE	GetModuleHandleA(LPCSTR name);
#ifdef __cplusplus
}
#endif
#define LOGPIXELSX	88
#define LOGPIXELSY	90
#define SM_CXSCREEN	0
#define SM_CYSCREEN	1
#define SM_CXFRAME	32
#define SM_CYFRAME	33
#define SM_CYCAPTION 4
#define SM_CXSIZEFRAME 32
#define SM_CYSIZEFRAME 33
#define SM_CXBORDER	5
#define SM_CYBORDER	6
#define SM_CMONITORS 80
#define ENUM_CURRENT_SETTINGS ((DWORD)-1)

#define GetClientRectA GetClientRect
// ANSI aliases: the MultiByte projects. The Unicode projects (NtlGui, NtlFlasher) take the W names declared in win32_gdi.h.
#ifndef UNICODE
#define CreateWindowEx		CreateWindowExA
#define RegisterClass		RegisterClassA
#define RegisterClassEx		RegisterClassExA
#define UnregisterClass		UnregisterClassA
#define DefWindowProc		DefWindowProcA
#define CallWindowProc		CallWindowProcA
#define SendMessage			SendMessageA
#define PostMessage			PostMessageA
#define PeekMessage			PeekMessageA
#define GetMessage			GetMessageA
#define DispatchMessage		DispatchMessageA
#define MessageBox			MessageBoxA
#define SetWindowText		SetWindowTextA
#define LoadCursor			LoadCursorA
#define LoadIcon			LoadIconA
#define GetModuleHandle		GetModuleHandleA
#define SetWindowLongPtr	SetWindowLongPtrA
#define GetWindowLongPtr	GetWindowLongPtrA
#define SetWindowLong		SetWindowLongA
#define GetWindowLong		GetWindowLongA
#define SystemParametersInfo SystemParametersInfoA
#define MapVirtualKey		MapVirtualKeyA
#define EnumDisplaySettings	EnumDisplaySettingsA
#define ChangeDisplaySettings ChangeDisplaySettingsA
#define GetMonitorInfo		GetMonitorInfoA
#endif // !UNICODE

#define SWP_NOSIZE			0x0001
#define SWP_NOMOVE			0x0002
#define SWP_NOZORDER		0x0004
#define SWP_NOACTIVATE		0x0010
#define SWP_SHOWWINDOW		0x0040
#define HWND_TOP			((HWND)0)
#define HWND_TOPMOST		((HWND)-1)
#define HWND_NOTOPMOST		((HWND)-2)
#define SWP_FRAMECHANGED	0x0020
#define SWP_NOREDRAW		0x0008
#define SWP_HIDEWINDOW		0x0080

#define IDC_IBEAM		MAKEINTRESOURCE(32513)
#define IDC_WAIT		MAKEINTRESOURCE(32514)
#define IDC_CROSS		MAKEINTRESOURCE(32515)
#define IDC_UPARROW		MAKEINTRESOURCE(32516)
#define IDC_SIZE		MAKEINTRESOURCE(32640)
#define IDC_ICON		MAKEINTRESOURCE(32641)
#define IDC_SIZENWSE	MAKEINTRESOURCE(32642)
#define IDC_SIZENESW	MAKEINTRESOURCE(32643)
#define IDC_SIZEWE		MAKEINTRESOURCE(32644)
#define IDC_SIZENS		MAKEINTRESOURCE(32645)
#define IDC_SIZEALL		MAKEINTRESOURCE(32646)
#define IDC_NO			MAKEINTRESOURCE(32648)
#define IDC_HAND		MAKEINTRESOURCE(32649)
#define IDC_APPSTARTING	MAKEINTRESOURCE(32650)
#define IDC_HELP		MAKEINTRESOURCE(32651)
#if !defined(UNICODE) || !defined(__cplusplus)
#define CreateWindow	CreateWindowA
#endif
#ifdef __cplusplus
extern "C" {
#endif
HACCEL		LoadAcceleratorsA(HINSTANCE instance, LPCSTR name);
#ifdef __cplusplus
}
#endif
#ifndef UNICODE
#define LoadAccelerators	LoadAcceleratorsA
#endif

#define SW_SHOWMINIMIZED	2
#define SW_SHOWMAXIMIZED	3
#define SW_MAXIMIZE			3
#define DM_BITSPERPEL		0x00040000
#define DM_PELSWIDTH		0x00080000
#define DM_PELSHEIGHT		0x00100000
#define DM_DISPLAYFREQUENCY	0x00400000
#define DISP_CHANGE_SUCCESSFUL	0
#define DISP_CHANGE_FAILED		(-1)
#define CDS_FULLSCREEN		0x00000004

typedef struct tagCREATESTRUCTA
{
	LPVOID		lpCreateParams;
	HINSTANCE	hInstance;
	HMENU		hMenu;
	HWND		hwndParent;
	int			cy;
	int			cx;
	int			y;
	int			x;
	LONG		style;
	LPCSTR		lpszName;
	LPCSTR		lpszClass;
	DWORD		dwExStyle;
} CREATESTRUCTA, *LPCREATESTRUCTA;
typedef CREATESTRUCTA CREATESTRUCT;

#ifndef __cplusplus
// plain C (RenderWare, Lua): the ANSI names
#define GetWindowLong		GetWindowLongA
#define SetWindowLong		SetWindowLongA
#define GetWindowLongPtr	GetWindowLongPtrA
#define SetWindowLongPtr	SetWindowLongPtrA
#define SetWindowText		SetWindowTextA
#define GetMonitorInfo		GetMonitorInfoA
#define EnumDisplaySettings	EnumDisplaySettingsA
#define ChangeDisplaySettings ChangeDisplaySettingsA
#define SystemParametersInfo SystemParametersInfoA
#define GetModuleHandle		GetModuleHandleA
#define PeekMessage			PeekMessageA
#define SendMessage			SendMessageA
#define PostMessage			PostMessageA
#define DispatchMessage		DispatchMessageA
#define MapVirtualKey		MapVirtualKeyA
#define LoadCursor			LoadCursorA
#endif

#ifdef __cplusplus
extern "C" {
#endif
HMENU		GetMenu(HWND window);
BOOL		IsWindowVisible(HWND window);
#ifdef __cplusplus
}
#endif
