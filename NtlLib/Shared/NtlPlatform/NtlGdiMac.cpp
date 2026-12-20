//*****************************************************************************
// NtlGdiMac.cpp - the GDI text subset of the Windows client on CoreText / CoreGraphics (macOS only)
//
// The GUI (NtlGui: CFontManager / CGuiFont) draws every string with GDI into a 32-bit DIB section, white on
// black, and turns the coverage into the alpha of a texture. The same calls are implemented here:
//
//   HFONT    a CTFont (+ underline / strike-out flags and a per-character width cache)
//   HBITMAP  a zeroed pixel buffer (what CreateDIBSection returns) with a CGBitmapContext on it
//   HDC      a memory device context: selected font / bitmap, text colour, background mode
//   HBRUSH   a solid colour
//
// Conventions follow GDI. lfHeight < 0 is the character (em) height in pixels, lfHeight > 0 the cell height
// (ascent + descent). tmHeight = ascent + descent. Text origin is the top-left of the cell (TA_TOP). Pixels
// are 0x00RRGGBB; glyph coverage is anti-aliased greyscale (no LCD smoothing), as the texture code expects.
// Private font files (AddFontResourceEx) are registered for this process only.
//*****************************************************************************
#if defined(__APPLE__)

// Apple's headers first: they must not see the Windows type names (BOOL, DWORD, ...).
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreFoundation/CoreFoundation.h>

#include "macos_shim/win32_client.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>

//=============================================================================
// Objects
//=============================================================================
enum eGdiKind { GDI_FONT = 1, GDI_BITMAP, GDI_BRUSH };

struct sGdiObject
{
	eGdiKind	kind;
	int			selectedCount;	// device contexts the object is selected into
	bool		deletePending;	// DeleteObject() was called while it was selected
	bool		stock;			// shared, never freed
	explicit sGdiObject( eGdiKind objectKind ) : kind( objectKind ), selectedCount( 0 ), deletePending( false ), stock( false ) {}
	virtual ~sGdiObject() {}
};

struct sGdiFont : sGdiObject
{
	CTFontRef							font;
	bool								underline;
	bool								strikeOut;
	LONG								weight;
	double								ascent;
	double								descent;
	double								leading;
	double								emSize;
	LONG								averageCharWidth;
	LONG								maxCharWidth;
	std::unordered_map<char16_t, int>	widthCache;

	sGdiFont() : sGdiObject( GDI_FONT ), font( NULL ), underline( false ), strikeOut( false ), weight( FW_NORMAL ),
		ascent( 0 ), descent( 0 ), leading( 0 ), emSize( 0 ), averageCharWidth( 0 ), maxCharWidth( 0 ) {}
	~sGdiFont() override { if ( font ) CFRelease( font ); }
};

struct sGdiBitmap : sGdiObject
{
	int				width;
	int				height;			// rows, top-down
	void*			bits;
	CGContextRef	context;

	sGdiBitmap() : sGdiObject( GDI_BITMAP ), width( 0 ), height( 0 ), bits( NULL ), context( NULL ) {}
	~sGdiBitmap() override
	{
		if ( context ) CGContextRelease( context );
		free( bits );
	}
};

struct sGdiBrush : sGdiObject
{
	COLORREF color;
	explicit sGdiBrush( COLORREF brushColor ) : sGdiObject( GDI_BRUSH ), color( brushColor ) {}
};

struct sGdiDeviceContext
{
	sGdiFont*	font;
	sGdiBitmap*	bitmap;
	sGdiBrush*	brush;
	COLORREF	textColor;
	COLORREF	backgroundColor;
	int			backgroundMode;
	UINT		textAlign;

	sGdiDeviceContext() : font( NULL ), bitmap( NULL ), brush( NULL ), textColor( 0 ), backgroundColor( 0x00FFFFFF ),
		backgroundMode( OPAQUE ), textAlign( TA_TOP ) {}
};

