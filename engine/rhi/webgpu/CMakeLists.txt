# The WebGPU backend of engine_rhi (plan F10 Tasks 9 and 10), added by engine/rhi/CMakeLists.txt when ENG_RHI_WEBGPU is ON.
target_sources(engine_rhi PRIVATE
    WebGpuDevice.h
    WebGpuDevice.cpp
    WgpuCommon.h
    WgpuTesting.h
    WgpuAwait.h
    WgpuAwait.cpp
    WgpuResources.cpp
    WgpuPipeline.cpp
    WgpuBindGroups.cpp
    WgpuCommandList.cpp
    WgpuCompute.cpp
    WgpuMips.cpp
    mip.wgsl.h
    WgpuQueries.cpp
    WgpuSwapchain.cpp)
target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_WEBGPU=1)

if(EMSCRIPTEN)
    # webgpu.h and its JavaScript side, the pinned local port (cmake/Web.cmake): nothing is downloaded.
    target_compile_options(engine_rhi PRIVATE "--use-port=${ENG_EMDAWNWEBGPU_PORT}")
    target_link_options(engine_rhi INTERFACE "--use-port=${ENG_EMDAWNWEBGPU_PORT}")
    set_target_properties(engine_rhi PROPERTIES CXX_SCAN_FOR_MODULES OFF) # emscan-deps does not know the port's headers
    return()
endif()

# Natively: Dawn (cmake/Dependencies.cmake ENG_WEBGPU_DAWN_DIR). Its archive has one static library, made with /MD and
# _ITERATOR_DEBUG_LEVEL 0, which a Debug program cannot link (LNK2038). So it is linked once into a DLL with that runtime, in
# every configuration, and the backend uses the C API of the DLL.
file(STRINGS "${ENG_WEBGPU_DAWN_DIR}/include/dawn/webgpu.h" _eng_wgpu_decls REGEX "^WGPU_EXPORT .*wgpu[A-Z][A-Za-z0-9]*\\(")
set(_eng_wgpu_def "EXPORTS\n    engDawnCreateInstance\n")
foreach(decl IN LISTS _eng_wgpu_decls)
    string(REGEX MATCH "(wgpu[A-Z][A-Za-z0-9]*)\\(" _ "${decl}")
    string(APPEND _eng_wgpu_def "    ${CMAKE_MATCH_1}\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/eng_webgpu_dawn.def" CONTENT "${_eng_wgpu_def}" @ONLY)

add_library(eng_webgpu_dawn SHARED DawnShim.h DawnShim.cpp "${CMAKE_CURRENT_BINARY_DIR}/eng_webgpu_dawn.def")
target_compile_features(eng_webgpu_dawn PRIVATE cxx_std_23)
set_target_properties(eng_webgpu_dawn PROPERTIES MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
target_include_directories(eng_webgpu_dawn SYSTEM PUBLIC "${ENG_WEBGPU_DAWN_DIR}/include")
target_compile_options(eng_webgpu_dawn PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
target_link_libraries(eng_webgpu_dawn PRIVATE "${ENG_WEBGPU_DAWN_DIR}/lib/webgpu_dawn.lib" user32 onecore_apiset dxguid)
target_link_options(eng_webgpu_dawn PRIVATE /ignore:4221)
# Dawn compiles its HLSL with DXC: the pinned one of the shader tools.
if(NOT ENG_DXC)
    set(ENG_DXC "${PROJECT_SOURCE_DIR}/third_party/tools/dxc/bin/x64/dxc.exe")
endif()
get_filename_component(_eng_dxc_dir "${ENG_DXC}" DIRECTORY)
if(NOT EXISTS "${_eng_dxc_dir}/dxcompiler.dll")
    message(FATAL_ERROR "ENG_RHI_WEBGPU: dxcompiler.dll not found in ${_eng_dxc_dir}: run python scripts/fetch_shader_tools.py")
endif()
target_compile_definitions(eng_webgpu_dawn PRIVATE ENG_DAWN_DXC_DIR="${_eng_dxc_dir}/")

target_link_libraries(engine_rhi PRIVATE eng_webgpu_dawn delayimp)
# Loaded by createWebGpuDevice from the build directory: a program that never makes a WebGPU device does not need the file.
# 4199: a program without a call into it.
target_link_options(engine_rhi INTERFACE "/DELAYLOAD:$<TARGET_FILE_NAME:eng_webgpu_dawn>" /ignore:4199)
target_compile_definitions(engine_rhi PRIVATE ENG_WEBGPU_DAWN_DLL="$<TARGET_FILE:eng_webgpu_dawn>")
