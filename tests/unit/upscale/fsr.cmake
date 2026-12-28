# Tests of the fsr adapter (plan F9 Task 5), included by CMakeLists.txt. Task 5 adds, inside
#   if(TARGET eng_sdk_fsr)
#       target_sources(upscale_tests PRIVATE test_fsr.cpp)
#       eng_add_upscale_test(fsr <backend>) for each of: vulkan d3d12
#   endif()
# Without the SDK nothing is registered.
