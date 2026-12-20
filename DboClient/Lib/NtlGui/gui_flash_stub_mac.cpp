// macOS Flash widget: optional GFx player and D3D9 backend, or SDK-free stub.
#include "gui_precomp.h"
#include "gui_flash_generic.h"
#ifdef DBO_GFX_NATIVE
#include "NtlGfxMac.h"
#include "NtlWide.h"
#include "gui_componentoption.h"
#include "gui_componenttokenizer.h"
#include "gui_guimanager.h"
#include "gui_scale.h"
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#endif
#ifdef DBO_GFX_D3D9
#include "NtlDeviceRestoreHandler.h"
#endif

START_GUI

#ifdef DBO_GFX_NATIVE
namespace {
struct NativeFlash {
    NtlGfxMovie* movie = nullptr;
    unsigned generation = 0;
    unsigned buttons = 0;
    bool useFont;
    bool frameCallback = false;
    bool autoRewind = false;
    bool updating = false;
    NtlGfx::ScaleMode scale = NtlGfx::ScaleMode::ShowAll;
    std::vector<std::u16string> wideArray;

    explicit NativeFlash(bool useFont) : useFont(useFont) {}
};
NativeFlash& State(CFlash_Generic* widget) { return *static_cast<NativeFlash*>(widget->m_pFlashObject); }
NtlGfxMovie* Movie(CFlash_Generic* widget) { return State(widget).movie; }
void ReleaseCapture(CFlash* flash) {
    if (auto* manager = flash->GetGuiManager(); manager && manager->GetCapturedMouse() == flash)
        flash->ReleaseMouse();
}
NtlGfx::KeyModifiers Modifiers() {
    return {bool(GetKeyState(VK_SHIFT) & 0x8000), bool(GetKeyState(VK_CONTROL) & 0x8000),
        bool(GetKeyState(VK_MENU) & 0x8000), bool(GetKeyState(VK_CAPITAL) & 1),
        bool(GetKeyState(VK_NUMLOCK) & 1), bool(GetKeyState(VK_SCROLL) & 1)};
}
}
CFlash_Generic::CFlash_Generic(CFlash* self, const char* path, BOOL useFont, BOOL originalSize, BOOL)
    : m_pFlashObject(new NativeFlash(useFont != FALSE)), m_pFlash(self) {
    m_stMovieEndData.Clear();
    m_SlotSetOption = self->SigSetOptions().Connect(this, &CFlash_Generic::OnSetOptions);
    m_slotResize = self->SigResize().Connect(this, &CFlash_Generic::OnResize);
    m_SlotMouseDown = self->SigMouseDown().Connect(this, &CFlash_Generic::OnMouseDown);
    m_SlotMouseUp = self->SigMouseUp().Connect(this, &CFlash_Generic::OnMouseUp);
    m_SlotMouseMove = self->SigMouseMove().Connect(this, &CFlash_Generic::OnMouseMove);
    m_SlotMouseWheel = self->SigMouseWheel().Connect(this, &CFlash_Generic::OnMouseWheel);
    m_SlotMouseLeave = self->SigMouseLeave().Connect(this, &CFlash_Generic::OnMouseLeave);
    m_SlotKeyDown = self->SigKeyDown().Connect(this, &CFlash_Generic::OnKeyDown);
    m_SlotKeyUp = self->SigKeyUp().Connect(this, &CFlash_Generic::OnKeyUp);
    m_SlotSetAlpha = self->SigSetAlpha().Connect(this, &CFlash_Generic::OnSetAlpha);
#ifdef DBO_GFX_D3D9
    m_SlotPaint = self->SigPaint().Connect(this, &CFlash_Generic::OnPaint);
#endif
    if (path) Load(path, originalSize);
}
void CFlash_Generic::OnSetOptions(const CComponentOptions& options) {
    if (options.Exists("usefont")) State(this).useFont = options.GetValueAsBool("usefont");
    if (options.Exists("resizetype")) {
        const auto mode = options.GetValue("resizetype");
        if (mode == "noscale") SetResizeType(CFlash::NOSCALE);
        else if (mode == "showall") SetResizeType(CFlash::SHOWALL);
        else if (mode == "exactfit") SetResizeType(CFlash::EXACTFIT);
    }
    if (options.Exists("filename"))
        Load(options.GetValue("filename").c_str(), options.Exists("originalsize") && options.GetValueAsBool("originalsize"));
    if (options.Exists("initplay")) NtlGfx::SetPlaying(Movie(this), options.GetValueAsBool("initplay"));
    if (options.Exists("autorewind")) State(this).autoRewind = options.GetValueAsBool("autorewind");
    if (options.Exists("framecallback")) SetFrameCallback(options.GetValueAsBool("framecallback"));
}
CFlash_Generic::~CFlash_Generic() { Unload(); delete &State(this); }
BOOL CFlash_Generic::Load(const char* name, BOOL originalSize) {
    Unload();
    auto& state = State(this);
    state.movie = NtlGfx::LoadFlash(name, {state.useFont, [](void* context, const char* command, const char* args) {
        auto* widget = static_cast<CFlash_Generic*>(context);
        if (!std::strcmp(command, "MovieEnd")) widget->m_stMovieEndData.SendMovieEndCallBack();
        else widget->m_vecFSCallBackData.emplace_back(command, args);
    }, this});
    if (!state.movie) return FALSE;
    NtlGfx::SetScaleMode(state.movie, state.scale);
    if (originalSize) m_pFlash->SetSize(NtlGfx::Width(state.movie), NtlGfx::Height(state.movie));
    SetFlashPosition();
    if (m_pFlash->GetAlpha() != 255) OnSetAlpha(m_pFlash->GetAlpha());
    return TRUE;
}
void CFlash_Generic::Unload() {
    auto& state = State(this);
    if (state.buttons) ReleaseCapture(m_pFlash);
    state.buttons = 0;
    NtlGfx::Unload(state.movie);
    state.movie = nullptr;
    ++state.generation;
    state.wideArray.clear();
    m_vecFSCallBackData.clear();
    m_stMovieEndData.Clear();
}
void CFlash_Generic::Update(float elapsed) {
    auto& state = State(this);
    if (!state.movie || state.updating) return;
    state.updating = true;
    if (state.frameCallback) {
        if (NtlGfx::AdvanceToEnd(state.movie, elapsed, state.autoRewind)) m_stMovieEndData.SendMovieEndCallBack();
    } else NtlGfx::Advance(state.movie, elapsed);

    // Signal handlers may unload/reload or invoke ActionScript. Don't iterate the live queue.
    const auto generation = state.generation;
    std::vector<stFSCallBackData> commands;
    commands.swap(m_vecFSCallBackData);
    if (m_stMovieEndData.DoSendMovieEndCallBack()) {
        m_stMovieEndData.Clear();
        m_sigMovieEnd(m_pFlash);
    }
    for (const auto& command : commands) {
        if (generation != state.generation) break;
        m_sigFSCallBack(command.m_strCommand.c_str(), command.m_strArgs.c_str());
    }
    state.updating = false;
}
BOOL CFlash_Generic::SetVariable(const char* path, const char* value) { return NtlGfx::Set(Movie(this), path, value); }
BOOL CFlash_Generic::SetVariableFloat(const char* path, float value) { return NtlGfx::SetNumber(Movie(this), path, value); }
const char* CFlash_Generic::GetVariable(const char* path) { return NtlGfx::Get(Movie(this), path); }
float CFlash_Generic::GetVariableFloat(const char* path) { return NtlGfx::GetNumber(Movie(this), path); }
CRectangle CFlash_Generic::GetFrameResolution() { return CRectangle(0, 0, NtlGfx::Width(Movie(this)), NtlGfx::Height(Movie(this))); }
INT CFlash_Generic::GetFrameCount() { return NtlGfx::Count(Movie(this)); }
float CFlash_Generic::GetFrameRate() { return NtlGfx::Rate(Movie(this)); }
BOOL CFlash_Generic::IsPlayMovie() { return NtlGfx::Playing(Movie(this)); }
DWORD CFlash_Generic::GetCurrentFrame() { return NtlGfx::Frame(Movie(this)); }
void CFlash_Generic::GotoFrame(DWORD frame) { NtlGfx::Seek(Movie(this), frame); }

