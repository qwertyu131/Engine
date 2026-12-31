# upscale_tests (plan F9 Task 3): the resolver without a GPU, the harness, and the suites of the SDK lanes.
#   test_resolve.cpp      suite upscale.resolve, ctest unit.upscale.resolve;
#   test_harness.cpp      suite upscale.harness, ctest unit.upscale.harness.<backend>;
#   <sdk>.cmake           Tasks 5 to 7: sources and ctest entries of one SDK, only when its target exists. Never a test that
#                         skips because an SDK is missing.
add_executable(upscale_tests
    test_main.cpp
    test_resolve.cpp
    test_harness.cpp
    Averager.h
    UpscaleHarness.h
    UpscaleHarness.cpp
    UpscaleContract.cpp
    ../renderer/FakeDevice.h
    ../common/CrashReport.h ../common/CrashReport.cpp
    ../common/TeardownCheck.h ../common/TeardownCheck.cpp)
target_link_libraries(upscale_tests PRIVATE engine::upscale engine::settings engine::rhi doctest::doctest)
target_compile_definitions(upscale_tests PRIVATE ENG_TEST_RHI_SHADER_DIR="${CMAKE_BINARY_DIR}/shaders_rhi_test")
if(ENG_RHI_METAL) # prepareDevice of TeardownCheck
    target_sources(upscale_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.h"
        "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.mm" ../rhi/MetalNative.h ../rhi/MetalNative.mm)
    target_include_directories(upscale_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/common")
    target_link_libraries(upscale_tests PRIVATE "-framework Metal" "-framework Foundation" "-framework QuartzCore")
endif()
if(MSVC)
    target_compile_options(upscale_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
endif()
if(NOT TARGET eng_sdk_fsr AND NOT TARGET eng_sdk_dlss AND NOT TARGET eng_sdk_xess)
    target_compile_definitions(upscale_tests PRIVATE ENG_TEST_NO_UPSCALER_SDK=1) # the case "built without SDKs"
endif()
eng_copy_upscaler_dlls(upscale_tests) # nothing without an SDK

# eng_add_upscale_test(<suite> [<backend>]): ctest entry unit.upscale.<suite>[.<backend>] of the doctest suite
# upscale.<suite>. A backend that the build does not have is left out; one that the machine lacks is Skipped.
function(eng_add_upscale_test suite)
    set(name unit.upscale.${suite})
    set(args --test-suite=upscale.${suite} --no-version=true)
    if(ARGC GREATER 1)
        if(NOT TARGET rhi_test_shaders OR NOT "${ARGV1}" IN_LIST ENG_BUILT_RHI_BACKENDS)
            return()
        endif()
        string(APPEND name .${ARGV1})
        list(APPEND args --backend=${ARGV1})
    endif()
    add_test(NAME ${name} COMMAND upscale_tests ${args})
    set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77 FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    if(ENG_ASAN AND MSVC)
        # The directory of the ASan runtime DLL, as in ../settings/CMakeLists.txt.
        get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endif()
endfunction()

eng_add_upscale_test(resolve)
if(TARGET rhi_test_shaders)
    add_dependencies(upscale_tests rhi_test_shaders) # shaders/test/upscale_pattern.hlsl
endif()
foreach(backend vulkan d3d11 d3d12)
    eng_add_upscale_test(harness ${backend})
endforeach()

include(fsr.cmake)
include(dlss.cmake)
include(xess.cmake)
