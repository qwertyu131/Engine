# interactivity_unit_tests (plan F16): engine/interactivity without a GPU. One ctest entry per doctest suite,
# unit.interactivity.<suite>:
#   operations  the operation table: 138 names, group counts, overloads
#   invalid     Khronos invalid graphs (invalid/invalid-index.json, 187 entries): each one is rejected with a reason
#   graph       Khronos valid graphs parse with 0 problems; compiled sockets; configuration rules; cvars
#   hostile     bad references, limits, deep nesting: a rejection within 120 s, also under ASan
#   pointer     JSON pointer templates
#   math        values of every math, type and ref operation; vector and matrix overloads
#   value       the evaluator: shared and deep value graphs, math/random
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
    test_evaluator.cpp)
target_link_libraries(interactivity_unit_tests PRIVATE engine::interactivity nlohmann_json::nlohmann_json doctest::doctest)
target_compile_definitions(interactivity_unit_tests PRIVATE
    ENG_TEST_INTERACTIVITY_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Test-Assets-Interactivity")
if(MSVC)
    target_compile_options(interactivity_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
endif()
set(ENG_INTERACTIVITY_SUITES operations invalid graph hostile pointer math value)
foreach(suite IN LISTS ENG_INTERACTIVITY_SUITES)
    add_test(NAME unit.interactivity.${suite}
             COMMAND interactivity_unit_tests --test-suite=interactivity.${suite} --no-version=true)
    set_tests_properties(unit.interactivity.${suite} PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()
set_tests_properties(unit.interactivity.hostile PROPERTIES TIMEOUT 120) # plan F16 Task 1
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite IN LISTS ENG_INTERACTIVITY_SUITES)
        set_tests_properties(unit.interactivity.${suite} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()