static sGdiObject* ToObject( HGDIOBJ handle ) { return reinterpret_cast<sGdiObject*>( handle ); }
static sGdiDeviceContext* ToContext( HDC handle ) { return reinterpret_cast<sGdiDeviceContext*>( handle ); }

static void Select( sGdiObject* object ) { if ( object ) ++object->selectedCount; }

static void Deselect( sGdiObject* object )
{
	if ( !object ) return;
	if ( --object->selectedCount <= 0 && object->deletePending && !object->stock )
		delete object;
}

//=============================================================================
// Fonts
//=============================================================================
static CFStringRef CreateString( const char16_t* text, int length )
{
	return CFStringCreateWithCharacters( kCFAllocatorDefault, reinterpret_cast<const UniChar*>( text ), length );
}

static CFStringRef CreateStringUtf8( const char* text )
{
	return CFStringCreateWithCString( kCFAllocatorDefault, text, kCFStringEncodingUTF8 );
}

// A line of text laid out with the font (kerning and glyph fallback for characters the font lacks, e.g. CJK).
static CTLineRef CreateLine( const sGdiFont* font, const char16_t* text, int length )
{
	CFStringRef string = CreateString( text, length );
	// kCTForegroundColorFromContextAttributeName: draw in the context's fill colour (SetTextColor), not CoreText's default black.
	CFStringRef keys[] = { kCTFontAttributeName, kCTForegroundColorFromContextAttributeName };
	CFTypeRef values[] = { font->font, kCFBooleanTrue };
	CFDictionaryRef attributes = CFDictionaryCreate( kCFAllocatorDefault, (const void**)keys, (const void**)values, 2,
		&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks );
	CFAttributedStringRef attributed = CFAttributedStringCreate( kCFAllocatorDefault, string, attributes );
	CTLineRef line = CTLineCreateWithAttributedString( attributed );
	CFRelease( attributed );
	CFRelease( attributes );
	CFRelease( string );
	return line;
}

static std::u16string FaceNameToUtf16( const WCHAR* faceName )
{
	size_t length = 0;
	while ( length < LF_FACESIZE && faceName[length] ) ++length;
	return std::u16string( faceName, length );
}

static void FillFontMetrics( sGdiFont* font )
{
	font->ascent = CTFontGetAscent( font->font );
	font->descent = CTFontGetDescent( font->font );
	font->leading = CTFontGetLeading( font->font );

	// Average width of the lower-case Latin alphabet (GDI reports the font's xAvgCharWidth, which is close).
	double total = 0;
	for ( char16_t letter = u'a'; letter <= u'z'; ++letter )
	{
		CTLineRef line = CreateLine( font, &letter, 1 );
		total += CTLineGetTypographicBounds( line, NULL, NULL, NULL );
		CFRelease( line );
	}
	font->averageCharWidth = (LONG)std::lround( total / 26.0 );
	font->maxCharWidth = (LONG)std::lround( font->emSize );
}

static sGdiFont* CreateFontObject( const std::u16string& faceName, LONG height, LONG weight, bool italic, bool underline, bool strikeOut )
{
	CFStringRef family = CreateString( faceName.data(), (int)faceName.size() );
	CFStringRef keys[] = { kCTFontFamilyNameAttribute };
	CFTypeRef values[] = { family };
	CFDictionaryRef attributes = CFDictionaryCreate( kCFAllocatorDefault, (const void**)keys, (const void**)values, 1,
		&kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks );
	CTFontDescriptorRef descriptor = CTFontDescriptorCreateWithAttributes( attributes );

	double requested = height < 0 ? -(double)height : ( height > 0 ? (double)height : 16.0 );
	CTFontRef base = CTFontCreateWithFontDescriptor( descriptor, requested, NULL );

	if ( height > 0 )
	{
		// A positive lfHeight is the cell height: scale the em so that ascent + descent equals it.
		double cell = CTFontGetAscent( base ) + CTFontGetDescent( base );
		if ( cell > 0 )
		{
			CTFontRef scaled = CTFontCreateWithFontDescriptor( descriptor, requested * requested / cell, NULL );
			CFRelease( base );
			base = scaled;
			requested = requested * requested / cell;
		}
	}

	CTFontSymbolicTraits traits = 0;
	if ( weight >= 600 ) traits |= kCTFontBoldTrait;
	if ( italic ) traits |= kCTFontItalicTrait;
	CTFontRef styled = traits ? CTFontCreateCopyWithSymbolicTraits( base, 0.0, NULL, traits, traits ) : NULL;

	sGdiFont* object = new sGdiFont;
	object->font = styled ? styled : base;
	if ( styled ) CFRelease( base );
	object->underline = underline;
	object->strikeOut = strikeOut;
	object->weight = weight ? weight : FW_NORMAL;
	object->emSize = requested;
	FillFontMetrics( object );

	CFRelease( descriptor );
	CFRelease( attributes );
	CFRelease( family );
	return object;
}

