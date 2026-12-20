# Only materialize build inputs. Never patch, build in, or package the original SDK.
set(gfx_copy "${CMAKE_CURRENT_BINARY_DIR}/gfx-sdk")
if(NOT EXISTS "${GFXSDK_DIR}/Include/GFxLoader.h")
    message(FATAL_ERROR "DBO_GFX_NATIVE requires the local GFx source SDK in GFXSDK_DIR")
endif()
file(GLOB_RECURSE gfx_inputs CONFIGURE_DEPENDS RELATIVE "${GFXSDK_DIR}"
    "${GFXSDK_DIR}/Include/*.h" "${GFXSDK_DIR}/Src/*.h" "${GFXSDK_DIR}/Src/*.cpp")
foreach(input IN LISTS gfx_inputs)
    configure_file("${GFXSDK_DIR}/${input}" "${gfx_copy}/${input}" COPYONLY)
endforeach()

function(gfx_replace input pattern replacement)
    file(READ "${gfx_copy}/${input}" content)
    string(REGEX REPLACE "${pattern}" "${replacement}" patched "${content}")
    if(content STREQUAL patched)
        message(FATAL_ERROR "Unsupported GFx SDK layout: ${input}")
    endif()
    file(WRITE "${gfx_copy}/${input}" "${patched}")
endfunction()
gfx_replace(Include/GTypes.h "#if defined\\(__x86_64__\\)" "#if defined(__aarch64__)\n#define GFC_CPU_ARM64\n#define GFC_64BIT_POINTERS\n#elif defined(__x86_64__)")
gfx_replace(Include/GTypes.h "long( +SInt32; // match [^\n]*\ntypedef unsigned )long" "int\\1int")
gfx_replace(Include/GAtomic.h "\\(__GNUC__ >= 4 && __GNUC_MINOR__ >= 1\\)" "(defined(__clang__) || (__GNUC__ >= 4 && __GNUC_MINOR__ >= 1))")

gfx_replace(Include/GHash.h "\\{ Assign\\(this," "{ this->Assign(this,")
gfx_replace(Include/GAtomic.h "\\{ Store_Release\\(" "{ this->Store_Release(")
gfx_replace(Src/GFxPlayer/GFxAction.cpp "(!localFrame\\) return )false(;\n +do)" "\\1nullptr\\2")
gfx_replace(Src/GFxPlayer/GFxTextField.cpp "pParentMatrix3D == false" "pParentMatrix3D == nullptr")
# Modern libpng hides the structs used by the SDK's optional PNG decoder.
gfx_replace(Include/GConfig.h "#define GFC_USE_LIBPNG" "/* no external PNG decoder */")
find_package(JPEG REQUIRED)
find_package(ZLIB REQUIRED)
file(GLOB gfx_sources "${gfx_copy}/Src/GKernel/*.cpp" "${gfx_copy}/Src/GKernel/HeapMH/*.cpp"
    "${gfx_copy}/Src/GFxPlayer/*.cpp" "${gfx_copy}/Src/GFxPlayer/AS/*.cpp" "${gfx_copy}/Src/GFxPlayer/Text/*.cpp"
    "${gfx_copy}/Src/GRenderer/*.cpp")
list(FILTER gfx_sources EXCLUDE REGEX "GThreads_win32|GRenderer(D3D|OGL|CommonImpl)|GFxFontProvider(FT2|Win32)")
add_library(gfx_native STATIC ${gfx_sources} gfx-sdk-probe.cpp)
target_include_directories(gfx_native PRIVATE "${gfx_copy}/Include" "${gfx_copy}/Src" "${gfx_copy}/Src/GFxPlayer" "${gfx_copy}/Src/GKernel" "${gfx_copy}/Src/GRenderer")
target_compile_options(gfx_native PRIVATE -Wno-register -fdelayed-template-parsing -Wno-c++11-narrowing)
target_include_directories(gfx_native PRIVATE "${gfx_copy}/Src/GFxAudio")
target_link_libraries(gfx_native PRIVATE JPEG::JPEG ZLIB::ZLIB)
target_compile_definitions(gfx_native PRIVATE GFC_BUILD_SHIPPING GFC_NO_SOUND GFC_NO_VIDEO GFC_NO_THREADSUPPORT)
set(gfx_wrapper "${DBO_ROOT}/DboClient/Lib/NtlFlasher")
target_sources(gfx_native PRIVATE "${gfx_wrapper}/NtlGfxMac.cpp"
    "${gfx_copy}/Src/GFxPlayer/AMP/GFxAmpViewStats.cpp"
    "${gfx_copy}/Src/GFxPlayer/AMP/GFxAmpProfileFrame.cpp" "${gfx_copy}/Src/GFxPlayer/AMP/GFxAmpStream.cpp"
    "${gfx_copy}/Src/GFxPlayer/IME/GASIme.cpp" "${gfx_copy}/Src/GFxPlayer/IME/GFxIMEManager.cpp")
add_executable(gfx_movie_test EXCLUDE_FROM_ALL gfx-movie-test.cpp)
target_include_directories(gfx_movie_test PRIVATE "${gfx_wrapper}")
target_link_libraries(gfx_movie_test PRIVATE gfx_native)
enable_testing()
add_test(NAME gfx_movie COMMAND gfx_movie_test)
