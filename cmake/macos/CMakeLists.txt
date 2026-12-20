# Native macOS (arm64) build of the Dragon Ball Online client. See docs/MACOS-NATIVE-PORT.md.
#
#   python3 scripts/macos/gen-client-cmake.py        # source lists from the .vcxproj files
#   scripts/macos/build-client.sh                    # configure + build with Ninja
#
# Every Visual Studio project becomes a static library; the compiler setup is the one scripts/macos/port-probe.py
# uses. Sources that do not build yet are listed in excluded-sources.txt.
cmake_minimum_required(VERSION 3.20)
project(OpenDBOClient C CXX OBJC OBJCXX)

get_filename_component(DBO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(DBO_SHIM        "${DBO_ROOT}/NtlLib/Shared/NtlPlatform/macos_shim")
set(DBO_SERVER_SHIM "${DBO_ROOT}/NtlLib/Shared/NtlPlatform/linux_shim")
set(DBO_PLATFORM    "${DBO_ROOT}/NtlLib/Shared/NtlPlatform")
set(DBO_DXVK        "${DBO_ROOT}/third_party/dxvk/include/native")
option(DBO_C_AS_CXX "Compile the RenderWare C sources as C++" OFF)
set(GFXSDK_DIR      "$ENV{HOME}/Projects/DBO/downloads/gfx/GFx SDK 3.3" CACHE PATH "Scaleform GFx 3.3 SDK")
option(DBO_GFX_PROBE "Add experimental, isolated GFx SDK compile targets (not linked into the client)" OFF)
option(DBO_GFX_NATIVE "Build native macOS GFx support from the local source SDK" OFF)
option(DBO_GFX_D3D9 "Enable the native GFx D3D9 renderer (requires offline shader compilation under Wine)" OFF)
if(DBO_GFX_D3D9 AND NOT DBO_GFX_NATIVE)
    message(FATAL_ERROR "DBO_GFX_D3D9 requires DBO_GFX_NATIVE")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

if(DBO_GFX_NATIVE)
    include(gfx-native.cmake)
endif()

if(DBO_GFX_PROBE)
    if(NOT EXISTS "${GFXSDK_DIR}/Include/GTypes.h" OR NOT EXISTS "${GFXSDK_DIR}/Src/GKernel/GAtomic.cpp")
        message(FATAL_ERROR "DBO_GFX_PROBE requires the GFx 3.3 source SDK at GFXSDK_DIR")
    endif()
    add_library(gfx_sdk_probe OBJECT EXCLUDE_FROM_ALL
        "${CMAKE_CURRENT_LIST_DIR}/gfx-sdk-probe.cpp"
        "${GFXSDK_DIR}/Src/GKernel/GAtomic.cpp"
        "${GFXSDK_DIR}/Src/GKernel/GTimer.cpp")
    target_include_directories(gfx_sdk_probe PRIVATE "${GFXSDK_DIR}/Include" "${GFXSDK_DIR}/Src")
    target_compile_options(gfx_sdk_probe PRIVATE -Wno-register)

    add_library(gfx_d3d9_probe OBJECT EXCLUDE_FROM_ALL "${GFXSDK_DIR}/Src/GRenderer/GRendererD3DxImpl.cpp")
    target_include_directories(gfx_d3d9_probe PRIVATE "${GFXSDK_DIR}/Include" "${GFXSDK_DIR}/Src" "${GFXSDK_DIR}/Src/GRenderer")
    target_include_directories(gfx_d3d9_probe SYSTEM PRIVATE "${DBO_SHIM}" /opt/homebrew/include "${DBO_SERVER_SHIM}" "${DBO_DXVK}/directx")
    target_compile_options(gfx_d3d9_probe PRIVATE "SHELL:-idirafter ${DBO_DXVK}/windows" -fms-extensions -Wno-register -ferror-limit=20)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/generated/projects.cmake")

# One include order for everything: the Win32 shim first, then Homebrew, the server's Linux layer, the platform
# headers, DXVK's Direct3D 9 / D3DX headers; DXVK's Windows base types go last.
set(DBO_COMMON_INCLUDES
    "${DBO_PLATFORM}")
set(DBO_COMMON_SYSTEM_INCLUDES
    "${DBO_SHIM}" "/opt/homebrew/include" "${DBO_SERVER_SHIM}" "${DBO_DXVK}/directx")

add_library(dbo_common INTERFACE)
target_include_directories(dbo_common INTERFACE ${DBO_COMMON_INCLUDES})
target_include_directories(dbo_common SYSTEM BEFORE INTERFACE ${DBO_COMMON_SYSTEM_INCLUDES})
target_compile_options(dbo_common INTERFACE
    "SHELL:-idirafter ${DBO_DXVK}/windows"
    -w
    $<$<COMPILE_LANGUAGE:CXX>:-fms-extensions>
    $<$<COMPILE_LANGUAGE:CXX>:-fdelayed-template-parsing>
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-address-of-temporary>
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-register>
    $<$<COMPILE_LANGUAGE:CXX>:-Wno-c++11-narrowing>
    $<$<COMPILE_LANGUAGE:C>:-fms-extensions>
    # RenderWare is K&R-era C
    $<$<COMPILE_LANGUAGE:C>:-Wno-implicit-function-declaration>
    $<$<COMPILE_LANGUAGE:C>:-Wno-int-conversion>
    $<$<COMPILE_LANGUAGE:C>:-Wno-incompatible-pointer-types>
    $<$<COMPILE_LANGUAGE:C>:-Wno-error=implicit-int>
    $<$<COMPILE_LANGUAGE:C>:-Wno-return-mismatch>
    -ffast-math
    -mms-bitfields
    -gline-tables-only
    -ferror-limit=0)
target_compile_definitions(dbo_common INTERFACE NDEBUG WIN64 _WIN64 NOASM DBO_GFX_STUB)

set(DBO_LIBRARY_TARGETS "")
foreach(project ${DBO_CLIENT_PROJECTS})
    include("${CMAKE_CURRENT_LIST_DIR}/generated/${project}.cmake")
    if(NOT ${project}_SOURCES)
        continue()
    endif()

    # The game executable is built as a library for now: its link step needs the whole platform layer first.
    add_library(${project} STATIC ${${project}_SOURCES})
    target_link_libraries(${project} PUBLIC dbo_common)
    target_include_directories(${project} PRIVATE ${${project}_INCLUDES})
    target_compile_definitions(${project} PRIVATE ${${project}_DEFINES})
    if(${project}_UNICODE)
        target_compile_definitions(${project} PRIVATE UNICODE _UNICODE)
    else()
        target_compile_definitions(${project} PRIVATE _MBCS)
    endif()
    set_target_properties(${project} PROPERTIES CXX_STANDARD ${${project}_CXX_STANDARD})

    # The precompiled header of the project is force-included into its C++ sources (the real PCH is a Windows
    # build optimisation; macOS compiles the header per file).
    if(${project}_PCH)
        foreach(source ${${project}_SOURCES})
            get_filename_component(extension "${source}" EXT)
            if(extension MATCHES "\\.(cpp|cc|cxx)$" AND NOT source IN_LIST ${project}_NO_PCH_SOURCES)
                set_property(SOURCE "${source}" APPEND PROPERTY COMPILE_OPTIONS -include "${${project}_PCH}")
            endif()
        endforeach()
        # the header sits next to the project files
        list(GET ${project}_SOURCES 0 first_source)
        get_filename_component(project_directory "${first_source}" DIRECTORY)
        target_include_directories(${project} PRIVATE "${project_directory}")
    endif()
    # RenderWare's C sources include <windows.h> and Direct3D 9, whose macOS stand-ins are C++: compile them as C++.
    # (Lua and the bundled libpng/zstd are plain C and stay C.)
    if(DBO_C_AS_CXX AND NOT project MATCHES "^(Lua)$")
        foreach(source ${${project}_SOURCES})
            if(source MATCHES "\\.c$" AND NOT source MATCHES "lpng1012|zstd")
                set_source_files_properties("${source}" PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-x;c++;-std=gnu++17;-Wno-c++11-narrowing")
            endif()
        endforeach()
    endif()
    list(APPEND DBO_LIBRARY_TARGETS ${project})
endforeach()

if(DBO_GFX_NATIVE)
    # Keep SDK headers/ABI out of the Win32-shim targets. DBO_GFX_STUB hides
    # the legacy D3D9 backend; only the macOS implementation sees this switch.
    set_property(SOURCE "${DBO_ROOT}/DboClient/Lib/NtlGui/gui_flash_stub_mac.cpp"
        "${DBO_ROOT}/DboClient/Lib/NtlFlasher/NtlFlasherStubMac.cpp"
        APPEND PROPERTY COMPILE_DEFINITIONS DBO_GFX_NATIVE)
    target_link_libraries(NtlGui PRIVATE gfx_native)
    target_link_libraries(NtlFlasher PRIVATE gfx_native)
endif()

# Platform layer: the server's portable Win32 emulation, plus the GDI text layer and the window/input layer.
set(DBO_PLATFORM_SOURCES
    "${DBO_PLATFORM}/NtlWideLinux.cpp"
    "${DBO_PLATFORM}/NtlPlatformLinuxCrt.cpp"
    "${DBO_PLATFORM}/NtlPlatformLinux.cpp"
    "${DBO_PLATFORM}/NtlGdiMac.cpp"
    "${DBO_PLATFORM}/NtlUniscribeMac.cpp"
    "${DBO_PLATFORM}/NtlPlatformMac.cpp"
    "${DBO_PLATFORM}/NtlNetEventsMac.cpp"
    "${DBO_PLATFORM}/NtlWindowMac.cpp"
    "${DBO_PLATFORM}/NtlD3dxMac.cpp"
    "${DBO_PLATFORM}/NtlD3dxEffectMac.cpp"
    "${DBO_PLATFORM}/NtlWaveOutMac.cpp"
    "${DBO_PLATFORM}/NtlAudioMac.cpp"
    "${DBO_PLATFORM}/NtlD3dxMathMac.c"
    "${DBO_ROOT}/DboClient/Lib/Discord/DiscordStub.cpp"
    "${DBO_ROOT}/NtlLib/Shared/NtlXMLLoader/NtlXMLDocLinux.cpp")
add_library(NtlPlatformMac STATIC ${DBO_PLATFORM_SOURCES})
# precompiled shaders (scripts/macos/build-shaders.py): the repository copy for runs from the build tree; a bundle carries its own
set_source_files_properties("${DBO_PLATFORM}/NtlD3dxEffectMac.cpp" PROPERTIES COMPILE_DEFINITIONS "DBO_SHADER_DIR=\"${DBO_ROOT}/DboClient/macos_shaders\"")
target_link_libraries(NtlPlatformMac PUBLIC dbo_common)
target_include_directories(NtlPlatformMac PRIVATE "${DBO_ROOT}/DboClient/Renderware/Include" "${DBO_ROOT}/DboClient/Lib/Discord" "${DBO_ROOT}/third_party/pugixml-1.16/src" "${DBO_ROOT}/NtlLib/Shared/NtlXMLLoader")
add_library(pugixml STATIC "${DBO_ROOT}/third_party/pugixml-1.16/src/pugixml.cpp")
find_library(SDL3_LIBRARY SDL3 PATHS /opt/homebrew/lib REQUIRED)
# audio decoders, linked statically so the app bundle needs no extra dylibs
foreach(audio_library vorbisfile vorbis ogg mpg123)
    find_library(DBO_AUDIO_${audio_library} NAMES lib${audio_library}.a PATHS /opt/homebrew/lib REQUIRED)
    list(APPEND DBO_AUDIO_LIBRARIES "${DBO_AUDIO_${audio_library}}")
endforeach()
target_link_libraries(NtlPlatformMac PUBLIC ${DBO_AUDIO_LIBRARIES})
target_link_libraries(NtlPlatformMac PUBLIC "${SDL3_LIBRARY}" pugixml "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation" iconv)

# The game: main() + every client library. Apple's linker resolves symbols across archives in any order.
# DXVK (Direct3D 9 on Vulkan): scripts/macos/build-dxvk.sh builds these two libraries.
set(DXVK_BUILD "${DBO_ROOT}/build/dxvk/src")
add_library(dxvk_d3d9 SHARED IMPORTED)
set_target_properties(dxvk_d3d9 PROPERTIES IMPORTED_LOCATION "${DXVK_BUILD}/d3d9/libdxvk_d3d9.0.dylib")
add_library(dxvk_dxgi SHARED IMPORTED)
set_target_properties(dxvk_dxgi PROPERTIES IMPORTED_LOCATION "${DXVK_BUILD}/dxgi/libdxvk_dxgi.0.dylib")

add_executable(OpenDBO "${DBO_PLATFORM}/NtlMainMac.cpp")
target_link_libraries(OpenDBO PRIVATE dbo_common ${DBO_LIBRARY_TARGETS} NtlPlatformMac dxvk_d3d9 dxvk_dxgi)
set_target_properties(OpenDBO PROPERTIES BUILD_RPATH "${DXVK_BUILD}/d3d9;${DXVK_BUILD}/dxgi;/opt/homebrew/lib")
target_link_options(OpenDBO PRIVATE -Wl,-dead_strip)
if(DBO_GFX_D3D9)
    include(gfx-d3d9.cmake)
endif()
