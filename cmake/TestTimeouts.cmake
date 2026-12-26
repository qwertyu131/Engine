# ENG_TEST_TIMEOUT_SCALE: every time limit of the tests x N, for a machine without a GPU (GitHub's Windows runner renders
# D3D11 / D3D12 in software, .github/workflows/ci.yml). It scales only the limits that catch a hang: the ctest TIMEOUTs, the
# limits of tests/viewer/run_viewer.py (environment variable of the same name) and the load limit of
# tests/unit/renderer/test_async_load.cpp. Images, counts and frame-time ratios are checked as always. Default 1: no change.
if(ENG_TEST_TIMEOUT_SCALE EQUAL 1)
    return()
endif()

function(eng_scale_test_timeouts dir)
    get_property(tests DIRECTORY "${dir}" PROPERTY TESTS)
    foreach(t IN LISTS tests)
        get_property(limit TEST "${t}" DIRECTORY "${dir}" PROPERTY TIMEOUT)
        if(NOT limit)
            set(limit 1500) # CTest's default
        endif()
        math(EXPR limit "${limit} * ${ENG_TEST_TIMEOUT_SCALE}")
        set_property(TEST "${t}" DIRECTORY "${dir}" PROPERTY TIMEOUT ${limit})
        set_property(TEST "${t}" DIRECTORY "${dir}" APPEND PROPERTY ENVIRONMENT_MODIFICATION
                     "ENG_TEST_TIMEOUT_SCALE=set:${ENG_TEST_TIMEOUT_SCALE}")
    endforeach()
    get_property(subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    foreach(d IN LISTS subdirs)
        eng_scale_test_timeouts("${d}")
    endforeach()
endfunction()
eng_scale_test_timeouts("${PROJECT_SOURCE_DIR}")
message(STATUS "test time limits x ${ENG_TEST_TIMEOUT_SCALE}")
