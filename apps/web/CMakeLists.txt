# The browser viewer (plan F10 Task 16). The build makes a site that any web server can serve (docs/web.md):
#   <build>/site/index.html, *.js, style.css, config/, environments/   the same in both web builds
#   <build>/site/webgpu/ or webgl2/                                    viewer.js, viewer.wasm and the shader pack of this build
# A site with both backends is the two directories in one.
# K-D: the facade only. The panels, the camera and the session are those of the desktop viewer and the Android app.
if(ENG_RHI_WEBGPU)
    set(_backend webgpu)
    set(_pack "${ENG_HOST_BUILD_DIR}/shaders/wgsl.shaderpack")
elseif(ENG_RHI_GLES)
    set(_backend webgl2)
    set(_pack "${ENG_HOST_BUILD_DIR}/shaders/glsl-es300.shaderpack")
else()
    return()
endif()
set(_site "${CMAKE_BINARY_DIR}/site")
set(_viewer "${PROJECT_SOURCE_DIR}/apps/viewer")
add_executable(web_viewer main.cpp
    "${_viewer}/Panels.h" "${_viewer}/Panels.cpp" "${_viewer}/InteractPanel.h" "${_viewer}/InteractPanel.cpp"
    "${_viewer}/TouchLayout.h" "${_viewer}/TouchLayout.cpp" "${_viewer}/Session.h" "${_viewer}/Session.cpp")
set_target_properties(web_viewer PROPERTIES OUTPUT_NAME viewer RUNTIME_OUTPUT_DIRECTORY "${_site}/${_backend}")
target_include_directories(web_viewer PRIVATE "${_viewer}" "${PROJECT_SOURCE_DIR}/apps/common")
target_link_libraries(web_viewer PRIVATE engine::facade nlohmann_json::nlohmann_json)
target_compile_options(web_viewer PRIVATE -Wall -Wextra -Wpedantic -Werror)
# app.js enters the program through the exported functions of main.cpp only; those of JSPI_EXPORTS return promises.
target_link_options(web_viewer PRIVATE -sMODULARIZE -sEXPORT_ES6 -sENVIRONMENT=web -sFORCE_FILESYSTEM --no-entry
    "-sJSPI_EXPORTS=webInit,webOpen,webFrame" "-sEXPORTED_RUNTIME_METHODS=ccall,FS,getExceptionMessage" -sEXCEPTION_STACK_TRACES)

# [from, to in the site]
set(_files "${CMAKE_CURRENT_SOURCE_DIR}/index.html" index.html
    "${CMAKE_CURRENT_SOURCE_DIR}/app.js" app.js
    "${CMAKE_CURRENT_SOURCE_DIR}/files.js" files.js
    "${CMAKE_CURRENT_SOURCE_DIR}/style.css" style.css
    "${PROJECT_SOURCE_DIR}/Config/DefaultEngine.ini" config/DefaultEngine.ini
    "${PROJECT_SOURCE_DIR}/Config/DefaultScalability.ini" config/DefaultScalability.ini
    "${PROJECT_SOURCE_DIR}/tests/assets/environments/Cannon_Exterior.hdr" environments/Cannon_Exterior.hdr
    "${_pack}" "${_backend}/")
set(_outputs)
while(_files)
    list(POP_FRONT _files _from _to)
    if(_to MATCHES "/$")
        cmake_path(GET _from FILENAME _name)
        string(APPEND _to "${_name}")
    endif()
    cmake_path(GET _to PARENT_PATH _dir)
    add_custom_command(OUTPUT "${_site}/${_to}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${_site}/${_dir}"
        COMMAND "${CMAKE_COMMAND}" -E copy "${_from}" "${_site}/${_to}"
        DEPENDS "${_from}" VERBATIM)
    list(APPEND _outputs "${_site}/${_to}")
endwhile()
add_custom_target(web_site ALL DEPENDS ${_outputs})
add_dependencies(web_site web_viewer)
