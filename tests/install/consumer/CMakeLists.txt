# A program outside the engine's build, as a user of the installed package writes it (plan F7 Task 8). The README shows it.
cmake_minimum_required(VERSION 3.28)
project(consumer LANGUAGES CXX)
find_package(Engine 1.0 REQUIRED CONFIG)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE engine::facade)
if(MSVC)
    target_compile_options(consumer PRIVATE /W4 /WX /permissive-)
endif()
