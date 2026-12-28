# glprobe (plan F10 Task 1): which OpenGL ES contexts the Windows OpenGL driver gives. A test tool with no dependency on the
# engine. In the root build with -DENG_BUILD_GLPROBE=ON, or alone without any of the root's dependencies:
#   cmake -S tools/glprobe -B build/glprobe
#   cmake --build build/glprobe --config Release
cmake_minimum_required(VERSION 3.28)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(glprobe LANGUAGES CXX)
endif()

add_executable(glprobe main.cpp)
target_compile_features(glprobe PRIVATE cxx_std_20)
target_compile_options(glprobe PRIVATE /W4 /WX /permissive- /utf-8)
target_link_libraries(glprobe PRIVATE opengl32 gdi32 user32)
