// GDI text for the macOS client: fonts, device contexts and DIB sections, drawn with CoreText / CoreGraphics
// (NtlGdiMac.mm). Only what the GUI needs: the font manager renders text white-on-black into a 32-bit DIB
// section and turns the coverage into alpha for the texture.
//
// A HFONT is a CTFont, a memory HDC is a small state block (selected font and bitmap, colours, background mode),
// a HBITMAP is a pixel buffer. Sizes follow GDI: a negative lfHeight is the character height in pixels
// (the em size); tmHeight is ascent + descent.
#pragma once

#ifdef __cplusplus
extern "C++" {

typedef struct tagTEXTMETRICW
{
	LONG	tmHeight;
	LONG	tmAscent;
	LONG	tmDescent;
	LONG	tmInternalLeading;
	LONG	tmExternalLeading;
	LONG	tmAveCharWidth;
	LONG	tmMaxCharWidth;
	LONG	tmWeight;
	LONG	tmOverhang;
	LONG	tmDigitizedAspectX;
	LONG	tmDigitizedAspectY;
	WCHAR	tmFirstChar;
	WCHAR	tmLastChar;
	WCHAR	tmDefaultChar;
	WCHAR	tmBreakChar;
	BYTE	tmItalic;
	BYTE	tmUnderlined;
	BYTE	tmStruckOut;
	BYTE	tmPitchAndFamily;
	BYTE	tmCharSet;
} TEXTMETRICW, *LPTEXTMETRICW;

typedef struct tagTEXTMETRICA
{
	LONG	tmHeight;
	LONG	tmAscent;
	LONG	tmDescent;
	LONG	tmInternalLeading;
	LONG	tmExternalLeading;
	LONG	tmAveCharWidth;
	LONG	tmMaxCharWidth;
	LONG	tmWeight;
	LONG	tmOverhang;
	LONG	tmDigitizedAspectX;
	LONG	tmDigitizedAspectY;
	BYTE	tmFirstChar;
	BYTE	tmLastChar;
	BYTE	tmDefaultChar;
	BYTE	tmBreakChar;
	BYTE	tmItalic;
	BYTE	tmUnderlined;
	BYTE	tmStruckOut;
	BYTE	tmPitchAndFamily;
	BYTE	tmCharSet;
} TEXTMETRICA, *LPTEXTMETRICA;

#define LF_FACESIZE 32

typedef struct tagLOGFONTW
{
	LONG	lfHeight;
	LONG	lfWidth;
	LONG	lfEscapement;
	LONG	lfOrientation;
	LONG	lfWeight;
	BYTE	lfItalic;
	BYTE	lfUnderline;
	BYTE	lfStrikeOut;
	BYTE	lfCharSet;
	BYTE	lfOutPrecision;
	BYTE	lfClipPrecision;
	BYTE	lfQuality;
	BYTE	lfPitchAndFamily;
	WCHAR	lfFaceName[LF_FACESIZE];
} LOGFONTW, *LPLOGFONTW;

typedef struct tagLOGFONTA
{
	LONG	lfHeight;
	LONG	lfWidth;
	LONG	lfEscapement;
	LONG	lfOrientation;
	LONG	lfWeight;
	BYTE	lfItalic;
	BYTE	lfUnderline;
	BYTE	lfStrikeOut;
	BYTE	lfCharSet;
	BYTE	lfOutPrecision;
	BYTE	lfClipPrecision;
	BYTE	lfQuality;
	BYTE	lfPitchAndFamily;
	CHAR	lfFaceName[LF_FACESIZE];
} LOGFONTA, *LPLOGFONTA;

typedef struct tagBITMAPINFOHEADER
{
	DWORD	biSize;
	LONG	biWidth;
	LONG	biHeight;
	WORD	biPlanes;
	WORD	biBitCount;
	DWORD	biCompression;
	DWORD	biSizeImage;
	LONG	biXPelsPerMeter;
	LONG	biYPelsPerMeter;
	DWORD	biClrUsed;
	DWORD	biClrImportant;
} BITMAPINFOHEADER, *PBITMAPINFOHEADER;

typedef struct tagRGBQUAD
{
	BYTE	rgbBlue;
	BYTE	rgbGreen;
	BYTE	rgbRed;
	BYTE	rgbReserved;
} RGBQUAD;

typedef struct tagBITMAPINFO
{
	BITMAPINFOHEADER	bmiHeader;
	RGBQUAD				bmiColors[1];
} BITMAPINFO, *LPBITMAPINFO;

typedef struct tagABC { int abcA; UINT abcB; int abcC; } ABC, *LPABC;

#define BI_RGB				0
#define DIB_RGB_COLORS		0

#define LOGPIXELSX			88
#define LOGPIXELSY			90
#define HORZSIZE			4
#define VERTSIZE			6
#define HORZRES				8
#define VERTRES				10

#define TRANSPARENT			1
#define OPAQUE				2
#define TA_LEFT				0
#define TA_TOP				0
#define TA_BASELINE			24
#define MM_TEXT				1
#define GM_COMPATIBLE		1
#define GM_ADVANCED			2
#define MWT_IDENTITY		1

#define FW_DONTCARE			0
#define FW_NORMAL			400
#define FW_BOLD				700
#define DEFAULT_CHARSET		1
#define ANSI_CHARSET		0
#define HANGEUL_CHARSET		129
#define SHIFTJIS_CHARSET	128
#define GB2312_CHARSET		134
#define CHINESEBIG5_CHARSET	136
#define OUT_DEFAULT_PRECIS	0
#define CLIP_DEFAULT_PRECIS	0
#define DEFAULT_QUALITY		0
#define ANTIALIASED_QUALITY	4
#define CLEARTYPE_QUALITY	5
#define DEFAULT_PITCH		0
#define FIXED_PITCH			1
#define VARIABLE_PITCH		2
#define FF_DONTCARE			(0 << 4)
#define FR_PRIVATE			0x10
#define FR_NOT_ENUM			0x20

#define CLR_INVALID			0xFFFFFFFF
#define GDI_ERROR			0xFFFFFFFFUL
#define ETO_OPAQUE			0x0002
#define ETO_CLIPPED			0x0004

// Objects handed to SelectObject / DeleteObject. The stock fonts return a shared system font.
#define SYSTEM_FONT			13
#define DEFAULT_GUI_FONT	17
#define OEM_FIXED_FONT		10

HDC			CreateCompatibleDC(HDC context);
BOOL		DeleteDC(HDC context);
HGDIOBJ		SelectObject(HDC context, HGDIOBJ object);
BOOL		DeleteObject(HGDIOBJ object);
HGDIOBJ		GetStockObject(int object);
HBITMAP		CreateDIBSection(HDC context, const BITMAPINFO* info, UINT usage, void** bits, HANDLE section, DWORD offset);
HBRUSH		CreateSolidBrush(COLORREF color);
int			FillRect(HDC context, const RECT* rect, HBRUSH brush);

COLORREF	SetTextColor(HDC context, COLORREF color);
COLORREF	SetBkColor(HDC context, COLORREF color);
int			SetBkMode(HDC context, int mode);
UINT		SetTextAlign(HDC context, UINT mode);
int			SetMapMode(HDC context, int mode);
int			SetGraphicsMode(HDC context, int mode);
BOOL		ModifyWorldTransform(HDC context, const void* transform, DWORD mode);
BOOL		SetViewportOrgEx(HDC context, int x, int y, POINT* previous);
BOOL		SetWindowOrgEx(HDC context, int x, int y, POINT* previous);
BOOL		DPtoLP(HDC context, POINT* points, int count);

HFONT		CreateFontIndirectW(const LOGFONTW* font);
HFONT		CreateFontIndirectA(const LOGFONTA* font);
HFONT		CreateFontW(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
					DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily, const WCHAR* faceName);
HFONT		CreateFontA(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
					DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily, const char* faceName);
BOOL		GetTextMetricsW(HDC context, TEXTMETRICW* metrics);
BOOL		GetTextMetricsA(HDC context, TEXTMETRICA* metrics);
BOOL		GetTextExtentPoint32W(HDC context, const WCHAR* text, int length, SIZE* size);
BOOL		GetTextExtentPoint32A(HDC context, const char* text, int length, SIZE* size);
BOOL		GetCharWidth32W(HDC context, UINT first, UINT last, int* widths);
BOOL		GetCharABCWidthsW(HDC context, UINT first, UINT last, ABC* widths);
BOOL		TextOutW(HDC context, int x, int y, const WCHAR* text, int length);
BOOL		TextOutA(HDC context, int x, int y, const char* text, int length);
int			AddFontResourceExW(const WCHAR* path, DWORD flags, void* reserved);
int			AddFontResourceExA(const char* path, DWORD flags, void* reserved);
BOOL		RemoveFontResourceExW(const WCHAR* path, DWORD flags, void* reserved);
BOOL		RemoveFontResourceExA(const char* path, DWORD flags, void* reserved);

#ifdef UNICODE
#	define LOGFONT				LOGFONTW
#	define TEXTMETRIC			TEXTMETRICW
#	define CreateFontIndirect	CreateFontIndirectW
#	define CreateFont			CreateFontW
#	define GetTextMetrics		GetTextMetricsW
#	define GetTextExtentPoint32	GetTextExtentPoint32W
#	define TextOut				TextOutW
#	define AddFontResourceEx	AddFontResourceExW
#	define RemoveFontResourceEx	RemoveFontResourceExW
#else
#	define LOGFONT				LOGFONTA
#	define TEXTMETRIC			TEXTMETRICA
#	define CreateFontIndirect	CreateFontIndirectA
#	define CreateFont			CreateFontA
#	define GetTextMetrics		GetTextMetricsA
#	define GetTextExtentPoint32	GetTextExtentPoint32A
#	define TextOut				TextOutA
#	define AddFontResourceEx	AddFontResourceExA
#	define RemoveFontResourceEx	RemoveFontResourceExA
#endif

} // extern "C++"
#endif
