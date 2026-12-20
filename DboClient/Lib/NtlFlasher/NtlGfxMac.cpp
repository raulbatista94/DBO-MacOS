#include "NtlGfxMac.h"
#include <GFxPlayer.h>
#include <GFxLoader.h>
#include <GFxFontLib.h>
#include <GFile.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <limits>
#include <string>
#include <strings.h>
#ifdef DBO_GFX_D3D9
#include <GRendererD3D9.h>
#endif

struct NtlGfxMovie {
    GPtr<GFxMovieView> view;
    bool ended = false;
};

namespace NtlGfx {
namespace {
PackReader packReader = nullptr;
struct PackFile : GMemoryFile {
    std::unique_ptr<unsigned char[]> buffer;
    PackFile(const char* path, std::unique_ptr<unsigned char[]> bytes, int size)
        : GMemoryFile(path, bytes.get(), size), buffer(std::move(bytes)) {}
};
struct FileOpener : GFxFileOpener {
    GFile* OpenFile(const char* path, int flags, int mode) override {
        if (!packReader) return GFxFileOpener::OpenFile(path, flags, mode);
        // The client pack index expects a flash root and a 1024-byte path including .\ and NUL.
        if (std::strncmp(path, "flash/", 6) || std::strlen(path) > 1021) return nullptr;
        void* data = nullptr;
        int size = 0;
        packReader(path, &data, &size);
        std::unique_ptr<unsigned char[]> bytes(static_cast<unsigned char*>(data));
        return bytes && size > 0 ? new PackFile(path, std::move(bytes), size) : nullptr;
    }
};
struct Runtime {
    GFxSystem system;
    GFxLoader loader{*new FileOpener};
    GPtr<GFxFontLib> fontLib;
    GPtr<GFxFontMap> fontMap;
#ifdef DBO_GFX_D3D9
    GPtr<GRendererD3D9> renderer;
    GPtr<IDirect3DStateBlock9> state;
    GPtr<GFxRenderConfig> config;
#endif
};
Runtime& GetRuntime() {
    static Runtime runtime;
    return runtime;
}
GPtr<GFxMovieDef> LoadDefinition(GFxLoader& loader, const char* path) {
    if (auto* definition = loader.CreateMovie(path, GFxLoader::LoadWaitCompletion)) return *definition;
    return {};
}
struct FSCommands : GFxFSCommandHandler {
    LoadOptions options;
    explicit FSCommands(LoadOptions options) : options(options) {}
    void Callback(GFxMovieView*, const char* command, const char* args) override {
        if (command) options.command(options.context, command, args ? args : "");
    }
};

std::string FlashPath(const char* name, bool nested) {
    std::string path = std::string("flash/") + name;
    std::replace(path.begin(), path.end(), '\\', '/');
    if (nested) {
        if (path.size() >= 4 && !strcasecmp(path.c_str() + path.size() - 4, ".swf"))
            path.resize(path.size() - 4);
        const auto leaf = path.find_last_of('/') + 1;
        if (leaf == path.size()) return {};
        path += "/" + path.substr(leaf) + ".swf";
    }
    return path;
}

GFxMovie::SetArrayType SdkArrayType(ArrayType type) {
    switch (type) {
        case ArrayType::Int: return GFxMovie::SA_Int;
        case ArrayType::Double: return GFxMovie::SA_Double;
        case ArrayType::Float: return GFxMovie::SA_Float;
        case ArrayType::String: return GFxMovie::SA_String;
    }
    return GFxMovie::SA_Value; // Not exposed across the bridge.
}
}
void SetPackReader(PackReader reader) { packReader = reader; }
NtlGfxMovie* Load(const char* path, LoadOptions options) {
    if (!path || !*path) return nullptr;
    auto& runtime = GetRuntime();
    if (options.useFont) {
        runtime.loader.SetFontLib(runtime.fontLib);
        runtime.loader.SetFontMap(runtime.fontMap);
    }
    auto definition = LoadDefinition(runtime.loader, path);
    GPtr<GFxMovieView> view;
    if (definition) {
        if (auto* instance = definition->CreateInstance(false)) view = *instance;
    }
    if (options.useFont) {
        runtime.loader.SetFontLib(nullptr);
        runtime.loader.SetFontMap(nullptr);
    }
    if (!view) return nullptr;
    if (options.command) {
        GPtr<FSCommands> commands = *new FSCommands(options);
        view->SetFSCommandHandler(commands);
    }
    if (options.useFont) {
        view->SetFontLib(runtime.fontLib);
        view->SetFontMap(runtime.fontMap);
    }
    view->SetMouseCursorCount(1);
    view->HandleEvent(GFxSetFocusEvent(GFxSpecialKeysState()));
    view->Advance(0, 0); // As in CreateInstance(true), but after installing the command handler.
    return new NtlGfxMovie{view};
}
NtlGfxMovie* LoadFlash(const char* name, LoadOptions options) {
    if (!name || !*name) return nullptr;
    // The movie URL must match its pack path so relative imports resolve there too.
    return Load(FlashPath(name, packReader != nullptr).c_str(), options);
}
void Unload(NtlGfxMovie* movie) { delete movie; }
void Advance(NtlGfxMovie* movie, float seconds) { if (movie) movie->view->Advance(seconds); }
bool AdvanceToEnd(NtlGfxMovie* movie, float seconds, bool autoRewind) {
    if (!movie) return false;
    // Step at most one frame so catch-up cannot wrap past the last frame.
    movie->view->Advance(std::clamp(seconds, 0.0f, 1.0f), 0);
    const auto count = Count(movie);
    if (!count || Frame(movie) != count - 1) {
        movie->ended = false;
        return false;
    }
    if (movie->ended) return false;
    if (autoRewind) {
        SetPlaying(movie, true);
        movie->view->Restart();
        return false;
    }
    SetPlaying(movie, false);
    movie->ended = true;
    return true;
}
void SetPlaying(NtlGfxMovie* movie, bool playing) {
    if (!movie) return;
    if (playing) movie->ended = false;
    movie->view->SetPlayState(playing ? GFxMovie::Playing : GFxMovie::Stopped);
}
void Seek(NtlGfxMovie* movie, unsigned frame) {
    if (movie && frame < Count(movie)) {
        movie->ended = false;
        movie->view->GotoFrame(frame);
    }
}
unsigned Frame(NtlGfxMovie* movie) { return movie ? movie->view->GetCurrentFrame() : 0; }
unsigned Count(NtlGfxMovie* movie) { return movie ? movie->view->GetFrameCount() : 0; }
float Rate(NtlGfxMovie* movie) { return movie ? movie->view->GetFrameRate() : 0; }
int Width(NtlGfxMovie* movie) { return movie ? int(movie->view->GetMovieDef()->GetWidth()) : 0; }
int Height(NtlGfxMovie* movie) { return movie ? int(movie->view->GetMovieDef()->GetHeight()) : 0; }
bool Playing(NtlGfxMovie* movie) { return movie && movie->view->GetPlayState() == GFxMovie::Playing; }
bool Set(NtlGfxMovie* movie, const char* name, const char* value) { return movie && movie->view->SetVariable(name, value); }
const char* Get(NtlGfxMovie* movie, const char* name) { return movie ? movie->view->GetVariable(name) : nullptr; }
bool SetNumber(NtlGfxMovie* movie, const char* name, double value) { return movie && movie->view->SetVariableDouble(name, value); }
double GetNumber(NtlGfxMovie* movie, const char* name) { return movie ? movie->view->GetVariableDouble(name) : 0; }
bool SetArray(NtlGfxMovie* movie, ArrayType type, const char* path, unsigned index, const void* data, unsigned count) {
    const auto sdkType = SdkArrayType(type);
    return movie && path && (!count || data) && count <= std::numeric_limits<unsigned>::max() - index &&
        sdkType != GFxMovie::SA_Value && movie->view->SetVariableArray(sdkType, path, index, data, count);
}
bool GetArray(NtlGfxMovie* movie, ArrayType type, const char* path, unsigned index, void* data, unsigned count) {
    const auto sdkType = SdkArrayType(type);
    return movie && path && (!count || data) && count <= std::numeric_limits<unsigned>::max() - index &&
        sdkType != GFxMovie::SA_Value && movie->view->GetVariableArray(sdkType, path, index, data, count);
}
const char* Invoke(NtlGfxMovie* movie, const char* path, const char* format, va_list args) {
    return movie && path ? movie->view->InvokeArgs(path, format, args) : nullptr;
}

void SetScaleMode(NtlGfxMovie* movie, ScaleMode mode) {
    if (!movie) return;
    switch (mode) {
        case ScaleMode::NoScale: movie->view->SetViewScaleMode(GFxMovieView::SM_NoScale); break;
        case ScaleMode::ShowAll: movie->view->SetViewScaleMode(GFxMovieView::SM_ShowAll); break;
        case ScaleMode::ExactFit: movie->view->SetViewScaleMode(GFxMovieView::SM_ExactFit); break;
    }
}
void ResizeViewport(NtlGfxMovie* movie, int width, int height, float viewportScale) {
    if (!movie || width <= 0 || height <= 0) return;
    GViewport viewport;
    movie->view->GetViewport(&viewport);
    if (viewport.Width == width && viewport.Height == height && viewport.Scale == viewportScale) return;
    viewport.Width = width;
    viewport.Height = height;
    viewport.Scale = viewportScale;
    movie->view->SetViewport(viewport);
}
bool MouseMove(NtlGfxMovie* movie, float x, float y) {
    return movie && movie->view->HandleEvent(GFxMouseEvent(GFxEvent::MouseMove, 0, x, y));
}
bool MouseButton(NtlGfxMovie* movie, unsigned button, bool down, float x, float y) {
    return movie && button < 3 && movie->view->HandleEvent(GFxMouseEvent(
        down ? GFxEvent::MouseDown : GFxEvent::MouseUp, button, x, y));
}
bool MouseWheel(NtlGfxMovie* movie, float delta, float x, float y) {
    return movie && movie->view->HandleEvent(GFxMouseEvent(GFxEvent::MouseWheel, 0, x, y, delta));
}
bool Key(NtlGfxMovie* movie, unsigned virtualKey, bool down, KeyModifiers modifiers) {
    switch (virtualKey) {
        case 0xa0: case 0xa1: virtualKey = GFxKey::Shift; break; // VK_LSHIFT / VK_RSHIFT
        case 0xa2: case 0xa3: virtualKey = GFxKey::Control; break;
        case 0xa4: case 0xa5: virtualKey = GFxKey::Alt; break;
    }
    // Most Windows VK codes already use Flash numbering. They are not characters.
    if (!movie || !virtualKey || virtualKey >= GFxKey::KeyCount) return false;
    GFxSpecialKeysState keys(0);
    keys.SetShiftPressed(modifiers.shift);
    keys.SetCtrlPressed(modifiers.control);
    keys.SetAltPressed(modifiers.alt);
    keys.SetCapsToggled(modifiers.capsLock);
    keys.SetNumToggled(modifiers.numLock);
    keys.SetScrollToggled(modifiers.scrollLock);
    return movie->view->HandleEvent(GFxKeyEvent(down ? GFxEvent::KeyDown : GFxEvent::KeyUp,
        static_cast<GFxKey::Code>(virtualKey), 0, 0, keys)) != GFxMovieView::HE_NotHandled;
}

bool AddFontLibrary(const char* name) {
    if (!name || !*name) return false;
    auto& runtime = GetRuntime();
    auto definition = LoadDefinition(runtime.loader, FlashPath(name, false).c_str());
    if (!definition && packReader) {
        const auto nested = FlashPath(name, true);
        if (!nested.empty()) definition = LoadDefinition(runtime.loader, nested.c_str());
    }
    if (!definition) return false;
    if (!runtime.fontLib) runtime.fontLib = *new GFxFontLib;
    runtime.fontLib->AddFontsFrom(definition);
    return true;
}
bool MapFont(const char* alias, const char* font, const char* style) {
    auto& runtime = GetRuntime();
    if (!runtime.fontMap) runtime.fontMap = *new GFxFontMap;
    auto flags = GFxFontMap::MFF_Normal;
    if (!std::strcmp(style, "bold")) flags = GFxFontMap::MFF_Bold;
    else if (!std::strcmp(style, "italic")) flags = GFxFontMap::MFF_Italic;
    else if (!std::strcmp(style, "bolditalic")) flags = GFxFontMap::MFF_BoldItalic;
    else if (!std::strcmp(style, "Original")) flags = GFxFontMap::MFF_FauxItalic;
    return runtime.fontMap->MapFont(alias, font, flags);
}
void ClearFonts() {
    auto& runtime = GetRuntime();
    runtime.fontMap = nullptr;
    runtime.fontLib = nullptr;
}
#ifdef DBO_GFX_D3D9
bool AttachRenderer(IDirect3DDevice9* device) {
    if (!device) return false;
    auto& runtime = GetRuntime();
    if (runtime.state && runtime.renderer->GetDirect3DDevice() == device) return true;
    DetachRenderer();
    GPtr<IDirect3DSwapChain9> chain;
    D3DPRESENT_PARAMETERS params{};
    if (FAILED(device->GetSwapChain(0, &chain.GetRawRef())) || FAILED(chain->GetPresentParameters(&params))) return false;
    if (!runtime.renderer) {
        auto* renderer = GRendererD3D9::CreateRenderer();
        if (!renderer) return false;
        runtime.renderer = *renderer;
    }
    if (!runtime.renderer->SetDependentVideoMode(device, &params, GRendererD3D9::VMConfig_NoSceneCalls |
            GRendererD3D9::VMConfig_UseManagedTex, params.hDeviceWindow) ||
        FAILED(device->CreateStateBlock(D3DSBT_ALL, &runtime.state.GetRawRef()))) {
        DetachRenderer();
        return false;
    }
    if (!runtime.config) runtime.config = *new GFxRenderConfig(runtime.renderer);
    runtime.loader.SetRenderConfig(runtime.config);
    return true;
}

void DetachRenderer() {
    auto& runtime = GetRuntime();
    runtime.state = nullptr;
    if (runtime.renderer && runtime.renderer->GetDirect3DDevice()) runtime.renderer->ResetVideoMode();
}

bool Draw(NtlGfxMovie* movie, int left, int top, int width, int height, const ClipRect* clip, float viewportScale) {
    if (!movie || width <= 0 || height <= 0) return false;
    if (clip && (clip->width <= 0 || clip->height <= 0)) return false;
    auto& runtime = GetRuntime();
    if (!runtime.state || runtime.renderer->CheckDisplayStatus() != GRendererD3D9::DisplayStatus_Ok) return false;
    auto* device = runtime.renderer->GetDirect3DDevice();
    D3DSURFACE_DESC desc{};
    GPtr<IDirect3DSurface9> target;
    if (FAILED(device->GetRenderTarget(0, &target.GetRawRef())) || FAILED(target->GetDesc(&desc)) ||
        FAILED(runtime.state->Capture())) return false;
    movie->view->SetRenderConfig(runtime.config);
    GViewport viewport(desc.Width, desc.Height, left, top, width, height);
    viewport.Scale = viewportScale;
    if (clip) viewport.SetScissorRect(clip->left, clip->top, clip->width, clip->height);
    movie->view->SetViewport(viewport);
    movie->view->SetBackgroundAlpha(0);
    movie->view->Display();
    return SUCCEEDED(runtime.state->Apply());
}
#endif
}
