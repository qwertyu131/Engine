# android_probe (plan F11 Task 2): a project of its own, without engine code.
#   cmake -S tests/tools/android_probe -B build/android-probe -G Ninja -DCMAKE_BUILD_TYPE=Release
#         -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake -DANDROID_ABI=x86_64
#         -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static
cmake_minimum_required(VERSION 3.28)
project(android_probe CXX)
add_executable(android_probe main.cpp)
target_compile_features(android_probe PRIVATE cxx_std_20)
target_compile_options(android_probe PRIVATE -Wall -Wextra -Werror -Wno-missing-field-initializers)
target_compile_definitions(android_probe PRIVATE VK_USE_PLATFORM_ANDROID_KHR)
target_link_libraries(android_probe PRIVATE vulkan EGL GLESv3 mediandk nativewindow)
