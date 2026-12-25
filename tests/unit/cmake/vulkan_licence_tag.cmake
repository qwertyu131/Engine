# Runs eng_check_vulkan_licence(VERSION TAG) of cmake/VulkanLicence.cmake; tests/unit/CMakeLists.txt checks the output.
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/VulkanLicence.cmake")
eng_check_vulkan_licence("${VERSION}" "${TAG}")
message(STATUS "checked")
