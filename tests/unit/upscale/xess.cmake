# Tests of the xess adapter (plan F9 Task 7), included by CMakeLists.txt. Without the SDK nothing is registered.
if(TARGET eng_sdk_xess)
    target_sources(upscale_tests PRIVATE test_xess.cpp)
    eng_add_upscale_test(xess d3d12)
    eng_add_upscale_test(xess vulkan)
endif()
