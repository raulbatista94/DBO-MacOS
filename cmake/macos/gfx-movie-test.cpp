#include "NtlGfxMac.h"
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>

// SWF 6, 64x64 stage, two frames at 12 fps. Frame 1 defines keyDown() and
// both frames issue an FSCommand via DoAction/GetURL.
constexpr unsigned char bytes[] = {
    'F','W','S',6,131,0,0,0, 96,0,40,0,0,40,0,0,12,2,0,
    51,3, 0x9b,12,0, 'k','e','y','D','o','w','n',0, 0,0, 35,0,
    0x96,10,0, 7,65,0,0,0, 7,1,0,0,0, // arguments: 'A', one argument
    0x96,5,0, 0,'K','e','y',0, 0x1c,   // GetVariable("Key")
    0x96,8,0, 0,'i','s','D','o','w','n',0, 0x52,0x3e, 0, // CallMethod, Return, End
    23,3, 0x83,19,0, 'F','S','C','o','m','m','a','n','d',':','r','e','a','d','y',0,'o','k',0, 0,
    64,0,
    26,3, 0x83,22,0, 'F','S','C','o','m','m','a','n','d',':','M','o','v','i','e','E','n','d',0,'a','s',0, 0,
    64,0,0,0
};
static_assert(sizeof(bytes) == bytes[4]);

static const char* Invoke(NtlGfxMovie* movie, const char* path, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const auto* result = NtlGfx::Invoke(movie, path, format, args);
    va_end(args);
    return result;
}
static bool Matches(const char* actual, const char* expected) {
    return actual && !std::strcmp(actual, expected);
}
static bool Check(bool value, const char* operation) {
    if (!value) std::fprintf(stderr, "GFx probe failed: %s\n", operation);
    return value;
}

int main() {
    char path[] = "gfx-test-XXXXXX.swf";
    int file = mkstemps(path, 4);
    if (file < 0) return 1;
    bool written = write(file, bytes, sizeof(bytes)) == sizeof(bytes);
    close(file);
    std::vector<std::string> commands;
    const NtlGfx::LoadOptions options{false, [](void* context, const char* command, const char* args) {
        static_cast<std::vector<std::string>*>(context)->emplace_back(std::string(command) + ":" + args);
    }, &commands};
    auto* movie = written ? NtlGfx::Load(path, options) : nullptr;
    unlink(path);
    bool valid = Check(movie && NtlGfx::Count(movie) == 2 && NtlGfx::Rate(movie) == 12 &&
        NtlGfx::Set(movie, "_root.test", "native") && Matches(NtlGfx::Get(movie, "_root.test"), "native"), "load and variables");
    valid &= Check(commands == std::vector<std::string>{"ready:ok"}, "first-frame FSCommand");
    valid &= Check(Matches(Invoke(movie, "_global.parseInt", "%s,%d", "ff", 16), "255") &&
        !Invoke(movie, "_root.nonexistent", nullptr), "Invoke arguments, return, missing method");

    const auto arrayRoundTrip = [movie](NtlGfx::ArrayType type, auto first, auto second) {
        using Element = decltype(first);
        const Element input[] = {first, second};
        Element output{};
        return NtlGfx::SetArray(movie, type, "_root.array", 1, input, 2) &&
            NtlGfx::GetArray(movie, type, "_root.array", 2, &output, 1) && output == second;
    };
    valid &= Check(arrayRoundTrip(NtlGfx::ArrayType::Int, -1, 42) &&
        arrayRoundTrip(NtlGfx::ArrayType::Float, 1.0f, 2.5f) &&
        arrayRoundTrip(NtlGfx::ArrayType::Double, 5.0, 1.125), "numeric arrays with offsets");
    const char* strings[] = {"native", "\xED\x95\x9C\xF0\x9F\x99\x82"};
    const char* output = nullptr;
    valid &= Check(NtlGfx::SetArray(movie, NtlGfx::ArrayType::String, "_root.strings", 0, strings, 2) &&
        NtlGfx::GetArray(movie, NtlGfx::ArrayType::String, "_root.strings", 1, &output, 1) &&
        Matches(output, strings[1]), "UTF-8 string arrays (widget UTF-16 transport)");

    NtlGfx::SetScaleMode(movie, NtlGfx::ScaleMode::ExactFit);
    NtlGfx::ResizeViewport(movie, 128, 128);
    valid &= Check(NtlGfx::MouseMove(movie, 64, 32) && NtlGfx::MouseButton(movie, 0, true, 64, 32) &&
        NtlGfx::MouseButton(movie, 0, false, 64, 32) && NtlGfx::MouseWheel(movie, -3, 64, 32), "mouse event delivery");
    NtlGfx::Advance(movie, 0);
    valid &= Check(NtlGfx::GetNumber(movie, "_root._xmouse") == 32 &&
        NtlGfx::GetNumber(movie, "_root._ymouse") == 16, "ActionScript mouse coordinates after resize");
    NtlGfx::SetScaleMode(movie, NtlGfx::ScaleMode::NoScale);
    NtlGfx::ResizeViewport(movie, 128, 128, 0.5f);
    NtlGfx::MouseMove(movie, 48, 24);
    NtlGfx::Advance(movie, 0);
    valid &= Check(NtlGfx::GetNumber(movie, "_root._xmouse") == 24 &&
        NtlGfx::GetNumber(movie, "_root._ymouse") == 12, "ActionScript mouse coordinates at 2x UI scale");
    valid &= Check(NtlGfx::Key(movie, 'A', true) && Matches(Invoke(movie, "_root.keyDown", nullptr), "true") &&
        NtlGfx::Key(movie, 'A', false) && Matches(Invoke(movie, "_root.keyDown", nullptr), "false"), "ActionScript key state");
    valid &= Check(NtlGfx::AdvanceToEnd(movie, 0.5f, false) && NtlGfx::Frame(movie) == 1 &&
        !NtlGfx::Playing(movie) && !NtlGfx::AdvanceToEnd(movie, 0.09f, false), "one-shot frame completion under catch-up");
    valid &= Check(commands == std::vector<std::string>{"ready:ok", "MovieEnd:as"}, "final-frame FSCommand");
    NtlGfx::Unload(movie);
    NtlGfx::SetPackReader([](const char* name, void** data, int* size) {
        if (std::strcmp(name, "flash/subdir/Test/Test.swf")) return;
        auto* copy = new unsigned char[sizeof(bytes)];
        std::memcpy(copy, bytes, sizeof(bytes));
        *data = copy;
        *size = sizeof(bytes);
    });
    valid &= Check(NtlGfx::AddFontLibrary("subdir\\Test.SWF") &&
        NtlGfx::MapFont("$ProbeFont", "Probe Font", "bolditalic"), "font library and alias registration");
    movie = NtlGfx::LoadFlash("subdir\\Test.SWF", {true});
    NtlGfx::Seek(movie, 1);
    valid &= Check(movie && NtlGfx::Frame(movie) == 1 &&
        NtlGfx::SetNumber(movie, "_root.number", 1.5) && NtlGfx::GetNumber(movie, "_root.number") == 1.5, "pack path, seek, numeric variable");
    valid &= Check(!NtlGfx::AdvanceToEnd(movie, 0, true) && NtlGfx::Frame(movie) == 0 && NtlGfx::Playing(movie), "auto rewind");
    NtlGfx::Unload(movie);
    NtlGfx::ClearFonts();
    NtlGfx::SetPackReader(nullptr);
    return valid ? 0 : 2;
}
