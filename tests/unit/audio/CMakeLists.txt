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
    test_device.cpp        # audio.device          Task 7
    test_android.cpp       # the same              Task 14
    test_cvars.cpp         # audio.cvars           Task 8
    test_system.cpp        # audio.e2e.system      Task 8
    test_sanitizer.cpp)    # audio.sanitizer       Task 11
if(ENG_AUDIO_VOICE AND NOT EMSCRIPTEN)
    target_sources(audio_unit_tests PRIVATE test_voice.cpp) # audio.voice   Task 16
endif()
if(ENG_AUDIO_HRTF AND NOT EMSCRIPTEN)
    target_sources(audio_unit_tests PRIVATE test_hrtf.cpp) # audio.hrtf    Task 15
endif()
target_include_directories(audio_unit_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/audio_lab") # Microphone.h
target_link_libraries(audio_unit_tests PRIVATE engine_audio_test doctest::doctest)
if(ANDROID) # they run on a phone too, from the same directory there (scripts/android_run.py)
    target_compile_definitions(audio_unit_tests PRIVATE ENG_TEST_F17_ASSETS="tests/assets/f17")
else()
    target_compile_definitions(audio_unit_tests PRIVATE ENG_TEST_F17_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f17")
endif()
if(ENG_AUDIO_OPUS)
    target_compile_definitions(audio_unit_tests PRIVATE ENG_AUDIO_OPUS=1)
endif()
if(MSVC)
    target_compile_options(audio_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(audio_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Wno-missing-field-initializers)
endif()

# audio.e2e.*: through Audio and the finished mixer; each in the file of its task.
set(ENG_AUDIO_SUITES contract rt mix decode stream fx spatial scene capture device cvars
    e2e.decode e2e.scene e2e.capture e2e.device e2e.system)
if(ENG_AUDIO_VOICE AND NOT EMSCRIPTEN)
    list(APPEND ENG_AUDIO_SUITES voice)
endif()
if(ENG_AUDIO_HRTF AND NOT EMSCRIPTEN)
    list(APPEND ENG_AUDIO_SUITES hrtf)
endif()
# The reports of the sanitizers fail a test. The line "ThreadSanitizer: Matched 1 suppressions" is none: test_main.cpp passes over one
# race of miniaudio, and print_suppressions shows it. "runtime error: " is UndefinedBehaviorSanitizer, which has no such word before its
# name. tests/unit/scripts/test_audio_isolation.py tries the pattern on lines of all kinds.
foreach(suite IN LISTS ENG_AUDIO_SUITES)
    add_test(NAME unit.audio.${suite} COMMAND audio_unit_tests --test-suite=audio.${suite} --no-version=true)
    if(ANDROID) # for the relative path above
        set_tests_properties(unit.audio.${suite} PROPERTIES WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    endif()
    set_tests_properties(unit.audio.${suite} PROPERTIES
        ENVIRONMENT "ENG_AUDIO_NO_HARDWARE=1"
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|;(ERROR|WARNING|FATAL): [A-Za-z]+Sanitizer: ;runtime error: ;SUMMARY: UndefinedBehaviorSanitizer")
endforeach()
# A build with -DCMAKE_C_FLAGS=-fsanitize=realtime (or thread) and the same CMAKE_CXX_FLAGS: this test does what the sanitizer
# must report, so a sanitizer that sees nothing fails.
if(CMAKE_CXX_FLAGS MATCHES "-fsanitize=(realtime|thread)")
    if(CMAKE_MATCH_1 STREQUAL "realtime")
        set(report "RealtimeSanitizer: unsafe-library-call")
    else()
        set(report "ThreadSanitizer: data race")
    endif()
    add_test(NAME unit.audio.sanitizer COMMAND audio_unit_tests --test-suite=audio.sanitizer --no-version=true)
    set_tests_properties(unit.audio.sanitizer PROPERTIES
        PASS_REGULAR_EXPRESSION "${report}" # ctest then ignores the exit code, so a failed CHECK needs the next line
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|;Status: FAILURE")
endif()
# Two threads that hand items over: both need a core, and a loaded machine makes it slower.
set_tests_properties(unit.audio.rt PROPERTIES PROCESSORS 2 TIMEOUT 600)
if(TEST unit.audio.voice) # some minutes of sound through the filters, slow in Debug and with a sanitizer
    set_tests_properties(unit.audio.voice PROPERTIES TIMEOUT 600)
endif()
if(TEST unit.audio.hrtf) # the same
    set_tests_properties(unit.audio.hrtf PROPERTIES PROCESSORS 2 TIMEOUT 600)
endif()
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite IN LISTS ENG_AUDIO_SUITES)
        set_tests_properties(unit.audio.${suite} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()

if(EMSCRIPTEN) # the rest are command line programs
    return()
endif()

# The program of apps/audio_lab, and the same source without a hardware backend (run_audio_lab.py says which one a test may run).
# The script sets ENG_AUDIO_NO_HARDWARE itself.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(audio_lab_test "${PROJECT_SOURCE_DIR}/apps/audio_lab/main.cpp")
target_link_libraries(audio_lab_test PRIVATE engine_audio_test eng_compat)
target_compile_options(audio_lab_test PRIVATE $<TARGET_PROPERTY:audio_lab,COMPILE_OPTIONS>)
set(eng_audio_has) # what the programs hold
if(ENG_AUDIO_HRTF)
    list(APPEND eng_audio_has --has hrtf)
endif()
if(ENG_AUDIO_VOICE)
    list(APPEND eng_audio_has --has voice)
endif()
function(eng_add_audio_lab_test program)
    foreach(case IN LISTS ARGN)
        add_test(NAME audio.lab.${case} COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_audio_lab.py"
                 --exe "$<TARGET_FILE:${program}>" --case ${case} ${eng_audio_has})
        if(ENG_ASAN AND MSVC)
            set_tests_properties(audio.lab.${case} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
        endif()
    endforeach()
endfunction()
eng_add_audio_lab_test(audio_lab render no_option list_blocked)
eng_add_audio_lab_test(audio_lab_test usage play_blocked null_play null_microphone)
if(APPLE) # the usage description in the program (Task 12); audio_unit_tests and audio_lab_test must not have one
    add_executable(audio_lab_plist_test "${PROJECT_SOURCE_DIR}/apps/audio_lab/main.cpp")
    target_link_libraries(audio_lab_plist_test PRIVATE engine_audio_test eng_compat)
    target_compile_options(audio_lab_plist_test PRIVATE $<TARGET_PROPERTY:audio_lab,COMPILE_OPTIONS>)
    target_link_options(audio_lab_plist_test PRIVATE $<TARGET_PROPERTY:audio_lab,LINK_OPTIONS>)
    eng_add_audio_lab_test(audio_lab usage_string)
    eng_add_audio_lab_test(audio_lab_plist_test mic_status_with_usage)
endif()

# The cost of the mixer: by hand, in Release, on a quiet machine. Not a ctest.
add_executable(audio_perf EXCLUDE_FROM_ALL audio_perf.cpp)
target_link_libraries(audio_perf PRIVATE engine_audio_test)
target_compile_options(audio_perf PRIVATE $<TARGET_PROPERTY:audio_lab,COMPILE_OPTIONS>)
