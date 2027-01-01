# CLI exit-code tests for the golden tool (plan F0 Task 3 Step 4, Review Focus 1-2, 4).
set(fx "${PROJECT_SOURCE_DIR}/tests/golden/fixtures")
set(script "${CMAKE_CURRENT_SOURCE_DIR}/cli_exit_code.cmake")
set(work "${CMAKE_CURRENT_BINARY_DIR}/cli")
# A program of another system runs through CMAKE_CROSSCOMPILING_EMULATOR (Android: scripts/android_run.py, plan F11 Task 4), which
# also brings the scratch directory there and back.
set(runner)
if(CMAKE_CROSSCOMPILING_EMULATOR)
    string(REPLACE ";" "|" runner "${CMAKE_CROSSCOMPILING_EMULATOR}")
    string(REGEX REPLACE "--$" "--sync|@WORK@|--" runner "${runner}")
    set(runner "-DRUNNER=${runner}")
endif()

function(golden_cli_test name expect)
    cmake_parse_arguments(PARSE_ARGV 2 T "" "EXPECT_IN_RESULTS;UTF8_FIXTURE" "ARGS")
    set(defs -DGOLDEN=$<TARGET_FILE:golden> -DEXPECT=${expect} -DWORK=${work}/${name} ${runner})
    if(T_EXPECT_IN_RESULTS)
        list(APPEND defs -DEXPECT_IN_RESULTS=${T_EXPECT_IN_RESULTS})
    endif()
    if(T_UTF8_FIXTURE)
        list(APPEND defs -DUTF8_FIXTURE=${T_UTF8_FIXTURE})
    endif()
    string(REPLACE ";" "|" args "${T_ARGS}") # "|"-separated; split again in the script
    add_test(NAME golden.cli.${name}
             COMMAND ${CMAKE_COMMAND} ${defs} "-DARGS=${args}" -P ${script})
endfunction()

golden_cli_test(identical 0 ARGS compare --test ${fx}/solid_red_64.png --ref ${fx}/solid_red_64_copy.png
                                       --out-diff @WORK@/diff.png --json @WORK@/result.json)
golden_cli_test(over_threshold 1 ARGS compare --test ${fx}/gray_64.png --ref ${fx}/solid_red_64.png
                                            --out-diff @WORK@/diff.png)
golden_cli_test(size_mismatch 2 ARGS compare --test ${fx}/solid_red_64.png --ref ${fx}/solid_red_32.png
                                           --out-diff @WORK@/diff.png)
golden_cli_test(channel_mismatch 2 ARGS compare --test ${fx}/solid_red_64.png --ref ${fx}/gray_64_l8.png
                                              --out-diff @WORK@/diff.png)
golden_cli_test(missing_input 2 ARGS compare --test ${fx}/solid_red_64.png --ref ${fx}/no_such_reference.png
                                           --out-diff @WORK@/diff.png)
golden_cli_test(bad_threshold 2 ARGS compare --test ${fx}/solid_red_64.png --ref ${fx}/solid_red_64_copy.png
                                           --out-diff @WORK@/diff.png --threshold-flip abc)
golden_cli_test(usage 2 ARGS compare --test ${fx}/solid_red_64.png)
golden_cli_test(utf8_paths 0 UTF8_FIXTURE ${fx}/solid_red_64.png
                ARGS compare --test @UTF8DIR@/red.png --ref ${fx}/solid_red_64_copy.png
                     --out-diff @UTF8DIR@/fark.png)
golden_cli_test(batch_pass 0 EXPECT_IN_RESULTS PASS
                ARGS batch --manifest ${fx}/batch_manifest_pass.json --out @WORK@/out)
golden_cli_test(batch_missing_reference 1 EXPECT_IN_RESULTS "missing-reference"
                ARGS batch --manifest ${fx}/batch_manifest.json --out @WORK@/out)
golden_cli_test(batch_bad_manifest 2 ARGS batch --manifest ${fx}/no_such_manifest.json --out @WORK@/out)

# Plan F8 Task 1: the F8 pins (f08/pins.json, both lists) as headless arguments. Every test below that renders a glTF scene
# gets them (${eng_f8_pins}), so what it checks does not depend on the defaults of the F8 effects.
set(eng_f8_pins)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/f08/pins.json)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/f08/pins.json eng_f8_pins_json)
foreach(eng_f8_list legacy added)
    string(JSON eng_f8_count LENGTH "${eng_f8_pins_json}" ${eng_f8_list})
    set(eng_f8_i 0)
    while(eng_f8_i LESS eng_f8_count)
        string(JSON eng_f8_pin GET "${eng_f8_pins_json}" ${eng_f8_list} ${eng_f8_i})
        list(APPEND eng_f8_pins --cvar ${eng_f8_pin})
        math(EXPR eng_f8_i "${eng_f8_i} + 1")
    endwhile()
endforeach()

# headless CLI exit codes (plan F0 Task 5): 0 = ok, 2 = usage / IO, 3 = backend not available.
function(headless_cli_test name expect)
    cmake_parse_arguments(PARSE_ARGV 2 T "" "EXPECT_IN_OUTPUT;EXPECT_FILE;EXPECT_REGEX;EXPECT_FILE_REGEX;EXPECT_FILE_REGEX2"
                          "ARGS")
    set(defs -DTOOL=$<TARGET_FILE:headless> -DEXPECT=${expect} -DWORK=${work}/headless_${name} ${runner})
    if(T_EXPECT_IN_OUTPUT)
        list(APPEND defs "-DEXPECT_IN_OUTPUT=${T_EXPECT_IN_OUTPUT}")
    endif()
    if(T_EXPECT_REGEX)
        list(APPEND defs "-DEXPECT_REGEX=${T_EXPECT_REGEX}")
    endif()
    if(T_EXPECT_FILE)
        list(APPEND defs "-DEXPECT_FILE=${T_EXPECT_FILE}")
    endif()
    foreach(v EXPECT_FILE_REGEX EXPECT_FILE_REGEX2)
        if(T_${v})
            list(APPEND defs "-D${v}=${T_${v}}")
        endif()
    endforeach()
    string(REPLACE ";" "|" args "${T_ARGS}")
    add_test(NAME headless.cli.${name}
             COMMAND ${CMAKE_COMMAND} ${defs} "-DARGS=${args}" -P ${script})
