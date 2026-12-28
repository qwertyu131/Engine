# The Android app (plan F11 Task 7): libeng_viewer.so, which NativeActivity loads. scripts/build_apk.py packs it.
# K-D: the facade only (engine::facade, include/engine).
enable_language(C) # the glue is one C file of the NDK
add_library(eng_viewer SHARED main.cpp "${ENG_ANDROID_GLUE_DIR}/android_native_app_glue.c")
target_include_directories(eng_viewer PRIVATE "${PROJECT_SOURCE_DIR}/apps/common")
target_include_directories(eng_viewer SYSTEM PRIVATE "${ENG_ANDROID_GLUE_DIR}")
target_link_libraries(eng_viewer PRIVATE engine::facade android log)
target_compile_options(eng_viewer PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-Werror>")
# NativeActivity finds this function by its name; nothing in the library refers to it.
target_link_options(eng_viewer PRIVATE -u ANativeActivity_onCreate)
