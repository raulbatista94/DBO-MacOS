# Native macOS client port (arm64, no Wine, no VM)

Status: **the native client is playable.** It renders the game in full colour through Direct3D 9 on DXVK/MoltenVK at
about 120-240 fps on an M1 Max, reads the 11 GB of pack files, connects to the Docker game server, logs in, passes server,
character and channel selection and enters the world (HUD, NPCs, other players, walking). Sound, movies, the shader
effects and the self-contained `OpenDBO.app` work. Native Flash rendering is opt-in. IME preedit is implemented but
not yet manually verified. `docs/MACOS-WINE.md` is the older route through Wine.

## Build and run

Use Apple Silicon macOS with Xcode Command Line Tools (`xcode-select --install`) and native Homebrew at
`/opt/homebrew`. A fresh clone contains the game source and precompiled game shaders. The build downloads the
pinned DXVK and pugixml sources. Game data is required only to run the app.

```sh
brew install cmake ninja meson pkgconf python glslang molten-vk vulkan-loader sdl3 sse2neon libogg libvorbis mpg123
scripts/macos/build-dxvk.sh                       # DXVK native Direct3D 9 -> build/dxvk (clones + patches DXVK)
scripts/macos/build-client.sh OpenDBO             # every client library and the game -> build/macos/OpenDBO
scripts/macos/package-app.sh                      # -> build/macos/OpenDBO.app
```

Once compatible OpenDBO game data is available locally, either use `OPENDBO_HOME` or package with `--game-dir`:

```sh
scripts/macos/run-native-client.sh                # runs it on DboClient/DragonBall
scripts/macos/run-native-client.sh --id=admin12 --pass=password    # fills the login form and presses Start
scripts/macos/package-app.sh --game-dir "$PWD/DboClient/DragonBall"  # -> build/macos/OpenDBO.app, self-contained, ad-hoc signed
scripts/macos/build-shaders.py --embedded         # only after a shader's HLSL changed: recompiles DboClient/macos_shaders (needs Wine Stable)
```

The login server comes from `ConfigOptions.xml` (`/config_options/op`, `ip` and `port`). To use another one without editing
the file, pass `--server=<host>[:<port>]` (e.g. `--server=localhost` or `--server=192.168.1.20:20200`) or set
`OPENDBO_SERVER` the same way. To pass an override to the app from Terminal, run
`open -n build/macos/OpenDBO.app --args --server=192.168.1.20:20200`. The command line wins, and a missing port keeps
the file's port. The client prints `[OpenDBO] login server ... (override)`.
This works on Windows too. Only servers that speak this repository's protocol and use its game data are supported.

The app finds the game data in `$OPENDBO_HOME`, then the directory recorded in `Contents/Resources/game.path`,
then `~/Library/Application Support/OpenDBO/game`, then the working directory. Omit `--game-dir` for distribution:
it embeds a local absolute path, not the data. The Docker servers must be running (`OpenDBO Server.command`).

The macOS UI follows the display's Retina scale independently of the 3D resolution. To override it for one run,
launch the executable with `OPENDBO_UI_SCALE=1.5 build/macos/OpenDBO.app/Contents/MacOS/OpenDBO`. Use `1` for the
original size. Values from `1` to `3` are supported; the client lowers the scale if needed to fit the legacy dialogs.

### Enable animated login and loading backgrounds

These backgrounds are Scaleform SWF movies. The SDK-free build uses Flash stubs, so the backgrounds and other
Flash widgets will be blank even when the game packs are present. To enable them in the standard native app:

```sh
brew install jpeg-turbo mingw-w64
GFXSDK_DIR="/path/to/GFx SDK 3.3" scripts/macos/build-client.sh --with-gfx OpenDBO gfx_movie_test gfx_d3d9_test
ctest --test-dir build/macos --output-on-failure
scripts/macos/package-app.sh --game-dir "$PWD/DboClient/DragonBall"
```

Supply your own licensed GFx 3.3 source SDK; it is not included in this repository. Install Wine Stable to provide
Wine and `d3dcompiler_47` for offline shader compilation. The packaged app includes the JPEG decoder and runs
natively. The build directory remembers the selection; use `--without-gfx` to return to the SDK-free build.

