# engine_upscale (plan F9 Task 3): the upscaler contract, the mode / quality resolver and one directory per SDK. It knows only
# the RHI. FSR1 is a pixel pass and lives in engine/renderer; only its status is here.
#
# Every file is compiled in every build. Code that needs an SDK is inside #if ENG_UPSCALE_HAS_<FSR|DLSS|XESS>, which is 1
# exactly when the SDK is on (cmake/Upscalers.cmake); without it the provider is a stub that says so.
add_library(engine_upscale STATIC
    Upscaler.h
    Resolve.h
    Resolve.cpp
    Registry.cpp
    fsr/Fsr.cpp
    fsr/FsrApi.h
    fsr/FsrVulkanNeeds.cpp
    metalfx/MetalFxUpscaler.h
    metalfx/MetalFxChoice.cpp
    dlss/Dlss.cpp
    dlss/NgxInstance.h
    dlss/NgxInstance.cpp
    dlss/DlssVulkanNeeds.cpp
    xess/Xess.cpp
    xess/XessApi.h
    xess/XessVulkanNeeds.cpp)
add_library(engine::upscale ALIAS engine_upscale)
target_compile_features(engine_upscale PUBLIC cxx_std_23)
target_link_libraries(engine_upscale PUBLIC engine::rhi)
if(ENG_RHI_VULKAN)
    target_link_libraries(engine_upscale PRIVATE eng_volk) # the loaded entry points are in engine_rhi
endif()
foreach(sdk fsr dlss xess)
    string(TOUPPER ${sdk} SDK)
    if(TARGET eng_sdk_${sdk})
        target_link_libraries(engine_upscale PRIVATE eng_sdk_${sdk})
        target_compile_definitions(engine_upscale PRIVATE ENG_UPSCALE_HAS_${SDK}=1)
    else()
        target_compile_definitions(engine_upscale PRIVATE ENG_UPSCALE_HAS_${SDK}=0)
    endif()
endforeach()
if(ENG_RHI_METAL)
    # Plan F13 Task 11: MetalFX is a framework of the system, nothing is fetched. The SDK of the iOS simulator does not have it.
    target_sources(engine_upscale PRIVATE metalfx/MetalFxUpscaler.mm)
    target_link_libraries(engine_upscale PRIVATE "-framework Metal" "-framework Foundation")
    if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        target_compile_definitions(engine_upscale PRIVATE ENG_UPSCALE_HAS_METALFX=0)
    else()
        target_compile_definitions(engine_upscale PRIVATE ENG_UPSCALE_HAS_METALFX=1)
        target_link_libraries(engine_upscale PRIVATE "-framework MetalFX")
    endif()
endif()
if(MSVC)
    target_compile_options(engine_upscale PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    target_compile_definitions(engine_upscale PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_compile_options(engine_upscale PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
