# viewer: windowed renderer with an RHI-drawn ImGui (plan F2 Task 6). Windows only for now (Win32 window).
# K-D (plan F3 Task 4): the facade only (engine::facade, include/engine; Dear ImGui comes with it for the panels).
add_executable(viewer main.cpp Panels.h Panels.cpp InteractPanel.h InteractPanel.cpp Session.h Session.cpp Compare.h Compare.cpp)
target_include_directories(viewer PRIVATE "${PROJECT_SOURCE_DIR}/apps/common") # InstallPaths.h (plan F7 Task 8)
target_link_libraries(viewer PRIVATE engine::facade golden_core nlohmann_json::nlohmann_json)
eng_copy_upscaler_dlls(viewer) # plan F9 Task 10; nothing without an SDK
if(TARGET shaders)
    target_compile_definitions(viewer PRIVATE ENG_DEFAULT_SHADER_DIR="${ENG_SHADER_LIB_DIR}")
    add_dependencies(viewer shaders)
endif()
target_compile_definitions(viewer PRIVATE ENG_DEFAULT_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets")
# Plan F5 Task 7: the ini layers of an interactive run (--config-dir default: the source tree's Config/).
target_compile_definitions(viewer PRIVATE ENG_DEFAULT_CONFIG_DIR="${PROJECT_SOURCE_DIR}/Config")
if(MSVC)
    target_compile_options(viewer PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    target_link_options(viewer PRIVATE /SUBSYSTEM:CONSOLE)
endif()
