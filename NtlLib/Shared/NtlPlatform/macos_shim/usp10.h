// Uniscribe, the part the GUI text box uses (caret <-> x conversion and word stops), implemented for macOS
// in NtlUniscribeMac.cpp on top of the GDI text measurement. Left-to-right layout, character by character:
// no shaping, ligatures or right-to-left reordering. That covers the game's languages (Latin, CJK, Hangul).
#pragma once
#include "win32_client.h"

#ifdef __cplusplus
extern "C++" {

typedef void* SCRIPT_STRING_ANALYSIS;

typedef struct tagSCRIPT_CONTROL
{
	DWORD uDefaultLanguage : 16;
	DWORD fContextDigits : 1;
	DWORD fInvertPreBoundDir : 1;
	DWORD fInvertPostBoundDir : 1;
	DWORD fLinkStringBefore : 1;
	DWORD fLinkStringAfter : 1;
	DWORD fNeutralOverride : 1;
	DWORD fNumericOverride : 1;
	DWORD fLegacyBidiClass : 1;
	DWORD fMergeNeutralItems : 1;
	DWORD fReserved : 7;
} SCRIPT_CONTROL;

typedef struct tagSCRIPT_STATE
{
	WORD uBidiLevel : 5;
	WORD fOverrideDirection : 1;
	WORD fInhibitSymSwap : 1;
	WORD fCharShape : 1;
	WORD fDigitSubstitute : 1;
	WORD fInhibitLigate : 1;
	WORD fDisplayZWG : 1;
	WORD fArabicNumContext : 1;
	WORD fGcpClusters : 1;
	WORD fReserved : 1;
	WORD fEngineReserved : 2;
} SCRIPT_STATE;

typedef struct tagSCRIPT_TABDEF
{
	int cTabStops;
	int iScale;
	int* pTabStops;
	int iTabOrigin;
} SCRIPT_TABDEF;

typedef struct tagSCRIPT_DIGITSUBSTITUTE
{
	DWORD NationalDigitLanguage : 16;
	DWORD TraditionalDigitLanguage : 16;
	DWORD DigitSubstitute : 8;
	DWORD dwReserved;
} SCRIPT_DIGITSUBSTITUTE;

typedef struct tagSCRIPT_LOGATTR
{
	BYTE fSoftBreak : 1;
	BYTE fWhiteSpace : 1;
	BYTE fCharStop : 1;
	BYTE fWordStop : 1;
	BYTE fInvalid : 1;
	BYTE fReserved : 3;
} SCRIPT_LOGATTR;

#define SSA_PASSWORD	0x00000001
#define SSA_TAB			0x00000002
#define SSA_CLIP		0x00000004
#define SSA_FIT			0x00000008
#define SSA_DZWG		0x00000010
#define SSA_FALLBACK	0x00000020
#define SSA_BREAK		0x00000040
#define SSA_GLYPHS		0x00000080
#define SSA_RTL			0x00000100
#define SSA_GCP			0x00000200
#define SSA_HOTKEY		0x00000400
#define SSA_METAFILE	0x00000800
#define SSA_LINK		0x00001000
#define SSA_HIDEHOTKEY	0x00002000

HRESULT ScriptApplyDigitSubstitution(const SCRIPT_DIGITSUBSTITUTE* substitute, SCRIPT_CONTROL* control, SCRIPT_STATE* state);
HRESULT ScriptStringAnalyse(HDC context, const void* string, int length, int glyphCount, int charset, DWORD flags, int clipWidth,
	SCRIPT_CONTROL* control, SCRIPT_STATE* state, const int* dx, SCRIPT_TABDEF* tabdef, const BYTE* inputClass, SCRIPT_STRING_ANALYSIS* analysis);
HRESULT ScriptStringCPtoX(SCRIPT_STRING_ANALYSIS analysis, int characterPosition, BOOL trailing, int* x);
HRESULT ScriptStringXtoCP(SCRIPT_STRING_ANALYSIS analysis, int x, int* characterPosition, int* trailing);
HRESULT ScriptStringFree(SCRIPT_STRING_ANALYSIS* analysis);
const SCRIPT_LOGATTR* ScriptString_pLogAttr(SCRIPT_STRING_ANALYSIS analysis);
const int* ScriptString_pcOutChars(SCRIPT_STRING_ANALYSIS analysis);

} // extern "C++"
#endif