endfunction()

set(tp --scene builtin:test-pattern --width 256 --height 256)
headless_cli_test(cpu_ok 0 EXPECT_FILE @WORK@/tp.png
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png)
set(eng_absent_backend metal)
if(ENG_RHI_METAL)
    set(eng_absent_backend d3d12)
endif()
headless_cli_test(backend_unavailable 3 EXPECT_IN_OUTPUT "backend '${eng_absent_backend}' not available in this build"
                  ARGS --backend ${eng_absent_backend} ${tp} --out @WORK@/tp.png)
headless_cli_test(bench 0 EXPECT_IN_OUTPUT "frame_ms_p95=" EXPECT_FILE @WORK@/tp.png
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --bench 5 --cvar r.Bench.WarmupFrames=2)
# --frames / --time-step (plan F8 Task 4).
headless_cli_test(frames_bad 2 EXPECT_IN_OUTPUT "--frames must be an integer"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --frames 0)
headless_cli_test(frames_bench 2 EXPECT_IN_OUTPUT "--frames and --bench are exclusive"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --frames 2 --bench 2)
headless_cli_test(time_step_alone 2 EXPECT_IN_OUTPUT "--time-step needs --frames"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --time-step 0.1)
headless_cli_test(cvar_unknown 2 EXPECT_IN_OUTPUT "unknown cvar 'r.No.Such'"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --cvar r.No.Such=1)
headless_cli_test(cvar_bad_value 2 EXPECT_IN_OUTPUT "rejected value"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --cvar r.Bench.WarmupFrames=abc)
headless_cli_test(scene_unsupported 2 EXPECT_IN_OUTPUT "not supported"
                  ARGS --backend cpu --scene model.glb --out @WORK@/tp.png)
headless_cli_test(bad_size 2 ARGS --backend cpu ${tp} --width 0 --out @WORK@/tp.png)
headless_cli_test(usage 2 ARGS --backend cpu)
headless_cli_test(utf8_out 0 EXPECT_FILE "@UTF8DIR@/desen.png"
                  ARGS --backend cpu ${tp} --out "@UTF8DIR@/desen.png")
# --png-channels 3 (plan F3 Task 5): an RGB PNG, as the Sample-Viewer references (canvas alpha: false).
headless_cli_test(png_channels_rgb 0 EXPECT_IN_OUTPUT "256x256, 3 channels" EXPECT_FILE @WORK@/tp.png
                  ARGS --backend cpu ${tp} --png-channels 3 --out @WORK@/tp.png)
headless_cli_test(png_channels_bad 2 EXPECT_IN_OUTPUT "--png-channels must be 3 or 4"
                  ARGS --backend cpu ${tp} --png-channels 2 --out @WORK@/tp.png)

# headless --dump-caps (plan F2 Task 7): the DeviceCaps table as JSON, without --scene / --out. The FL10_0
# entry caps D3D11 at feature level 10_0 (T0); the JSON lands under a non-ASCII path with spaces.
headless_cli_test(bad_vulkan_version 2 EXPECT_IN_OUTPUT "--vulkan-version must be one of"
                  ARGS --backend vulkan --vulkan-version 1.0 --dump-caps @WORK@/caps.json)
headless_cli_test(dump_caps_bad_feature_level 2 EXPECT_IN_OUTPUT "--d3d11-feature-level must be one of"
                  ARGS --backend d3d11 --d3d11-feature-level 9_3 --dump-caps @WORK@/caps.json)
# --gles-version (plan F10 Task 13): the cap of the OpenGL ES version.
headless_cli_test(gles_version_bad 2 EXPECT_IN_OUTPUT "--gles-version must be 300 or 320 (got '310')"
                  ARGS --backend gles --gles-version 310 --dump-caps @WORK@/caps.json)
if(ENG_RHI_D3D11)
    headless_cli_test(gles_version_other_backend 2 EXPECT_IN_OUTPUT "--gles-version needs --backend gles"
                      ARGS --backend d3d11 --gles-version 300 --dump-caps @WORK@/caps.json)
