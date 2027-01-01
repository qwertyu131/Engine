# Steam Audio for engine/audio/hrtf (plan F17 Task 15), included by Dependencies.cmake with ENG_AUDIO_HRTF=ON. It makes the target
# eng_steam_audio: the core of Steam Audio 4.8.1 as a static library with the PFFFT of its dependencies.json.
#
# The CMake project of Steam Audio cannot be a part of another one: it takes CMAKE_HOME_DIRECTORY for its own, changes global
# options and copies its library into the plugins next to it. The target below has the source list and the definitions of its
# src/core/CMakeLists.txt for a build with STEAMAUDIO_ENABLE_{IPP,MKL,EMBREE,RADEONRAYS,TRUEAUDIONEXT,AVX} off. With
#   IPL_DISABLE_SOFA   its own switch: no reader for SOFA files, so no libmysofa and no zlib (260 MB of sample files). The HRTF is
#                      the one that is compiled in, subject 124 of the CIPIC database at 24000, 44100 and 48000 Hz.
#   eng_prefix.h       phonon.h before STEAMAUDIO_BUILDING_CORE: else every program that links it would export its functions.
#   hrtf_database.cpp  a copy with one call replaced. float4::round() of neon_float4.h does not round: it adds 0.5 with the sign of the
#                      number and only changes the type to and fro. On ARM the phase of each HRIR became +-pi, and the sound reached both
#                      ears at the same time. vrndnq_f32 rounds as the SSE2 instruction of sse_float4.h does.
# FlatBuffers is needed by the scene files of Steam Audio: its headers, and its compiler while building.
if(NOT TARGET eng_steam_audio)
    set(sa "${steam_audio_SOURCE_DIR}/core/src/core")
    set(sa_config "${CMAKE_BINARY_DIR}/steam_audio_config")
    set(PROJECT_VERSION_MAJOR 4)
    set(PROJECT_VERSION_MINOR 8)
    set(PROJECT_VERSION_PATCH 1)
    configure_file("${sa}/phonon_version.h.in" "${sa_config}/phonon_version.h" @ONLY)
    file(CONFIGURE OUTPUT "${sa_config}/mysofa.h" CONTENT "// empty: pch.h asks for it, IPL_DISABLE_SOFA leaves it unused\n")
    set(sa_no_android_log "")
    if(ANDROID) # its messages go to the callback of hrtf/SteamHrtf.cpp; a program that is linked statically has no liblog
        set(sa_no_android_log "#define __android_log_print(...) ((void)0)\n")
    endif()
    file(CONFIGURE OUTPUT "${sa_config}/eng_prefix.h"
         CONTENT "#include \"phonon.h\"\n#define STEAMAUDIO_BUILDING_CORE\n#include \"pch.h\"\n${sa_no_android_log}")

    # The compiler runs while building. With the AddressSanitizer of MSVC it needs the DLL beside cl.exe.
    set(flatc "$<TARGET_FILE:flatc>")
    set(flatc_target flatc)
    if(ANDROID) # it runs on this machine and not on the phone: built once more, with the compiler of this machine
        include(ExternalProject)
        set(flatc "${CMAKE_BINARY_DIR}/flatc_host/build/flatc")
        if(CMAKE_HOST_WIN32)
            string(APPEND flatc ".exe")
        endif()
        ExternalProject_Add(eng_flatc_host
            PREFIX "${CMAKE_BINARY_DIR}/flatc_host"
            SOURCE_DIR "${flatbuffers_SOURCE_DIR}"
            BINARY_DIR "${CMAKE_BINARY_DIR}/flatc_host/build"
            CMAKE_GENERATOR Ninja
            CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_CXX_FLAGS=-w
                -DFLATBUFFERS_BUILD_TESTS=OFF -DFLATBUFFERS_BUILD_FLATLIB=OFF -DFLATBUFFERS_BUILD_FLATHASH=OFF -DFLATBUFFERS_INSTALL=OFF
            BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target flatc
            BUILD_BYPRODUCTS "${flatc}"
            INSTALL_COMMAND ""
            EXCLUDE_FROM_ALL TRUE)
        set(flatc_target eng_flatc_host)
    endif()
    if(ENG_ASAN AND MSVC)
        get_filename_component(cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        set(flatc "${CMAKE_COMMAND}" -E env --modify "PATH=path_list_prepend:${cl_dir}" "${flatc}")
    endif()
    set(schemas "")
    foreach(schema vector sphere triangle mesh material static_mesh scene energy_field reverb baked_reflection_data path_visibility
                   path_data probe_batch)
        add_custom_command(OUTPUT "${sa_config}/${schema}.fbs.h"
            COMMAND ${flatc} --cpp --scoped-enums --filename-suffix .fbs -o "${sa_config}/" "${sa}/${schema}.fbs"
            DEPENDS ${flatc_target} "${sa}/${schema}.fbs"
            VERBATIM)
        list(APPEND schemas "${sa_config}/${schema}.fbs.h")
    endforeach()

    # All sources of the directory but those of the parts that are off and of other systems, a tool and a test. The archive is
    # pinned by its hash, so the list cannot change.
    file(GLOB sa_sources "${sa}/*.cpp" "${sa}/sh/*.cc")
    list(FILTER sa_sources EXCLUDE REGEX
         "/(embree_|ffts_|float8_|hrtf2sh|ipp_|octree_probes|opencl_|pch\\.|radeonrays_|sofa_hrtf_map|tan_|vdsp_)[^/]*$")
    file(READ "${sa}/hrtf_database.cpp" sa_hrtf)
    string(REPLACE "float4::round(" "engRound(" sa_hrtf_fixed "${sa_hrtf}")
    if(sa_hrtf_fixed STREQUAL sa_hrtf)
        message(FATAL_ERROR "Steam Audio: hrtf_database.cpp does not call float4::round() any more; is the fix for ARM still needed?")
    endif()
    file(CONFIGURE OUTPUT "${sa_config}/hrtf_database.cpp" @ONLY CONTENT [[
// Changed for the engine from Steam Audio's hrtf_database.cpp: engRound() in place of float4::round(), see cmake/SteamAudio.cmake.
#include "float4.h"
#if defined(IPL_CPU_ARM64)
static inline ipl::float4_t engRound(ipl::float4_t x) { return vrndnq_f32(x); }
#else
static inline ipl::float4_t engRound(ipl::float4_t x) { return ipl::float4::round(x); }
#endif
@sa_hrtf_fixed@]])
    list(REMOVE_ITEM sa_sources "${sa}/hrtf_database.cpp")
    add_library(eng_steam_audio STATIC EXCLUDE_FROM_ALL ${sa_sources} "${sa_config}/hrtf_database.cpp" ${schemas})
    target_include_directories(eng_steam_audio SYSTEM PUBLIC "${sa}" "${sa_config}"
                               PRIVATE "${flatbuffers_SOURCE_DIR}/include" "${pffft_SOURCE_DIR}")
    target_compile_definitions(eng_steam_audio PRIVATE IPL_DISABLE_SOFA)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
        # Not precompiled: with the flag below Clang 20 then reads functions of <random> later, when its built-in __is_signed hides
        # the one of libstdc++.
        target_compile_options(eng_steam_audio PRIVATE -include "${sa_config}/eng_prefix.h")
    else()
        target_precompile_headers(eng_steam_audio PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${sa_config}/eng_prefix.h>")
    endif()
    set_target_properties(eng_steam_audio PROPERTIES CXX_STANDARD 14 CXX_EXTENSIONS ON)

    add_library(eng_pffft STATIC EXCLUDE_FROM_ALL "${pffft_SOURCE_DIR}/pffft.c" "${pffft_SOURCE_DIR}/pffft_common.c")
    target_link_libraries(eng_steam_audio PRIVATE eng_pffft)
    if(MSVC)
        target_compile_definitions(eng_steam_audio PRIVATE WIN32 WINDOWS UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN
            NOMINMAX _DISABLE_EXTENDED_ALIGNED_STORAGE)
        target_compile_options(eng_steam_audio PRIVATE /W0)
        target_compile_definitions(eng_pffft PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
        target_compile_options(eng_pffft PRIVATE /W0)
    else()
        target_compile_options(eng_steam_audio PRIVATE -w)
        target_compile_options(eng_pffft PRIVATE -w)
        target_compile_options(flatc PRIVATE -w) # its own flags have -Werror
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            # flatbuffers.h assigns a class that cannot be assigned, in a function of a template that nobody uses. Clang 20 reports
            # that when it reads the function, the flag makes it read only those that are used.
            target_compile_options(eng_steam_audio PRIVATE -fdelayed-template-parsing)
            target_compile_options(flatc PRIVATE -fdelayed-template-parsing)
        endif()
        if(NOT APPLE)
            find_package(Threads REQUIRED)
            target_link_libraries(eng_pffft PUBLIC m)
            target_link_libraries(eng_steam_audio PUBLIC ${CMAKE_DL_LIBS} Threads::Threads)
        endif()
    endif()
endif()
