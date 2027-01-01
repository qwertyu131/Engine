cmake_minimum_required(VERSION 3.28)

# macOS 13 is the first system with MSL 3.0 (plan F13, M2); 13.3 is the first whose C++ library has std::format for
# floating-point numbers, and iOS 16.3 is its counterpart. Must be set before project(); other platforms ignore it.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "16.3" CACHE STRING "Oldest iOS that the build runs on")
else()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "Oldest macOS that the build runs on")
endif()

project(Engine
    VERSION 1.4.0
    DESCRIPTION "Cross-platform native glTF 2.0 renderer"
    LANGUAGES C CXX) # C: MikkTSpace (engine/asset, plan F3 Task 2)

if(APPLE) # Metal, Cocoa (plan F13)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 23) # cxx_std_23 of a target does not reach its .mm files
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    set(CMAKE_OBJCXX_EXTENSIONS OFF)
    add_compile_options($<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
endif()
if(IOS) # iPhone and iPad (plan F13 Task 10): the engine and apps/ios_smoke, with the Xcode generator
    enable_language(OBJC) # miniaudio (plan F17 Task 12)
    set(CMAKE_XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC YES) # Xcode has one set of C++ options for the .cpp and .mm of a target
    # One build directory is for one SDK: Release/ instead of Release-iphoneos/, as with every other generator.
    set_property(GLOBAL PROPERTY XCODE_EMIT_EFFECTIVE_PLATFORM_NAME OFF)
    set(ENG_BUILD_TESTS OFF) # command-line programs do not run there
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# No incremental linking on MSVC (Debug / RelWithDebInfo default to /INCREMENTAL). Measured (worklist f04.t06, Task 6
# review round 2): after a build at 9dde52a, the first build at 1222421 failed with LNK1235 "corrupt or invalid COFF
# symbol table" on engine_renderer.lib for viewer, headless, renderer_unit_tests and renderer_reference_tests, 2 of 2
# times, while dumpbin /symbols reads that lib cleanly and a rerun links the same lib; with those four exes' .ilk files
# moved aside the same transition linked (exit 0). The incremental linker state, not the lib, is what fails.
if(MSVC)
    foreach(kind EXE SHARED MODULE)
        foreach(cfg DEBUG RELWITHDEBINFO)
            string(REGEX REPLACE "/INCREMENTAL(:YES)?( |$)" "/INCREMENTAL:NO\\2" CMAKE_${kind}_LINKER_FLAGS_${cfg}
                   "${CMAKE_${kind}_LINKER_FLAGS_${cfg}}")
        endforeach()
    endforeach()
endif()

option(ENG_BUILD_TESTS "Build unit tests" ON)
set(ENG_TEST_TIMEOUT_SCALE 1 CACHE STRING "Factor on every time limit of the tests (cmake/TestTimeouts.cmake)")
# shaderc is an offline build tool. Windows: every target (DXC/FXC/Tint toolchain of plan F1). Linux: SPIR-V and MSL, on
# when the pinned DXC is there (plan F12 Task 3). Without it the variable is off but not cached, so the first configure
# after the fetch turns it on. Other hosts: DXC has no build for them.
if(WIN32 OR (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EXISTS "${PROJECT_SOURCE_DIR}/third_party/tools/dxc-linux/bin/dxc"))
    option(ENG_BUILD_SHADERC "Build the offline shader compiler tools/shaderc" ON)
elseif(NOT DEFINED CACHE{ENG_BUILD_SHADERC})
    set(ENG_BUILD_SHADERC OFF)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(STATUS "shaderc and the shaders are not built: no DXC (run python3 scripts/fetch_shader_tools.py)")
    endif()
endif()

# The audio library engine::audio (plan F17), separate from the renderer. ON where its platform task is accepted.
if(WIN32)
    option(ENG_AUDIO "Build the audio library" ON)
else()
    option(ENG_AUDIO "Build the audio library" OFF)
endif()
option(ENG_AUDIO_OPUS "Audio library: decode Opus files" ON)
option(ENG_AUDIO_VOICE "Audio library: echo cancellation, noise suppression and gain control of the microphone (SpeexDSP; not on the web, where the browser does it)" OFF)
option(ENG_AUDIO_HRTF "Audio library: HRTF for headphones (Steam Audio; not on the web)" OFF)

# AddressSanitizer build (plan F3 Task 2 Review Focus 1: the malformed-file tests run under it). Applied to every
# target, dependencies included, before any is declared (mixed ASan / non-ASan objects do not link on MSVC). MSVC:
# /fsanitize=address is incompatible with /RTC1 (CMake's Debug default), which is removed here.
option(ENG_ASAN "Build with AddressSanitizer (MSVC /fsanitize=address)" OFF)
if(ENG_ASAN)
    if(MSVC)
        add_compile_options(/fsanitize=address /Zi)
        add_link_options(/INCREMENTAL:NO /DEBUG)
        foreach(v CMAKE_CXX_FLAGS_DEBUG CMAKE_C_FLAGS_DEBUG)
            string(REPLACE "/RTC1" "" ${v} "${${v}}")
        endforeach()
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address)
    endif()