void CFlash_Generic::SetFlashPosition() {
    const RECT rect = GuiToPixelRect(m_pFlash->GetScreenRect());
    NtlGfx::ResizeViewport(Movie(this), rect.right - rect.left, rect.bottom - rect.top, 1.0f / GetGuiScale());
}
void CFlash_Generic::OnResize(INT, INT) { SetFlashPosition(); }
void CFlash_Generic::OnMouseDown(const CKey& key) {
    const unsigned button = key.m_nID;
    const float scale = GetGuiScale();
    if (NtlGfx::MouseButton(Movie(this), button, true, key.m_fX * scale, key.m_fY * scale)) {
        State(this).buttons |= 1u << button;
        m_pFlash->CaptureMouse();
    }
}
void CFlash_Generic::OnMouseUp(const CKey& key) {
    const unsigned button = key.m_nID;
    const float scale = GetGuiScale();
    if (NtlGfx::MouseButton(Movie(this), button, false, key.m_fX * scale, key.m_fY * scale)) {
        auto& buttons = State(this).buttons;
        const auto wasCaptured = buttons != 0;
        buttons &= ~(1u << button);
        if (wasCaptured && !buttons) ReleaseCapture(m_pFlash);
    }
}
void CFlash_Generic::OnMouseMove(INT, INT positionX, INT positionY) {
    const float scale = GetGuiScale();
    NtlGfx::MouseMove(Movie(this), positionX * scale, positionY * scale);
}
void CFlash_Generic::OnMouseLeave(CComponent*) { NtlGfx::MouseMove(Movie(this), -1, -1); }
void CFlash_Generic::OnMouseWheel(INT, short delta, CPos& pos) {
    const float scale = GetGuiScale();
    NtlGfx::MouseWheel(Movie(this), delta / float(WHEEL_DELTA) * 3, pos.x * scale, pos.y * scale);
}
void CFlash_Generic::OnKeyDown(CComponent*, CInputDevice*, const CKey& key) {
    NtlGfx::Key(Movie(this), key.m_dwVKey, true, Modifiers());
}
void CFlash_Generic::OnKeyUp(CComponent*, CInputDevice*, const CKey& key) {
    NtlGfx::Key(Movie(this), key.m_dwVKey, false, Modifiers());
}
void CFlash_Generic::OnSetAlpha(BYTE alpha) { SetVariableFloat("_root._alpha", alpha * (100.0f / 255.0f)); }
#else
CFlash_Generic::CFlash_Generic(CFlash* pSelf, CONST CHAR*, BOOL, BOOL, BOOL) : m_pFlashObject(NULL), m_pFlash(pSelf) { m_stMovieEndData.Clear(); }
CFlash_Generic::~CFlash_Generic(VOID) {}

