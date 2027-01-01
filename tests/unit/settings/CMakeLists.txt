# settings_unit_tests (plan F5 Task 2): engine/settings without a GPU.
#   test_ini.cpp          Review Focus 1 ini fixtures (tests/assets/f05/bad, scripts/make_f05_assets.py), one per item;
#   test_config.cpp       the ini layers, Review Focus 2, a platform scalability override, saveUserConfig, the repo Config/
#                         byte-identity guard;
#   test_scalability.cpp  the seven groups, level 3 = registered defaults, every row valid;
#   test_console.cpp      the console grammar (Settings::execute);
#   test_autodetect.cpp   plan F5 Task 6: the auto-detect level mapping (settings::suggestLevel, Review Focus 5).
# Also built under ASan (build/asan, ENG_ASAN): unit.settings.ini is part of the F5 ASan gate.
add_executable(settings_unit_tests
    test_main.cpp
    SettingsTestEnv.h
    test_ini.cpp
    test_config.cpp
    test_scalability.cpp
    test_console.cpp
    test_autodetect.cpp)
target_link_libraries(settings_unit_tests PRIVATE engine::settings doctest::doctest)
target_compile_definitions(settings_unit_tests PRIVATE
    ENG_TEST_F05_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f05"
    ENG_TEST_CONFIG_DIR="${PROJECT_SOURCE_DIR}/Config")
if(MSVC)
    target_compile_options(settings_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(settings_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
foreach(suite ini config scalability console autodetect)
    add_test(NAME unit.settings.${suite} COMMAND settings_unit_tests --test-suite=settings.${suite} --no-version=true)
    set_tests_properties(unit.settings.${suite} PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite ini config scalability console autodetect)
        set_tests_properties(unit.settings.${suite} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()
