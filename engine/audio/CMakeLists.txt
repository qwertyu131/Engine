# The audio library (plan F17), beside the renderer: it links engine::engine (cvars, log, jobs) and nothing of the renderer, and
# nothing of the renderer links it. Two targets from one source list:
#   engine_audio       (engine::audio) for programs
#   engine_audio_test  for test programs: no hardware backend is compiled in, so a test cannot open a device
set(ENG_AUDIO_SOURCES
    include/engine/audio/Types.h
    include/engine/audio/Android.h
    include/engine/audio/Audio.h
    include/engine/audio/Capture.h
    include/engine/audio/SceneAudio.h
    include/engine/audio/Version.h
    Impl.h
    NotBuilt.h
    Audio.cpp
    Backend.h
    NullBackend.cpp
    Cvars.h
    Cvars.cpp
    Worker.h
    Worker.cpp
    rt/Spsc.h
    rt/FrameRing.h
    rt/Block.h
    rt/Guard.h
    rt/Guard.cpp
    rt/Renderer.h
    rt/Renderer.cpp
    # Task 2
    AudioVoices.cpp
    rt/Mixer.h
    rt/Mixer.cpp
    rt/Voice.h
    rt/Voice.cpp
    rt/Bus.h
    rt/Bus.cpp
    rt/Resampler.h
    rt/Resampler.cpp
    # Task 3
    AudioSounds.cpp
    Decoder.h
    Decoder.cpp
    Sound.h
    Sound.cpp
    Stream.h
    Stream.cpp
    # Task 4
    AudioEffects.cpp
    rt/fx/Effect.h
    rt/fx/Effect.cpp
    rt/fx/Biquad.h
    rt/fx/Biquad.cpp
    rt/fx/Delay.h
    rt/fx/Delay.cpp
    rt/fx/Reverb.h
    rt/fx/Reverb.cpp
    rt/fx/Dynamics.h
    rt/fx/Dynamics.cpp
    # Task 5
    SceneAudio.cpp
    rt/Spatial.h
    rt/Spatial.cpp
    # Task 6
    Capture.cpp
    WavWriter.h
    WavWriter.cpp
    rt/Meter.h
    rt/Meter.cpp
    rt/Monitor.h
    # Task 7
    AudioDevices.cpp
    system/MaBackend.h
    system/MaBackend.cpp
    system/DevicePoll.h
    system/DevicePoll.cpp
    system/Permission.h
    system/PermissionAndroid.h
    system/Session.h
    third_party/Miniaudio.h
    third_party/Miniaudio.cpp
    third_party/MiniaudioDecoders.h
    third_party/StbVorbis.h)
if(WIN32)
    list(APPEND ENG_AUDIO_SOURCES system/PermissionWin32.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND ENG_AUDIO_SOURCES system/PermissionPosix.cpp)
    find_package(Threads REQUIRED)
elseif(ANDROID) # miniaudio loads AAudio at run time
    list(APPEND ENG_AUDIO_SOURCES system/PermissionAndroid.cpp)
    find_package(Threads REQUIRED)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin") # macOS; miniaudio loads Core Audio at run time
    list(APPEND ENG_AUDIO_SOURCES system/PermissionApple.mm)
    set_source_files_properties(system/PermissionApple.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
elseif(IOS) # ARC for the whole project: see the root CMakeLists.txt
    list(APPEND ENG_AUDIO_SOURCES system/PermissionApple.mm system/SessionIos.mm)
elseif(EMSCRIPTEN) # the devices are the browser's, through JavaScript of our own (Task 13)
    list(REMOVE_ITEM ENG_AUDIO_SOURCES system/MaBackend.h system/MaBackend.cpp system/Permission.h system/Session.h)
    list(APPEND ENG_AUDIO_SOURCES web/WebBackend.cpp web/audio_web.js web/audio_worklet.js)
else()
    message(FATAL_ERROR "ENG_AUDIO: the audio library does not know this system; configure with -DENG_AUDIO=OFF")
endif()

if(ENG_AUDIO_VOICE AND NOT EMSCRIPTEN) # Task 16
    list(APPEND ENG_AUDIO_SOURCES
        rt/PlayedTap.h
        voice/VoiceProcessor.h
        voice/SpeexProcessor.cpp
        voice/PlayedSignal.h
        voice/PlayedSignal.cpp)
endif()

if(ENG_AUDIO_HRTF AND NOT EMSCRIPTEN) # Task 15
    list(APPEND ENG_AUDIO_SOURCES hrtf/SteamHrtf.h hrtf/SteamHrtf.cpp)
endif()

# The two C files that hold a library and code of ours: the SYSTEM directory of the library turns its warnings off, ours are errors.
function(eng_own_warnings name)
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /WX /utf-8 /external:W0)
    else()
        target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