endif()

# One rounding per operation, as MSVC and x86-64 without FMA do it: clang's default fuses a * b + c on arm64, and then every
# recorded float (the pose hashes of unit.scene.guard, the splat sort keys) is a different one.
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

# Parallel compile of the files inside each MSBuild project (Visual Studio generators only; Ninja already runs one
# cl.exe per file). Project-level parallelism (-maxCpuCount) comes from Directory.Build.rsp in the repo root.
if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
    add_compile_options(/MP)
endif()

# Android programs without an Android system (plan F11 Task 1): linked statically with bionic, a plain Linux kernel of the same
# CPU runs them, so CI runs the unit tests without an emulator. They cannot load a driver (no dynamic loader). Shared
# libraries, the form an app loads, are linked as usual.
if(ANDROID)
    option(ENG_ANDROID_STATIC_PROGRAMS "Link the programs statically, to run them on a Linux kernel without Android" OFF)
    if(ENG_ANDROID_STATIC_PROGRAMS)
        add_link_options("$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-static>")
    endif()
    # The glue between NativeActivity and android_main (engine/platform/android, apps/android): Apache-2.0, part of the NDK.
    set(ENG_ANDROID_GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
    if(NOT EXISTS "${ENG_ANDROID_GLUE_DIR}/android_native_app_glue.h")
        message(FATAL_ERROR "android_native_app_glue.h not found in ${ENG_ANDROID_GLUE_DIR}")
    endif()
endif()

include(cmake/Dependencies.cmake)
include(cmake/Upscalers.cmake)
if(ENG_BUILD_SHADERC)
    include(cmake/ShaderTools.cmake)
endif()

if(ANDROID AND NOT ENG_ANDROID_STATIC_PROGRAMS AND NOT DEFINED CMAKE_CROSSCOMPILING_EMULATOR)
    # ctest starts the programs on the device or emulator (plan F11 Task 4). After Dependencies.cmake: their checks at configure
    # time need no device. The time limit of a test is ctest's.
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(CMAKE_CROSSCOMPILING_EMULATOR "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/android_run.py" --timeout 7200 --)
endif()

add_subdirectory(engine)
add_subdirectory(tools/golden)
set(ENG_PREBUILT_SHADER_DIR "" CACHE PATH "Without shaderc: a directory with the folders shaders and shaders_rhi_test of a build that has it")
if(ENG_BUILD_SHADERC)
    add_subdirectory(tools/shaderc)

    # Shader build step (plan F2 Task 2): every shader of shaders/library.json for the RHI targets,
    # into ${ENG_SHADER_LIB_DIR}/<shader>/<target>/<key>/ (engine/rhi ShaderLibrary), then (plan F5 Task 4)
    # ${ENG_SHADER_LIB_DIR}/<target>.shaderpack. The stamp is written only after both scripts exit 0, so a
    # failed compile / pack reruns on the next build.
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(ENG_SHADER_LIB_DIR "${CMAKE_BINARY_DIR}/shaders")
    # The runtime targets of the RHI backends (engine/rhi ShaderLibrary.h shaderTarget): the library, its packs and the
    # RHI test shaders (tests/unit/CMakeLists.txt) use this one list (plan F7 Task 1).
    if(WIN32)
        set(ENG_RHI_SHADER_TARGETS "spirv,dxbc,dxil")
    else()
        set(ENG_RHI_SHADER_TARGETS "spirv") # of the Vulkan backend, the only one that runs there
    endif()
    # Plan F10: the targets of the WebGPU and GLES backends too. The web build takes their packs from such a host build.
    option(ENG_WEB_SHADERS "Also compile and pack the shader targets wgsl, glsl-es300 and glsl-es320" OFF)
    # Plan F11: an Android build with ENG_RHI_GLES takes its packs from a Linux host build, which cannot make wgsl (no Tint).
    option(ENG_GLES_SHADERS "Also compile and pack the shader targets glsl-es300 and glsl-es320" ${ENG_RHI_GLES})
    if(ENG_WEB_SHADERS OR ENG_RHI_WEBGPU) # the shaders of the backend's own tests
        string(APPEND ENG_RHI_SHADER_TARGETS ",wgsl")
    endif()
    if(ENG_WEB_SHADERS OR ENG_GLES_SHADERS)
        string(APPEND ENG_RHI_SHADER_TARGETS ",glsl-es300,glsl-es320")
    endif()
    file(GLOB_RECURSE ENG_SHADER_INPUTS CONFIGURE_DEPENDS
        "${PROJECT_SOURCE_DIR}/shaders/*.hlsl" "${PROJECT_SOURCE_DIR}/shaders/*.hlsli" "${PROJECT_SOURCE_DIR}/shaders/*.json"
        "${PROJECT_SOURCE_DIR}/third_party/fsr1/*.h") # shaders/post/fsr1.hlsli includes them
    add_custom_command(
        OUTPUT "${ENG_SHADER_LIB_DIR}/.stamp"
        COMMAND "${CMAKE_COMMAND}" -E rm -f "${ENG_SHADER_LIB_DIR}/.stamp"
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/compile_shaders.py"
                --library "${PROJECT_SOURCE_DIR}/shaders/library.json" --targets "${ENG_RHI_SHADER_TARGETS}"
                --out "${ENG_SHADER_LIB_DIR}" --shaderc "$<TARGET_FILE:shaderc>"
        # Plan F5 Task 4: <target>.shaderpack per runtime target next to the loose tree (ShaderLibrary prefers it).
        COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/pack_shaders.py"
                --in "${ENG_SHADER_LIB_DIR}" --out "${ENG_SHADER_LIB_DIR}" --targets "${ENG_RHI_SHADER_TARGETS}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${ENG_SHADER_LIB_DIR}/.stamp"
        DEPENDS shaderc ${ENG_SHADER_INPUTS} "${PROJECT_SOURCE_DIR}/scripts/compile_shaders.py"
                "${PROJECT_SOURCE_DIR}/scripts/pack_shaders.py"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
        COMMENT "Compiling RHI shaders (shaders/library.json -> ${ENG_SHADER_LIB_DIR})"
        VERBATIM)
    add_custom_target(shaders ALL DEPENDS "${ENG_SHADER_LIB_DIR}/.stamp")
elseif(ENG_PREBUILT_SHADER_DIR) # plan F11 Task 4: a target system without a shader compiler
    set(ENG_SHADER_LIB_DIR "${ENG_PREBUILT_SHADER_DIR}/shaders")
    set(_eng_packs)
    if(ENG_RHI_VULKAN)
        list(APPEND _eng_packs spirv)
    endif()
    if(ENG_RHI_GLES)
        list(APPEND _eng_packs glsl-es300 glsl-es320)
    endif()
    foreach(pack IN LISTS _eng_packs)
        if(NOT EXISTS "${ENG_SHADER_LIB_DIR}/${pack}.shaderpack")
            message(FATAL_ERROR "ENG_PREBUILT_SHADER_DIR: no ${ENG_SHADER_LIB_DIR}/${pack}.shaderpack")
        endif()
    endforeach()
    add_custom_target(shaders)
elseif(ENG_RHI_METAL)
    # Plan F13 Task 4b: the text comes from another machine (metal.yml: the job msl), Apple's compiler makes the libraries here.
    set(ENG_PREBUILT_MSL_DIR "" CACHE PATH "MSL tree for the shader library of a Mac build (cmake/MslTree.cmake)")
    include(cmake/MslTree.cmake)
    eng_check_msl_tree("${ENG_PREBUILT_MSL_DIR}" "${ENG_REQUIRE_RHI_BACKENDS}")
    if(ENG_PREBUILT_MSL_DIR)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        set(ENG_SHADER_LIB_DIR "${CMAKE_BINARY_DIR}/shaders")
        if(NOT IOS)
            set(eng_metal_sdk macosx)
        elseif(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator") # a name or a path
            set(eng_metal_sdk iphonesimulator)
        else()
            set(eng_metal_sdk iphoneos)
        endif()
        file(GLOB_RECURSE ENG_SHADER_INPUTS CONFIGURE_DEPENDS "${ENG_PREBUILT_MSL_DIR}/*.metal" "${ENG_PREBUILT_MSL_DIR}/*.json")
        add_custom_command(
            OUTPUT "${ENG_SHADER_LIB_DIR}/.stamp"
            COMMAND "${CMAKE_COMMAND}" -E rm -f "${ENG_SHADER_LIB_DIR}/.stamp"
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${ENG_PREBUILT_MSL_DIR}" "${ENG_SHADER_LIB_DIR}"
            COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/build_metallib.py"
                    --in "${ENG_SHADER_LIB_DIR}" --sdk ${eng_metal_sdk} --min-os "${CMAKE_OSX_DEPLOYMENT_TARGET}"
            COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/pack_shaders.py"
                    --in "${ENG_SHADER_LIB_DIR}" --out "${ENG_SHADER_LIB_DIR}" --targets msl
            COMMAND "${CMAKE_COMMAND}" -E touch "${ENG_SHADER_LIB_DIR}/.stamp"
            DEPENDS ${ENG_SHADER_INPUTS} "${PROJECT_SOURCE_DIR}/scripts/build_metallib.py"
                    "${PROJECT_SOURCE_DIR}/scripts/pack_shaders.py"
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            COMMENT "Building the Metal shader library (${ENG_PREBUILT_MSL_DIR} -> ${ENG_SHADER_LIB_DIR})"
            VERBATIM)
        add_custom_target(shaders ALL DEPENDS "${ENG_SHADER_LIB_DIR}/.stamp")
    endif()
endif()
if(NOT IOS)
    add_subdirectory(apps/headless)
elseif(TARGET shaders)
    add_subdirectory(apps/ios_smoke)
endif()
if(TARGET engine_platform AND NOT ANDROID AND NOT EMSCRIPTEN) # a window: Windows, macOS, or Linux with the window libraries (plan F12 Task 9)
    add_subdirectory(apps/viewer)
elseif(EMSCRIPTEN)
    add_subdirectory(apps/web)
endif()
if(ENG_AUDIO AND NOT EMSCRIPTEN AND NOT IOS) # a command line program; the browser has tests/web/audio/page.html
    add_subdirectory(apps/audio_lab)
endif()
if(ANDROID)
    add_subdirectory(apps/android)
endif()

# D3D11 VS -> PS linkage checker (plan F2 Task 1; spike tool, not run by ctest). Windows-only, optional.
if(WIN32)
    option(ENG_BUILD_D3D11_LINKCHECK "Build tests/tools/d3d11_linkcheck" ON)
    if(ENG_BUILD_D3D11_LINKCHECK)
        add_subdirectory(tests/tools/d3d11_linkcheck)
    endif()
endif()

# OpenGL ES contexts of the Windows driver (plan F10 Task 1; probe, not run by ctest).
if(WIN32)
    option(ENG_BUILD_GLPROBE "Build tools/glprobe" OFF)
    if(ENG_BUILD_GLPROBE)
        add_subdirectory(tools/glprobe)
    endif()
endif()

if(ENG_BUILD_TESTS)
    enable_testing()
    include(cmake/TestSkip.cmake) # ENG_BACKEND_ABSENT_SKIP_REGEX (GPU ctest entries)
    add_subdirectory(tests/unit)
    if(NOT EMSCRIPTEN) # they start programs; the browser runs come with plan F10 Tasks 12 and 15
        add_subdirectory(tests/golden)
    elseif(ENG_AUDIO)
        add_subdirectory(tests/web/audio)
    endif()
    if(TARGET viewer)
        add_subdirectory(tests/viewer)
    endif()
    if(ANDROID)
        add_subdirectory(tests/android)
    endif()
endif()

include(cmake/Install.cmake) # cmake --install and its tests (plan F7 Task 8); last: it reads the finished targets
if(ENG_BUILD_TESTS)
    include(cmake/TestTimeouts.cmake) # after every add_test
endif()