static sGdiFont* StockFont()
{
	static sGdiFont* font = NULL;
	if ( !font )
	{
		font = CreateFontObject( u"Helvetica", -13, FW_NORMAL, false, false, false );
		font->stock = true;
	}
	return font;
}

static int MeasureWidth( sGdiFont* font, const char16_t* text, int length )
{
	if ( length <= 0 ) return 0;
	if ( length == 1 )
	{
		auto cached = font->widthCache.find( text[0] );
		if ( cached != font->widthCache.end() ) return cached->second;
	}
	CTLineRef line = CreateLine( font, text, length );
	int width = (int)std::lround( CTLineGetTypographicBounds( line, NULL, NULL, NULL ) );
	CFRelease( line );
	if ( length == 1 ) font->widthCache[text[0]] = width;
	return width;
}

static LOGFONTW ToWideLogFont( const LOGFONTA* source )
{
	LOGFONTW result;
	memcpy( &result, source, offsetof( LOGFONTW, lfFaceName ) );
	memset( result.lfFaceName, 0, sizeof( result.lfFaceName ) );
	for ( int index = 0; index < LF_FACESIZE - 1 && source->lfFaceName[index]; ++index )
		result.lfFaceName[index] = (unsigned char)source->lfFaceName[index];
	return result;
}

HFONT CreateFontIndirectW( const LOGFONTW* logFont )
{
	if ( !logFont ) return NULL;
	return reinterpret_cast<HFONT>( CreateFontObject( FaceNameToUtf16( logFont->lfFaceName ), logFont->lfHeight, logFont->lfWeight,
		logFont->lfItalic != 0, logFont->lfUnderline != 0, logFont->lfStrikeOut != 0 ) );
}

HFONT CreateFontIndirectA( const LOGFONTA* logFont )
{
	if ( !logFont ) return NULL;
	LOGFONTW wide = ToWideLogFont( logFont );
	return CreateFontIndirectW( &wide );
}

HFONT CreateFontW( int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
	DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily, const WCHAR* faceName )
{
	LOGFONTW logFont;
	memset( &logFont, 0, sizeof( logFont ) );
	logFont.lfHeight = height; logFont.lfWidth = width; logFont.lfEscapement = escapement; logFont.lfOrientation = orientation;
	logFont.lfWeight = weight; logFont.lfItalic = (BYTE)italic; logFont.lfUnderline = (BYTE)underline; logFont.lfStrikeOut = (BYTE)strikeOut;
	logFont.lfCharSet = (BYTE)charSet;
	if ( faceName ) for ( int index = 0; index < LF_FACESIZE - 1 && faceName[index]; ++index ) logFont.lfFaceName[index] = faceName[index];
	return CreateFontIndirectW( &logFont );
}

HFONT CreateFontA( int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
	DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily, const char* faceName )
{
	LOGFONTA logFont;
	memset( &logFont, 0, sizeof( logFont ) );
	logFont.lfHeight = height; logFont.lfWidth = width; logFont.lfEscapement = escapement; logFont.lfOrientation = orientation;
	logFont.lfWeight = weight; logFont.lfItalic = (BYTE)italic; logFont.lfUnderline = (BYTE)underline; logFont.lfStrikeOut = (BYTE)strikeOut;
	logFont.lfCharSet = (BYTE)charSet;
	if ( faceName ) strncpy( logFont.lfFaceName, faceName, LF_FACESIZE - 1 );
	return CreateFontIndirectA( &logFont );
}