BOOL CFlash_Generic::Load(CONST CHAR*, BOOL) { return FALSE; }
VOID CFlash_Generic::Unload(VOID) {}
VOID CFlash_Generic::Update(FLOAT) {}
BOOL CFlash_Generic::SetVariable(const CHAR*, const CHAR*) { return FALSE; }
BOOL CFlash_Generic::SetVariableFloat(const CHAR*, FLOAT) { return FALSE; }
const CHAR* CFlash_Generic::GetVariable(const CHAR*) { return NULL; }
FLOAT CFlash_Generic::GetVariableFloat(const CHAR*) { return 0.0f; }
CRectangle CFlash_Generic::GetFrameResolution(VOID) { return CRectangle(0, 0, 0, 0); }
INT CFlash_Generic::GetFrameCount(VOID) { return 0; }
FLOAT CFlash_Generic::GetFrameRate(VOID) { return 0.0f; }
BOOL CFlash_Generic::IsPlayMovie(VOID) { return FALSE; }
DWORD CFlash_Generic::GetCurrentFrame(VOID) { return 0; }
VOID CFlash_Generic::GotoFrame(DWORD) {}
BOOL CFlash_Generic::SetVariable(const CHAR*, const WCHAR*) { return FALSE; }
const WCHAR* CFlash_Generic::GetVariableWideStr(const CHAR*) { return NULL; }
#endif
#ifdef DBO_GFX_NATIVE
BOOL CFlash_Generic::SetVariable(const CHAR* path, const WCHAR* value) {
    return value && SetVariable(path, NtlUtf16ToUtf8(value).c_str());
}
const WCHAR* CFlash_Generic::GetVariableWideStr(const CHAR* path) {
    const char* value = GetVariable(path);
    if (!value) return nullptr;
    thread_local std::u16string result;
    result = NtlUtf8ToUtf16(value);
    return result.c_str();
}
namespace {
bool ToArrayType(INT type, NtlGfx::ArrayType& result) {
    switch (type) {
        case CFlash::SA_INT: result = NtlGfx::ArrayType::Int; return true;
        case CFlash::SA_DOUBLE: result = NtlGfx::ArrayType::Double; return true;
        case CFlash::SA_FLOAT: result = NtlGfx::ArrayType::Float; return true;
        case CFlash::SA_STRING: result = NtlGfx::ArrayType::String; return true;
        default: return false;
    }
}
}
BOOL CFlash_Generic::SetVariableArray(INT type, const CHAR* path, DWORD index, const VOID* data, DWORD count) {
    auto* movie = Movie(this);
    if (!movie || !path || (count && !data)) return FALSE;
    NtlGfx::ArrayType sdkType;
    if (ToArrayType(type, sdkType)) return NtlGfx::SetArray(movie, sdkType, path, index, data, count);
    if (type != CFlash::SA_WSTRING) return FALSE;
    auto* input = static_cast<const WCHAR* const*>(data);
    std::vector<std::string> strings(count);
    std::vector<const char*> utf8(count);
    for (DWORD entry = 0; entry < count; ++entry) {
        if (input[entry]) strings[entry] = NtlUtf16ToUtf8(input[entry]);
        utf8[entry] = strings[entry].c_str();
    }
    return NtlGfx::SetArray(movie, NtlGfx::ArrayType::String, path, index, utf8.data(), count);
}
BOOL CFlash_Generic::GetVariableArray(INT type, const CHAR* path, DWORD index, VOID* data, DWORD count) {
    auto* movie = Movie(this);
    if (!movie || !path || (count && !data)) return FALSE;
    NtlGfx::ArrayType sdkType;
    if (ToArrayType(type, sdkType)) return NtlGfx::GetArray(movie, sdkType, path, index, data, count);
    if (type != CFlash::SA_WSTRING) return FALSE;
    // Never pass Windows UTF-16 storage to the SDK's macOS wchar_t (UTF-32) API.
    std::vector<const char*> utf8(count);
    if (!NtlGfx::GetArray(movie, NtlGfx::ArrayType::String, path, index, utf8.data(), count)) return FALSE;
    auto& strings = State(this).wideArray;
    strings.clear();
    strings.resize(count);
    auto* output = static_cast<const WCHAR**>(data);
    for (DWORD entry = 0; entry < count; ++entry) {
        if (utf8[entry]) strings[entry] = NtlUtf8ToUtf16(utf8[entry]);
        output[entry] = utf8[entry] ? strings[entry].c_str() : nullptr;
    }
    return TRUE;
}
const CHAR* CFlash_Generic::Invoke(const CHAR* path, const CHAR* format, va_list args) {
    // The SDK expects wchar_t* for %ls; the widget caller supplies UTF-16 WCHAR*.
    if (format && std::strstr(format, "%ls")) return nullptr;
    return NtlGfx::Invoke(Movie(this), path, format, args);
}
void CFlash_Generic::SetResizeType(INT type) {
    auto& state = State(this);
    switch (type) {
        case CFlash::NOSCALE: state.scale = NtlGfx::ScaleMode::NoScale; break;
        case CFlash::SHOWALL: state.scale = NtlGfx::ScaleMode::ShowAll; break;
        case CFlash::EXACTFIT: state.scale = NtlGfx::ScaleMode::ExactFit; break;
        default: return;
    }
    NtlGfx::SetScaleMode(state.movie, state.scale);
}
void CFlash_Generic::SetFrameCallback(BOOL enabled) { State(this).frameCallback = enabled; }
BOOL CFlash_Generic::HasFrameCallback() { return State(this).frameCallback; }
#else
BOOL CFlash_Generic::SetVariableArray(INT, const CHAR*, DWORD, const VOID*, DWORD) { return FALSE; }
BOOL CFlash_Generic::GetVariableArray(INT, const CHAR*, DWORD, VOID*, DWORD) { return FALSE; }
const CHAR* CFlash_Generic::Invoke(const CHAR*, const CHAR*, va_list) { return NULL; }
VOID CFlash_Generic::SetResizeType(INT) {}
VOID CFlash_Generic::SetFrameCallback(BOOL) {}
BOOL CFlash_Generic::HasFrameCallback(VOID) { return FALSE; }
#endif

