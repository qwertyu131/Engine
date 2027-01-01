# apps/viewer ctest entries (plan F2 Task 6): viewer.{frames,resize,ui,click}.{vulkan,d3d11,d3d12} (plan F5 Task 1:
# viewer.timeline.{vulkan,d3d11}; plan F6 Task 9: viewer.material.{vulkan,d3d11}; plan F6b Task 5:
# viewer.splats.{vulkan,d3d11,d3d12}; plan F10 Task 13: viewer.{frames,resize,ui}.gles;
# plan F16 Task 7: viewer.interact.{vulkan,d3d11,d3d12}; plan F8 Task 13:
# viewer.compare.*, viewer.post.{vulkan,d3d11,d3d12}; plan F9 Task 10: viewer.upscaler.{vulkan,d3d11,d3d12},
# viewer.upscaler.dlss, viewer.compare.{fsr,dlss}; plan F4 Task 7:
# viewer.anim.{vulkan,d3d11}, viewer.dragdrop.anim, viewer.anim.layers; plan F12 Task 9: viewer.script_input.vulkan; plan F13
# Task 9: viewer.{frames,resize,ui,click}.metal, viewer.compare.metal_metal), driven by
# tests/viewer/run_viewer.py (pixel checks on the screenshots; a run that does not exit within 60 s is
# reported as a hang with its state, and then ended). The viewer opens a real window on the desktop.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
if(TARGET viewer)
    set(eng_viewer_exe "$<TARGET_FILE:viewer>")
else()
    # Not built: the entries still exist and fail (the runner cannot start the viewer).
    set(eng_viewer_exe "${CMAKE_BINARY_DIR}/apps/viewer/viewer-not-built.exe")
endif()
set(eng_viewer_backends)
if(ENG_RHI_VULKAN)
    list(APPEND eng_viewer_backends vulkan)
endif()
if(ENG_RHI_D3D11)
    list(APPEND eng_viewer_backends d3d11)
endif()
if(ENG_RHI_D3D12)
    list(APPEND eng_viewer_backends d3d12) # plan F7 Task 6; last: the single-backend entries use the first one
endif()
# Plan F12 Task 9: the input actions of --script; no message to the window, so the same check runs on Linux. The label is that
# of the entries that open real windows (tests/unit/CMakeLists.txt).
if(ENG_RHI_VULKAN)
    add_test(NAME viewer.script_input.vulkan
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend vulkan --check script_input
                     --work "${CMAKE_CURRENT_BINARY_DIR}/script_input_vulkan")
    set_tests_properties(viewer.script_input.vulkan PROPERTIES TIMEOUT 400 RUN_SERIAL TRUE SKIP_RETURN_CODE 77 LABELS window)