template <typename TextMetric, typename Char>
static void StoreMetrics( const sGdiFont* font, TextMetric* metrics )
{
	memset( metrics, 0, sizeof( *metrics ) );
	LONG ascent = (LONG)std::lround( font->ascent );
	LONG descent = (LONG)std::lround( font->descent );
	metrics->tmAscent = ascent;
	metrics->tmDescent = descent;
	metrics->tmHeight = ascent + descent;
	metrics->tmInternalLeading = std::max<LONG>( 0, metrics->tmHeight - (LONG)std::lround( font->emSize ) );
	metrics->tmExternalLeading = (LONG)std::lround( font->leading );
	metrics->tmAveCharWidth = font->averageCharWidth;
	metrics->tmMaxCharWidth = font->maxCharWidth;
	metrics->tmWeight = font->weight;
	metrics->tmItalic = ( CTFontGetSymbolicTraits( font->font ) & kCTFontItalicTrait ) ? 1 : 0;
	metrics->tmUnderlined = font->underline;
	metrics->tmStruckOut = font->strikeOut;
	metrics->tmFirstChar = (Char)32;
	metrics->tmLastChar = (Char)255;
	metrics->tmDefaultChar = (Char)63;
	metrics->tmBreakChar = (Char)32;
	metrics->tmPitchAndFamily = VARIABLE_PITCH;
	metrics->tmCharSet = DEFAULT_CHARSET;
}

static sGdiFont* SelectedFont( HDC context )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	if ( !deviceContext ) return NULL;
	return deviceContext->font ? deviceContext->font : StockFont();
}

BOOL GetTextMetricsW( HDC context, TEXTMETRICW* metrics )
{
	sGdiFont* font = SelectedFont( context );
	if ( !font || !metrics ) return FALSE;
	StoreMetrics<TEXTMETRICW, WCHAR>( font, metrics );
	return TRUE;
}

BOOL GetTextMetricsA( HDC context, TEXTMETRICA* metrics )
{
	sGdiFont* font = SelectedFont( context );
	if ( !font || !metrics ) return FALSE;
	StoreMetrics<TEXTMETRICA, BYTE>( font, metrics );
	return TRUE;
}

BOOL GetTextExtentPoint32W( HDC context, const WCHAR* text, int length, SIZE* size )
{
	sGdiFont* font = SelectedFont( context );
	if ( !font || !size || ( length > 0 && !text ) ) return FALSE;
	size->cx = MeasureWidth( font, text, length );
	size->cy = (LONG)std::lround( font->ascent ) + (LONG)std::lround( font->descent );
	return TRUE;
}

BOOL GetTextExtentPoint32A( HDC context, const char* text, int length, SIZE* size )
{
	if ( !text || length < 0 ) return FALSE;
	std::u16string wide;
	for ( int index = 0; index < length; ++index ) wide.push_back( (unsigned char)text[index] );
	return GetTextExtentPoint32W( context, wide.data(), (int)wide.size(), size );
}

BOOL GetCharWidth32W( HDC context, UINT first, UINT last, int* widths )
{
	sGdiFont* font = SelectedFont( context );
	if ( !font || !widths || last < first ) return FALSE;
	for ( UINT code = first; code <= last; ++code )
	{
		char16_t character = (char16_t)code;
		widths[code - first] = MeasureWidth( font, &character, 1 );
	}
	return TRUE;
}

BOOL GetCharABCWidthsW( HDC context, UINT first, UINT last, ABC* widths )
{
	sGdiFont* font = SelectedFont( context );
	if ( !font || !widths || last < first ) return FALSE;
	for ( UINT code = first; code <= last; ++code )
	{
		char16_t character = (char16_t)code;
		ABC& entry = widths[code - first];
		entry.abcA = 0;
		entry.abcB = (UINT)MeasureWidth( font, &character, 1 );
		entry.abcC = 0;
	}
	return TRUE;
}

