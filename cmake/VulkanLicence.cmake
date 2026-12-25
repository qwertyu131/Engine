# The Vulkan headers come from the installed SDK, their licence files from the pinned Vulkan-Headers tag `tag`
# (Dependencies.cmake): warns when the SDK's header version (Vulkan_VERSION, "1.4.341") is not the one of the tag.
function(eng_check_vulkan_licence version tag)
    string(REGEX REPLACE "^vulkan-sdk-([0-9]+\\.[0-9]+\\.[0-9]+).*$" "\\1" pinned "${tag}")
    if(NOT version STREQUAL pinned)
        message(WARNING "The installed Vulkan SDK has headers of version '${version}', but the licence files are those of "
                        "Vulkan-Headers ${tag}: update the tag and its hashes in cmake/Dependencies.cmake, or install that SDK.")
    endif()
endfunction()
