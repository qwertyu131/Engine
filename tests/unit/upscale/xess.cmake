# Tests of the xess adapter (plan F9 Task 7), included by CMakeLists.txt. Task 7 adds, inside
#   if(TARGET eng_sdk_xess)
#       target_sources(upscale_tests PRIVATE test_xess.cpp)
#       eng_add_upscale_test(xess <backend>) for each of: vulkan d3d12
#   endif()
# Without the SDK nothing is registered.
