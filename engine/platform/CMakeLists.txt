# engine_platform: native windows, Win32 (plan F2 Task 6) and X11 (plan F12 Task 5).
if(WIN32)
    add_library(engine_platform STATIC Window.h win32/Win32Window.cpp)
    target_link_libraries(engine_platform PRIVATE user32 shell32)
    target_compile_definitions(engine_platform PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
elseif(ENG_X11_FOUND)
    add_library(engine_platform STATIC
        Window.h
        linux/LinuxWindow.cpp
        linux/WaylandWindow.h
        linux/WaylandWindow.cpp
        linux/X11Window.h
        linux/X11Window.cpp
        linux/XkbKeys.h
        linux/XkbKeys.cpp)
    target_link_libraries(engine_platform PRIVATE PkgConfig::ENG_X11)
    # A program that links the facade but opens no window (headless) does not list the window libraries.
    target_link_options(engine_platform INTERFACE LINKER:--as-needed)
else()
    message(STATUS "engine_platform (windows) is not built: it needs Windows, or xcb, xcb-xkb, xkbcommon and xkbcommon-x11 on Linux")
    return()
endif()
add_library(engine::platform ALIAS engine_platform)
target_include_directories(engine_platform PUBLIC "${PROJECT_SOURCE_DIR}/engine")
target_link_libraries(engine_platform PUBLIC engine::rhi)
if(MSVC)
    target_compile_options(engine_platform PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(engine_platform PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
