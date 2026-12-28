# Tests of the fsr adapter (plan F9 Task 5), included by CMakeLists.txt. Without the SDK nothing is registered.
#
# Vulkan runs without the validation layer: the shaders of SDK 2.4.0 cause a warning there with which every submit fails
# (T5-Q1 in the plan). The cases "the debug checker is silent" and "the validation layer on Vulkan" turn the layer on again
# and accept that one warning and nothing else.
if(TARGET eng_sdk_fsr)
    target_sources(upscale_tests PRIVATE test_fsr.cpp)
    eng_add_upscale_test(fsr d3d12)
    eng_add_upscale_test(fsr vulkan --no-validation)
endif()
