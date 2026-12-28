# Tests of the dlss adapter (plan F9 Task 6), included by CMakeLists.txt. Task 6 adds, inside
#   if(TARGET eng_sdk_dlss)
#       target_sources(upscale_tests PRIVATE test_dlss.cpp)
#       eng_add_upscale_test(dlss <backend>) for each of: vulkan d3d11 d3d12
#   endif()
# Without the SDK nothing is registered.
