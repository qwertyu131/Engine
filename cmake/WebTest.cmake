# Programs of the web build that run in the installed Firefox (plan F10 Task 12a, tools/webtest/run.mjs). Emscripten only.

# Links `target` for the page tools/webtest/harness.js. It replaces the link options that the target got from its directory:
# those of tests/unit are for Node. No JSPI_EXPORTS: main is one by default, and the page enters nothing else.
function(eng_web_program target)
    set_property(TARGET ${target} PROPERTY LINK_OPTIONS
        -sMODULARIZE -sEXPORT_ES6 -sINVOKE_RUN=0 -sEXIT_RUNTIME -sENVIRONMENT=web -sFORCE_FILESYSTEM
        -sEXPORTED_RUNTIME_METHODS=callMain,FS,getExceptionMessage
        -sEXCEPTION_STACK_TRACES --profiling-funcs) # a trap or a lost exception names the C++ functions
endfunction()

# eng_add_web_test(NAME <test> TARGET <program> BACKEND webgpu|webgl2 [REQUIRED] [TIMEOUT <s>] [ASSETS <dir or file>...]
#                  [ARGS <argument>...])
# The CTest entry of a program of eng_web_program(). Label "browser": such a test needs Firefox and a GPU (ctest -LE browser).
# REQUIRED: a run without Firefox, without a hardware adapter or without the backend fails, it is not Skipped.
function(eng_add_web_test)
    cmake_parse_arguments(PARSE_ARGV 0 arg "REQUIRED" "NAME;TARGET;BACKEND;TIMEOUT" "ASSETS;ARGS")
    if(NOT arg_TIMEOUT)
        set(arg_TIMEOUT 300)
    endif()
    list(TRANSFORM arg_ASSETS PREPEND "--assets;")
    add_test(NAME ${arg_NAME} COMMAND "${NODE_JS_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/webtest/run.mjs"
        --module "$<TARGET_FILE:${arg_TARGET}>" --backend ${arg_BACKEND} --timeout ${arg_TIMEOUT} ${arg_ASSETS} -- ${arg_ARGS})
    math(EXPR limit "${arg_TIMEOUT} + 180") # the harness ends first and closes its Firefox
    set_tests_properties(${arg_NAME} PROPERTIES TIMEOUT ${limit} LABELS browser)
    if(NOT arg_REQUIRED)
        set_tests_properties(${arg_NAME} PROPERTIES SKIP_RETURN_CODE 77)
    endif()
endfunction()
