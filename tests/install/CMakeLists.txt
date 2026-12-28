# cmake --install (plan F7 Task 8), label `install`: run_install.py installs the tested configuration into
# <build>/install_test/<config>/ç dist ü and uses it. install.tree installs; the others that need the tree get it as a
# ctest fixture. Included by cmake/Install.cmake.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(_eng_install_args --build "${CMAKE_BINARY_DIR}" --config $<CONFIG> --cmake "${CMAKE_COMMAND}"
    --generator "${CMAKE_GENERATOR}")
get_filename_component(_eng_tools "${CMAKE_AR}" DIRECTORY)
list(APPEND _eng_install_args --dumpbin "${_eng_tools}/dumpbin.exe")
foreach(check tree headless consumer audio-consumer licenses)
    add_test(NAME install.${check}
             COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/run_install.py" --check ${check} ${_eng_install_args})
    set_tests_properties(install.${check} PROPERTIES LABELS install TIMEOUT 300)
endforeach()
set_tests_properties(install.tree PROPERTIES FIXTURES_SETUP eng_install)
set_tests_properties(install.consumer install.audio-consumer PROPERTIES TIMEOUT 534) # 4 x 133.47 s (with an f06 golden running)
set_tests_properties(install.headless install.consumer install.audio-consumer PROPERTIES FIXTURES_REQUIRED eng_install)
