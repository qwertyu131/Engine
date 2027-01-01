# engine_rhi: backend-independent RHI + the backends compiled into this build (plan F2 Task 2).
#
# C++23 for this target: the pinned interface (plan F2 Task 2) uses std::expected (<expected> is C++23;
# MSVC does not provide it under /std:c++20), as tools/golden does. The `engine` core library stays C++20.
add_library(engine_rhi STATIC
    Rhi.h
    Foreign.h
    RhiTypes.h
    Types.h
    Types.cpp
    DeviceCaps.h
    DeviceCaps.cpp
    HandlePool.h
    Multisample.h
    Multisample.cpp
    BindGroupLayout.cpp
    Registry.cpp
    ShaderLibrary.h
    ShaderLibrary.cpp
    ShaderPack.h
    ShaderPack.cpp)
add_library(engine::rhi ALIAS engine_rhi)
target_compile_features(engine_rhi PUBLIC cxx_std_23)
target_link_libraries(engine_rhi PUBLIC engine::engine PRIVATE nlohmann_json::nlohmann_json)

if(ENG_RHI_VULKAN)
    target_sources(engine_rhi PRIVATE
        vulkan/VkCommon.h
        vulkan/SpirvPointSize.h
        vulkan/SpirvPointSize.cpp
        vulkan/VkFeatureCheck.h
        vulkan/VkFeatureCheck.cpp
        vulkan/VkNeeds.h
        vulkan/VkNeeds.cpp
        vulkan/VkTesting.h
        vulkan/VkForeign.cpp
        vulkan/VkLibs.cpp
        vulkan/VkDevice.cpp
        vulkan/VkCommandList.cpp
        vulkan/VkRenderPass.h
        vulkan/VkRenderPass.cpp
        vulkan/VkResources.cpp
        vulkan/VkUpload.cpp
        vulkan/VkBindGroups.cpp
        vulkan/VkCompute.cpp
        vulkan/VkValidation.cpp
        vulkan/VkSurface.h
        vulkan/VkSurface.cpp
        vulkan/VkSwapchain.cpp)
    target_link_libraries(engine_rhi PRIVATE eng_volk eng_vma)
    target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_VULKAN=1)
    if(WIN32)
        target_compile_definitions(engine_rhi PRIVATE VK_USE_PLATFORM_WIN32_KHR)
    elseif(ANDROID)
        target_compile_definitions(engine_rhi PRIVATE VK_USE_PLATFORM_ANDROID_KHR)
    endif()
    # Plan F12 Task 7: headers only. The host brings the window and its connection, and headless does not need the libraries.
    if(ENG_X11_FOUND)
        target_compile_definitions(engine_rhi PRIVATE VK_USE_PLATFORM_XCB_KHR)
        target_include_directories(engine_rhi SYSTEM PRIVATE ${ENG_X11_INCLUDE_DIRS})
    endif()
    if(ENG_WAYLAND_FOUND)
        target_compile_definitions(engine_rhi PRIVATE VK_USE_PLATFORM_WAYLAND_KHR)
        target_include_directories(engine_rhi SYSTEM PRIVATE ${ENG_WAYLAND_INCLUDE_DIRS})
    endif()
endif()
if(ENG_RHI_D3D11 OR ENG_RHI_D3D12)
    target_sources(engine_rhi PRIVATE DxgiCommon.h DxgiCommon.cpp)
endif()
if(ENG_RHI_D3D11)
    target_sources(engine_rhi PRIVATE
        d3d11/D3D11Common.h
        d3d11/D3D11Device.cpp
        d3d11/D3D11CommandList.cpp
        d3d11/D3D11Resources.cpp
        d3d11/D3D11BindGroups.cpp
        d3d11/D3D11Compute.cpp
        d3d11/D3D11Foreign.cpp
        d3d11/D3D11Validation.cpp
        d3d11/D3D11Swapchain.cpp)
    target_link_libraries(engine_rhi PRIVATE d3d11 dxgi dxguid)
    target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_D3D11=1)
endif()
if(ENG_RHI_D3D12)
    target_sources(engine_rhi PRIVATE
        d3d12/D3D12Common.h
        d3d12/D3D12Teardown.h
        d3d12/D3D12Testing.h
        d3d12/D3D12Descriptors.h
        d3d12/D3D12Descriptors.cpp
        d3d12/D3D12RootSignature.cpp
        d3d12/D3D12Pipeline.cpp
        d3d12/D3D12BindGroups.cpp
        d3d12/D3D12Compute.cpp
        d3d12/D3D12Foreign.cpp
        d3d12/D3D12Mips.cpp
        d3d12/MipDownsampleDxil.h
        d3d12/D3D12Libs.cpp
        d3d12/D3D12Device.cpp
        d3d12/D3D12Resources.cpp
        d3d12/D3D12Swapchain.cpp
        d3d12/D3D12Upload.cpp
        d3d12/D3D12CommandList.cpp
        d3d12/D3D12Validation.cpp)
    target_link_libraries(engine_rhi PRIVATE eng_d3d12ma d3d12 dxgi dxguid)
    target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_D3D12=1)
endif()
if(ENG_RHI_METAL)
    target_sources(engine_rhi PRIVATE
        metal/MtlBindGroups.mm
        metal/MtlCommandList.mm
        metal/MtlCommon.h
        metal/MtlCompute.mm
        metal/MtlDevice.mm
        metal/MtlForeign.mm
        metal/MtlFormats.mm
        metal/MtlPipeline.mm
        metal/MtlResources.mm
        metal/MtlSwapchain.mm
        metal/MtlUpload.mm
        metal/MtlValidation.mm)
    target_link_libraries(engine_rhi PRIVATE "-framework Metal" "-framework Foundation" "-framework QuartzCore"
        "-framework CoreGraphics")
    target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_METAL=1)
    # Plan F13, D11: a check of the CI. It has no effect on a build for a device.
    option(ENG_METAL_SIMULATOR "Accept the Metal device of the iOS simulator, which has neither family Mac2 nor Apple4" OFF)
    if(ENG_METAL_SIMULATOR)
        target_compile_definitions(engine_rhi PRIVATE ENG_METAL_SIMULATOR=1)
    endif()
endif()
# Plan F10: the backends of the web and of Android; each owns the CMake file of its directory.
if(ENG_RHI_GLES)
    add_subdirectory(gles)
endif()
if(ENG_RHI_WEBGPU)
    add_subdirectory(webgpu)
endif()

if(MSVC)
    target_compile_options(engine_rhi PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    target_compile_definitions(engine_rhi PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_compile_options(engine_rhi PRIVATE -Wall -Wextra -Wpedantic -Werror)
    # `VkFoo info{VK_STRUCTURE_TYPE_FOO};` is how every Vulkan struct starts: the other fields are zero on purpose. Only for
    # the Vulkan sources (plan F12 Task 4).
    get_target_property(_eng_rhi_sources engine_rhi SOURCES)
    list(FILTER _eng_rhi_sources INCLUDE REGEX "^vulkan/.*\\.cpp$")
    set_source_files_properties(${_eng_rhi_sources} PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
endif()