//=============================================================================
// Private font files (AddFontResourceEx / RemoveFontResourceEx)
//=============================================================================
static bool PathExists( const std::string& path )
{
	struct stat info;
	return stat( path.c_str(), &info ) == 0;
}

// The paths come from Windows code ("C:\game\font\NAME.ttf" style: backslashes, any letter case).
static std::string ResolveFontPath( std::string path )
{
	for ( char& character : path ) if ( character == '\\' ) character = '/';
	if ( path.empty() || PathExists( path ) ) return path;

	std::string current = path[0] == '/' ? "/" : "";
	size_t index = path[0] == '/' ? 1 : 0;
	while ( index <= path.size() )
	{
		size_t end = path.find( '/', index );
		if ( end == std::string::npos ) end = path.size();
		std::string component = path.substr( index, end - index );
		index = end + 1;
		if ( component.empty() ) continue;
		std::string candidate = ( current.empty() || current == "/" ) ? current + component : current + "/" + component;
		if ( !PathExists( candidate ) )
		{
			DIR* directory = opendir( current.empty() ? "." : current.c_str() );
			if ( !directory ) return path;
			bool found = false;
			while ( struct dirent* entry = readdir( directory ) )
			{
				if ( strcasecmp( entry->d_name, component.c_str() ) == 0 )
				{
					candidate = ( current.empty() || current == "/" ) ? current + entry->d_name : current + "/" + entry->d_name;
					found = true;
					break;
				}
			}
			closedir( directory );
			if ( !found ) return path;
		}
		current = candidate;
	}
	return current;
}

static int RegisterFontFile( const std::string& windowsPath, bool registerFile )
{
	std::string path = ResolveFontPath( windowsPath );
	CFStringRef pathString = CreateStringUtf8( path.c_str() );
	CFURLRef url = CFURLCreateWithFileSystemPath( kCFAllocatorDefault, pathString, kCFURLPOSIXPathStyle, false );
	CFErrorRef error = NULL;
	bool succeeded = registerFile
		? CTFontManagerRegisterFontsForURL( url, kCTFontManagerScopeProcess, &error )
		: CTFontManagerUnregisterFontsForURL( url, kCTFontManagerScopeProcess, &error );
	// Registering a file twice is reported as an error but the font is available: treat it as success.
	if ( !succeeded && error && registerFile && CFErrorGetCode( error ) == kCTFontManagerErrorAlreadyRegistered ) succeeded = true;
	if ( error ) CFRelease( error );
	CFRelease( url );
	CFRelease( pathString );
	return succeeded ? 1 : 0;
}

int AddFontResourceExW( const WCHAR* path, DWORD, void* ) { return path ? RegisterFontFile( NtlUtf16ToUtf8( path ), true ) : 0; }
int AddFontResourceExA( const char* path, DWORD, void* ) { return path ? RegisterFontFile( path, true ) : 0; }
BOOL RemoveFontResourceExW( const WCHAR* path, DWORD, void* ) { return path ? RegisterFontFile( NtlUtf16ToUtf8( path ), false ) : 0; }
BOOL RemoveFontResourceExA( const char* path, DWORD, void* ) { return path ? RegisterFontFile( path, false ) : 0; }

//=============================================================================
// Device contexts, bitmaps, brushes
//=============================================================================
HDC CreateCompatibleDC( HDC )
{
	return reinterpret_cast<HDC>( new sGdiDeviceContext );
}

BOOL DeleteDC( HDC context )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	if ( !deviceContext ) return FALSE;
	Deselect( deviceContext->font );
	Deselect( deviceContext->bitmap );
	Deselect( deviceContext->brush );
	delete deviceContext;
	return TRUE;
}