Development aids (macOS only, off by default): `OPENDBO_TRACE=1` prints the window pump, socket events and network
lines; `OPENDBO_AUTOSHOT=N[,M...]` writes the Direct3D back buffer to `ScreenShot/autoshot_N.bmp` after N seconds (useful
because `screencapture` needs a permission this setup does not have); `OPENDBO_INPUT="sec:click:x,y;sec:text:abc;sec:key:vk;sec:hold:W,3;sec:wheel:-5;sec:rdrag:700,0;..."` replays clicks, typed text, key presses,
held keys, and SDL wheel notches and relative right-button drag events in pixels;
`OPENDBO_TRACE_AUDIO=1`, `OPENDBO_TRACE_TEXTURE=1` and `OPENDBO_TRACE_SHADER=1` print the audio mixer, decal textures and the
shader / effect cache; `OPENDBO_DUMP_RT=<seconds>` writes the world render target and the composited back buffer to
`ScreenShot/rt_*.bmp`; `OPENDBO_DUMP_SHADERS=<dir>` collects the HLSL the cache is missing; `kill -USR2 <pid>` prints the
main thread's stack. To stop a run, `kill -9` the process.

## State of the port

| Area | State |
|---|---|
| Build | CMake generated from the `.vcxproj` files (`scripts/macos/gen-client-cmake.py`); ~1,350 files compile for arm64, RenderWare in plain C |
| Window, input, cursor, timers | **works** (SDL3; `NtlWindowMac.cpp`), DirectInput keyboard emulated; IME preedit bridge tested, the focused input box reports its caret as the candidate-window position (`NtlMacSetTextInputArea`); a real input method not tried by hand |
| Rendering | **works**: Direct3D 9 through DXVK 3.2 patched for MoltenVK (`scripts/macos/dxvk-macos.patch`) |
| GUI text | **works** (CoreText replaces GDI/Uniscribe) |
| Pack files, tables, XML | **works** (XML on pugixml; pack reads fixed to honour `OVERLAPPED` offsets) |
| Network | **works** (Winsock events and `WSAAsyncSelect` emulated on `poll`): login, server select, character select, channel select, game server |
| World | **works**: the character enters the village, NPCs and the HUD show, click-to-move walks (the server confirms the new position and state) |
| 3D scenes | **works**: terrain, buildings, vegetation, characters (toon shading and outlines), water, particles, shadows, render-to-texture (minimap, HUD portrait, character viewer) |
| Shaders / effects | **works**: HLSL is compiled offline (`scripts/macos/build-shaders.py`, vkd3d-shader through Wine's `d3dcompiler_47`) into `DboClient/macos_shaders`; `NtlD3dxEffectMac.cpp` looks the byte code up for `D3DXCompileShader` and implements `ID3DXEffect` (techniques, passes, states, constants through the constant table). Terrain shader, vegetation wind, soft particles, bloom, dynamic shadows, depth atmosphere, FXAA/SSAA and the post-effect cameras are available through the in-game options |
| Flash UI | **opt-in**: packaged build renders the original login and Majin world-loading SWFs from the packs. Native probes cover mouse/keyboard input, font registration, callbacks and ActionScript calls. Live widget interaction and font rendering still need coverage; Flash text/IME and some API operations are unsupported. SDK-free builds still use stubs |
| Audio | **works**: `NtlAudioMac.cpp` implements the FMOD calls on SDL3 audio (WAV incl. ADPCM, Ogg Vorbis, MP3; volume, pitch, 3D, channel groups, fades) |
| Movies | **works**: logo / opening movies (pl_mpeg video, audio through the `waveOut` emulation on SDL) |
| Packaging | `scripts/macos/package-app.sh` builds `OpenDBO.app` (SDL3, Vulkan loader, MoltenVK and DXVK inside, ad-hoc signed). `--sign <identity>` adds the hardened runtime and a secure timestamp; an Apple Development–signed build with the hardened runtime was verified to run. Notarization needs a Developer ID Application certificate (see below) |

The renderer uses static vertex strides and completion fences on macOS. DXVK now fails fast on device loss or a command-completion
timeout (5 s) instead of attempting GPU cleanup on that path: it logs `DxvkSubmissionQueue: ... aborting` to stderr and
`OpenDBO_d3d9.log`, and the process ends with SIGABRT (exit 134) after flushing `dbolog.txt`. Automatic recovery is not implemented.
`OPENDBO_TEST_GPU_FAULT=device-lost@<seconds>` or `hang@<seconds>` injects one such failure that many seconds after the first
GPU submission, to test this path; both were verified in the world. The game folder path must be shorter than 200 characters (the
original limit, sized for the 260-character Windows paths); 199 was verified to render the world, and a longer one now shows a
native alert (`MessageBoxA` in `NtlWindowMac.cpp`, SDL3) instead of quitting silently. The client writes `dbolog.txt`
in the writable game-data directory. Keyboard movement, login and chat were verified with scripted input; so were the wheel (zoom) and the right-drag camera
(mouse capture through `SetCursorPos`/`GetCursorPos` at Retina density 2), and the audio mixer feeding the output device.
What a person still has to judge: the feel of a real mouse or trackpad, hearing the sound, and a real input method. The Windows `Release|x64` build passed with MSVC v142 using `-SkipInstall -SkipCopyBack`.

For performance diagnosis, `OPENDBO_FPS_TRACE=1` reports game-loop FPS every 10 seconds. At 1920x1080 with a 240 FPS cap,
the packaged GFx build measured 232-234 FPS in a stationary village scene with `MTL_DEBUG_LAYER` off. A comparable
validated run of the packaged GFx build measured 123-126 FPS. These counters do not measure display refresh or dropped presents.

The grayscale / washed-out / translucent / white-box look the first builds had was one bug: a depth-compare sample
(`OpImageSampleDref*`) next to ordinary samples makes MoltenVK declare the image as a depth texture, so every sample returned
the red channel in all four. DXVK's fixed-function shader and its SM1-3 translation no longer emit that path on macOS
(`dxvk-macos.patch`; shadow-map sampling is not used by this client).

DXVK needs four things MoltenVK does not offer, all patched: the portability instance extension, geometry shaders /
cull distance / depth clip (only Direct3D 10/11 use them), and `nullDescriptor` (replaced by zero-filled dummy buffers
and 1x1 dummy images for slots nothing is bound to).


## Notarizing a release

Needs an Apple Developer Program membership and a "Developer ID Application" certificate in the keychain
(`security find-identity -v -p codesigning` lists it; an "Apple Development" one is not enough). Then:

```sh
xcrun notarytool store-credentials opendbo-notary --apple-id <id> --team-id <team>   # once; asks for an app-specific password
scripts/macos/package-app.sh --sign "Developer ID Application: <name> (<team>)"      # no --game-dir for a release
ditto -c -k --keepParent build/macos/OpenDBO.app build/macos/OpenDBO.zip
xcrun notarytool submit build/macos/OpenDBO.zip --keychain-profile opendbo-notary --wait
xcrun stapler staple build/macos/OpenDBO.app && spctl -a -vv build/macos/OpenDBO.app
```

No entitlements are passed: the client loads only libraries from its own bundle. A hardened-runtime build reached the login
screen without any (2026-12-19); the world was not entered with it, so check that once before a release.

## What was measured

- Size: about 2.8 million lines of C++ in `DboClient` and `NtlLib`, written against Win32 and Visual Studio.
- Graphics: Direct3D 9 only. 27 client source files call the device directly, plus RenderWare's D3D9 driver
  (RenderWare's source is in `DboClient/Renderware`).
- D3DX: mostly the math types (`D3DXVECTOR3`, `D3DXMATRIX`, ...). The effect framework and the shader compiler
  (`D3DXCompileShader`, `ID3DXEffect`) are used in about nine files: terrain, vegetation, soft particles, bloom,
  dynamic shadows, depth atmosphere and the post-effect cameras.
- Flash UI: through Scaleform GFx 3.3, wrapped in `Lib/NtlFlasher` and `Lib/NtlGui/gui_flash_generic.cpp`. The SDK
  (`~/Projects/DBO/downloads/gfx`) ships **its full source** (344 `.cpp` files), including `GRendererD3D9` and OpenGL
  renderers (`GRendererOGL`, `GRendererOGL2`). The shipped source predates Apple Silicon and needs a platform port before it can be used.
- DirectInput: used only by `NtlWorldDI` (two copies): one keyboard device that fills a 256-byte key array.
- Text: the GUI draws fonts with GDI (`CreateFont`, `TextOut`, a DIB section) and uses Uniscribe (`ScriptString*`) for
  caret positions. To be backed by CoreText.
- MSXML (`IXMLDOMNode`, `IXMLDOMElement`, `_variant_t`): about 20 files in NtlSimulation and NtlPresentation. To be
  backed by pugixml (`third_party/pugixml-1.16`).
- Other Windows pieces: DirectSound/FMOD, DirectShow movies (the files are mp4), registry, COM,
  BugTrap, Discord RPC, 25 files with inline assembly.
- The server already builds on Linux through a Win32 shim (`NtlLib/Shared/NtlPlatform/linux_shim`) and generated
  CMake lists (`scripts/linux/gen-cmake-sources.py`). The client port starts from that.
- First probe (`scripts/macos/port-probe.py`): 0 of 40 `NtlCore` files compile, because the shim has no
  `windowsx.h` / `winuser.h`. Each missing header exposes the next layer; 81 distinct Win32 windowing symbols
  (687 uses) are used in the client.

## Plan

1. **Compatibility layer (`macos_shim`).** Windows headers and types the client needs (windowing messages, GDI
   structs, COM basics), built on the server shim. Goal: every client library passes `port-probe.py`.
2. **CMake for the client**, generated from the `.vcxproj` files like the server. Build the libraries natively
   with clang for arm64: NtlCore, NtlFramework, NtlGui, NtlSimulation, NtlPresentation, RenderWare, the plugins.
3. **Window and input on SDL3.** Replace the Win32 window, message loop, DirectInput and cursor code.
4. **Rendering.** Keep the Direct3D 9 call sites and run them on a native D3D9-to-Vulkan layer (DXVK built for
   macOS) over MoltenVK. This is the same translation the Wine setup already uses, without Wine. Shaders are
   precompiled offline to bytecode (HLSL compiler on the Windows VM, or vkd3d-shader), so the runtime shader
   compiler is not needed. The few `ID3DXEffect` users are ported by hand.
5. **Flash UI.** Port GFx 3.3 to arm64 and build its D3D9 renderer against the layer from step 4.
6. **Audio, movies, the rest.** FMOD has a macOS library; movies move from DirectShow to AVFoundation; BugTrap,
   Discord and the patcher are dropped or replaced; inline assembly is rewritten in C++.
7. **Package** as a signed, notarized `OpenDBO.app`.

## Main risks

- DXVK on MoltenVK does not support every Direct3D 9 feature; some effects may need workarounds.
- The Win32 layer touches many files, so step 1 is large even though it is mechanical.
- Every visual result needs a person looking at the screen. The game's data (`pack/*.pak`) is used as it is.

## Progress (syntax-only compile of every library, `scripts/macos/port-probe.py`)

The layer lives in `NtlLib/Shared/NtlPlatform/macos_shim` (first on the include path, then the server's `linux_shim`).
Direct3D 9, D3DX and COM headers come from DXVK's native headers (`third_party/dxvk`, not committed: clone
`https://github.com/doitsujin/dxvk` and run `git submodule update --init include/native/directx`). x86 SIMD in
RenderWare maps to NEON through `sse2neon` (`brew install sse2neon`).

| Library | Files that compile | Blocked by |
|---|---|---|
| NtlCore | 35 / 40 | BugTrap, NetAPI (`lm.h`), `ddraw.h`, SEH helper `GetExceptionCode` |
| NtlFramework | 9 / 10 | one address-of-temporary / handle detail |
| NtlSound | 17 / 18 | one SSE pause intrinsic |
| NtlMovie | 3 / 3 | |
| NtlGui | 91 / 93 | `wchar_t` vs `char16_t` in the GFx API (1 file); needs the GFx include path |
| NtlSimulation | 207 / 219 | `GetAncestor`, a few type/iterator details |
| NtlPresentation | 210 / 220 | `winternl.h`, DIK_* keys, D3D line-state helpers, `GetExceptionCode` |
| NtlFlasher | 1 / 3 | `wchar_t` vs `char16_t` in the GFx API, `VK_F15` |
| Client (the game executable) | 314 / 347 | waveOut audio structs, `LoadCursorFromFile`, `ShellExecute`, `COPYDATASTRUCT`, `imagehlp.h`, a few overload details |

Done: the whole shared precompiled header (Windows headers, Direct3D 9, RenderWare) compiles on arm64.
The client's wide strings were rewritten with the server's `fix-wide-literals.py` (`L"..."` -> `NTL_W("...")`,
`wchar_t` -> `WCHAR`, `std::wstring` -> `NtlWString`); on Windows these expand to the same tokens.

MSXML is done: the client's `IXMLDOMNode`/`IXMLDOMElement`/`_variant_t` calls run on the server's pugixml
DOM (`NtlLib/Shared/NtlXMLLoader/NtlXMLDocLinux.cpp`), extended with the write side the model, item and
character script tools use (`createElement`, `createTextNode`, `createProcessingInstruction`, `appendChild`,
`put_text`, `setAttribute`, `save`). A native arm64 round trip (create, save, reload, XPath, attribute read,
XML escaping) passes. The server's `NtlPlatformLinux*.cpp` also compile and link on macOS now
(`__APPLE__` branches for `stat` times, `strerror_r`, random bytes and memory status).
MSVC's `for each(T x in c)` was rewritten to range-for with `scripts/macos/fix-for-each.py` (143 loops in 41 files;
the Windows build is unchanged in meaning but has not been re-run).

GDI text is done: fonts, memory DCs, DIB sections, `TextOut`, text metrics and private font files run on
CoreText / CoreGraphics (`NtlGdiMac.cpp`), and the Uniscribe calls of the text box (caret to x, x to caret, word
stops) are implemented on the same measurement (`NtlUniscribeMac.cpp`, left-to-right, no shaping: enough for Latin,
CJK and Hangul). A native test renders bold Latin, Hangul and Japanese white-on-black into a DIB the way the font
manager expects (greyscale coverage, no LCD smoothing) and checks metrics and caret maths. Open points: tune the
glyph weight against the font manager's alpha cut-off (`GUI_FONT_ALPHA_FIX_VALUE`), which was tuned for GDI;
the Windows IME (`imm32`) is stubbed and will be replaced by SDL3 text input and composition events.

## Original GFx SDK compile probes

The SDK-free client does not require the SDK. The following diagnostic targets compile the original SDK sources
directly. For a working native renderer, use the `--with-gfx` build above instead:

```sh
cmake -S cmake/macos -B build/gfx-probe -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 -DDBO_GFX_PROBE=ON -DGFXSDK_DIR="$HOME/Projects/DBO/downloads/gfx/GFx SDK 3.3"
cmake --build build/gfx-probe --target gfx_sdk_probe gfx_d3d9_probe --parallel 2 -- -k 0
```

The original SDK probes fail on arm64 CPU detection, integer widths, atomics and D3DX declarations. The native
client build applies its compatibility changes to a build-tree copy of the SDK.

Two more source rewrites for clang, both repeatable with the probe: `--fix-temporaries` (MSVC lets a temporary bind to a
`T&`: `T& x = f();` becomes a copy, an argument becomes `NtlAsLvalue(expr)`, see `NtlLvalue.h`; about 1,300 sites in the libraries and the game executable), and the
`typename` keyword in the GUI signal/slot templates. Five UTF-16 source files were converted to UTF-8 with BOM (clang
cannot read UTF-16). `#if defined(_MSC_VER) && _MSC_VER >= 1400` (use the `_s` CRT functions) became
`!defined(_MSC_VER) || ...` in 32 files. Scaleform GFx 3.3 takes `wchar_t`, which is 4 bytes on macOS: it needs a
conversion layer at the GFx boundary (step 5).

Next: the registry/DirectInput/library implementations in
`NtlPlatformMac.cpp`, then CMake for the libraries.
