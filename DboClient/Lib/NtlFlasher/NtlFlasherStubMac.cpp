// macOS: see NtlGui/gui_flash_stub_mac.cpp. The Flash movie object and its resource loader are not available yet.
#include "precomp_ntlflasher.h"
#include "NtlFlasherManager.h"

#ifdef DBO_GFX_NATIVE
#include "NtlGfxMac.h"
void LinkFlashResourceLoad(CallFlashResourcePack reader) { NtlGfx::SetPackReader(reader); }
void UnLinkFlashResourceLoad() { NtlGfx::SetPackReader(nullptr); }
#else
void LinkFlashResourceLoad(CallFlashResourcePack) {}
void UnLinkFlashResourceLoad(void) {}
#endif
