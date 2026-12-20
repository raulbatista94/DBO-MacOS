#include "NtlGfxMac.h"
#include <d3d9.h>
#include <SDL3/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

template<class T> struct Com {
    T* ptr = nullptr;
    ~Com() { if (ptr) ptr->Release(); }
    T* operator->() const { return ptr; }
};

static bool Check(HRESULT result, const char* operation) {
    if (SUCCEEDED(result)) return true;
    std::fprintf(stderr, "%s failed: 0x%08x\n", operation, unsigned(result));
    return false;
}

static int Render(SDL_Window* window, bool show) {
    Com<IDirect3D9> d3d;
    d3d.ptr = Direct3DCreate9(D3D_SDK_VERSION);
    if (!d3d.ptr) return 2;
    D3DPRESENT_PARAMETERS params{};
    params.BackBufferWidth = params.BackBufferHeight = 64;
    params.BackBufferFormat = D3DFMT_X8R8G8B8;
    params.SwapEffect = D3DSWAPEFFECT_DISCARD;
    params.hDeviceWindow = window;
    params.Windowed = TRUE;
    Com<IDirect3DDevice9> device;
    if (!Check(d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
        D3DCREATE_HARDWARE_VERTEXPROCESSING, &params, &device.ptr), "CreateDevice")) return 3;
    if (!NtlGfx::AttachRenderer(device.ptr)) {
        std::fprintf(stderr, "GFx renderer initialization failed\n");
        return 4;
    }
    struct Detach { ~Detach() { NtlGfx::DetachRenderer(); } } detach;

    // SWF 6: 64x64 stage, red DefineShape covering [16,48) on both axes,
    // PlaceObject2 at depth 1, one ShowFrame. No assets from the game or SDK.
    static constexpr unsigned char swf[] = {
        70,87,83,6,64,0,0,0,96,0,40,0,0,40,0,0,12,1,0,159,0,1,0,96,160,30,0,160,30,0,1,0,
        255,0,0,0,16,21,74,2,129,228,80,28,170,3,146,192,114,216,0,0,134,6,6,1,0,1,0,0,64,0,0,0
    };
    NtlGfx::SetPackReader([](const char* path, void** data, int* size) {
        if (std::strcmp(path, "flash/render-test.swf")) return;
        auto* bytes = new unsigned char[sizeof(swf)];
        std::memcpy(bytes, swf, sizeof(swf));
        *data = bytes;
        *size = sizeof(swf);
    });
    std::unique_ptr<NtlGfxMovie, decltype(&NtlGfx::Unload)> movie(NtlGfx::Load("flash/render-test.swf"), NtlGfx::Unload);
    NtlGfx::SetPackReader(nullptr);
    if (!movie || NtlGfx::Width(movie.get()) != 64 || NtlGfx::Height(movie.get()) != 64) return 5;
    const auto drawAndCheck = [&](const NtlGfx::ClipRect* clip, float viewportScale = 1.0f) -> int {
        if (!Check(device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE), "SetRenderState")) return 6;
        if (!Check(device->Clear(0, nullptr, D3DCLEAR_TARGET, 0xff102040, 1, 0), "Clear") ||
            !Check(device->BeginScene(), "BeginScene")) return 6;
        const bool drawn = NtlGfx::Draw(movie.get(), 0, 0, 64, 64, clip, viewportScale);
        if (!Check(device->EndScene(), "EndScene") || !drawn) return 7;
        DWORD blend = TRUE;
        if (!Check(device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend), "GetRenderState") || blend) return 7;

        Com<IDirect3DSurface9> target, readback;
        if (!Check(device->GetRenderTarget(0, &target.ptr), "GetRenderTarget") ||
            !Check(device->CreateOffscreenPlainSurface(64, 64, params.BackBufferFormat, D3DPOOL_SYSTEMMEM,
                &readback.ptr, nullptr), "CreateOffscreenPlainSurface") ||
            !Check(device->GetRenderTargetData(target.ptr, readback.ptr), "GetRenderTargetData")) return 8;
        D3DLOCKED_RECT locked{};
        if (!Check(readback->LockRect(&locked, nullptr, D3DLOCK_READONLY), "LockRect")) return 9;
        const auto* pixels = static_cast<const unsigned char*>(locked.pBits);
        const auto color = [&](int column, int row) {
            const auto* pixel = pixels + row * locked.Pitch + column * 4;
            return unsigned(pixel[2]) << 16 | unsigned(pixel[1]) << 8 | pixel[0];
        };
        const auto center = color(32, 32), corner = color(4, 4), edge = color(20, 32);
        readback->UnlockRect();
        std::printf("SWF center=%06x, corner=%06x, edge=%06x%s\n", center, corner, edge,
            clip ? " (after reset, clipped)" : (viewportScale != 1.0f ? " (2x UI scale)" : ""));
        const unsigned expectedCorner = viewportScale == 1.0f ? 0x102040 : 0xff0000;
        return center == 0xff0000 && corner == expectedCorner && edge == (clip ? 0x102040 : 0xff0000) ? 0 : 10;
    };
    if (int result = drawAndCheck(nullptr)) return result;
    NtlGfx::SetScaleMode(movie.get(), NtlGfx::ScaleMode::NoScale);
    if (int result = drawAndCheck(nullptr, 0.5f)) return result;
    NtlGfx::SetScaleMode(movie.get(), NtlGfx::ScaleMode::ExactFit);
    NtlGfx::DetachRenderer();
    if (NtlGfx::Draw(movie.get(), 0, 0, 64, 64) || !Check(device->Reset(&params), "Reset") ||
        !NtlGfx::AttachRenderer(device.ptr)) return 11;
    const NtlGfx::ClipRect clip{24, 0, 40, 64};
    if (int result = drawAndCheck(&clip)) return result;

    if (show) {
        if (!Check(device->Present(nullptr, nullptr, nullptr, nullptr), "Present")) return 12;
        const auto deadline = SDL_GetTicks() + 2500;
        while (SDL_GetTicks() < deadline) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return 0;
            SDL_Delay(16);
        }
    }
    return 0;
}

int main(int argc, char** argv) {
    const bool show = argc == 2 && std::strcmp(argv[1], "--show") == 0;
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);
    setenv("SDL_VULKAN_LIBRARY", "/opt/homebrew/lib/libvulkan.1.dylib", 0);
    setenv("VK_ICD_FILENAMES", "/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json", 0);
    setenv("MVK_CONFIG_VK_SEMAPHORE_SUPPORT_STYLE", "3", 0);
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    auto* window = SDL_CreateWindow("GFx D3D9 synthetic SWF", 256, 256,
        SDL_WINDOW_VULKAN | (show ? 0 : SDL_WINDOW_HIDDEN));
    if (!window) std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
    const int result = window ? Render(window, show) : 1;
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
