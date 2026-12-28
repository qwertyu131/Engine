# audio_lab (plan F17 Task 8): the program for checks by hand with real sound devices (docs/audio.md). It uses the public interface
# of the audio library and nothing of the renderer. Its tests are in tests/unit/audio.
add_executable(audio_lab main.cpp)
target_link_libraries(audio_lab PRIVATE engine::audio)
if(MSVC)
    target_compile_options(audio_lab PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(audio_lab PRIVATE -Wall -Wextra -Wpedantic -Werror -Wno-missing-field-initializers)
endif()