endif()
# Plan F11 Task 8: the panel for touch screens, which the Android app draws, in a window of this system.
if(TARGET viewer AND ENG_RHI_VULKAN)
    set(viewer_dir "${PROJECT_SOURCE_DIR}/apps/viewer")
    add_executable(touch_panel_tests test_touch_panel.cpp "${viewer_dir}/Panels.cpp" "${viewer_dir}/InteractPanel.cpp"
        "${viewer_dir}/TouchLayout.cpp" "${PROJECT_SOURCE_DIR}/engine/platform/android/TouchInput.cpp")
    target_include_directories(touch_panel_tests PRIVATE "${viewer_dir}" "${PROJECT_SOURCE_DIR}/engine")
    target_link_libraries(touch_panel_tests PRIVATE engine::facade golden_core nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(touch_panel_tests PRIVATE ENG_TEST_SHADER_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets")
    if(MSVC)
        target_compile_options(touch_panel_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    else()
        target_compile_options(touch_panel_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME viewer.touch_panel.vulkan
             COMMAND touch_panel_tests --no-version=true "--pictures=${CMAKE_CURRENT_BINARY_DIR}/touch_panel")
    set_tests_properties(viewer.touch_panel.vulkan PROPERTIES TIMEOUT 400 RUN_SERIAL TRUE LABELS window
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endif()
# Plan F12 Task 10, Linux: the window system is that of the environment (engine/Window.h), and CI runs the list once on X11 and
# once on Wayland, where own_window and compare.window are skipped (run_viewer.py says why). resize needs a window manager on X11,
# which minimises the window. macOS (plan F13 Task 9): the input goes into --script. The other checks below run on Windows only.
if(NOT WIN32)
    function(eng_viewer_window_test name check backend timeout)
        add_test(NAME ${name}
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "${eng_viewer_exe}" --backend ${backend} --check ${check}
                         --work "${CMAKE_CURRENT_BINARY_DIR}/${check}" ${ARGN})
        set_tests_properties(${name} PROPERTIES TIMEOUT ${timeout} RUN_SERIAL TRUE SKIP_RETURN_CODE 77 LABELS window)
    endfunction()
    if(ENG_RHI_METAL)
        foreach(check frames resize ui click)
            eng_viewer_window_test(viewer.${check}.metal ${check} metal 150)
        endforeach()
        # One backend against itself: this build has no other one. The images must be equal.
        eng_viewer_window_test(viewer.compare.metal_metal compare metal,metal 200 --golden "$<TARGET_FILE:golden>")
    endif()
    if(ENG_RHI_VULKAN)
        foreach(check frames resize ui click glb)
            eng_viewer_window_test(viewer.${check}.vulkan ${check} vulkan 150)
        endforeach()
        eng_viewer_window_test(viewer.console.vulkan console vulkan 200)
        eng_viewer_window_test(viewer.orbit orbit vulkan 622)
        eng_viewer_window_test(viewer.dragdrop dragdrop vulkan 270 --script-input) # XDND: unit.platform.x11
        eng_viewer_window_test(viewer.own_window own_window vulkan 250)
        eng_viewer_window_test(viewer.compare.window compare_window vulkan,vulkan 340)
        if(ENG_AUDIO)
            eng_viewer_window_test(viewer.audio audio vulkan 500)
        endif()
    endif()
    return()
endif()
foreach(b IN LISTS eng_viewer_backends)
    foreach(check frames resize ui click glb)
        add_test(NAME viewer.${check}.${b}
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "${eng_viewer_exe}" --backend ${b} --check ${check}
                         --work "${CMAKE_CURRENT_BINARY_DIR}/${check}_${b}")
        # Two viewer runs of <= 60 s each at most (ui); the runner itself reports a hang first.
        set_tests_properties(viewer.${check}.${b} PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    endforeach()
endforeach()
# Plan F10 Task 13-G: a window on OpenGL ES (WGL). `gles` is not in eng_viewer_backends, so only these checks run on it.
if(ENG_RHI_GLES AND NOT EMSCRIPTEN)
    foreach(check frames resize ui)
        add_test(NAME viewer.${check}.gles
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "${eng_viewer_exe}" --backend gles --check ${check}
                         --work "${CMAKE_CURRENT_BINARY_DIR}/${check}_gles")
        set_tests_properties(viewer.${check}.gles PROPERTIES TIMEOUT 150 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    endforeach()
endif()
# Plan F3 Task 8: drag-and-drop of a .glb onto the window (WM_DROPFILES posted by run_viewer.py), one backend. TIMEOUT
# 270: 4 x 66.03 s rounded up (two viewer runs since plan F7 Task 7).
if(eng_viewer_backends)
    list(GET eng_viewer_backends 0 eng_dragdrop_backend)
    add_test(NAME viewer.dragdrop
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${eng_dragdrop_backend} --check dragdrop
                     --work "${CMAKE_CURRENT_BINARY_DIR}/dragdrop")
    set_tests_properties(viewer.dragdrop PROPERTIES TIMEOUT 270 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    # Plan F7 Task 3: with a second viewer open, the script's input goes to the window of its own viewer process.
    add_test(NAME viewer.own_window
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${eng_dragdrop_backend} --check own_window
                     --work "${CMAKE_CURRENT_BINARY_DIR}/own_window")
    set_tests_properties(viewer.own_window PROPERTIES TIMEOUT 250 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    # The orbit camera (left drag rotates, F fits again), driven by posted Win32 mouse / key messages.
    add_test(NAME viewer.orbit
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${eng_dragdrop_backend} --check orbit
                     --work "${CMAKE_CURRENT_BINARY_DIR}/orbit")
    set_tests_properties(viewer.orbit PROPERTIES TIMEOUT 622 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    # Plan F4 Task 7: CesiumMan dropped over a playing BoxAnimated; the layered rig (--layer) vs walk alone.
    foreach(check dragdrop_anim layers)
        set(name dragdrop.anim)
        if(check STREQUAL "layers")
            set(name anim.layers)
        endif()
        add_test(NAME viewer.${name}
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "${eng_viewer_exe}" --backend ${eng_dragdrop_backend} --check ${check}
                         --work "${CMAKE_CURRENT_BINARY_DIR}/${check}")
        set_tests_properties(viewer.${name} PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    endforeach()
endif()
# Plan F4 Task 7: the animation clock (--time paused, --play +1/60 s per frame) on both backends.
foreach(b IN LISTS eng_viewer_backends)
    add_test(NAME viewer.anim.${b}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${b} --check anim
                     --work "${CMAKE_CURRENT_BINARY_DIR}/anim_${b}")
    set_tests_properties(viewer.anim.${b} PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endforeach()
# Plan F5 Task 7: the debug UI (console, Scalability tab and Save, Capabilities tab, a pending RequiresRestart value),
# driven by posted Win32 input; every run passes --user-dir <work>/user (never the default Saved/Config).
foreach(b IN LISTS eng_viewer_backends)
    add_test(NAME viewer.console.${b}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${b} --check console
                     --work "${CMAKE_CURRENT_BINARY_DIR}/console_${b}")
    set_tests_properties(viewer.console.${b} PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endforeach()
if(eng_viewer_backends)
    foreach(check scalability captable)
        add_test(NAME viewer.${check}
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "${eng_viewer_exe}" --backend ${eng_dragdrop_backend} --check ${check}
                         --work "${CMAKE_CURRENT_BINARY_DIR}/${check}")
        set_tests_properties(viewer.${check} PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    endforeach()
endif()
if(ENG_RHI_VULKAN AND ENG_RHI_D3D11)
    # A vulkan run sets r.RHI.PreferredBackend d3d11 (pending), saves it, and the next start without --backend is d3d11.
    add_test(NAME viewer.restart_pending
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend vulkan --check restart_pending
                     --work "${CMAKE_CURRENT_BINARY_DIR}/restart_pending")
    set_tests_properties(viewer.restart_pending PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endif()
# Plan F7 Task 6: the runtime backend switch.
if(ENG_RHI_VULKAN AND ENG_RHI_D3D11 AND ENG_RHI_D3D12 AND TARGET shaders)
    foreach(check backend_switch backend_switch_variant backend_switch_fail backend_switch_async)
        add_test(NAME viewer.${check}
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "${eng_viewer_exe}" --backend vulkan --check ${check} --golden "$<TARGET_FILE:golden>"
                         --shader-dir "${ENG_SHADER_LIB_DIR}" --work "${CMAKE_CURRENT_BINARY_DIR}/${check}")
        set_tests_properties(viewer.${check} PROPERTIES TIMEOUT 626 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    endforeach()
endif()
# Plan F6 Task 9: the Material tab (variant combo on MaterialsVariantsShoe, the Clearcoat switch on ClearCoatTest).
foreach(b IN LISTS eng_viewer_backends)
    add_test(NAME viewer.material.${b}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${b} --check material
                     --work "${CMAKE_CURRENT_BINARY_DIR}/material_${b}")
    set_tests_properties(viewer.material.${b} PROPERTIES TIMEOUT 250 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endforeach()
# Plan F6b Task 5: the Splats tab (load line, SH degree slider, r.Splat.Enable) on tests/assets/f06b/sh3.gltf.
foreach(b IN LISTS eng_viewer_backends)
    add_test(NAME viewer.splats.${b}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${b} --check splats
                     --work "${CMAKE_CURRENT_BINARY_DIR}/splats_${b}")
    set_tests_properties(viewer.splats.${b} PROPERTIES TIMEOUT 250 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endforeach()
# Plan F16 Task 7: a behaviour graph in the viewer (hover, click, drag, the Interact tab, --no-interact).
foreach(b IN LISTS eng_viewer_backends)
    add_test(NAME viewer.interact.${b}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${b} --check interact
                     --work "${CMAKE_CURRENT_BINARY_DIR}/interact_${b}")
    set_tests_properties(viewer.interact.${b} PROPERTIES TIMEOUT 400 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endforeach()
# Plan F5 Task 1: the timeline (Space play / pause, time-slider scrub, Loop checkbox) driven by posted Win32 input.
foreach(b IN LISTS eng_viewer_backends)
    add_test(NAME viewer.timeline.${b}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${b} --check timeline
                     --work "${CMAKE_CURRENT_BINARY_DIR}/timeline_${b}")
    set_tests_properties(viewer.timeline.${b} PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endforeach()
# Plan F8 Task 13: `--compare <A>,<B>`: the image and FLIP value of --compare-out for three pairs (d3d12,d3d12 = two live
# D3D12 renderers in one process), and the window.
if(ENG_RHI_VULKAN AND ENG_RHI_D3D11)
    set(eng_compare_pairs "vulkan,d3d11")
    if(ENG_RHI_D3D12)
        list(APPEND eng_compare_pairs "vulkan,d3d12" "d3d12,d3d12")
    endif()
    foreach(pair IN LISTS eng_compare_pairs)
        string(REPLACE "," "_" name "${pair}")
        add_test(NAME viewer.compare.${name}
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "${eng_viewer_exe}" --backend ${pair} --check compare --golden "$<TARGET_FILE:golden>"
                         --work "${CMAKE_CURRENT_BINARY_DIR}/compare_${name}")
        set_tests_properties(viewer.compare.${name} PROPERTIES TIMEOUT 560 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    endforeach()
    add_test(NAME viewer.compare.window
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend vulkan,d3d11 --check compare_window
                     --work "${CMAKE_CURRENT_BINARY_DIR}/compare_window")
    set_tests_properties(viewer.compare.window PROPERTIES TIMEOUT 340 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endif()
# Plan F8 Task 13: post effects, render size and frame graph numbers in the Frame tab.
foreach(b IN LISTS eng_viewer_backends)
    add_test(NAME viewer.post.${b}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${b} --check post
                     --work "${CMAKE_CURRENT_BINARY_DIR}/post_${b}")
    set_tests_properties(viewer.post.${b} PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endforeach()
# Plan F17 Task 17: the Audio tab, without any sound device or microphone.
if(ENG_AUDIO AND eng_viewer_backends)
    set(eng_viewer_audio_has) # the switches that work (Task 16b); the others must be greyed out
    if(ENG_AUDIO_HRTF)
        list(APPEND eng_viewer_audio_has --has hrtf)
    endif()
    if(ENG_AUDIO_VOICE)
        list(APPEND eng_viewer_audio_has --has voice)
    endif()
    add_test(NAME viewer.audio
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${eng_dragdrop_backend} --check audio
                     --work "${CMAKE_CURRENT_BINARY_DIR}/audio" ${eng_viewer_audio_has})
    set_tests_properties(viewer.audio PROPERTIES TIMEOUT 500 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    # A minimised window closes the microphone. The same viewer with the library of the tests, which holds no hardware backend, and
    # with scripted devices, so that a microphone can be open at all.
    if(TARGET viewer)
        get_target_property(sources viewer SOURCES)
        get_target_property(libraries viewer LINK_LIBRARIES)
        list(TRANSFORM sources PREPEND "${PROJECT_SOURCE_DIR}/apps/viewer/")
        list(TRANSFORM libraries REPLACE "^engine::audio$" engine_audio_test)
        add_executable(viewer_audio_test ${sources} ScriptedMicrophone.cpp)
        target_include_directories(viewer_audio_test PRIVATE $<TARGET_PROPERTY:viewer,INCLUDE_DIRECTORIES>)
        target_link_libraries(viewer_audio_test PRIVATE ${libraries})
        target_compile_definitions(viewer_audio_test PRIVATE $<TARGET_PROPERTY:viewer,COMPILE_DEFINITIONS>)
        target_compile_options(viewer_audio_test PRIVATE $<TARGET_PROPERTY:viewer,COMPILE_OPTIONS>)
        target_link_options(viewer_audio_test PRIVATE $<TARGET_PROPERTY:viewer,LINK_OPTIONS>)
        if(TARGET shaders)
            add_dependencies(viewer_audio_test shaders)
        endif()
        add_test(NAME viewer.audio.minimise
                 COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                         --viewer "$<TARGET_FILE:viewer_audio_test>" --backend ${eng_dragdrop_backend} --check audio_minimise
                         --work "${CMAKE_CURRENT_BINARY_DIR}/audio_minimise" ${eng_viewer_audio_has})
        set_tests_properties(viewer.audio.minimise PROPERTIES TIMEOUT 250 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
    endif()
endif()

# Plan F9 Task 10: the upscaler section of the Frame tab, and --compare with an upscaler. The expected states follow from the
# SDKs of this build; a build without one has the same tests. Only the two dlss tests let NVIDIA's driver contact NVIDIA.
set(eng_viewer_sdks "")
foreach(sdk fsr dlss xess)
    if(TARGET eng_sdk_${sdk})
        list(APPEND eng_viewer_sdks ${sdk})
    endif()
endforeach()
list(JOIN eng_viewer_sdks "," eng_viewer_sdks)
function(eng_viewer_upscaler_test name backend check)
    add_test(NAME viewer.${name}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_viewer.py"
                     --viewer "${eng_viewer_exe}" --backend ${backend} --check ${check} "--sdks=${eng_viewer_sdks}"
                     --work "${CMAKE_CURRENT_BINARY_DIR}/${name}")
    set_tests_properties(viewer.${name} PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)
endfunction()
foreach(b IN LISTS eng_viewer_backends)
    eng_viewer_upscaler_test(upscaler.${b} ${b} upscaler)
endforeach()
if(TARGET eng_sdk_dlss AND ENG_RHI_VULKAN)
    eng_viewer_upscaler_test(upscaler.dlss vulkan upscaler_dlss)
endif()
if(ENG_RHI_VULKAN AND ENG_RHI_D3D11)
    eng_viewer_upscaler_test(compare.fsr d3d11,vulkan compare_fsr) # off with the reason on d3d11
endif()
if(ENG_RHI_VULKAN AND ENG_RHI_D3D12)
    eng_viewer_upscaler_test(compare.dlss vulkan,d3d12 compare_dlss)
endif()
