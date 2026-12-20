//*****************************************************************************
// NtlUniscribeMac.cpp - the Uniscribe calls of CUniBuffer (gui_unibuffer.cpp) for macOS
//
// What the text box needs from Uniscribe: the x of every caret position (CPtoX), the caret position under an
// x (XtoCP, for mouse clicks) and the word stops (Ctrl+Left / Ctrl+Right). Layout is left to right and the
// width of each character is the GDI text extent of the font selected into the device context, which is what
// the on-screen text uses, so the caret lines up with the glyphs.
//*****************************************************************************
#if defined(__APPLE__)

#include "macos_shim/usp10.h"

#include <vector>

struct sScriptStringAnalysis
{
	std::vector<int>			positions;		// positions[index] = x of the left edge of character index; the last entry is the total width
	std::vector<SCRIPT_LOGATTR>	attributes;
	int							outputCharacters;
};

static bool IsWhiteSpace( char16_t character )
{
	return character == u' ' || character == u'\t' || character == u'\n' || character == u'\r' || character == 0x3000 || character == 0x00A0;
}

// Ideographs and kana are words of their own (Uniscribe breaks between them); Hangul and Latin follow spaces.
static bool IsIdeograph( char16_t character )
{
	return ( character >= 0x3040 && character <= 0x30FF ) || ( character >= 0x3400 && character <= 0x9FFF ) || ( character >= 0xF900 && character <= 0xFAFF );
}

static bool IsWordCharacter( char16_t character )
{
	return !IsWhiteSpace( character ) && !( character < 0x80 && !( ( character >= u'0' && character <= u'9' ) || ( character >= u'a' && character <= u'z' ) || ( character >= u'A' && character <= u'Z' ) || character == u'_' ) );
}

static bool IsLowSurrogate( char16_t character ) { return character >= 0xDC00 && character <= 0xDFFF; }

HRESULT ScriptApplyDigitSubstitution( const SCRIPT_DIGITSUBSTITUTE*, SCRIPT_CONTROL* control, SCRIPT_STATE* state )
{
	if ( control ) memset( control, 0, sizeof( *control ) );
	if ( state ) memset( state, 0, sizeof( *state ) );
	return S_OK;
}

HRESULT ScriptStringAnalyse( HDC context, const void* string, int length, int, int, DWORD, int,
	SCRIPT_CONTROL*, SCRIPT_STATE*, const int*, SCRIPT_TABDEF*, const BYTE*, SCRIPT_STRING_ANALYSIS* analysis )
{
	if ( !context || !string || length <= 0 || !analysis ) return E_INVALIDARG;
	const char16_t* text = static_cast<const char16_t*>( string );

	sScriptStringAnalysis* result = new sScriptStringAnalysis;
	result->outputCharacters = length;
	result->positions.assign( (size_t)length + 1, 0 );
	result->attributes.assign( (size_t)length, SCRIPT_LOGATTR() );

	int x = 0;
	for ( int index = 0; index < length; ++index )
	{
		result->positions[index] = x;

		SCRIPT_LOGATTR& attribute = result->attributes[index];
		memset( &attribute, 0, sizeof( attribute ) );
		attribute.fWhiteSpace = IsWhiteSpace( text[index] );
		attribute.fCharStop = !IsLowSurrogate( text[index] );

		bool startsWord = IsWordCharacter( text[index] ) &&
			( index == 0 || !IsWordCharacter( text[index - 1] ) || IsIdeograph( text[index] ) || IsIdeograph( text[index - 1] ) );
		attribute.fWordStop = startsWord;
		attribute.fSoftBreak = index > 0 && IsWhiteSpace( text[index - 1] ) && !attribute.fWhiteSpace;

		SIZE size = { 0, 0 };
		// The terminating NUL has no width; a surrogate pair is measured on its high half.
		if ( text[index] != 0 && !IsLowSurrogate( text[index] ) )
		{
			int units = ( index + 1 < length && IsLowSurrogate( text[index + 1] ) ) ? 2 : 1;
			GetTextExtentPoint32W( context, text + index, units, &size );
		}
		x += size.cx;
	}
	result->positions[length] = x;

	*analysis = result;
	return S_OK;
}

HRESULT ScriptStringCPtoX( SCRIPT_STRING_ANALYSIS analysis, int characterPosition, BOOL trailing, int* x )
{
	sScriptStringAnalysis* state = static_cast<sScriptStringAnalysis*>( analysis );
	if ( !state || !x ) return E_INVALIDARG;
	int last = (int)state->positions.size() - 1;
	if ( characterPosition < 0 ) characterPosition = 0;
	if ( characterPosition > last ) characterPosition = last;

	int edge = characterPosition + ( trailing ? 1 : 0 );
	if ( edge > last ) edge = last;
	*x = state->positions[edge];
	return S_OK;
}

HRESULT ScriptStringXtoCP( SCRIPT_STRING_ANALYSIS analysis, int x, int* characterPosition, int* trailing )
{
	sScriptStringAnalysis* state = static_cast<sScriptStringAnalysis*>( analysis );
	if ( !state || !characterPosition || !trailing ) return E_INVALIDARG;
	int count = (int)state->positions.size() - 1;

	if ( x < 0 )								// left of the text
	{
		*characterPosition = -1;
		*trailing = TRUE;
		return S_OK;
	}
	if ( x >= state->positions[count] )			// right of the text
	{
		*characterPosition = count;
		*trailing = FALSE;
		return S_OK;
	}
	for ( int index = 0; index < count; ++index )
	{
		int left = state->positions[index];
		int right = state->positions[index + 1];
		if ( x >= left && x < right )
		{
			*characterPosition = index;
			*trailing = ( x - left ) * 2 >= ( right - left ) ? TRUE : FALSE;	// the second half belongs to the trailing edge
			return S_OK;
		}
	}
	*characterPosition = count;
	*trailing = FALSE;
	return S_OK;
}

HRESULT ScriptStringFree( SCRIPT_STRING_ANALYSIS* analysis )
{
	if ( !analysis ) return E_INVALIDARG;
	delete static_cast<sScriptStringAnalysis*>( *analysis );
	*analysis = NULL;
	return S_OK;
}

const SCRIPT_LOGATTR* ScriptString_pLogAttr( SCRIPT_STRING_ANALYSIS analysis )
{
	sScriptStringAnalysis* state = static_cast<sScriptStringAnalysis*>( analysis );
	return state ? state->attributes.data() : NULL;
}

const int* ScriptString_pcOutChars( SCRIPT_STRING_ANALYSIS analysis )
{
	sScriptStringAnalysis* state = static_cast<sScriptStringAnalysis*>( analysis );
	return state ? &state->outputCharacters : NULL;
}

#endif // __APPLE__