HBITMAP CreateDIBSection( HDC, const BITMAPINFO* info, UINT, void** bits, HANDLE, DWORD )
{
	if ( !info || info->bmiHeader.biBitCount != 32 || info->bmiHeader.biWidth <= 0 || info->bmiHeader.biHeight == 0 ) return NULL;

	sGdiBitmap* bitmap = new sGdiBitmap;
	bitmap->width = info->bmiHeader.biWidth;
	bitmap->height = info->bmiHeader.biHeight < 0 ? -info->bmiHeader.biHeight : info->bmiHeader.biHeight;	// the font manager asks for top-down
	bitmap->bits = calloc( (size_t)bitmap->width * bitmap->height, 4 );

	CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
	bitmap->context = CGBitmapContextCreate( bitmap->bits, bitmap->width, bitmap->height, 8, (size_t)bitmap->width * 4, colorSpace,
		kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little );	// bytes B G R x = a little-endian 0x00RRGGBB
	CGColorSpaceRelease( colorSpace );
	if ( !bitmap->context ) { delete bitmap; return NULL; }

	// Top-down rows, like the DIB: flip the CoreGraphics (bottom-up) coordinate system once.
	CGContextTranslateCTM( bitmap->context, 0, bitmap->height );
	CGContextScaleCTM( bitmap->context, 1, -1 );
	CGContextSetShouldAntialias( bitmap->context, true );
	CGContextSetShouldSmoothFonts( bitmap->context, false );			// greyscale coverage, no LCD fringes
	CGContextSetAllowsFontSubpixelPositioning( bitmap->context, false );
	CGContextSetShouldSubpixelQuantizeFonts( bitmap->context, true );

	if ( bits ) *bits = bitmap->bits;
	return reinterpret_cast<HBITMAP>( bitmap );
}

HBRUSH CreateSolidBrush( COLORREF color )
{
	return reinterpret_cast<HBRUSH>( new sGdiBrush( color ) );
}

HGDIOBJ GetStockObject( int object )
{
	switch ( object )
	{
	case SYSTEM_FONT: case DEFAULT_GUI_FONT: case OEM_FIXED_FONT:
		return reinterpret_cast<HGDIOBJ>( StockFont() );
	default:
		return NULL;
	}
}

HGDIOBJ SelectObject( HDC context, HGDIOBJ handle )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	sGdiObject* object = ToObject( handle );
	if ( !deviceContext || !object ) return NULL;

	sGdiObject* previous = NULL;
	switch ( object->kind )
	{
	case GDI_FONT:
		previous = deviceContext->font ? deviceContext->font : StockFont();
		Select( object );
		Deselect( deviceContext->font );
		deviceContext->font = static_cast<sGdiFont*>( object );
		break;
	case GDI_BITMAP:
		previous = deviceContext->bitmap;
		Select( object );
		Deselect( deviceContext->bitmap );
		deviceContext->bitmap = static_cast<sGdiBitmap*>( object );
		break;
	case GDI_BRUSH:
		previous = deviceContext->brush;
		Select( object );
		Deselect( deviceContext->brush );
		deviceContext->brush = static_cast<sGdiBrush*>( object );
		break;
	}
	return reinterpret_cast<HGDIOBJ>( previous );
}

BOOL DeleteObject( HGDIOBJ handle )
{
	sGdiObject* object = ToObject( handle );
	if ( !object ) return FALSE;
	if ( object->stock ) return TRUE;
	if ( object->selectedCount > 0 ) { object->deletePending = true; return TRUE; }
	delete object;
	return TRUE;
}

//=============================================================================
// Drawing state and output
//=============================================================================
COLORREF SetTextColor( HDC context, COLORREF color )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	if ( !deviceContext ) return CLR_INVALID;
	COLORREF previous = deviceContext->textColor;
	deviceContext->textColor = color;
	return previous;
}

COLORREF SetBkColor( HDC context, COLORREF color )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	if ( !deviceContext ) return CLR_INVALID;
	COLORREF previous = deviceContext->backgroundColor;
	deviceContext->backgroundColor = color;
	return previous;
}

int SetBkMode( HDC context, int mode )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	if ( !deviceContext ) return 0;
	int previous = deviceContext->backgroundMode;
	deviceContext->backgroundMode = mode;
	return previous;
}

