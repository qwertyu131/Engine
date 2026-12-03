# engine_settings (plan F5 Task 2, spec §8): ini parsing and the ini layers, the scalability table and groups (moved here
# from engine/renderer/RenderSettings.cpp), the console grammar, and the facade Settings methods. Depends only on the
# engine core (CVar, Log); engine_renderer and engine_facade link it. C++23 (std::expected via core/Result.h).
add_library(engine_settings STATIC
    Ini.h
    Ini.cpp
    Scalability.h
    Scalability.cpp
    Config.h
    Config.cpp
    Console.h
    Console.cpp
    Settings.cpp
    AutoDetect.h
    AutoDetect.cpp
    "${PROJECT_SOURCE_DIR}/include/engine/Settings.h")
add_library(engine::settings ALIAS engine_settings)
# Config/DefaultScalability.ini (the sg.* table) embedded as a string: no run-time file lookup without an explicit
# Settings::loadConfig (plan F5 Global Constraints: no implicit ini in headless or tests).
file(READ "${PROJECT_SOURCE_DIR}/Config/DefaultScalability.ini" ENG_SCALABILITY_INI)
configure_file(ScalabilityIni.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/ScalabilityIni.h" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/Config/DefaultScalability.ini")
target_include_directories(engine_settings PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(engine_settings PUBLIC "${PROJECT_SOURCE_DIR}/engine")
target_compile_features(engine_settings PUBLIC cxx_std_23)
target_link_libraries(engine_settings PUBLIC engine::engine)
if(MSVC)
    target_compile_options(engine_settings PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    target_compile_definitions(engine_settings PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_compile_options(engine_settings PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
