# A program that uses only the audio library of the installed package (plan F17 Task 9). docs/audio.md shows it.
cmake_minimum_required(VERSION 3.28)
project(audio_consumer LANGUAGES CXX)
find_package(Engine 1.0 REQUIRED CONFIG COMPONENTS audio)
add_executable(audio_consumer main.cpp)
target_link_libraries(audio_consumer PRIVATE engine::audio)
if(MSVC)
    target_compile_options(audio_consumer PRIVATE /W4 /WX /permissive-)
endif()
