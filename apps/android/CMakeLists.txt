# The Android app (plan F11 Tasks 7 and 8): libeng_viewer.so, which NativeActivity loads. scripts/build_apk.py packs it.
# K-D: the facade only (engine::facade, include/engine; Dear ImGui comes with it). The panels are those of apps/viewer.
enable_language(C) # the glue is one C file of the NDK
add_library(eng_viewer SHARED main.cpp BackendChoice.h
    ../viewer/Panels.h ../viewer/Panels.cpp ../viewer/InteractPanel.h ../viewer/InteractPanel.cpp
    ../viewer/TouchLayout.h ../viewer/TouchLayout.cpp "${ENG_ANDROID_GLUE_DIR}/android_native_app_glue.c")
target_include_directories(eng_viewer PRIVATE "${PROJECT_SOURCE_DIR}/apps/common" "${PROJECT_SOURCE_DIR}/apps/viewer")
target_include_directories(eng_viewer SYSTEM PRIVATE "${ENG_ANDROID_GLUE_DIR}")
target_link_libraries(eng_viewer PRIVATE engine::facade nlohmann_json::nlohmann_json android log)
if(ENG_AUDIO) # the section Audio of the panel (plan F17 Task 14)
    target_sources(eng_viewer PRIVATE AudioSection.h AudioSection.cpp)
    target_link_libraries(eng_viewer PRIVATE engine::audio)
    target_compile_definitions(eng_viewer PRIVATE ENG_VIEWER_AUDIO=1)
endif()
target_compile_options(eng_viewer PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-Werror>")
# NativeActivity finds this function by its name; nothing in the library refers to it.
target_link_options(eng_viewer PRIVATE -u ANativeActivity_onCreate)
