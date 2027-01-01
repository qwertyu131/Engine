# ENG_PREBUILT_MSL_DIR (plan F13 Task 4b): the MSL text of the shader library, made on Linux or Windows by
#   python scripts/compile_shaders.py --library shaders/library.json --targets msl --out <dir>
# because DXC has no macOS build. A Mac build without it has no shader library and no tests that need one; that is an error
# when ENG_REQUIRE_RHI_BACKENDS lists metal.
#
# Script mode (tests/unit/scripts/test_ctest_rules.py):
#   cmake -DENG_PREBUILT_MSL_DIR=<dir> -DENG_REQUIRE_RHI_BACKENDS="metal" -P cmake/MslTree.cmake

function(eng_check_msl_tree tree required)
    if(NOT tree)
        set(text "metal: no MSL tree (ENG_PREBUILT_MSL_DIR); GPU tests are not built")
        if("metal" IN_LIST required)
            message(FATAL_ERROR "${text}, but ENG_REQUIRE_RHI_BACKENDS lists metal")
        endif()
        message(STATUS "${text}")
    elseif(NOT EXISTS "${tree}/summary.json")
        message(FATAL_ERROR "ENG_PREBUILT_MSL_DIR: ${tree} has no summary.json (output of scripts/compile_shaders.py --library)")
    endif()
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    cmake_policy(VERSION 3.28)
    eng_check_msl_tree("${ENG_PREBUILT_MSL_DIR}" "${ENG_REQUIRE_RHI_BACKENDS}")
endif()