#ifdef DBO_GFX_D3D9
namespace {
struct FlashDeviceHooks {
    DEVICE_RESTORE_HANDLE release = nullptr;
    DEVICE_RESTORE_HANDLE restore = nullptr;

    int Release() { NtlGfx::DetachRenderer(); return 1; }
    int Restore() {
        if (!NtlGfx::AttachRenderer(static_cast<IDirect3DDevice9*>(RwD3D9GetCurrentD3DDevice())))
            std::fprintf(stderr, "[OpenDBO] GFx D3D9 renderer unavailable; movies will not draw\n");
        return 1;
    }
} flashDevice;
}

void CFlash_Generic::OnPaint() {
    if (!Movie(this)) return;
    const RECT rect = GuiToPixelRect(m_pFlash->GetScreenRect());
    const float viewportScale = 1.0f / GetGuiScale();
    if (const auto* bounds = m_pFlash->IsClipped() ? m_pFlash->GetClippingRect() : nullptr) {
        const RECT pixels = GuiToPixelRect(*bounds);
        const NtlGfx::ClipRect clip{pixels.left, pixels.top, pixels.right - pixels.left, pixels.bottom - pixels.top};
        NtlGfx::Draw(Movie(this), rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, &clip, viewportScale);
    } else {
        NtlGfx::Draw(Movie(this), rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, nullptr, viewportScale);
    }
}

