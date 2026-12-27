# CMake toolchain file of the web build (plan F10 Task 11): the pinned Emscripten and the flags that every object and every
# program needs, third-party libraries and ExternalProjects included. Used by the presets web-webgpu and web-webgl2.
#
# Tools: python scripts/fetch_web_tools.py. They are in ENG_WEB_TOOLS_DIR (environment variable, read at the first configure)
# or in third_party/tools.
if(DEFINED ENV{ENG_WEB_TOOLS_DIR})
    file(TO_CMAKE_PATH "$ENV{ENG_WEB_TOOLS_DIR}" _eng_web_tools)
else()
    get_filename_component(_eng_web_tools "${CMAKE_CURRENT_LIST_DIR}/../third_party/tools" ABSOLUTE)
endif()
set(ENG_WEB_TOOLS_DIR "${_eng_web_tools}" CACHE PATH "Directory of the web toolchain (scripts/fetch_web_tools.py)")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ENG_WEB_TOOLS_DIR)

set(_eng_emscripten "${ENG_WEB_TOOLS_DIR}/emsdk/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake")
set(ENG_EMDAWNWEBGPU_PORT "${ENG_WEB_TOOLS_DIR}/emdawnwebgpu_pkg/emdawnwebgpu.port.py") # emcc --use-port=, compile and link
if(NOT EXISTS "${_eng_emscripten}" OR NOT EXISTS "${ENG_EMDAWNWEBGPU_PORT}")
    message(FATAL_ERROR "web toolchain not found in ${ENG_WEB_TOOLS_DIR}: run python scripts/fetch_web_tools.py")
endif()

# C++ exceptions and setjmp / longjmp (libjpeg-turbo) as WebAssembly exceptions, in all code: the two kinds do not mix.
set(CMAKE_C_FLAGS_INIT "-fwasm-exceptions")
set(CMAKE_CXX_FLAGS_INIT "-fwasm-exceptions")
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG" CACHE STRING "Release flags")
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG" CACHE STRING "Release flags")
# JSPI: C++ waits for a JavaScript promise (tools/webtest/await_probe).
set(CMAKE_EXE_LINKER_FLAGS_INIT "-sJSPI -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=1MB")

include("${_eng_emscripten}")
