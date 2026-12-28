# interactivity_unit_tests (plan F16): engine/interactivity without a GPU. One ctest entry per doctest suite,
# unit.interactivity.<suite>:
#   operations  the operation table: 138 names, group counts, overloads
#   invalid     Khronos invalid graphs (invalid/invalid-index.json, 187 entries): each one is rejected with a reason
#   graph       Khronos valid graphs parse with 0 problems; compiled sockets; configuration rules; cvars
#   hostile     bad references, limits, deep nesting: a rejection within 120 s (ASan: 300 s)
#   pointer     JSON pointer templates
#   math        values of every math, type and ref operation; vector and matrix overloads
#   value       the evaluator: shared and deep value graphs, math/random
#   runtime     flow operations, events, variables, delays, time, determinism
#   runtime_hostile  graphs that never end: stopped by a work cap within 120 s (ASan: 300 s)
#   object_model  every pointer of the Object Model: type, access, value; interpolation; the write set
#   animation   effective time, animation/start, stop and stopAt
#   hover       hover and select events: bubbling, a pointer at rest, skipped nodes, event/stopPropagation
# interactivity_conformance runs the Khronos test assets; unit.interactivity.conformance.<i> has every fourth case.
# interactivity_perf measures tick and pick for the phase gate; unit.interactivity.perf_smoke only runs it.
# The assets come from scripts/fetch_assets.py --only interactivity-assets; a missing checkout is a failure with a hint.
# Also built under ASan (build/asan, ENG_ASAN).
add_executable(interactivity_unit_tests
    test_main.cpp
    InteractivityTestEnv.h
    test_operations.cpp
    test_graph.cpp
    test_invalid_assets.cpp
    test_pointer_syntax.cpp
    test_math.cpp
    test_evaluator.cpp
    RuntimeTestEnv.h
    test_runtime.cpp
    test_runtime_hostile.cpp
    object_model_pointers.inl
    test_object_model.cpp
    test_animation_control.cpp
    test_hover.cpp)
target_link_libraries(interactivity_unit_tests PRIVATE engine::interactivity nlohmann_json::nlohmann_json doctest::doctest)
target_compile_definitions(interactivity_unit_tests PRIVATE
    ENG_TEST_REPO="${PROJECT_SOURCE_DIR}"
    ENG_TEST_INTERACTIVITY_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Test-Assets-Interactivity")
if(MSVC)
    target_compile_options(interactivity_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(interactivity_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
set(ENG_INTERACTIVITY_SUITES operations invalid graph hostile pointer math value runtime runtime_hostile object_model animation hover)
foreach(suite IN LISTS ENG_INTERACTIVITY_SUITES)
    add_test(NAME unit.interactivity.${suite}
             COMMAND interactivity_unit_tests --test-suite=interactivity.${suite} --no-version=true)
    set_tests_properties(unit.interactivity.${suite} PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()
# Plan F16 Tasks 1 and 3. The bound that matters is the work counter; ASan on a loaded machine needs more time.
set(_eng_hostile_timeout 120)
if(ENG_ASAN)
    set(_eng_hostile_timeout 300)
endif()
set_tests_properties(unit.interactivity.hostile unit.interactivity.runtime_hostile PROPERTIES TIMEOUT ${_eng_hostile_timeout})

add_executable(interactivity_conformance
    ConformanceRunner.h
    ConformanceRunner.cpp
    test_conformance.cpp)
target_link_libraries(interactivity_conformance PRIVATE engine::interactivity nlohmann_json::nlohmann_json doctest::doctest)
target_compile_definitions(interactivity_conformance PRIVATE
    ENG_TEST_INTERACTIVITY_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Test-Assets-Interactivity")
if(MSVC)
    target_compile_options(interactivity_conformance PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(interactivity_conformance PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
foreach(shard RANGE 3)
    add_test(NAME unit.interactivity.conformance.${shard}
             COMMAND interactivity_conformance --shard=${shard}/4
                     --report=${CMAKE_CURRENT_BINARY_DIR}/conformance_$<CONFIG>_${shard}.json)
    list(APPEND ENG_INTERACTIVITY_SUITES conformance.${shard}) # the ASan environment below
endforeach()

add_executable(interactivity_perf interactivity_perf.cpp)
target_link_libraries(interactivity_perf PRIVATE engine::interactivity nlohmann_json::nlohmann_json)
target_compile_definitions(interactivity_perf PRIVATE
    ENG_PERF_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models"
    ENG_PERF_INTERACTIVITY_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Test-Assets-Interactivity/Models")
if(MSVC)
    target_compile_options(interactivity_perf PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(interactivity_perf PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME unit.interactivity.perf_smoke COMMAND interactivity_perf --iterations=2)
list(APPEND ENG_INTERACTIVITY_SUITES perf_smoke) # the ASan environment below
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite IN LISTS ENG_INTERACTIVITY_SUITES)
        set_tests_properties(unit.interactivity.${suite} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()
