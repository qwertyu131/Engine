# Tests of the fsr adapter (plan F9 Task 5), included by CMakeLists.txt. Without the SDK nothing is registered.
if(TARGET eng_sdk_fsr)
    target_sources(upscale_tests PRIVATE test_fsr.cpp)
    eng_add_upscale_test(fsr d3d12)
    eng_add_upscale_test(fsr vulkan)
endif()
