# The audio library in the installed Firefox (plan F17 Task 13). Not eng_add_web_test: these tests need no GPU, they enter the
# module many times, and a missing Firefox is a failure here, not a skip.
add_executable(audio_page page.cpp)
target_link_libraries(audio_page PRIVATE engine::audio)
target_compile_options(audio_page PRIVATE -Wall -Wextra -Wpedantic -Werror -Wno-missing-field-initializers)
target_link_options(audio_page PRIVATE -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web -sFORCE_FILESYSTEM -sJSPI_EXPORTS=pageSlow
    -sEXPORTED_RUNTIME_METHODS=FS,UTF8ToString --no-entry)

function(eng_add_audio_page_test name file timeout)
    add_test(NAME ${name} COMMAND "${NODE_JS_EXECUTABLE}" --test "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
    set_tests_properties(${name} PROPERTIES LABELS browser TIMEOUT ${timeout} RUN_SERIAL TRUE # it measures sound in real time
        ENVIRONMENT "ENG_AUDIO_PAGE=$<TARGET_FILE_DIR:audio_page>;${ARGN}"
        FAIL_REGULAR_EXPRESSION "tests 0[\r\n];skipped [1-9]") # Node passes both
endfunction()
eng_add_audio_page_test(web.audio test_audio.mjs 900)
eng_add_audio_page_test(web.audio.steady test_audio.mjs 300 ENG_AUDIO_STEADY=1) # 30 s without a gap: a quiet machine