add_library(eng_stb_vorbis STATIC EXCLUDE_FROM_ALL third_party/StbVorbis.h third_party/stb_vorbis_impl.c)
target_include_directories(eng_stb_vorbis SYSTEM PRIVATE "${stb_vorbis_c_SOURCE_DIR}")
eng_own_warnings(eng_stb_vorbis)

function(eng_add_audio_library name miniaudio)
    set(impl third_party/miniaudio_impl.c)
    if(IOS)
        set(impl third_party/miniaudio_impl.m) # Objective-C; it includes the other one
    endif()
    add_library(${miniaudio} STATIC EXCLUDE_FROM_ALL third_party/Miniaudio.h ${impl})
    target_include_directories(${miniaudio} SYSTEM PUBLIC "${miniaudio_h_SOURCE_DIR}")
    eng_own_warnings(${miniaudio})
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR ANDROID) # miniaudio loads PulseAudio, ALSA or AAudio at run time: no package to build with
        target_link_libraries(${miniaudio} PUBLIC ${CMAKE_DL_LIBS} Threads::Threads m)
    endif()

    add_library(${name} STATIC ${ENG_AUDIO_SOURCES})
    target_include_directories(${name} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_features(${name} PUBLIC cxx_std_23)
    target_link_libraries(${name} PUBLIC engine::engine PRIVATE ${miniaudio} eng_stb_vorbis)
    if(APPLE)
        set_target_properties(${name} PROPERTIES OBJCXX_STANDARD 23) # as cxx_std_23, for the .mm
        target_link_libraries(${name} PRIVATE "-framework AVFoundation" "-framework Foundation")
    endif()
    if(IOS)
        target_link_libraries(${miniaudio} PUBLIC "-framework AVFoundation" "-framework AudioToolbox" "-framework CoreFoundation")
        target_link_libraries(${name} PRIVATE "-framework UIKit") # a notification of the app
    endif()
    if(EMSCRIPTEN) # every program that links the library
        set(js "${CMAKE_CURRENT_SOURCE_DIR}/web")
        target_link_options(${name} INTERFACE "$<BUILD_INTERFACE:SHELL:--js-library \"${js}/audio_web.js\">")
        set_property(TARGET ${name} APPEND PROPERTY INTERFACE_LINK_DEPENDS
            "$<BUILD_INTERFACE:${js}/audio_web.js;${js}/audio_worklet.js>")
    endif()
    if(ENG_AUDIO_OPUS)
        target_link_libraries(${name} PRIVATE eng_opusfile)
        target_compile_definitions(${name} PRIVATE ENG_AUDIO_OPUS=1)
    endif()
    if(ENG_AUDIO_VOICE AND NOT EMSCRIPTEN)
        target_link_libraries(${name} PRIVATE eng_speexdsp)
        target_compile_definitions(${name} PRIVATE ENG_AUDIO_VOICE=1)
    endif()
    if(ENG_AUDIO_HRTF AND NOT EMSCRIPTEN)
        target_link_libraries(${name} PRIVATE eng_steam_audio)
        target_compile_definitions(${name} PRIVATE ENG_AUDIO_HRTF=1)
    endif()
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /WX /permissive- /external:W0)
    else()
        # {.field = value} names what it sets on purpose; clang calls the other fields missing.
        target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic -Werror -Wno-missing-field-initializers)
    endif()
endfunction()

eng_add_audio_library(engine_audio eng_miniaudio)
add_library(engine::audio ALIAS engine_audio)

if(ENG_BUILD_TESTS)
    eng_add_audio_library(engine_audio_test eng_miniaudio_test)
    target_compile_definitions(eng_miniaudio_test PUBLIC ENG_AUDIO_TEST_BACKENDS=1)
    target_link_libraries(engine_audio_test PUBLIC eng_miniaudio_test) # the tests ask miniaudio for its backends
    if(ENG_AUDIO_VOICE AND NOT EMSCRIPTEN) # the tests include Impl.h, which it changes
        target_compile_definitions(engine_audio_test INTERFACE ENG_AUDIO_VOICE=1)
    endif()
    if(ENG_AUDIO_HRTF AND NOT EMSCRIPTEN) # and Cvars.h
        target_compile_definitions(engine_audio_test INTERFACE ENG_AUDIO_HRTF=1)
    endif()
    set_target_properties(engine_audio_test PROPERTIES EXCLUDE_FROM_ALL ON)
endif()
