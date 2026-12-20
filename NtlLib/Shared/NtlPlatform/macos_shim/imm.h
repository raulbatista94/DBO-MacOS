// macOS stand-in for <imm.h>. The Windows IME (imm32.dll) does not exist here: the input box loads it
// dynamically; SDL3 supplies the composition snapshot while a message is dispatched.
#pragma once
#include "win32_client.h"

#ifdef __cplusplus
extern "C++" {

NTL_DECLARE_HANDLE(HIMCC);

#define GCS_COMPREADSTR			0x0001
#define GCS_COMPREADATTR		0x0002
#define GCS_COMPREADCLAUSE		0x0004
#define GCS_COMPSTR				0x0008
#define GCS_COMPATTR			0x0010
#define GCS_COMPCLAUSE			0x0020
#define GCS_CURSORPOS			0x0080
#define GCS_DELTASTART			0x0100
#define GCS_RESULTREADSTR		0x0200
#define GCS_RESULTREADCLAUSE	0x0400
#define GCS_RESULTSTR			0x0800
#define GCS_RESULTCLAUSE		0x1000

#define ATTR_INPUT				0x00
#define ATTR_TARGET_CONVERTED	0x01
#define ATTR_CONVERTED			0x02
#define ATTR_TARGET_NOTCONVERTED 0x03
#define ATTR_INPUT_ERROR		0x04
#define ATTR_FIXEDCONVERTED		0x05

#define IME_CMODE_ALPHANUMERIC	0x0000
#define IME_CMODE_NATIVE		0x0001
#define IME_CMODE_KATAKANA		0x0002
#define IME_CMODE_LANGUAGE		0x0003
#define IME_CMODE_FULLSHAPE		0x0008
#define IME_CMODE_ROMAN			0x0010
#define IME_CMODE_CHARCODE		0x0020
#define IME_CMODE_HANJACONVERT	0x0040
#define IME_CMODE_SOFTKBD		0x0080
#define IME_CMODE_NOCONVERSION	0x0100
#define IME_CMODE_EUDC			0x0200
#define IME_CMODE_SYMBOL		0x0400
#define IME_CMODE_FIXED			0x0800

#define IMN_CLOSESTATUSWINDOW	0x0001
#define IMN_OPENSTATUSWINDOW	0x0002
#define IMN_CHANGECANDIDATE		0x0003
#define IMN_CLOSECANDIDATE		0x0004
#define IMN_OPENCANDIDATE		0x0005
#define IMN_SETCONVERSIONMODE	0x0006
#define IMN_SETSENTENCEMODE		0x0007
#define IMN_SETOPENSTATUS		0x0008
#define IMN_SETCANDIDATEPOS		0x0009
#define IMN_SETCOMPOSITIONFONT	0x000A
#define IMN_SETCOMPOSITIONWINDOW 0x000B
#define IMN_SETSTATUSWINDOWPOS	0x000C
#define IMN_GUIDELINE			0x000D
#define IMN_PRIVATE				0x000E

#define NI_OPENCANDIDATE		0x0010
#define NI_CLOSECANDIDATE		0x0011
#define NI_SELECTCANDIDATESTR	0x0012
#define NI_CHANGECANDIDATELIST	0x0013
#define NI_FINALIZECONVERSIONRESULT 0x0014
#define NI_COMPOSITIONSTR		0x0015
#define NI_SETCANDIDATE_PAGESTART 0x0016
#define NI_SETCANDIDATE_PAGESIZE 0x0017
#define NI_IMEMENUSELECTED		0x0018

#define CPS_COMPLETE			0x0001
#define CPS_CONVERT				0x0002
#define CPS_REVERT				0x0003
#define CPS_CANCEL				0x0004

#define IMM_ERROR_NODATA		(-1)
#define IMM_ERROR_GENERAL		(-2)

#define LANG_NEUTRAL			0x00
#define LANG_CHINESE			0x04
#define LANG_JAPANESE			0x11
#define LANG_KOREAN				0x12
#define SUBLANG_CHINESE_TRADITIONAL	0x01
#define SUBLANG_CHINESE_SIMPLIFIED	0x02
#define PRIMARYLANGID(languageId)	((WORD)(languageId) & 0x03ff)
#define SUBLANGID(languageId)		((WORD)(languageId) >> 10)

#ifndef WM_INPUTLANGCHANGE
#define WM_INPUTLANGCHANGE		0x0051
#endif

typedef struct tagCANDIDATELIST
{
	DWORD dwSize;
	DWORD dwStyle;
	DWORD dwCount;
	DWORD dwSelection;
	DWORD dwPageStart;
	DWORD dwPageSize;
	DWORD dwOffset[1];
} CANDIDATELIST, *LPCANDIDATELIST;

typedef struct tagCOMPOSITIONFORM { DWORD dwStyle; POINT ptCurrentPos; RECT rcArea; } COMPOSITIONFORM, *LPCOMPOSITIONFORM;
typedef struct tagCANDIDATEFORM { DWORD dwIndex; DWORD dwStyle; POINT ptCurrentPos; RECT rcArea; } CANDIDATEFORM, *LPCANDIDATEFORM;

typedef struct tagINPUTCONTEXT
{
	HWND			hWnd;
	BOOL			fOpen;
	POINT			ptStatusWndPos;
	POINT			ptSoftKbdPos;
	DWORD			fdwConversion;
	DWORD			fdwSentence;
	BYTE			lfFont[92];			// LOGFONTA / LOGFONTW union (unused here)
	COMPOSITIONFORM	cfCompForm;
	CANDIDATEFORM	cfCandForm[4];
	HIMCC			hCompStr;
	HIMCC			hCandInfo;
	HIMCC			hGuideLine;
	HIMCC			hPrivate;
	DWORD			dwNumMsgBuf;
	HIMCC			hMsgBuf;
	DWORD			fdwInit;
	DWORD			dwReserve[3];
} INPUTCONTEXT, *LPINPUTCONTEXT;

// Called directly by the GUI; there is no Windows IME, so there is no context and nothing to configure.
inline HIMC		ImmGetContext(HWND)								{ return NULL; }
inline BOOL		ImmReleaseContext(HWND, HIMC)					{ return TRUE; }
inline HIMC		ImmAssociateContext(HWND, HIMC)					{ return NULL; }
inline BOOL		ImmGetConversionStatus(HIMC, LPDWORD conversion, LPDWORD sentence)	{ if (conversion) *conversion = 0; if (sentence) *sentence = 0; return FALSE; }
inline BOOL		ImmSetConversionStatus(HIMC, DWORD, DWORD)		{ return FALSE; }
inline BOOL		ImmGetOpenStatus(HIMC)							{ return FALSE; }
inline BOOL		ImmSetOpenStatus(HIMC, BOOL)					{ return FALSE; }
inline BOOL		ImmIsIME(HKL)									{ return FALSE; }
inline BOOL		ImmNotifyIME(HIMC, DWORD, DWORD, DWORD)			{ return FALSE; }
inline BOOL		ImmDisableTextFrameService(DWORD)				{ return TRUE; }
inline HWND		ImmGetDefaultIMEWnd(HWND)						{ return NULL; }
inline UINT		ImmGetVirtualKey(HWND)							{ return 0; }
inline BOOL		ImmSimulateHotKey(HWND, DWORD)					{ return FALSE; }
LONG NtlMacGetCompositionString(HWND window, DWORD index, LPVOID buffer, DWORD size);
void NtlMacCancelComposition(HWND window);
// where the input method shows its candidate window: the caret of the focused input box, in client pixels
void NtlMacSetTextInputArea(HWND window, int x, int y, int width, int height);
inline UINT		ImmGetIMEFileNameA(HKL, LPSTR, UINT)			{ return 0; }

} // extern "C++"
#endif
