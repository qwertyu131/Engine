# audio_unit_tests (plan F17): the audio library without a sound device. It links engine_audio_test, which holds no hardware
# backend: no test here can open a microphone or play a sound. One suite per task, in the task's own file.
add_executable(audio_unit_tests
    test_main.cpp
    AudioTestUtil.h
    FakeBackend.h
    test_contract.cpp      # audio.contract        Task 1
    test_rt.cpp            # audio.rt              Task 1
    test_mix.cpp           # audio.mix             Task 2
    test_decode.cpp        # audio.decode, .stream Task 3
    test_fx.cpp            # audio.fx              Task 4
    test_spatial.cpp       # audio.spatial         Task 5
    test_scene_audio.cpp   # audio.scene           Task 5
    test_capture.cpp       # audio.capture         Task 6
    test_device.cpp)       # audio.device          Task 7
target_link_libraries(audio_unit_tests PRIVATE engine_audio_test doctest::doctest)
target_compile_definitions(audio_unit_tests PRIVATE ENG_TEST_F17_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f17")
if(ENG_AUDIO_OPUS)
    target_compile_definitions(audio_unit_tests PRIVATE ENG_AUDIO_OPUS=1)
endif()
if(MSVC)
    target_compile_options(audio_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(audio_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

# The suites audio.e2e.* need the finished mixer; Task 8 registers them.
set(ENG_AUDIO_SUITES contract rt mix decode stream fx spatial scene capture device)
foreach(suite IN LISTS ENG_AUDIO_SUITES)
    add_test(NAME unit.audio.${suite} COMMAND audio_unit_tests --test-suite=audio.${suite} --no-version=true)
    set_tests_properties(unit.audio.${suite} PROPERTIES
        ENVIRONMENT "ENG_AUDIO_NO_HARDWARE=1"
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()
# Two threads that hand items over: both need a core, and a loaded machine makes it slower.
set_tests_properties(unit.audio.rt PROPERTIES PROCESSORS 2 TIMEOUT 600)
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite IN LISTS ENG_AUDIO_SUITES)
        set_tests_properties(unit.audio.${suite} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()
