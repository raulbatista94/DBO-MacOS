find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(GFX_WINE wine HINTS "/Applications/Wine Stable.app/Contents/Resources/wine/bin" REQUIRED)
set(GFX_WINEPREFIX "$ENV{TMPDIR}/opendbo-wine-prefix" CACHE PATH "Wine prefix for the offline GFx shader compiler")
set(GFX_HLSLC "" CACHE FILEPATH "Optional prebuilt offline D3D9 HLSL compiler executable")

set(renderer_dir "${gfx_copy}/Src/GRenderer")
set(renderer_src "${renderer_dir}/GRendererD3DxImpl.cpp")
set(renderer_gen "${CMAKE_CURRENT_BINARY_DIR}/gfx-d3d9")
set(gfx_hlslc_exe "${GFX_HLSLC}")
if(NOT gfx_hlslc_exe)
    find_program(GFX_MINGW_CC x86_64-w64-mingw32-gcc REQUIRED)
    set(gfx_hlslc_exe "${renderer_gen}/hlslc.exe")
    set(gfx_hlslc_src "${DBO_ROOT}/scripts/macos/hlslc/hlslc.c")
    add_custom_command(OUTPUT "${gfx_hlslc_exe}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${renderer_gen}"
        COMMAND "${GFX_MINGW_CC}" -O2 "${gfx_hlslc_src}" -o "${gfx_hlslc_exe}"
        DEPENDS "${gfx_hlslc_src}" VERBATIM)
elseif(NOT EXISTS "${gfx_hlslc_exe}")
    message(FATAL_ERROR "GFX_HLSLC does not exist: ${gfx_hlslc_exe}")
endif()
add_custom_command(OUTPUT "${renderer_gen}/Renderer.cpp" "${renderer_gen}/Shaders.inc"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_LIST_DIR}/gfx-d3d9-generate.py"
        "${renderer_src}" "${renderer_gen}" "${CMAKE_CXX_COMPILER}"
        "${GFX_WINE}" "${GFX_WINEPREFIX}" "${gfx_hlslc_exe}"
    DEPENDS "${renderer_src}" "${renderer_dir}/ShadersD3D9/hlsl.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/gfx-d3d9-generate.py" "${gfx_hlslc_exe}"
    VERBATIM)

function(gfx_d3d9_headers target)
    target_include_directories(${target} SYSTEM PRIVATE ${DBO_COMMON_SYSTEM_INCLUDES})
    target_compile_options(${target} PRIVATE "SHELL:-idirafter ${DBO_DXVK}/windows" -fms-extensions)
endfunction()

gfx_d3d9_headers(gfx_native)
target_include_directories(gfx_native PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
target_sources(gfx_native PRIVATE "${renderer_gen}/Renderer.cpp" "${renderer_dir}/GRendererCommonImpl.cpp")
target_compile_definitions(gfx_native PRIVATE DBO_GFX_D3D9)
# OpenDBO already links the platform library. Link it into the test binaries
# too, without inheriting the client's Win32 defines in the SDK translation units.
target_link_libraries(gfx_movie_test PRIVATE NtlPlatformMac)
set_property(SOURCE "${DBO_ROOT}/DboClient/Lib/NtlGui/gui_flash_stub_mac.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS DBO_GFX_D3D9)

add_executable(gfx_d3d9_test EXCLUDE_FROM_ALL gfx-d3d9-test.cpp)
gfx_d3d9_headers(gfx_d3d9_test)
target_include_directories(gfx_d3d9_test PRIVATE "${gfx_wrapper}")
target_compile_definitions(gfx_d3d9_test PRIVATE DBO_GFX_D3D9)
target_link_libraries(gfx_d3d9_test PRIVATE gfx_native NtlPlatformMac dxvk_d3d9 "${SDL3_LIBRARY}")
get_filename_component(gfx_sdl_dir "${SDL3_LIBRARY}" DIRECTORY)
set_target_properties(gfx_d3d9_test PROPERTIES BUILD_RPATH "${DXVK_BUILD}/d3d9;${gfx_sdl_dir}")
add_test(NAME gfx_d3d9 COMMAND gfx_d3d9_test)
