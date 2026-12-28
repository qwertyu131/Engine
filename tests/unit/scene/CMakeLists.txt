# scene_unit_tests (plan F4 Task 2): the animation sampler (engine/scene/Animation.h) and its refactor guard.
#   test_anim_guard.cpp  scene::instantiate on every animated Sample-Assets model equals the F3 values
#                        (anim_guard_f3.json, written by the F3 code: `scene_unit_tests --write-guard=<file>`);
#   test_animation.cpp   the sampler / pose functions against hand values and Sample-Viewer's rules;
#   test_pointer.cpp     KHR_animation_pointer targets (plan F4 Task 5): resolvePointer / channelTarget / pointer poses;
#   test_layers.cpp      animation layers with bone-subtree masks (plan F4 Task 7): resolveLayer / applyLayers;
#   test_picking.cpp     CPU ray picking (plan F16 Task 5) against hand values and a test of every triangle.
add_executable(scene_unit_tests
    test_main.cpp
    SceneTestEnv.h
    test_anim_guard.cpp
    test_animation.cpp
    test_pointer.cpp
    test_layers.cpp
    test_picking.cpp)
target_link_libraries(scene_unit_tests PRIVATE engine::scene engine::asset nlohmann_json::nlohmann_json doctest::doctest)
target_compile_definitions(scene_unit_tests PRIVATE
    ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models"
    ENG_TEST_F04_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f04"
    ENG_TEST_ANIM_GUARD="${CMAKE_CURRENT_SOURCE_DIR}/anim_guard_f3.json")
if(MSVC)
    target_compile_options(scene_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(scene_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
foreach(suite animation guard hostile pointer layers picking)
    add_test(NAME unit.scene.${suite} COMMAND scene_unit_tests --test-suite=scene.${suite} --no-version=true)
    set_tests_properties(unit.scene.${suite} PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()
set_tests_properties(unit.scene.guard PROPERTIES TIMEOUT 1200)
# Review Focus 1: a quadratic default-set check on 2 x 200000 channels cannot finish in 120 s (the linear one: 3.4 - 3.9 s
# Debug alone, 17 - 22 s measured in the review tree under `ctest -j 8`).
set_tests_properties(unit.scene.hostile PROPERTIES TIMEOUT 120)
if(ENG_ASAN)
    set_tests_properties(unit.scene.hostile PROPERTIES TIMEOUT 300) # plan F16
endif()
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe. Without it the tests do not fail
    # but wait in the loader's error message.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite animation guard hostile pointer layers picking)
        set_tests_properties(unit.scene.${suite} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()