UINT SetTextAlign( HDC context, UINT mode )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	if ( !deviceContext ) return GDI_ERROR;
	UINT previous = deviceContext->textAlign;
	deviceContext->textAlign = mode;
	return previous;
}

int SetMapMode( HDC, int )										{ return MM_TEXT; }
int SetGraphicsMode( HDC, int )									{ return GM_COMPATIBLE; }
BOOL ModifyWorldTransform( HDC, const void*, DWORD )			{ return TRUE; }
BOOL SetViewportOrgEx( HDC, int, int, POINT* previous )			{ if ( previous ) previous->x = previous->y = 0; return TRUE; }
BOOL SetWindowOrgEx( HDC, int, int, POINT* previous )			{ if ( previous ) previous->x = previous->y = 0; return TRUE; }
BOOL DPtoLP( HDC, POINT*, int )									{ return TRUE; }	// MM_TEXT: device = logical units

int GetDeviceCaps( HDC, int index )
{
	switch ( index )
	{
	case LOGPIXELSX: case LOGPIXELSY:	return 96;
	case HORZSIZE:						return 508;		// 1920 x 1080 px at 96 dpi, in millimetres
	case VERTSIZE:						return 286;
	case HORZRES:						return 1920;
	case VERTRES:						return 1080;
	default:							return 0;
	}
}

static void SetFillColor( CGContextRef context, COLORREF color )
{
	CGContextSetRGBFillColor( context, GetRValue( color ) / 255.0, GetGValue( color ) / 255.0, GetBValue( color ) / 255.0, 1.0 );
}

int FillRect( HDC context, const RECT* rect, HBRUSH brush )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	sGdiBrush* solid = reinterpret_cast<sGdiBrush*>( brush );
	if ( !deviceContext || !deviceContext->bitmap || !rect || !solid ) return 0;

	CGContextRef target = deviceContext->bitmap->context;
	SetFillColor( target, solid->color );
	CGContextFillRect( target, CGRectMake( rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top ) );
	return 1;
}

BOOL TextOutW( HDC context, int x, int y, const WCHAR* text, int length )
{
	sGdiDeviceContext* deviceContext = ToContext( context );
	if ( !deviceContext || !deviceContext->bitmap || ( length > 0 && !text ) ) return FALSE;
	if ( length <= 0 ) return TRUE;

	sGdiFont* font = SelectedFont( context );
	CGContextRef target = deviceContext->bitmap->context;
	int width = MeasureWidth( font, text, length );
	double ascent = std::round( font->ascent );
	double cellHeight = ascent + std::round( font->descent );

	if ( deviceContext->backgroundMode == OPAQUE )
	{
		SetFillColor( target, deviceContext->backgroundColor );
		CGContextFillRect( target, CGRectMake( x, y, width, cellHeight ) );
	}

	CTLineRef line = CreateLine( font, text, length );
	CGContextSaveGState( target );
	SetFillColor( target, deviceContext->textColor );
	CGContextSetTextMatrix( target, CGAffineTransformMakeScale( 1, -1 ) );	// the CTM is flipped: keep the glyphs upright
	CGContextSetTextPosition( target, x, y + ascent );						// baseline
	CTLineDraw( line, target );
	if ( font->underline )
		CGContextFillRect( target, CGRectMake( x, y + ascent + 1, width, std::max( 1.0, font->emSize / 14.0 ) ) );
	if ( font->strikeOut )
		CGContextFillRect( target, CGRectMake( x, y + ascent * 0.6, width, std::max( 1.0, font->emSize / 14.0 ) ) );
	CGContextRestoreGState( target );
	CFRelease( line );
	return TRUE;
}

BOOL TextOutA( HDC context, int x, int y, const char* text, int length )
{
	if ( length > 0 && !text ) return FALSE;
	std::u16string wide;
	for ( int index = 0; index < length; ++index ) wide.push_back( (unsigned char)text[index] );
	return TextOutW( context, x, y, wide.data(), (int)wide.size() );
}

#endif // __APPLE__