endif()
if(ENG_RHI_GLES AND NOT EMSCRIPTEN)
    headless_cli_test(dump_caps_gles_es300 0 EXPECT_IN_OUTPUT "caps: gles tier 0 (3.0," EXPECT_FILE @WORK@/caps.json
                      EXPECT_FILE_REGEX "OpenGL ES 3.0 context, capped by --gles-version 300,"
                      ARGS --backend gles --gles-version 300 --dump-caps @WORK@/caps.json)
    headless_cli_test(dump_caps_gles_es320 0 EXPECT_IN_OUTPUT "caps: gles tier 1 (3.2," EXPECT_FILE @WORK@/caps.json
                      EXPECT_FILE_REGEX "OpenGL ES 3.2 context,"
                      ARGS --backend gles --gles-version 320 --dump-caps @WORK@/caps.json)
    set_tests_properties(headless.cli.dump_caps_gles_es300 headless.cli.dump_caps_gles_es320 PROPERTIES
        SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
endif()
if(ENG_RHI_D3D11)
    headless_cli_test(dump_caps_d3d11_fl10_0 0 EXPECT_IN_OUTPUT "caps: d3d11 tier 0 (10_0"
                      EXPECT_FILE "@UTF8DIR@/caps fl10.json"
                      ARGS --backend d3d11 --d3d11-feature-level 10_0 --dump-caps "@UTF8DIR@/caps fl10.json")
    headless_cli_test(dump_caps_d3d11_warp 0 EXPECT_IN_OUTPUT "caps: d3d11 tier 1 (11_1"
                      EXPECT_FILE @WORK@/caps.json
                      ARGS --backend d3d11 --warp --dump-caps @WORK@/caps.json)
endif()
if(ENG_RHI_VULKAN)
    headless_cli_test(dump_caps_vulkan 0 EXPECT_IN_OUTPUT "caps: vulkan tier 2"
                      EXPECT_FILE @WORK@/caps.json
                      ARGS --backend vulkan --dump-caps @WORK@/caps.json)
endif()

# headless --bench on a GPU backend (plan F2 Task 8): the scene and ONE offscreen target are created once;
# a timed frame = record + submit + GPU wait (no target creation, no readback); the PNG is the last frame.
# gpu_frame_ms > 0 on every backend (plan F7 Task 5 Step 0): the timestamps of the timed frames.
set(eng_gpu_frame_ms_positive "gpu_frame_ms=(0\\.0*[1-9]|[1-9])")
if(ENG_RHI_D3D11)
    headless_cli_test(bench_gpu_d3d11 0
                      EXPECT_IN_OUTPUT "bench: d3d11 builtin:triangle 64x64, 3 timed frames after 1 warm-up, one offscreen target"
                      EXPECT_REGEX "${eng_gpu_frame_ms_positive}"
                      EXPECT_FILE @WORK@/tri.png
                      ARGS --backend d3d11 --scene builtin:triangle --width 64 --height 64 --bench 3
                           --cvar r.Bench.WarmupFrames=1 --out @WORK@/tri.png)
endif()
# F5 Task 6 review fix: the D3D11 GPU wait is an ID3D11Fence event (Signal + SetEventOnCompletion + wait), not the
# GetData(EVENT) poll, whose one blocking call per frame ended on the 15.6 ms system timer tick (build/f5_fix2/
# diag_wait.log). The device logs the wait it uses; hardware at FL 11_1 and FL 10_0 must use the fence.
if(ENG_RHI_D3D11)
    headless_cli_test(d3d11_wait_fence 0 EXPECT_IN_OUTPUT "d3d11: GPU wait: ID3D11Fence event"
                      EXPECT_FILE @WORK@/tri.png
                      ARGS --backend d3d11 --scene builtin:triangle --width 64 --height 64 --bench 3 --out @WORK@/tri.png)
    headless_cli_test(d3d11_wait_fence_fl10_0 0 EXPECT_IN_OUTPUT "d3d11: GPU wait: ID3D11Fence event"
                      EXPECT_FILE @WORK@/tri.png
                      ARGS --backend d3d11 --d3d11-feature-level 10_0 --scene builtin:triangle --width 64 --height 64
                           --bench 3 --out @WORK@/tri.png)
endif()
if(ENG_RHI_VULKAN)
    headless_cli_test(bench_gpu_vulkan 0
                      EXPECT_IN_OUTPUT "bench: vulkan builtin:triangle 64x64, 3 timed frames after 1 warm-up, one offscreen target"
                      EXPECT_REGEX "${eng_gpu_frame_ms_positive}"
                      EXPECT_FILE @WORK@/tri.png
                      ARGS --backend vulkan --scene builtin:triangle --width 64 --height 64 --bench 3
                           --cvar r.Bench.WarmupFrames=1 --out @WORK@/tri.png)
endif()
if(ENG_RHI_D3D12)
    headless_cli_test(bench_gpu_d3d12 0
                      EXPECT_IN_OUTPUT "bench: d3d12 builtin:triangle 64x64, 3 timed frames after 1 warm-up, one offscreen target"
                      EXPECT_REGEX "${eng_gpu_frame_ms_positive}"
                      EXPECT_FILE @WORK@/tri.png
                      ARGS --backend d3d12 --scene builtin:triangle --width 64 --height 64 --bench 3
                           --cvar r.Bench.WarmupFrames=1 --out @WORK@/tri.png)
endif()

# headless on D3D12 (plan F7 Task 5), debug layer + GPU-based validation + live-object report on: a render, WARP, and the
# caps (T2 without bindless). The "live object" check is part of every exit 0 here (Renderer::finish).
if(ENG_RHI_D3D12)
    headless_cli_test(d3d12_ok 0 EXPECT_IN_OUTPUT ", debug layer, GPU-based validation" EXPECT_FILE @WORK@/tri.png
                      ARGS --backend d3d12 --scene builtin:triangle --width 64 --height 64 --out @WORK@/tri.png)
    headless_cli_test(d3d12_warp 0 EXPECT_IN_OUTPUT "Microsoft Basic Render Driver" EXPECT_FILE @WORK@/tri.png
                      ARGS --backend d3d12 --warp --scene builtin:triangle --width 64 --height 64 --out @WORK@/tri.png)
    headless_cli_test(d3d12_caps 0 EXPECT_IN_OUTPUT "caps: d3d12 tier 2 (12_" EXPECT_FILE @WORK@/caps.json
                      EXPECT_FILE_REGEX ".tier.: 2,"
                      ARGS --backend d3d12 --dump-caps @WORK@/caps.json)
endif()

# headless --light (plan F3 Task 8: the Sponza bench's lights): a malformed spec is a usage error before any device
# exists; a good one adds a light to the glTF scene (the asset's one + 1).
headless_cli_test(light_bad 2 EXPECT_IN_OUTPUT "bad value 'lamp' for type"
                  ARGS --backend cpu ${tp} --light type=lamp --out @WORK@/tp.png)
headless_cli_test(light_no_type 2 EXPECT_IN_OUTPUT "--light needs type=directional|point|spot"
                  ARGS --backend cpu ${tp} --light pos=0,0,1 --out @WORK@/tp.png)
if(ENG_RHI_D3D11)
    headless_cli_test(light_gpu_d3d11 0 EXPECT_IN_OUTPUT "1 light(s) added; the scene has 2" EXPECT_FILE @WORK@/l.png
                      ARGS --backend d3d11 --scene ${PROJECT_SOURCE_DIR}/tests/assets/f03/lights/directional.gltf
                           --width 64 --height 64 ${eng_f8_pins} --light type=point:pos=0,0,2:intensity=5:name=extra
                           --out @WORK@/l.png)
endif()

# GPU CLI entries: a backend absent on the machine is ctest Skipped, not Failed, as the unit.rhi.* / viewer.*
# entries. Only the backend-absent text of device creation skips (cmake/TestSkip.cmake, plan F3 Task 1): any
# other exit 3 on a present backend (e.g. "pipeline needs TIER 1, device is TIER 0") is a failure.
# Plan F4 Task 1 carry-over 4: on a T0 device the renderer's r.Lighting.MaxLights default is 8 (PlatformIni); a
# command-line 64 outranks it (reads 64) and the T0 light loop still clamps it to 8 with a warning.
if(ENG_RHI_D3D11)
    headless_cli_test(maxlights_t0_cmdline 0
                      EXPECT_IN_OUTPUT "r.Lighting.MaxLights 64: this tier (T0) draws at most 8 lights per object"
                      EXPECT_FILE @WORK@/m.png
                      ARGS --backend d3d11 --d3d11-feature-level 10_0
                           --scene ${PROJECT_SOURCE_DIR}/tests/assets/f03/lights/spot.gltf --width 64 --height 64
                           ${eng_f8_pins} --cvar r.Lighting.MaxLights=64 --out @WORK@/m.png)
    # T0: the CPU IBL takes every hardware thread (see unit.renderer.d3d11-fl10_0 in tests/unit/CMakeLists.txt).
    set_tests_properties(headless.cli.maxlights_t0_cmdline PROPERTIES PROCESSORS 4)
endif()

# headless --time / --animations (plan F4 Task 3, Review Focus 2): a non-finite time and an unknown animation index are
# usage errors; a negative time renders the clamped first key (byte-identical to --time 0, BoxAnimated's first keys are
# at t = 0 and 1.25); a huge time (1e30) wraps (JS remainder) and renders.
set(box ${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models/BoxAnimated/glTF/BoxAnimated.gltf)
headless_cli_test(time_nan 2 EXPECT_IN_OUTPUT "--time must be a finite number"
                  ARGS --backend vulkan --scene ${box} --time nan --out @WORK@/b.png)
headless_cli_test(time_inf 2 EXPECT_IN_OUTPUT "--time must be a finite number"
                  ARGS --backend d3d11 --scene ${box} --time -inf --out @WORK@/b.png)
headless_cli_test(animations_bad 2 EXPECT_IN_OUTPUT "--animations must be default, all, none or a list"
                  ARGS --backend vulkan --scene ${box} --animations 0,x --out @WORK@/b.png)
if(ENG_RHI_VULKAN)
    headless_cli_test(time_huge 0 EXPECT_FILE @WORK@/b.png
                      ARGS --backend vulkan --scene ${box} --width 64 --height 64 ${eng_f8_pins} --time 1e30
                           --out @WORK@/b.png)
    headless_cli_test(animations_bad_index 2 EXPECT_IN_OUTPUT "animation 5 does not exist (1 animations)"
                      ARGS --backend vulkan --scene ${box} --width 64 --height 64 --animations 5 --out @WORK@/b.png)
    string(REPLACE ";" "|" pins "${eng_f8_pins}")
    add_test(NAME headless.cli.frames_time_step # plan F8 Task 4: the third frame is the one at 0.5 + 2 x 0.1
             COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:headless> -DWORK=${work}/headless_frames ${runner}
                     "-DARGS_A=${pins}|--backend|vulkan|--scene|${box}|--width|128|--height|128|--time|0.5|--frames|3|--time-step|0.1|--out|@WORK@/a.png"
                     "-DARGS_B=${pins}|--backend|vulkan|--scene|${box}|--width|128|--height|128|--time|0.7|--out|@WORK@/b.png"
                     -DOUT_A=@WORK@/a.png -DOUT_B=@WORK@/b.png
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/headless_same_png.cmake)
    add_test(NAME headless.cli.time_negative_equals_zero
             COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:headless> -DWORK=${work}/headless_time_negative ${runner}
                     "-DARGS_A=${pins}|--backend|vulkan|--scene|${box}|--width|128|--height|128|--time|-5|--out|@WORK@/neg.png"
                     "-DARGS_B=${pins}|--backend|vulkan|--scene|${box}|--width|128|--height|128|--time|0|--out|@WORK@/zero.png"
                     -DOUT_A=@WORK@/neg.png -DOUT_B=@WORK@/zero.png
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/headless_same_png.cmake)
endif()

# headless --gltf-camera (plan F4 Task 5): renders through the asset's camera <index> (Renderer::sceneCamera at --time);
# not a number is a usage error, an index the asset does not have exits 2 with the facade's message. Cameras camera 1 is
# orthographic.
set(cameras ${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models/Cameras/glTF/Cameras.gltf)
headless_cli_test(gltf_camera_bad 2 EXPECT_IN_OUTPUT "--gltf-camera must be an integer"
                  ARGS --backend vulkan --scene ${cameras} --gltf-camera x --out @WORK@/c.png)
if(ENG_RHI_VULKAN)
    headless_cli_test(gltf_camera_ortho 0 EXPECT_IN_OUTPUT "camera 1: orthographic" EXPECT_FILE @WORK@/c.png
                      ARGS --backend vulkan --scene ${cameras} --width 64 --height 64 ${eng_f8_pins} --gltf-camera 1
                           --out @WORK@/c.png)
    headless_cli_test(gltf_camera_bad_index 2 EXPECT_IN_OUTPUT "camera 2 does not exist (2 cameras)"
                      ARGS --backend vulkan --scene ${cameras} --width 64 --height 64 --gltf-camera 2 --out @WORK@/c.png)
    set(animated_camera ${PROJECT_SOURCE_DIR}/tests/assets/f04/pointer_camera.gltf) # its yfov changes with the time
    add_test(NAME headless.cli.frames_gltf_camera # plan F9 Task 9: the camera of the third frame is the one at 0.5 + 2 x 0.25
             COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:headless> -DWORK=${work}/headless_frames_camera ${runner}
                     "-DARGS_A=${pins}|--backend|vulkan|--scene|${animated_camera}|--gltf-camera|0|--width|128|--height|128|--time|0.5|--frames|3|--time-step|0.25|--out|@WORK@/a.png"
                     "-DARGS_B=${pins}|--backend|vulkan|--scene|${animated_camera}|--gltf-camera|0|--width|128|--height|128|--time|1.0|--out|@WORK@/b.png"
                     -DOUT_A=@WORK@/a.png -DOUT_B=@WORK@/b.png
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/headless_same_png.cmake)
endif()

# headless --variant (plan F6 Task 8): a KHR_materials_variants name or index; an unknown one exits 2 with the variant
# names (needs the asset: a GPU backend). MaterialsVariantsShoe has midnight, beach, street.
set(shoe ${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models/MaterialsVariantsShoe/glTF/MaterialsVariantsShoe.gltf)
if(ENG_RHI_VULKAN)
    headless_cli_test(variant_bad 2 EXPECT_IN_OUTPUT "--variant: no variant nope (have: midnight, beach, street)"
                      ARGS --backend vulkan --scene ${shoe} --width 64 --height 64 --variant nope --out @WORK@/v.png)
    headless_cli_test(variant_bad_index 2 EXPECT_IN_OUTPUT "--variant: no variant 3 (have: midnight, beach, street)"
                      ARGS --backend vulkan --scene ${shoe} --width 64 --height 64 --variant 3 --out @WORK@/v.png)
    headless_cli_test(variant_ok 0 EXPECT_IN_OUTPUT "variant 1: beach" EXPECT_FILE @WORK@/v.png
                      ARGS --backend vulkan --scene ${shoe} --width 64 --height 64 ${eng_f8_pins} --variant beach
                           --out @WORK@/v.png)
endif()

# headless --layer (plan F4 Task 7): exclusive with --animations and a malformed spec are usage errors before any device
# exists; an animation / node the asset does not have exits 2 with the field named (needs the asset: a GPU backend).
headless_cli_test(layer_animations_exclusive 2 EXPECT_IN_OUTPUT "--layer and --animations are exclusive"
                  ARGS --backend vulkan --scene ${box} --layer anim=0 --animations all --out @WORK@/b.png)
headless_cli_test(layer_bad_spec 2 EXPECT_IN_OUTPUT "--layer 1: bad value 'x' for time"
                  ARGS --backend vulkan --scene ${box} --layer anim=0,time=x --out @WORK@/b.png)
headless_cli_test(layer_no_anim 2 EXPECT_IN_OUTPUT "--layer 2: anim is required"
                  ARGS --backend vulkan --scene ${box} --layer anim=0 --layer time=1 --out @WORK@/b.png)
if(ENG_RHI_VULKAN)
    headless_cli_test(layer_bad 2 EXPECT_IN_OUTPUT "--layer 1: anim=9: no such animation (1 animations)"
                      ARGS --backend vulkan --scene ${box} --width 64 --height 64 --layer anim=9 --out @WORK@/b.png)
    headless_cli_test(layer_bad_node 2 EXPECT_IN_OUTPUT "--layer 1: root=nope: no such node"
                      ARGS --backend vulkan --scene ${box} --width 64 --height 64 --layer anim=0,root=nope
                           --out @WORK@/b.png)
    # --bench on an animated scene (plan F4 Task 7 Part B): time = --time + i / 60 per frame, and the average
    # FrameStats::animationCpuMs as a finite number.
    headless_cli_test(bench_anim 0 EXPECT_REGEX "anim_cpu_ms_avg=[0-9]+\\.[0-9]+" EXPECT_FILE @WORK@/fox.png
                      ARGS --backend vulkan --scene ${PROJECT_SOURCE_DIR}/tests/assets/f04/fox-x10.gltf --width 64
                           --height 64 ${eng_f8_pins} --bench 5 --out @WORK@/fox.png)
endif()

# headless --interact (plan F16 Task 6): a script against the behaviour graph of the asset. A bad script and the options
# it excludes are usage errors before any device exists; an asset without a valid graph, a name the graph does not have and
# a failed expectation exit 2 (the image of the last one is still written).
set(f16 ${PROJECT_SOURCE_DIR}/tests/assets/f16)
set(interact ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/interact)
foreach(t "unknown_key|unknown key 'ticks'" "wrong_type|the value is not 1 number" "zero_step|'step' must be > 0"
          "too_many_ticks|more than 1000000 ticks" "late_action|'t' is after the last tick" "no_such_file|cannot read the file")
    string(REPLACE "|" ";" t "${t}")
    list(GET t 0 name)
    list(GET t 1 message)
    headless_cli_test(interact_${name} 2 EXPECT_IN_OUTPUT "${message}"
                      ARGS --backend vulkan --scene ${f16}/facade.gltf --interact ${interact}/${name}.json --out @WORK@/i.png)
endforeach()
foreach(t "time|1" "animations|all" "layer|anim=0" "bench|3")
    string(REPLACE "|" ";" t "${t}")
    list(GET t 0 name)
    list(GET t 1 value)
    headless_cli_test(interact_excludes_${name} 2 EXPECT_IN_OUTPUT "--interact and --${name} are exclusive"
                      ARGS --backend vulkan --scene ${f16}/animation.gltf --interact ${interact}/empty.json --${name} ${value}
                           --out @WORK@/i.png)
endforeach()
headless_cli_test(interact_cpu 2 EXPECT_IN_OUTPUT "--interact needs a GPU backend"
                  ARGS --backend cpu ${tp} --interact ${interact}/empty.json --out @WORK@/i.png)
if(ENG_RHI_VULKAN)
    headless_cli_test(interact_ok 0 EXPECT_REGEX "event .opened. {.amount.:1.5}.*variable .total. = 1.5.*variable .late. = true"
                      EXPECT_FILE @WORK@/i.png
                      ARGS --backend vulkan --scene ${f16}/facade.gltf --width 64 --height 64 ${eng_f8_pins}
                           --interact ${interact}/events.json --out @WORK@/i.png)
    headless_cli_test(interact_failed_expect 2 EXPECT_IN_OUTPUT "interact: expect failed: {\"equals\":2,\"variable\":\"count\"} (got 1)"
                      EXPECT_FILE @WORK@/i.png
                      ARGS --backend vulkan --scene ${f16}/click.gltf ${eng_f8_pins} --interact ${interact}/failed_expect.json
                           --out @WORK@/i.png)
    headless_cli_test(interact_unknown_event 2 EXPECT_IN_OUTPUT "the graph has no event 'nope'"
                      ARGS --backend vulkan --scene ${f16}/facade.gltf --interact ${interact}/unknown_event.json --out @WORK@/i.png)
    headless_cli_test(interact_unknown_variable 2 EXPECT_IN_OUTPUT "the graph has no variable 'nope'"
                      ARGS --backend vulkan --scene ${f16}/facade.gltf --interact ${interact}/unknown_variable.json
                           --out @WORK@/i.png)
    headless_cli_test(interact_no_graph 2 EXPECT_IN_OUTPUT "the asset has no behaviour graph"
                      ARGS --backend vulkan --scene ${f16}/click.end.gltf --interact ${interact}/empty.json --out @WORK@/i.png)
    headless_cli_test(interact_builtin 2 EXPECT_IN_OUTPUT "is not a glTF scene"
                      ARGS --backend vulkan --scene builtin:triangle --interact ${interact}/empty.json --out @WORK@/i.png)
    # tests/assets/f16/bad: the asset renders with a warning, and --interact on it exits 2.
    file(READ ${f16}/bad/expected.json expected)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${f16}/bad/expected.json)
    string(JSON n LENGTH "${expected}" fixtures)
    math(EXPR n "${n} - 1")
    set(interact_bad)
    foreach(i RANGE ${n})
        string(JSON file GET "${expected}" fixtures ${i} file)
        string(JSON warning GET "${expected}" fixtures ${i} warning)
        get_filename_component(name ${file} NAME_WE)
        headless_cli_test(interactivity_bad_${name} 0 EXPECT_IN_OUTPUT "${warning}" EXPECT_FILE @WORK@/i.png
                          ARGS --backend vulkan --scene ${f16}/bad/${file} --width 64 --height 64 ${eng_f8_pins}
                               --out @WORK@/i.png)
        headless_cli_test(interact_bad_${name} 2 EXPECT_IN_OUTPUT "--interact: startInteractivity: invalid graph: "
                          ARGS --backend vulkan --scene ${f16}/bad/${file} --interact ${interact}/empty.json --out @WORK@/i.png)
        list(APPEND interact_bad interactivity_bad_${name} interact_bad_${name})
    endforeach()
endif()

foreach(t interact_ok interact_failed_expect interact_unknown_event interact_unknown_variable interact_no_graph interact_builtin
          ${interact_bad} dump_caps_d3d11_fl10_0 dump_caps_d3d11_warp dump_caps_vulkan bench_gpu_d3d11 bench_gpu_vulkan
          bench_gpu_d3d12 light_gpu_d3d11 d3d11_wait_fence d3d11_wait_fence_fl10_0 d3d12_ok d3d12_warp d3d12_caps
          maxlights_t0_cmdline time_huge animations_bad_index frames_time_step time_negative_equals_zero gltf_camera_ortho
          gltf_camera_bad_index layer_bad layer_bad_node bench_anim)
    if(TEST headless.cli.${t})
        set_tests_properties(headless.cli.${t} PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
    endif()
endforeach()

# The --dump-caps JSON content (plan F3 Task 1): rhi_unit_tests --caps-json parses the file the dump_caps entry
# wrote (tier / apiVersion / note present, field names = forEachCapsField). ASCII paths only: rhi_unit_tests
# takes a narrow command line.
if(TARGET rhi_unit_tests)
    foreach(t dump_caps_vulkan dump_caps_d3d11_warp d3d12_caps)
        if(TEST headless.cli.${t})
            set_tests_properties(headless.cli.${t} PROPERTIES FIXTURES_SETUP caps_json_${t})
            add_test(NAME headless.dump_caps_json.${t}
                     COMMAND rhi_unit_tests --caps-json=${work}/headless_${t}/caps.json --no-version=true)
            set_tests_properties(headless.dump_caps_json.${t} PROPERTIES FIXTURES_REQUIRED caps_json_${t}
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endif()
    endforeach()
endif()

# Plan F5 Task 2: settings options. --sg takes 0..4 or <Group>=0..4 (a scalabilityGroupName), anything else is exit 2;
# --dump-cvars writes every cvar after create and every option: the user ini's r.Shadow.MapResolution keeps its UserIni
# value over the ShadowQuality=1 row, and sg.ShadowQuality is CommandLine.
headless_cli_test(sg_bad 2 EXPECT_IN_OUTPUT "--sg expects 0..4 or <Group>=0..4"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --sg 7)
headless_cli_test(sg_bad_group 2 EXPECT_IN_OUTPUT "--sg expects 0..4 or <Group>=0..4"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --sg Foo=1)
headless_cli_test(ini_missing 2 EXPECT_IN_OUTPUT "no_such.ini"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --ini "${PROJECT_SOURCE_DIR}/tests/assets/f05/ini/no_such.ini")
set(eng_headless_backends ${ENG_BUILT_RHI_BACKENDS})
if(eng_headless_backends)
    list(GET eng_headless_backends 0 eng_cvars_backend)
    headless_cli_test(dump_cvars 0 EXPECT_FILE @WORK@/cvars.json
                      EXPECT_FILE_REGEX "r.Shadow.MapResolution.: ..value.: .1024., .source.: .UserIni."
                      EXPECT_FILE_REGEX2 "sg.ShadowQuality.: ..value.: .1., .source.: .CommandLine."
                      ARGS --backend ${eng_cvars_backend} --sg ShadowQuality=1
                           --ini "${PROJECT_SOURCE_DIR}/tests/assets/f05/ini/user.ini" --dump-cvars @WORK@/cvars.json)
endif()
if(TEST headless.cli.dump_cvars)
    set_tests_properties(headless.cli.dump_cvars PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
endif()
# Plan F5 Task 2: Renderer::create's own behaviour. After create (markStarted) a RequiresRestart cvar set from the command
# line keeps its value and is pending; an ini cvar still unregistered after create is logged once.
if(eng_headless_backends)
    headless_cli_test(restart_pending 0 EXPECT_FILE @WORK@/cvars.json
                      EXPECT_FILE_REGEX "RHI.PreferredBackend.: ..value.: .., .source.: .Default.[^\n]*.pending.: .d3d11."
                      ARGS --backend ${eng_cvars_backend} --cvar r.RHI.PreferredBackend=d3d11 --dump-cvars @WORK@/cvars.json)
    headless_cli_test(ini_unknown_cvar 0 EXPECT_IN_OUTPUT "ini: unknown cvar r.No.Such.CVar ("
                      ARGS --backend ${eng_cvars_backend} --ini "${PROJECT_SOURCE_DIR}/tests/assets/f05/bad/unknown_cvar.ini"
                           --dump-cvars @WORK@/cvars.json)
    foreach(t restart_pending ini_unknown_cvar)
        set_tests_properties(headless.cli.${t} PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
    endforeach()
endif()

# Plan F5 Task 5: --no-validation is a bench-only diagnostic (exit 2 without --bench, before any device exists); the K-E
# reference scene (Sponza + 10 Fox + 64 point lights + a sun) benches through its glTF camera 0 with a finite
# frame_ms_avg and the frame_stats line.
headless_cli_test(no_validation_needs_bench 2 EXPECT_IN_OUTPUT "--no-validation needs --bench"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --no-validation)
# Plan F9 Task 9: --no-gpu-validation leaves out only the GPU-based validation of D3D12, so it needs that backend.
headless_cli_test(no_gpu_validation_needs_d3d12 2 EXPECT_IN_OUTPUT "--no-gpu-validation needs --backend d3d12"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --no-gpu-validation)
if(eng_headless_backends)
    headless_cli_test(bench_reference 0 EXPECT_REGEX "frame_ms_avg=[0-9]+\\.[0-9]+ "
                      EXPECT_IN_OUTPUT "frame_stats draws="
                      EXPECT_FILE @WORK@/ref.png
                      ARGS --backend ${eng_cvars_backend} --scene ${PROJECT_SOURCE_DIR}/tests/assets/f05/reference_scene.gltf
                           --width 160 --height 90 ${eng_f8_pins} --bench 5 --gltf-camera 0 --out @WORK@/ref.png)
    set_tests_properties(headless.cli.bench_reference PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
endif()

# Plan F8 Task 12: the stages of Renderer::instantiate, one line for a glTF scene.
if(eng_headless_backends)
    set(ms "[0-9]+\\.[0-9]+")
    headless_cli_test(instantiate_stats 0
                      EXPECT_REGEX "instantiate_ms=${ms} ibl=${ms} textures=${ms} geometry=${ms} pipelines=${ms}"
                      EXPECT_FILE @WORK@/box.png
                      ARGS --backend ${eng_cvars_backend} --scene ${box} --width 64 --height 64 ${eng_f8_pins}
                           --out @WORK@/box.png)
    set_tests_properties(headless.cli.instantiate_stats PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
endif()

# Plan F5 Task 6: --autodetect prints the benchmark result and applies the level at UserIni before rendering (the dumped
# sg.ShadowQuality comes from UserIni); without a GPU backend it is a usage error.
headless_cli_test(autodetect_needs_gpu 2 EXPECT_IN_OUTPUT "--autodetect needs a GPU backend"
                  ARGS --backend cpu ${tp} --out @WORK@/tp.png --autodetect)
if(eng_headless_backends)
    headless_cli_test(autodetect 0 EXPECT_REGEX "autodetect: level=[0-3] gpu_ms=[0-9]+\\.[0-9]+ reason=PI "
                      EXPECT_FILE @WORK@/cvars.json
                      EXPECT_FILE_REGEX "sg.ShadowQuality.: ..value.: .[0-3]., .source.: .UserIni."
                      ARGS --backend ${eng_cvars_backend} --autodetect --dump-cvars @WORK@/cvars.json)
    set_tests_properties(headless.cli.autodetect PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
endif()

# Plan F10 Task 13: glTF scenes on native WebGPU (Dawn). Exit 0 also means that the device had no validation error. The default
# settings, not the F8 pins: TAA, bloom and SSAO run too.
if(ENG_RHI_WEBGPU AND NOT EMSCRIPTEN)
    set(models "${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    foreach(t "pbr_spheres=builtin:pbr-spheres=backend webgpu"
              "BoxTextured=${models}/BoxTextured/glTF/BoxTextured.gltf=feature TAA: ON"
              "CesiumMan=${models}/CesiumMan/glTF/CesiumMan.gltf=feature skinning: ON (storage buffer)"
              "MorphStressTest=${models}/MorphStressTest/glTF/MorphStressTest.gltf=feature morph targets: ON (storage buffer)"
              "DamagedHelmet=${models}/DamagedHelmet/glTF/DamagedHelmet.gltf=feature IBL: ON (GPU prefilter)"
              "many_10k=${PROJECT_SOURCE_DIR}/tests/assets/f06b/many_10k.glb=KHR_gaussian_splatting: ON (GPU sort"
              "ClearCoatTest=${models}/ClearCoatTest/glTF/ClearCoatTest.gltf=KHR_materials_clearcoat: ON (shader-only (LAYER group))"
              "TransmissionTest=${models}/TransmissionTest/glTF/TransmissionTest.gltf=KHR_materials_transmission: ON (transmission pass")
        string(REGEX MATCH "^([^=]+)=([^=]+)=(.+)$" _ "${t}")
        set(name webgpu_${CMAKE_MATCH_1})
        headless_cli_test(${name} 0 EXPECT_IN_OUTPUT "${CMAKE_MATCH_3}" EXPECT_FILE @WORK@/out.png
                          ARGS --backend webgpu --scene ${CMAKE_MATCH_2} --width 256 --height 256 --out @WORK@/out.png)
        set_tests_properties(headless.cli.${name} PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
    endforeach()
endif()

# Plan F10 Task 13-G: the same on OpenGL ES, 3.2 (tier 1) and 3.0 (tier 0, the shaders and the paths of WebGL2). The rows show that
# the passes of that tier ran.
if(ENG_RHI_GLES AND NOT EMSCRIPTEN)
    set(models "${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    set(f06b_10k "${PROJECT_SOURCE_DIR}/tests/assets/f06b/many_10k.glb")
    set(spot "${PROJECT_SOURCE_DIR}/tests/assets/f03/lights/spot.gltf")
    foreach(t "320_pbr_spheres=builtin:pbr-spheres=backend gles"
              "320_BoxTextured=${models}/BoxTextured/glTF/BoxTextured.gltf=feature TAA: ON"
              "320_CesiumMan=${models}/CesiumMan/glTF/CesiumMan.gltf=feature skinning: ON (storage buffer)"
              "320_MorphStressTest=${models}/MorphStressTest/glTF/MorphStressTest.gltf=feature morph targets: ON (storage buffer)"
              "320_DamagedHelmet=${models}/DamagedHelmet/glTF/DamagedHelmet.gltf=feature IBL: ON (GPU prefilter)"
              "320_many_10k=${f06b_10k}=KHR_gaussian_splatting: ON (GPU sort"
              "320_spot=${spot}=feature clustered lighting: ON"
              "320_ClearCoatTest=${models}/ClearCoatTest/glTF/ClearCoatTest.gltf=KHR_materials_clearcoat: ON (shader-only (LAYER group))"
              "320_TransmissionTest=${models}/TransmissionTest/glTF/TransmissionTest.gltf=KHR_materials_transmission: ON (transmission pass"
              "300_ClearCoatTest=${models}/ClearCoatTest/glTF/ClearCoatTest.gltf=KHR_materials_clearcoat: ON (shader-only (LAYER group))"
              "300_TransmissionTest=${models}/TransmissionTest/glTF/TransmissionTest.gltf=KHR_materials_transmission: FALLBACK (single-level screen copy"
              "300_pbr_spheres=builtin:pbr-spheres=backend gles"
              "300_BoxTextured=${models}/BoxTextured/glTF/BoxTextured.gltf=feature TAA: FALLBACK (FXAA"
              "300_CesiumMan=${models}/CesiumMan/glTF/CesiumMan.gltf=feature skinning: FALLBACK (uniform array"
              "300_MorphStressTest=${models}/MorphStressTest/glTF/MorphStressTest.gltf=feature morph targets: FALLBACK (CPU morph: mesh 0 primitive 0"
              "300_DamagedHelmet=${models}/DamagedHelmet/glTF/DamagedHelmet.gltf=feature IBL: ON (GPU prefilter)"
              "300_many_10k=${f06b_10k}=KHR_gaussian_splatting: FALLBACK (CPU sort, 10000 of 10000 splats)"
              "300_spot=${spot}=feature clustered lighting: FALLBACK (forward, 8 lights: no storage buffers)")
        string(REGEX MATCH "^(3[02]0)_([^=]+)=([^=]+)=(.+)$" _ "${t}")
        set(version ${CMAKE_MATCH_1})
        set(name gles${version}_${CMAKE_MATCH_2})
        headless_cli_test(${name} 0 EXPECT_IN_OUTPUT "${CMAKE_MATCH_4}" EXPECT_FILE @WORK@/out.png
                          ARGS --backend gles --gles-version ${version} --scene ${CMAKE_MATCH_3} --width 256 --height 256
                               --out @WORK@/out.png)
        set_tests_properties(headless.cli.${name} PROPERTIES SKIP_REGULAR_EXPRESSION "${ENG_BACKEND_ABSENT_SKIP_REGEX}")
        if(version EQUAL 300)
            set_tests_properties(headless.cli.${name} PROPERTIES PROCESSORS 4) # T0: the CPU IBL, see maxlights_t0_cmdline
        endif()
    endforeach()
endif()

# Plan F13 Task 8: the Metal backend; label `gpu`: metal.yml runs these one at a time.
if(ENG_RHI_METAL)
    headless_cli_test(metal_ok 0 EXPECT_IN_OUTPUT "metal" EXPECT_FILE @WORK@/tri.png
                      ARGS --backend metal --scene builtin:triangle --width 64 --height 64 --out @WORK@/tri.png)
    headless_cli_test(dump_caps_metal 0 EXPECT_IN_OUTPUT "caps: metal tier 2" EXPECT_FILE @WORK@/caps.json
                      ARGS --backend metal --dump-caps @WORK@/caps.json)
    headless_cli_test(bench_gpu_metal 0
                      EXPECT_IN_OUTPUT "bench: metal builtin:triangle 64x64, 3 timed frames after 1 warm-up, one offscreen target"
                      EXPECT_REGEX "${eng_gpu_frame_ms_positive}"
                      EXPECT_FILE @WORK@/tri.png
                      ARGS --backend metal --scene builtin:triangle --width 64 --height 64 --bench 3
                           --cvar r.Bench.WarmupFrames=1 --out @WORK@/tri.png)
    foreach(t metal_ok dump_caps_metal bench_gpu_metal dump_cvars restart_pending ini_unknown_cvar bench_reference
              instantiate_stats autodetect)
        set_tests_properties(headless.cli.${t} PROPERTIES LABELS gpu TIMEOUT 600)
    endforeach()
endif()

# Plan F13 Task 5: a wrong Metal call ends the program with exit code 4 and the text of the validation layer.
if(ENG_RHI_METAL)
    add_test(NAME headless.metal_validation_exit CONFIGURATIONS Debug # a Release build has no --metal-validation-selftest
             COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:headless> -DEXPECT=4 -DWORK=${work}/headless_metal_validation_exit
                     "-DEXPECT_IN_OUTPUT=renderPipelineState must be set"
                     "-DEXPECT_REGEX=abort while Metal API validation is on"
                     -DARGS=--metal-validation-selftest -P ${script})
    set_tests_properties(headless.metal_validation_exit PROPERTIES LABELS gpu TIMEOUT 120)
endif()
