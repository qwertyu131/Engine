# engine_platform: native windows, Win32 (plan F2 Task 6), X11 (plan F12 Task 5), Wayland (plan F12 Task 6) and Cocoa (plan F13
# Task 7).
if(WIN32)
    add_library(engine_platform STATIC Window.h win32/Win32Window.cpp)
    target_link_libraries(engine_platform PRIVATE user32 shell32)
    target_compile_definitions(engine_platform PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin") # not iOS: a host brings its own layer there
    add_library(engine_platform STATIC
        Window.h
        cocoa/CocoaKeys.h
        cocoa/CocoaKeys.mm
        cocoa/CocoaWindow.h
        cocoa/CocoaWindow.mm)
    target_link_libraries(engine_platform PRIVATE "-framework Cocoa" "-framework QuartzCore")
elseif(ENG_X11_FOUND AND ENG_WAYLAND_FOUND AND ENG_WAYLAND_PROTOCOLS_FOUND AND ENG_WAYLAND_SCANNER)
    # <name>-client.h and <name>-server.h (for the compositor of the unit tests), and the C code that both sides link. The
    # warnings of generated code are not ours.
    pkg_get_variable(protocol_dir wayland-protocols pkgdatadir)
    set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/wayland")
    file(MAKE_DIRECTORY "${generated_dir}")
    set(generated)
    foreach(protocol
            stable/xdg-shell/xdg-shell
            stable/viewporter/viewporter
            staging/fractional-scale/fractional-scale-v1
            unstable/xdg-decoration/xdg-decoration-unstable-v1)
        set(xml "${protocol_dir}/${protocol}.xml")
        if(NOT EXISTS "${xml}")
            message(FATAL_ERROR "wayland-protocols has no ${xml}")
        endif()
        get_filename_component(name "${protocol}" NAME)
        foreach(output client-header:-client.h server-header:-server.h private-code:.c)
            string(REPLACE ":" ";" output "${output}")
            list(GET output 0 mode)
            list(GET output 1 suffix)
            add_custom_command(OUTPUT "${generated_dir}/${name}${suffix}"
                COMMAND "${ENG_WAYLAND_SCANNER}" ${mode} "${xml}" "${generated_dir}/${name}${suffix}"
                DEPENDS "${xml}" VERBATIM)
            list(APPEND generated "${generated_dir}/${name}${suffix}")
        endforeach()
    endforeach()
    add_library(eng_wayland_protocols STATIC ${generated})
    target_include_directories(eng_wayland_protocols SYSTEM PUBLIC "${generated_dir}")
    target_link_libraries(eng_wayland_protocols PUBLIC PkgConfig::ENG_WAYLAND)
    add_library(engine_platform STATIC
        Window.h
        linux/LinuxWindow.cpp
        linux/WaylandWindow.h
        linux/WaylandWindow.cpp
        linux/X11Window.h
        linux/X11Window.cpp
        linux/XkbKeys.h
        linux/XkbKeys.cpp)
    # A newer libwayland adds events to its listener structs; they belong to interface versions that the window does not bind.
    set_source_files_properties(linux/WaylandWindow.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    target_link_libraries(engine_platform PRIVATE PkgConfig::ENG_X11 eng_wayland_protocols)
    # A program that links the facade but opens no window (headless) does not list the window libraries.
    target_link_options(engine_platform INTERFACE LINKER:--as-needed)
else()
    message(STATUS "engine_platform (windows) is not built: it needs Windows, macOS, or on Linux xcb, xcb-xkb, xkbcommon, xkbcommon-x11, wayland-client, wayland-cursor, wayland-protocols and wayland-scanner")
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
