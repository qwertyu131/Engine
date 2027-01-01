# cmake --install <build> --config <cfg> --prefix <dir> (plan F7 Task 8, spec 14): the library, its public headers, the
# shader packs, the two apps, the default ini files, the CMake package and the licences. It needs only the targets
# engine_facade, headless and viewer (with their shaders) of that configuration, and with ENG_AUDIO=ON engine_audio: the audio
# library is a second library of the package, the component `audio` (plan F17 Task 9).
# Dependencies install nothing: their own install options are off, or they are EXCLUDE_FROM_ALL (tests/install compares the
# whole tree).
if(NOT MSVC OR NOT TARGET shaders)
    message(STATUS "no install rules: they need MSVC and the shader build step")
    return()
endif()
if(ENG_RHI_WEBGPU) # its Dawn is a DLL in the build directory, for tests only (plan F10 D2)
    message(STATUS "no install rules: ENG_RHI_WEBGPU is ON, and native Dawn is never shipped")
    return()
endif()
# The package is built without the upscaler SDKs (plan F9, decision D2): engine.lib would hold NVIDIA's import library.
if(TARGET eng_sdk_fsr OR TARGET eng_sdk_dlss OR TARGET eng_sdk_xess)
    install(CODE "message(FATAL_ERROR \"the install package is built without upscaler SDKs: use the preset win-msvc\")")
    if(ENG_BUILD_TESTS)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        # It reads files of the repository only, so it runs here too (the other install tests: tests/install/CMakeLists.txt).
        add_test(NAME install.licenses
                 COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/install/run_install.py" --check licenses
                         --build "${CMAKE_BINARY_DIR}" --config $<CONFIG>)
        set_tests_properties(install.licenses PROPERTIES LABELS install TIMEOUT 300)
        add_test(NAME install.refused_with_sdk
                 COMMAND "${CMAKE_COMMAND}" --install "${CMAKE_BINARY_DIR}" --config $<CONFIG>
                         --prefix "${CMAKE_BINARY_DIR}/install_test/$<CONFIG>/refused")
        set_tests_properties(install.refused_with_sdk PROPERTIES LABELS install
                             PASS_REGULAR_EXPRESSION "the install package is built without upscaler SDKs")
    endif()
    return()
endif()
include(CMakePackageConfigHelpers)
include("${CMAKE_CURRENT_LIST_DIR}/MergeStaticLibs.cmake")

set(ENG_INSTALL_WORK "${CMAKE_BINARY_DIR}/install")

# lib/<name>.lib from the libraries of ARGN: merged at install time, so the normal build does not pay for it.
function(eng_install_merged_lib name)
    list(JOIN ARGN "\"\n\"" libs)
    file(GENERATE OUTPUT "${ENG_INSTALL_WORK}/$<CONFIG>/${name}_libs.rsp" CONTENT "\"${libs}\"\n")
    install(CODE "
        set(_work \"${ENG_INSTALL_WORK}/\${CMAKE_INSTALL_CONFIG_NAME}\")
        execute_process(COMMAND \"${CMAKE_AR}\" /NOLOGO /WX:NO \"/OUT:\${_work}/${name}.lib\" \"@\${_work}/${name}_libs.rsp\"
            RESULT_VARIABLE _result OUTPUT_FILE \"\${_work}/${name}_lib.log\" ERROR_FILE \"\${_work}/${name}_lib.log\")
        if(NOT _result EQUAL 0)
            message(FATAL_ERROR \"merging ${name}.lib failed (\${_result}), see \${_work}/${name}_lib.log\")
        endif()")
    install(FILES "${ENG_INSTALL_WORK}/$<CONFIG>/${name}.lib" DESTINATION lib)
endfunction()

eng_collect_static_libs(ENG_PACKAGE_LIBS engine_facade)
eng_install_merged_lib(engine ${ENG_PACKAGE_LIBS})
set(ENG_PACKAGE_AUDIO OFF)
set(ENG_PACKAGE_AUDIO_LINK "")
if(ENG_AUDIO)
    set(ENG_PACKAGE_AUDIO ON)
    eng_collect_static_libs(ENG_AUDIO_LIBS engine_audio EXCLUDE engine) # the core is in engine.lib
    eng_install_merged_lib(engine_audio ${ENG_AUDIO_LIBS})
    set(ENG_PACKAGE_AUDIO_LINK engine::facade ${ENG_AUDIO_LIBS_SYSTEM})
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/engine/audio/include/engine" DESTINATION include)
endif()

# lib/cmake/Engine
get_target_property(ENG_PACKAGE_DEFINITIONS eng_imgui INTERFACE_COMPILE_DEFINITIONS) # imgui.h must match the library
set(ENG_PACKAGE_SYSTEM_LIBS "${ENG_PACKAGE_LIBS_SYSTEM}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/EngineConfig.cmake.in" "${ENG_INSTALL_WORK}/EngineConfig.cmake" @ONLY)
file(GENERATE OUTPUT "${ENG_INSTALL_WORK}/$<CONFIG>/EngineConfig.cmake" INPUT "${ENG_INSTALL_WORK}/EngineConfig.cmake")
write_basic_package_version_file("${ENG_INSTALL_WORK}/EngineConfigVersion.cmake" COMPATIBILITY SameMajorVersion)
install(FILES "${ENG_INSTALL_WORK}/$<CONFIG>/EngineConfig.cmake" "${ENG_INSTALL_WORK}/EngineConfigVersion.cmake"
        DESTINATION lib/cmake/Engine)

install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/engine" DESTINATION include)
install(FILES "${imgui_SOURCE_DIR}/imgui.h" "${imgui_SOURCE_DIR}/imconfig.h" DESTINATION include)
install(TARGETS viewer headless RUNTIME DESTINATION bin)
foreach(target spirv dxbc dxil)
    install(FILES "${ENG_SHADER_LIB_DIR}/${target}.shaderpack" DESTINATION shaders)
endforeach()
install(DIRECTORY "${PROJECT_SOURCE_DIR}/Config" DESTINATION .)
install(FILES "${PROJECT_SOURCE_DIR}/docs/facade-changelog.md" DESTINATION . RENAME CHANGELOG.md)

install(CODE "
    set(ENG_LICENSES_JSON \"${CMAKE_CURRENT_LIST_DIR}/licenses.json\")
    set(ENG_LICENSES_OUT \"${ENG_INSTALL_WORK}/\${CMAKE_INSTALL_CONFIG_NAME}/licenses\")
    set(ENG_LICENSES_deps \"${CMAKE_BINARY_DIR}/_deps\")
    set(ENG_LICENSES_repo \"${PROJECT_SOURCE_DIR}\")
    set(ENG_AUDIO \"${ENG_AUDIO}\")
    set(ENG_AUDIO_OPUS \"${ENG_AUDIO_OPUS}\")
    set(ENG_AUDIO_VOICE \"${ENG_AUDIO_VOICE}\")
    set(ENG_AUDIO_HRTF \"${ENG_AUDIO_HRTF}\")
    include(\"${CMAKE_CURRENT_LIST_DIR}/InstallLicenses.cmake\")")
install(DIRECTORY "${ENG_INSTALL_WORK}/$<CONFIG>/licenses" DESTINATION .)

if(ENG_BUILD_TESTS AND NOT ENG_ASAN) # an ASan library needs an ASan consumer
    add_subdirectory("${PROJECT_SOURCE_DIR}/tests/install" "${CMAKE_BINARY_DIR}/tests/install")
endif()