BOOL CFlash_Generic::CreateFlashManager(HWND) {
    if (!flashDevice.release) {
        auto* handler = CNtlDeviceRestoreHandler::GetInstance();
        flashDevice.release = handler->LinkDeviceRelease(&flashDevice, &FlashDeviceHooks::Release);
        flashDevice.restore = handler->LinkDeviceRestore(&flashDevice, &FlashDeviceHooks::Restore);
    }
    flashDevice.Restore();
    return TRUE; // GUI setup must still succeed if the renderer is unavailable.
}
void CFlash_Generic::DeleteFlashManager() {
    NtlGfx::ClearFonts();
    if (!flashDevice.release) return;
    auto* handler = CNtlDeviceRestoreHandler::GetInstance();
    handler->UnLinkDeviceRelease(flashDevice.release);
    handler->UnLinkDeviceRestore(flashDevice.restore);
    flashDevice.release = flashDevice.restore = nullptr;
    flashDevice.Release();
}
void CFlash_Generic::ResetFlashRenderer() { flashDevice.Release(); }
#else
BOOL CFlash_Generic::CreateFlashManager(HWND) { return TRUE; }
VOID CFlash_Generic::DeleteFlashManager(VOID) {
#ifdef DBO_GFX_NATIVE
    NtlGfx::ClearFonts();
#endif
}
VOID CFlash_Generic::ResetFlashRenderer(VOID) {}
#endif
BOOL CFlash_Generic::ParseFlashFont(const CHAR* filename) {
#ifdef DBO_GFX_NATIVE
    if (!filename || !*filename) return TRUE;
    NtlGfx::ClearFonts();
    void* data = nullptr;
    unsigned int length = 0;
    // The GUI pack reader expects a path containing the GUI root.
    if (g_fnCallPack && std::strlen(filename) <= 1021 && std::strstr(filename, "gui"))
        g_fnCallPack(filename, &data, &length);
    std::unique_ptr<unsigned char[]> packed(static_cast<unsigned char*>(data));
    auto tokens = packed && length && length < std::numeric_limits<int>::max()
        ? std::make_unique<CComponentTokenizer>(reinterpret_cast<const char*>(packed.get()), int(length))
        : std::make_unique<CComponentTokenizer>(std::string(filename), false);
    if (!tokens->IsSuccess()) return TRUE; // Font assets are optional in a native installation.
    auto utf8 = [](const std::string& value) {
        const auto decoded = NtlUtf8ToUtf16(value.c_str());
        if (NtlUtf16ToUtf8(decoded.c_str()) == value) return value;
        const auto count = MultiByteToWideChar(CP_ACP, 0, value.c_str(), -1, nullptr, 0);
        if (count <= 0) return value;
        std::u16string converted(count, 0);
        MultiByteToWideChar(CP_ACP, 0, value.c_str(), -1, converted.data(), count);
        return NtlUtf16ToUtf8(converted.c_str());
    };
    for (auto directive = tokens->GetNextToken(); !directive.empty(); directive = tokens->GetNextToken()) {
        if (directive == "fontlib") {
            const auto library = tokens->GetNextToken();
            if (library.empty() || tokens->GetNextToken() != ";") break;
            if (!NtlGfx::AddFontLibrary(library.c_str()))
                std::fprintf(stderr, "[OpenDBO] GFx font library unavailable: %s\n", library.c_str());
        } else if (directive == "map") {
            const auto alias = utf8(tokens->GetNextToken());
            if (alias.empty() || tokens->GetNextToken() != "=") break;
            const auto font = utf8(tokens->GetNextToken());
            auto end = tokens->GetNextToken();
            std::string style = "normal";
            if (end == ",") {
                style = tokens->GetNextToken();
                end = tokens->GetNextToken();
            }
            if (font.empty() || end != ";") break;
            NtlGfx::MapFont(alias.c_str(), font.c_str(), style.c_str());
        }
    }
#endif
    return TRUE;
}
VOID CFlash_Generic::SetScreenSize(INT, INT) {}

END_GUI
