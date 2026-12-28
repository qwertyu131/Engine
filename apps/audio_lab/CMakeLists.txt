# audio_lab (plan F17 Task 8): the program for checks by hand with real sound devices (docs/audio.md). It uses the public interface
# of the audio library and nothing of the renderer. Its tests are in tests/unit/audio.
add_executable(audio_lab main.cpp)
target_link_libraries(audio_lab PRIVATE engine::audio eng_compat)
if(MSVC)
    target_compile_options(audio_lab PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(audio_lab PRIVATE -Wall -Wextra -Wpedantic -Werror -Wno-missing-field-initializers)
endif()
if(APPLE)
    # A program without a bundle carries its Info.plist in itself. Without the usage description in it macOS would end the program
    # when it asks for the microphone; the library then refuses (docs/audio.md).
    configure_file(Info.plist.in "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)
    # MUTANT target_link_options(audio_lab PRIVATE "-Wl,-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
    set_target_properties(audio_lab PROPERTIES LINK_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
endif()
