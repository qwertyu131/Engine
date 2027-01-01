# The facade inside a shared library, as an Activity loads it (plan F11 Task 1). -z defs (the NDK's default) makes an undefined
# symbol a link error; CI checks the 16 KB alignment of the segments (.github/workflows/android.yml).
add_library(engine_android_link_check SHARED link_check.cpp)
target_link_libraries(engine_android_link_check PRIVATE engine::facade)
target_compile_options(engine_android_link_check PRIVATE -Wall -Wextra -Wpedantic -Werror)
