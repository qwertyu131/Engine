# Tests of the DLSS adapter (plan F9 Task 6), included by CMakeLists.txt. ctest unit.upscale.dlss.<vulkan | d3d11 | d3d12>.
# Without the SDK nothing is registered.
if(TARGET eng_sdk_dlss)
    target_sources(upscale_tests PRIVATE test_dlss.cpp)
    # NgxInstance.h shows its functions only with the SDK; the test does not include the headers of NVIDIA.
    target_compile_definitions(upscale_tests PRIVATE ENG_UPSCALE_HAS_DLSS=1
        ENG_TEST_DLSS_SOURCE_DIR="${PROJECT_SOURCE_DIR}/engine/upscale/dlss")
    foreach(backend vulkan d3d11 d3d12)
        eng_add_upscale_test(dlss ${backend})
    endforeach()
endif()
