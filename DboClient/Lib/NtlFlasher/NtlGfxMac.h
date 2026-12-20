#pragma once
#include <cstdarg>

// Main-thread only. Keep the client's Windows types and SDK ABI on separate sides.
struct NtlGfxMovie;
struct IDirect3DDevice9;
namespace NtlGfx {
using PackReader = void (*)(const char*, void**, int*);
void SetPackReader(PackReader reader);
using CommandHandler = void (*)(void*, const char*, const char*);
struct LoadOptions {
    bool useFont = false;
    CommandHandler command = nullptr;
    void* context = nullptr;
};
NtlGfxMovie* Load(const char* path, LoadOptions options = {});
// Load a logical movie name relative to the client's flash directory.
NtlGfxMovie* LoadFlash(const char* name, LoadOptions options = {});
void Unload(NtlGfxMovie* movie);
void Advance(NtlGfxMovie* movie, float seconds);
// Returns true once when a frame-callback movie reaches the last frame and stops.
bool AdvanceToEnd(NtlGfxMovie* movie, float seconds, bool autoRewind);
void SetPlaying(NtlGfxMovie* movie, bool playing);
void Seek(NtlGfxMovie* movie, unsigned frame);
unsigned Frame(NtlGfxMovie* movie);
unsigned Count(NtlGfxMovie* movie);
float Rate(NtlGfxMovie* movie);
int Width(NtlGfxMovie* movie);
int Height(NtlGfxMovie* movie);
bool Playing(NtlGfxMovie* movie);
bool Set(NtlGfxMovie* movie, const char* name, const char* value);
const char* Get(NtlGfxMovie* movie, const char* name);
bool SetNumber(NtlGfxMovie* movie, const char* name, double value);
double GetNumber(NtlGfxMovie* movie, const char* name);
enum class ArrayType { Int, Double, Float, String };
bool SetArray(NtlGfxMovie* movie, ArrayType type, const char* path, unsigned index, const void* data, unsigned count);
bool GetArray(NtlGfxMovie* movie, ArrayType type, const char* path, unsigned index, void* data, unsigned count);
// Returned strings are owned by the movie and can be invalidated by subsequent GFx calls.
const char* Invoke(NtlGfxMovie* movie, const char* path, const char* format, va_list args);

enum class ScaleMode { NoScale, ShowAll, ExactFit };
void SetScaleMode(NtlGfxMovie* movie, ScaleMode mode);
void ResizeViewport(NtlGfxMovie* movie, int width, int height, float viewportScale = 1.0f);
// Coordinates are widget-local pixels. Button indices are 0 (left), 1 (right), 2 (middle).
bool MouseMove(NtlGfxMovie* movie, float x, float y);
bool MouseButton(NtlGfxMovie* movie, unsigned button, bool down, float x, float y);
bool MouseWheel(NtlGfxMovie* movie, float delta, float x, float y);
struct KeyModifiers { bool shift, control, alt, capsLock, numLock, scrollLock; };
bool Key(NtlGfxMovie* movie, unsigned virtualKey, bool down, KeyModifiers modifiers = {});

bool AddFontLibrary(const char* name);
bool MapFont(const char* alias, const char* font, const char* style);
void ClearFonts();
#ifdef DBO_GFX_D3D9
struct ClipRect { int left, top, width, height; };
bool AttachRenderer(IDirect3DDevice9* device);
void DetachRenderer();
// The caller owns BeginScene/EndScene and the active target.
bool Draw(NtlGfxMovie* movie, int left, int top, int width, int height,
    const ClipRect* clip = nullptr, float viewportScale = 1.0f);
#endif
}
