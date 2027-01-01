if(EMSCRIPTEN) # the programs run under Node, with the source tree mounted (web_pre.js; plan F10 Task 11)
    configure_file(web_pre.js.in "${CMAKE_CURRENT_BINARY_DIR}/web_pre.js" @ONLY)
    add_compile_options(-Wall -Wextra -Werror) # all of the test programs; the library targets set their own
    add_link_options(-lnodefs.js -sFORCE_FILESYSTEM -sEXIT_RUNTIME "SHELL:--pre-js \"${CMAKE_CURRENT_BINARY_DIR}/web_pre.js\"")
endif()

add_executable(engine_unit_tests
    test_main.cpp
    core/test_log.cpp
    core/test_cvar.cpp
    core/test_jobs.cpp
    core/test_from_chars.cpp
    golden/test_compare.cpp
    headless/test_pattern.cpp
    facade/test_layer_spec.cpp)
if(NOT EMSCRIPTEN) # a program in a browser has no file of its own
    target_sources(engine_unit_tests PRIVATE apps/test_install_paths.cpp)
endif()

target_include_directories(engine_unit_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/common") # InstallPaths.h
target_link_libraries(engine_unit_tests PRIVATE engine::engine golden_core headless_core nlohmann_json::nlohmann_json doctest::doctest)
target_compile_definitions(engine_unit_tests PRIVATE
    ENG_GOLDEN_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/golden/fixtures")
if(MSVC)
    target_compile_options(engine_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(engine_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

# One CTest entry per doctest suite, so `ctest -R <suite>` selects real test cases.
set(ENG_UNIT_SUITES log assert cvar jobs from_chars golden headless layer_spec)
if(NOT EMSCRIPTEN)
    list(APPEND ENG_UNIT_SUITES install_paths)
endif()
foreach(suite IN LISTS ENG_UNIT_SUITES)
    add_test(NAME unit.${suite}
             COMMAND engine_unit_tests --test-suite=${suite} --no-version=true)
    # doctest exits 0 when a filter matches nothing; treat an empty suite as a failure.
    set_tests_properties(unit.${suite} PROPERTIES
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()

# Catch-all: every case in the binary (guards against cases outside a listed suite).
add_test(NAME unit.all COMMAND engine_unit_tests --no-version=true)
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe (same as unit.asset.* and
    # unit.settings.*); without it engine_unit_tests cannot start in build/asan.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite IN LISTS ENG_UNIT_SUITES ITEMS all)
        set_tests_properties(unit.${suite} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()

# --- asset (F3 Task 2) -------------------------------------------------------------------------------
# glTF loader tests: Sample-Assets (tests/assets/glTF-Sample-Assets, scripts/fetch_assets.py), the F3 fixtures
# (tests/assets/f03, scripts/make_f03_assets.py) and the pinned glTF-Validator for the conformance suite. A missing
# asset checkout or validator is a failure with a fetch hint, never a skip.
file(READ "${PROJECT_SOURCE_DIR}/tests/assets/assets.lock.json" _eng_assets_lock)
string(JSON ENG_GLTF_VALIDATOR_VERSION GET "${_eng_assets_lock}" "gltf-validator" "version")
if(WIN32)
    set(ENG_GLTF_VALIDATOR "${PROJECT_SOURCE_DIR}/tests/assets/tools/gltf_validator-${ENG_GLTF_VALIDATOR_VERSION}-win64/gltf_validator.exe")
elseif(APPLE)
    set(ENG_GLTF_VALIDATOR "${PROJECT_SOURCE_DIR}/tests/assets/tools/gltf_validator-${ENG_GLTF_VALIDATOR_VERSION}-macos64/gltf_validator")
else()
    set(ENG_GLTF_VALIDATOR "${PROJECT_SOURCE_DIR}/tests/assets/tools/gltf_validator-${ENG_GLTF_VALIDATOR_VERSION}-linux64/gltf_validator")
endif()
add_executable(asset_unit_tests
    asset/test_main.cpp
    asset/AssetTestEnv.h
    asset/test_loader.cpp
    asset/test_bad_files.cpp
    asset/test_conformance.cpp
    asset/test_decoders.cpp
    asset/test_async_loader.cpp
    asset/test_splats.cpp
    asset/test_image_based_lights.cpp)
target_link_libraries(asset_unit_tests PRIVATE engine::asset nlohmann_json::nlohmann_json doctest::doctest eng_draco meshoptimizer eng_bcdec)
target_compile_definitions(asset_unit_tests PRIVATE
    ENG_TEST_F03_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f03"
    ENG_TEST_F04_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f04"
    ENG_TEST_F06_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f06"
    ENG_TEST_F06B_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f06b"
    ENG_TEST_F08_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f08"
    ENG_TEST_SPLAT_TESTS="${PROJECT_SOURCE_DIR}/tests/assets/gltf-splat-tests"
    ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models"
    ENG_TEST_GLTF_VALIDATOR="${ENG_GLTF_VALIDATOR}"
    ENG_TEST_CONFORMANCE_OUT="${PROJECT_SOURCE_DIR}/build/f03/conformance.json")
if(MSVC)
    target_compile_options(asset_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(asset_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
# Plan F6 Task 3: asset.f06 (the test_loader F6 suite of Task 2) was not registered; it runs as unit.asset.f06.
foreach(suite loader missing paths bad conformance decoders f06 async splat ibl)
    if(EMSCRIPTEN AND suite STREQUAL "conformance")
        continue() # it starts the glTF-Validator, a second program: not possible in WebAssembly (docs/web.md)
    endif()
    add_test(NAME unit.asset.${suite} COMMAND asset_unit_tests --test-suite=asset.${suite} --no-version=true)
    set_tests_properties(unit.asset.${suite} PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endforeach()
# Every Sample-Assets variant: ~610 s (decoders) / ~350 s (conformance) Debug alone on the dev machine. Under
# `ctest -j 8` the review tree measured decoders > 1200 s twice (f04.t02 review round 3), so 3600 s as under ASan.
# After TIMEOUT 3600 + PROCESSORS 4 (main tree, `ctest -j 8`, 92/92, build/f4_r5/ctest.txt): decoders 619.8 s,
# conformance 325.7 s. The cause of the > 1200 s runs is inferred (CPU contention from the CPU-IBL tests), not measured.
set_tests_properties(unit.asset.decoders PROPERTIES TIMEOUT 3600)
if(TEST unit.asset.conformance)
    set_tests_properties(unit.asset.conformance PROPERTIES TIMEOUT 3600)
endif()
# unit.asset.bad compares the CPU time of two loads (linear parent chain): alone, so no other test shares its cores
# (review of f04.t02: the ratio failed once under `ctest -j 8`).
set_tests_properties(unit.asset.bad PROPERTIES RUN_SERIAL TRUE)
if(ENG_ASAN)
    # Every Sample-Assets decoder variant under ASan: ~980 s Debug on the dev machine (review of f03.t03); 3600 s
    # leaves a 3.5x margin (the same TIMEOUT as the Debug build above).
    set_tests_properties(unit.asset.conformance unit.asset.decoders PROPERTIES TIMEOUT 3600)
endif()
if(ENG_ASAN AND MSVC)
    # The MSVC ASan runtime DLL (clang_rt.asan_dynamic-x86_64.dll) sits next to cl.exe.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(suite loader missing paths bad conformance decoders f06 async splat ibl)
        set_tests_properties(unit.asset.${suite} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endforeach()
endif()

# --- scene (F4 Task 2) ------------------------------------------------------------------------------
add_subdirectory(scene)

# --- settings (F5 Task 2) ---------------------------------------------------------------------------
add_subdirectory(settings)

# --- interactivity (F16) ----------------------------------------------------------------------------
add_subdirectory(interactivity)

# --- shaderc (F1) ------------------------------------------------------------------------------
# Separate binary: it needs the offline toolchain. Missing tool -> exit 77 -> ctest "Skipped" with
# the reason printed (see tests/unit/shaderc/test_main.cpp).
if(ENG_BUILD_SHADERC)
    add_executable(shaderc_unit_tests
        shaderc/test_main.cpp
        shaderc/ShaderTestTools.h
        shaderc/test_targets.cpp
        shaderc/test_reflection.cpp
        shaderc/test_pbr.cpp)
    target_link_libraries(shaderc_unit_tests PRIVATE shaderc_core nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(shaderc_unit_tests PRIVATE
        ENG_TEST_DXC="${ENG_DXC}"
        ENG_TEST_FXC="${ENG_FXC}"
        ENG_TEST_TINT="${ENG_TINT}"
        ENG_TEST_SPIRV_VAL="${ENG_SPIRV_VAL}"
        ENG_TEST_GLSLANG="${ENG_GLSLANG}"
        ENG_TEST_SHADER_DIR="${PROJECT_SOURCE_DIR}/shaders")
    if(MSVC)
        target_compile_options(shaderc_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    else()
        target_compile_options(shaderc_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    add_test(NAME unit.shaderc COMMAND shaderc_unit_tests --test-suite=shaderc --no-version=true)
    set_tests_properties(unit.shaderc PROPERTIES
        SKIP_RETURN_CODE 77
        TIMEOUT 5400 # 2827.8 s on the machine at 100 % CPU (plan F10 Task 3), 683 s when it was quieter
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

    # Child processes and temp files of shaderc (plan F12 Task 3): no shader tool needed, never skipped.
    add_executable(shaderc_test_helper shaderc/process_helper.cpp)
    target_compile_features(shaderc_test_helper PRIVATE cxx_std_20)
    add_executable(shaderc_process_tests shaderc/test_process.cpp)
    target_link_libraries(shaderc_process_tests PRIVATE shaderc_core doctest::doctest)
    target_compile_definitions(shaderc_process_tests PRIVATE ENG_TEST_PROCESS_HELPER="$<TARGET_FILE:shaderc_test_helper>")
    add_dependencies(shaderc_process_tests shaderc_test_helper)
    foreach(t shaderc_test_helper shaderc_process_tests)
        if(MSVC)
            target_compile_options(${t} PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
        else()
            target_compile_options(${t} PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endif()
    endforeach()
    add_test(NAME unit.shaderc.process COMMAND shaderc_process_tests --no-version=true)
    set_tests_properties(unit.shaderc.process PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

    # CLI exit codes (0 ok / 1 failure / 2 usage or tool missing), outputs under a non-ASCII path.
    set(sc_script "${PROJECT_SOURCE_DIR}/tests/golden/cli_exit_code.cmake")
    set(sc_src "${PROJECT_SOURCE_DIR}/shaders/test/triangle.hlsl")
    set(sc_have_tools TRUE)
    set(sc_tools ENG_DXC ENG_SPIRV_VAL ENG_GLSLANG)
    if(WIN32)
        list(APPEND sc_tools ENG_FXC ENG_TINT)
    endif()
    foreach(v IN LISTS sc_tools)
        if(NOT ${v})
            set(sc_have_tools FALSE)
        endif()
    endforeach()
    function(shaderc_cli_test name expect)
        cmake_parse_arguments(PARSE_ARGV 2 T "" "EXPECT_IN_OUTPUT;EXPECT_FILE;EXPECT_FILE_REGEX;UTF8_SRC" "ARGS")
        if(NOT sc_have_tools)
            # Same skip path as the unit tests: prints the missing tool, exit 77 -> ctest "Skipped".
            add_test(NAME shaderc.cli.${name} COMMAND shaderc_unit_tests)
            set_tests_properties(shaderc.cli.${name} PROPERTIES SKIP_RETURN_CODE 77)
            return()
        endif()
        set(defs -DTOOL=$<TARGET_FILE:shaderc> -DEXPECT=${expect} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/shaderc_cli/${name})
        if(T_EXPECT_IN_OUTPUT)
            list(APPEND defs "-DEXPECT_IN_OUTPUT=${T_EXPECT_IN_OUTPUT}")
        endif()
        if(T_EXPECT_FILE)
            list(APPEND defs "-DEXPECT_FILE=${T_EXPECT_FILE}")
        endif()
        if(T_EXPECT_FILE_REGEX)
            list(APPEND defs "-DEXPECT_FILE_REGEX=${T_EXPECT_FILE_REGEX}")
        endif()
        if(T_UTF8_SRC) # copied to @UTF8DIR@ (WORK/"ç ğ ü test") under its own file name
            get_filename_component(sc_name "${T_UTF8_SRC}" NAME)
            list(APPEND defs "-DUTF8_FIXTURE=${T_UTF8_SRC}" "-DUTF8_FIXTURE_NAME=${sc_name}")
        endif()
        string(REPLACE ";" "|" args "${T_ARGS}")
        add_test(NAME shaderc.cli.${name} COMMAND ${CMAKE_COMMAND} ${defs} "-DARGS=${args}" -P ${sc_script})
    endfunction()

    if(WIN32)
    set(sc_any_target all)
    shaderc_cli_test(all_targets_vs 0 EXPECT_FILE "@WORK@/ç ğ ü out/triangle.VSMain.wgsl.wgsl"
        ARGS compile --src ${sc_src} --entry VSMain --stage vs --target all --out "@WORK@/ç ğ ü out" --validate)
    shaderc_cli_test(all_targets_fs 0 EXPECT_FILE "@WORK@/ç ğ ü out/triangle.PSMain.glsl-es300.refl.json"
        ARGS compile --src ${sc_src} --entry PSMain --stage fs --target all --out "@WORK@/ç ğ ü out" --validate)
    # Review Focus 5: non-ASCII + spaces in BOTH --src and --out.
    shaderc_cli_test(utf8_src_and_out 0 UTF8_SRC ${sc_src}
        EXPECT_FILE "@UTF8DIR@/çıktı ğ/triangle.PSMain.dxbc.dxbc"
        ARGS compile --src "@UTF8DIR@/triangle.hlsl" --entry PSMain --stage fs --target all
             --out "@UTF8DIR@/çıktı ğ" --validate)
    shaderc_cli_test(utf8_src_dxbc_direct 0 UTF8_SRC ${sc_src}
        EXPECT_FILE "@UTF8DIR@/out/triangle.VSMain.dxbc.dxbc"
        ARGS compile --src "@UTF8DIR@/triangle.hlsl" --entry VSMain --stage vs --target dxbc --dxbc-path direct
             --out "@UTF8DIR@/out" --validate)
    shaderc_cli_test(dxbc_direct 0 EXPECT_FILE "@WORK@/out/triangle.PSMain.dxbc.dxbc"
        ARGS compile --src ${sc_src} --entry PSMain --stage fs --target dxbc --dxbc-path direct --out @WORK@/out --validate)
    shaderc_cli_test(unsupported_feature 1
        EXPECT_IN_OUTPUT "target glsl-es300 does not support storage buffers (TIER=1)"
        ARGS compile --src ${PROJECT_SOURCE_DIR}/shaders/test/needs_storage.hlsl --entry VSMain --stage vs
             --target glsl-es300 --define TIER=1 --out @WORK@/out)
    else()
    # Plan F12 Task 3: spirv, msl and (plan F11 Task 9) GLSL ES; every other target is refused by name before any output.
    set(sc_any_target spirv)
    shaderc_cli_test(linux_dxbc_refused 2 EXPECT_IN_OUTPUT "target 'dxbc' needs the Windows toolchain"
        ARGS compile --src ${sc_src} --entry PSMain --stage fs --target dxbc --out @WORK@/out --validate)
    shaderc_cli_test(linux_all_refused 2 EXPECT_IN_OUTPUT "target 'dxil' needs the Windows toolchain"
        ARGS compile --src ${sc_src} --entry PSMain --stage fs --target all --out @WORK@/out --validate)
    shaderc_cli_test(utf8_src_and_out_spirv 0 UTF8_SRC ${sc_src}
        EXPECT_FILE "@UTF8DIR@/çıktı ğ/triangle.PSMain.spirv.spv"
        ARGS compile --src "@UTF8DIR@/triangle.hlsl" --entry PSMain --stage fs --target spirv
             --out "@UTF8DIR@/çıktı ğ" --validate)
    shaderc_cli_test(utf8_src_and_out_msl 0 UTF8_SRC ${sc_src}
        EXPECT_FILE "@UTF8DIR@/çıktı ğ/triangle.VSMain.msl.metal"
        ARGS compile --src "@UTF8DIR@/triangle.hlsl" --entry VSMain --stage vs --target msl
             --out "@UTF8DIR@/çıktı ğ" --validate)
    endif()
    shaderc_cli_test(tool_missing 2 EXPECT_IN_OUTPUT "tool not found: spirv-val (run scripts/fetch_shader_tools.py)"
        ARGS compile --src ${sc_src} --entry VSMain --stage vs --target spirv --out @WORK@/out --validate
             --tool spirv-val=@WORK@/no-such-spirv-val.exe)
    shaderc_cli_test(usage 2 EXPECT_IN_OUTPUT "are required"
        ARGS compile --src ${sc_src} --entry VSMain --stage vs --target spirv)
    shaderc_cli_test(bad_target 2 EXPECT_IN_OUTPUT "unknown target"
        ARGS compile --src ${sc_src} --entry VSMain --stage vs --target hlsl --out @WORK@/out)
    # Plan F13 Task 4b: the CLI hands the platform to the translation.
    shaderc_cli_test(bad_msl_platform 2 EXPECT_IN_OUTPUT "unknown --msl-platform 'tvos'"
        ARGS compile --src ${sc_src} --entry VSMain --stage vs --target msl --msl-platform tvos --out @WORK@/out)
    shaderc_cli_test(msl_platform_ios 0 EXPECT_FILE "@WORK@/out/msl_platform.CSMain.msl.metal" EXPECT_FILE_REGEX "quad_broadcast_first"
        ARGS compile --src ${CMAKE_CURRENT_SOURCE_DIR}/shaderc/data/msl_platform.hlsl --entry CSMain --stage cs
             --target msl --msl-platform ios --out @WORK@/out)
    # Review Focus 1 + 2: convention violation / unsupported feature -> exit 1 with the error text.
    shaderc_cli_test(binding_collision 1 EXPECT_IN_OUTPUT "binding collision in space2: b0 and t0"
        ARGS compile --src ${PROJECT_SOURCE_DIR}/shaders/test/bindings_collide.hlsl --entry PSMain --stage fs
             --target ${sc_any_target} --out @WORK@/out)
    shaderc_cli_test(compile_error 1 EXPECT_IN_OUTPUT "NoSuchEntry"
        ARGS compile --src ${sc_src} --entry NoSuchEntry --stage vs --target spirv --out @WORK@/out)

    # Plan F1 Task 5: the committed MSL under tests/shaders/msl (validated by the macOS CI job with
    # `xcrun metal`) must be byte-identical to what this shaderc produces; refresh with
    # `python scripts/msl_artifacts.py`.
    find_package(Python3 COMPONENTS Interpreter)
    if(NOT sc_have_tools)
        add_test(NAME shaderc.msl_artifacts_fresh COMMAND shaderc_unit_tests)
        set_tests_properties(shaderc.msl_artifacts_fresh PROPERTIES SKIP_RETURN_CODE 77)
    elseif(Python3_Interpreter_FOUND)
        add_test(NAME shaderc.msl_artifacts_fresh
                 COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/scripts/msl_artifacts.py --check
                         --shaderc $<TARGET_FILE:shaderc>)
    else()
        message(WARNING "Python 3 not found: ctest shaderc.msl_artifacts_fresh is not registered")
    endif()
    # Plan F7 Task 3: the committed DXIL of the D3D12 generateMips shader equals a fresh compilation.
    if(NOT WIN32)
        # dxil needs the Windows toolchain
    elseif(NOT sc_have_tools)
        add_test(NAME shaderc.mip_dxil_fresh COMMAND shaderc_unit_tests)
        set_tests_properties(shaderc.mip_dxil_fresh PROPERTIES SKIP_RETURN_CODE 77)
    elseif(Python3_Interpreter_FOUND)
        add_test(NAME shaderc.mip_dxil_fresh
                 COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/scripts/gen_mip_dxil.py --check
                         --shaderc $<TARGET_FILE:shaderc>)
        set_tests_properties(shaderc.mip_dxil_fresh PROPERTIES TIMEOUT 106) # 4 x 26.48 s (full `ctest -j 8`, plan F7 Task 4)
    else()
        message(WARNING "Python 3 not found: ctest shaderc.mip_dxil_fresh is not registered")
    endif()
endif()

# --- RHI (F2) ----------------------------------------------------------------------------------
# rhi_unit_tests needs the shader library of the `shaders` build step (built first). One ctest entry
# per backend configuration; a backend that is compiled in but absent on the machine reports ctest
# "Skipped" with the reason (exit 77), a missing validation layer is a failure (tests/unit/rhi/test_main.cpp).
# The web build has no shader compiler: its program reads the shaders of a host build when it runs (plan F10 Task 12b).
if(EMSCRIPTEN)
    set(ENG_HOST_BUILD_DIR "${PROJECT_SOURCE_DIR}/build/win-msvc" CACHE PATH
        "Host build with ENG_RHI_WEBGPU or ENG_WEB_SHADERS ON: the browser tests read its shaders/ and shaders_rhi_test/")
    set(ENG_SHADER_LIB_DIR "${ENG_HOST_BUILD_DIR}/shaders")
    set(ENG_RHI_TEST_SHADER_DIR "${ENG_HOST_BUILD_DIR}/shaders_rhi_test")
    set(ENG_WGSL_TEST_REFLECTION "${ENG_HOST_BUILD_DIR}/shaders_wgsl_test/pbr.PSMain.wgsl.refl.json")
endif()
# A Mac build has the library from a prebuilt MSL tree (plan F13 Task 4b) and no shaderc, so what needs shaderc is not
# registered there.
if(TARGET shaders)
    # Plan F10 Task 2: no change may touch an existing shader output. Reads the library that the `shaders` step made. After a
    # wanted change of a shader: shader_digest.py --write (plan F10, section 3, says from which tree). The ASan build
    # compiles no shader library, a build with ENG_PREBUILT_SHADER_DIR has one that another build made.
    # shaderc makes no D3D blobs on another system than Windows.
    if(TARGET shaderc AND NOT ENG_ASAN)
        if(WIN32)
            set(digest_targets "spirv,dxbc,dxil")
        else()
            set(digest_targets "spirv")
        endif()
        add_test(NAME shaders.digest
                 COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/shader_digest.py" --dir "${ENG_SHADER_LIB_DIR}"
                         --targets "${digest_targets}" --check "${PROJECT_SOURCE_DIR}/tests/golden/f10/shader_digest.json")
    endif()

    # RHI-only test shaders (plan F4 Task 3: test_dynamic_buffer), outside shaders/library.json so the engine library's
    # compile_shaders counts stay as F3. Same layout as the `shaders` step (ShaderLibrary).
    if(ENG_PREBUILT_SHADER_DIR AND NOT ENG_BUILD_SHADERC)
        set(ENG_RHI_TEST_SHADER_DIR "${ENG_PREBUILT_SHADER_DIR}/shaders_rhi_test")
        add_custom_target(rhi_test_shaders)
    else()
        set(ENG_RHI_TEST_SHADER_DIR "${CMAKE_BINARY_DIR}/shaders_rhi_test")
        if(ENG_RHI_METAL)
            # Plan F13 Task 6: metal.yml writes one directory per shader list, side by side.
            cmake_path(GET ENG_PREBUILT_MSL_DIR PARENT_PATH ENG_RHI_TEST_MSL_DIR)
            string(APPEND ENG_RHI_TEST_MSL_DIR "/tests_unit_rhi_shaders")
            if(NOT EXISTS "${ENG_RHI_TEST_MSL_DIR}/summary.json")
                message(FATAL_ERROR "metal: ${ENG_RHI_TEST_MSL_DIR} has no summary.json. ENG_PREBUILT_MSL_DIR needs a neighbour of "
                                    "that name: scripts/compile_shaders.py --library tests/unit/rhi/shaders/library.json --targets msl")
            endif()
            file(GLOB_RECURSE ENG_RHI_TEST_SHADER_INPUTS CONFIGURE_DEPENDS
                "${ENG_RHI_TEST_MSL_DIR}/*.metal" "${ENG_RHI_TEST_MSL_DIR}/*.json")
            add_custom_command(
                OUTPUT "${ENG_RHI_TEST_SHADER_DIR}/.stamp"
                COMMAND "${CMAKE_COMMAND}" -E rm -f "${ENG_RHI_TEST_SHADER_DIR}/.stamp"
                COMMAND "${CMAKE_COMMAND}" -E copy_directory "${ENG_RHI_TEST_MSL_DIR}" "${ENG_RHI_TEST_SHADER_DIR}"
                COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/build_metallib.py"
                        --in "${ENG_RHI_TEST_SHADER_DIR}" --sdk macosx --min-os "${CMAKE_OSX_DEPLOYMENT_TARGET}"
                COMMAND "${CMAKE_COMMAND}" -E touch "${ENG_RHI_TEST_SHADER_DIR}/.stamp"
                DEPENDS ${ENG_RHI_TEST_SHADER_INPUTS} "${PROJECT_SOURCE_DIR}/scripts/build_metallib.py"
                COMMENT "Building the Metal libraries of the RHI test shaders (${ENG_RHI_TEST_MSL_DIR} -> ${ENG_RHI_TEST_SHADER_DIR})"
                VERBATIM)
        else()
            file(GLOB ENG_RHI_TEST_SHADER_INPUTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/rhi/shaders/*"
                "${PROJECT_SOURCE_DIR}/shaders/test/upscale_pattern.*") # plan F9 Task 3
            add_custom_command(
                OUTPUT "${ENG_RHI_TEST_SHADER_DIR}/.stamp"
                COMMAND "${CMAKE_COMMAND}" -E rm -f "${ENG_RHI_TEST_SHADER_DIR}/.stamp"
                COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/compile_shaders.py"
                        --library "${CMAKE_CURRENT_SOURCE_DIR}/rhi/shaders/library.json" --targets "${ENG_RHI_SHADER_TARGETS}"
                        --out "${ENG_RHI_TEST_SHADER_DIR}" --shaderc "$<TARGET_FILE:shaderc>"
                COMMAND "${CMAKE_COMMAND}" -E touch "${ENG_RHI_TEST_SHADER_DIR}/.stamp"
                DEPENDS shaderc ${ENG_RHI_TEST_SHADER_INPUTS} "${PROJECT_SOURCE_DIR}/scripts/compile_shaders.py"
                WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
                COMMENT "Compiling RHI test shaders (tests/unit/rhi/shaders/library.json -> ${ENG_RHI_TEST_SHADER_DIR})"
                VERBATIM)
            # Plan F10 Task 4: one real wgsl reflection for test_shader_library.cpp, also without ENG_WEB_SHADERS. Tint is there on
            # Windows only (tools/shaderc hostTargetError).
            if(WIN32)
                set(ENG_WGSL_TEST_DIR "${CMAKE_BINARY_DIR}/shaders_wgsl_test")
                set(ENG_WGSL_TEST_REFLECTION "${ENG_WGSL_TEST_DIR}/pbr.PSMain.wgsl.refl.json")
                add_custom_command(
                    OUTPUT "${ENG_WGSL_TEST_REFLECTION}"
                    COMMAND "$<TARGET_FILE:shaderc>" compile --src "${PROJECT_SOURCE_DIR}/shaders/pbr/pbr.hlsl" --entry PSMain --stage fs
                            --target wgsl --define TIER=1 --out "${ENG_WGSL_TEST_DIR}"
                    DEPENDS shaderc ${ENG_SHADER_INPUTS}
                    COMMENT "Compiling pbr PSMain for wgsl (${ENG_WGSL_TEST_REFLECTION})"
                    VERBATIM)
            endif()
        endif()
        add_custom_target(rhi_test_shaders DEPENDS "${ENG_RHI_TEST_SHADER_DIR}/.stamp" ${ENG_WGSL_TEST_REFLECTION})
    endif()

    # Plan F13 Task 4: every shader of both libraries becomes MSL whose argument indices fit the direct binding of the Metal
    # backend. The build above makes no msl: no backend on this machine loads it. Apple's compiler runs in CI only.
    if(TARGET shaderc AND NOT ENG_ASAN)
        foreach(library IN ITEMS shaders tests/unit/rhi/shaders)
            string(REPLACE "/" "_" name "${library}")
            add_test(NAME shaders.msl_compile.${name}
                     COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/compile_shaders.py" --targets msl --jobs 4
                             --library "${PROJECT_SOURCE_DIR}/${library}/library.json"
                             --out "${CMAKE_BINARY_DIR}/shaders_msl/${name}" --shaderc "$<TARGET_FILE:shaderc>")
            set_tests_properties(shaders.msl_compile.${name} PROPERTIES FIXTURES_SETUP shaders_msl)
        endforeach()
        add_test(NAME shaders.msl_limits
                 COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/check_metal.py"
                         --limits "${CMAKE_BINARY_DIR}/shaders_msl")
        set_tests_properties(shaders.msl_limits PROPERTIES FIXTURES_REQUIRED shaders_msl)
    endif()
endif()

if(TARGET shaders OR EMSCRIPTEN)
    add_executable(rhi_unit_tests
        rhi/test_main.cpp
        rhi/RhiTestEnv.h
        rhi/test_shader_library.cpp
        rhi/test_triangle.cpp
        rhi/test_bind_group.cpp
        rhi/test_cube.cpp
        rhi/test_d3d11.cpp
        rhi/test_d3d12.cpp
        rhi/test_cross_backend.cpp
        rhi/test_pbr_spheres.cpp
        rhi/test_caps.cpp
        rhi/test_texture_upload.cpp
        rhi/test_subresource.cpp
        rhi/test_generate_mips.cpp
        rhi/test_gles.cpp
        rhi/test_depth_sample.cpp
        rhi/test_dynamic_buffer.cpp
        rhi/test_gpu_time.cpp
        rhi/test_compute.cpp
        rhi/test_point_size.cpp
        rhi/test_surface.cpp
        rhi/test_webgpu.cpp
        rhi/test_foreign.cpp
        rhi/SceneProbes.h
        common/CrashReport.h
        common/CrashReport.cpp)
    target_link_libraries(rhi_unit_tests PRIVATE engine::rhi engine::renderer golden_core nlohmann_json::nlohmann_json doctest::doctest
    eng_bcdec)
    if(ENG_RHI_VULKAN)
        # test_caps.cpp calls Vulkan through volk (the loaded entry points live in engine_rhi, VkLibs.cpp).
        target_link_libraries(rhi_unit_tests PRIVATE eng_volk)
    endif()
    if(ANDROID AND ENG_RHI_GLES)
        target_link_libraries(rhi_unit_tests PRIVATE mediandk nativewindow) # the windows of test_gles.cpp
    endif()
    target_compile_definitions(rhi_unit_tests PRIVATE ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_RHI_SHADER_DIR="${ENG_RHI_TEST_SHADER_DIR}"
        "$<$<BOOL:${ENG_WGSL_TEST_REFLECTION}>:ENG_TEST_WGSL_REFLECTION=\"${ENG_WGSL_TEST_REFLECTION}\">"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_RHI_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/rhi/data"
        ENG_TEST_CAPS_DIR="${PROJECT_SOURCE_DIR}/docs/caps")
    if(ENG_RHI_METAL)
        # Plan F13 Task 5: three libraries of the committed MSL (tests/shaders/msl), one of them with two functions.
        set(metallib_dir "${CMAKE_CURRENT_BINARY_DIR}/metallib")
        set(airs)
        foreach(entry VSMain PSMain)
            set(msl "${PROJECT_SOURCE_DIR}/tests/shaders/msl/pbr.T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0.${entry}.metal")
            set(air "${metallib_dir}/pbr.${entry}.air")
            add_custom_command(OUTPUT "${air}"
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${metallib_dir}"
                COMMAND xcrun -sdk macosx metal -std=metal3.0 "-mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}" -c "${msl}" -o "${air}"
                DEPENDS "${msl}" VERBATIM)
            add_custom_command(OUTPUT "${metallib_dir}/pbr.${entry}.metallib"
                COMMAND xcrun -sdk macosx metallib "${air}" -o "${metallib_dir}/pbr.${entry}.metallib"
                DEPENDS "${air}" VERBATIM)
            list(APPEND airs "${air}")
        endforeach()
        add_custom_command(OUTPUT "${metallib_dir}/two_functions.metallib"
            COMMAND xcrun -sdk macosx metallib ${airs} -o "${metallib_dir}/two_functions.metallib"
            DEPENDS ${airs} VERBATIM)
        target_sources(rhi_unit_tests PRIVATE
            rhi/MetalNative.h
            rhi/MetalNative.mm
            rhi/test_metal.mm
            rhi/test_metal_draw.mm
            rhi/test_metal_swapchain.mm
            "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.h"
            "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.mm"
            "${metallib_dir}/pbr.VSMain.metallib"
            "${metallib_dir}/pbr.PSMain.metallib"
            "${metallib_dir}/two_functions.metallib")
        target_include_directories(rhi_unit_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/common")
        target_link_libraries(rhi_unit_tests PRIVATE "-framework Metal" "-framework Foundation" "-framework QuartzCore")
        target_compile_definitions(rhi_unit_tests PRIVATE ENG_TEST_METALLIB_DIR="${metallib_dir}")
    endif()
    if(MSVC)
        target_compile_options(rhi_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    else()
        target_compile_options(rhi_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
        # {VK_STRUCTURE_TYPE_...}, as in engine/rhi
        set_source_files_properties(rhi/test_foreign.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    endif()
endif()
if(TARGET shaders)
    add_dependencies(rhi_unit_tests shaders rhi_test_shaders)
    add_test(NAME unit.rhi.shaderlib COMMAND rhi_unit_tests --no-version=true)
    # Plan F5 Task 3: the backend-independent caps suite on its own (capsFromJson / capsToJson, docs/caps), so
    # `ctest -R unit.rhi.caps` selects it; unit.rhi.shaderlib runs it too.
    add_test(NAME unit.rhi.caps COMMAND rhi_unit_tests --no-version=true --test-suite=rhi.caps)
    set_tests_properties(unit.rhi.caps PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    # Plan F10 M1b: the rule of test_main.cpp itself. The case of rhi.selftest asserts nothing, so the program has to fail.
    add_test(NAME unit.rhi.no_assertion
             COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:rhi_unit_tests> -DEXPECT=1
                     "-DEXPECT_IN_OUTPUT=FAIL: no assertion ran in the case"
                     "-DARGS=--no-version=true|--test-suite=rhi.selftest"
                     -P ${PROJECT_SOURCE_DIR}/tests/golden/cli_exit_code.cmake)
    set(rhi_backends)
    if(ENG_RHI_VULKAN)
        # Plan F12 Task 4: window surfaces, the part without a window. No device; unit.rhi.shaderlib runs it too.
        add_test(NAME unit.rhi.surface COMMAND rhi_unit_tests --no-version=true --test-suite=rhi.surface)
        set_tests_properties(unit.rhi.surface PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        list(APPEND rhi_backends vulkan vulkan-1.1) # vulkan-1.1: capped at Vulkan 1.1, render passes (plan F11 Task 5)
    endif()
    if(ENG_RHI_D3D11)
        # d3d11-fl10_0 / d3d11-warp-fl10_0: D3D11 capped at FL10_0 = T0 (plan F2 Task 7, suite rhi.t0).
        list(APPEND rhi_backends d3d11 d3d11-warp d3d11-fl10_0 d3d11-warp-fl10_0)
    endif()
    if(ENG_RHI_D3D12)
        # Plan F7 Task 2: suite rhi.d3d12.core on hardware and WARP; device removal in its own process.
        # Plan F7 Task 3: d3d12 / d3d12-warp run suites rhi.device and rhi.d3d12.
        list(APPEND rhi_backends d3d12 d3d12-warp d3d12-core d3d12-warp-core d3d12-removed)
    endif()
    if(ENG_RHI_GLES)
        # Plan F10 Task 2: ES 3.0 (tier 0) and ES 3.2 (tier 1) contexts, DeviceDesc::glesVersionCap.
        list(APPEND rhi_backends gles-es300 gles-es320)
    endif()
    if(ENG_RHI_WEBGPU)
        list(APPEND rhi_backends webgpu)
    endif()
    if(ENG_RHI_METAL)
        # Plan F13 Task 5 to 7: one process for the device; one without the validation layer; one for point lists, which the
        # layer may stop; one for swapchains on a CAMetalLayer without a window; one that needs no device.
        list(APPEND rhi_backends metal)
        add_test(NAME unit.rhi.metal_formats COMMAND rhi_unit_tests --test-suite=rhi.metal.formats --no-version=true)
        add_test(NAME unit.rhi.metal_no_layer COMMAND rhi_unit_tests --rhi-backend=metal-no-layer --no-version=true)
        add_test(NAME unit.rhi.metal_points COMMAND rhi_unit_tests --rhi-backend=metal-points --no-version=true)
        add_test(NAME unit.rhi.metal_swapchain COMMAND rhi_unit_tests --rhi-backend=metal-swapchain --no-version=true)
        set_tests_properties(unit.rhi.metal_formats unit.rhi.metal_no_layer unit.rhi.metal_points unit.rhi.metal_swapchain PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endif()
    foreach(b IN LISTS rhi_backends)
        add_test(NAME unit.rhi.${b} COMMAND rhi_unit_tests --rhi-backend=${b} --no-version=true)
        set_tests_properties(unit.rhi.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    if(ENG_RHI_METAL)
        set_tests_properties(unit.rhi.metal unit.rhi.metal_no_layer unit.rhi.metal_points unit.rhi.metal_swapchain
            PROPERTIES TIMEOUT 300 LABELS gpu)
    endif()
    if(ENG_RHI_D3D12)
        # Plan F7 Task 3 Step 0: 4 x the time measured in one `ctest -j 8 -R "unit.rhi|headless.cli|viewer.own"` (Debug,
        # 170.59 / 60.76 / 32.40 s, other lanes running: GPU-based validation is slow and varies).
        set_tests_properties(unit.rhi.d3d12-core PROPERTIES TIMEOUT 683)
        set_tests_properties(unit.rhi.d3d12-warp-core PROPERTIES TIMEOUT 244)
        set_tests_properties(unit.rhi.d3d12-removed PROPERTIES TIMEOUT 130)
        # Plan F7 Task 3 and 4, the same rule: 299.21 / 212.87 s in the full `ctest -j 8` with other builds running.
        set_tests_properties(unit.rhi.d3d12 PROPERTIES TIMEOUT 1197)
        set_tests_properties(unit.rhi.d3d12-warp PROPERTIES TIMEOUT 852)
    endif()
    # Plan F9 Task 2: suite rhi.foreign in its own entries, so that a gate can run it alone (ASan). Not on FL10_0: no
    # storage textures there.
    foreach(b vulkan d3d11 d3d11-warp d3d12 d3d12-warp metal)
        if(b IN_LIST rhi_backends)
            add_test(NAME unit.rhi.foreign.${b} COMMAND rhi_unit_tests --rhi-backend=${b} --foreign --no-version=true)
            set_tests_properties(unit.rhi.foreign.${b} PROPERTIES
                TIMEOUT 600
                SKIP_RETURN_CODE 77
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endif()
    endforeach()
    if(ENG_RHI_METAL)
        set_property(TEST unit.rhi.foreign.metal PROPERTY LABELS gpu)
    endif()
    set_tests_properties(unit.rhi.shaderlib PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    # Plan F13 Task 8: unit.rhi.metal has the cases of unit.rhi.vulkan, apart from the listed ones. Windows keeps the list right.
    if(Python3_Interpreter_FOUND AND (ENG_RHI_METAL OR (WIN32 AND ENG_RHI_VULKAN AND NOT ENG_ASAN)))
        add_test(NAME unit.rhi.case_list
                 COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/check_rhi_cases.py" --exe $<TARGET_FILE:rhi_unit_tests>
                         --backend $<IF:$<BOOL:${ENG_RHI_METAL}>,metal,vulkan>)
    endif()
    # ENG_REQUIRE_RHI_BACKENDS (plan F3 Task 1): every required backend has its ctest entry.
    foreach(b IN LISTS ENG_REQUIRE_RHI_BACKENDS)
        if(NOT TEST unit.rhi.${b})
            message(FATAL_ERROR "ENG_REQUIRE_RHI_BACKENDS lists '${b}' but ctest entry unit.rhi.${b} is not registered")
        endif()
    endforeach()
    # Plan F2 Task 4, F7 Task 3: image equality of D3D11 and D3D12 (hardware + WARP) with Vulkan and with each other. A build
    # without D3D12 compares D3D11 with Vulkan. A backend of the build that the machine lacks: Skipped.
    if(ENG_RHI_VULKAN AND ENG_RHI_D3D11)
        add_test(NAME unit.rhi.cross COMMAND rhi_unit_tests --rhi-backend=cross --no-version=true)
        set_tests_properties(unit.rhi.cross PROPERTIES
            TIMEOUT 1189 # 4 x 297.14 s (full `ctest -j 8`, plan F7 Task 4)
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        if(ENG_RHI_GLES)
            # Without an OpenGL ES 3.2 device the older comparisons still run: the cases that are left on such a machine. Suite
            # rhi.cross.gles is left out as a whole.
            add_test(NAME unit.rhi.cross.without_gles COMMAND rhi_unit_tests --rhi-backend=cross --rhi-missing=gles-es320
                     --list-test-cases --no-version=true --no-colors=true)
            set_tests_properties(unit.rhi.cross.without_gles PROPERTIES
                TIMEOUT 600
                PASS_REGULAR_EXPRESSION "D3D11 \\(hardware and WARP\\) vs Vulkan"
                FAIL_REGULAR_EXPRESSION "builtin:[^\n]*OpenGL ES;integer target"
                SKIP_REGULAR_EXPRESSION "SKIP: backend (vulkan|d3d1|webgpu)")
        endif()
    endif()
endif()

# --- shader pack (F5 Task 4) -----------------------------------------------------------------------
# The .shaderpack reader on its own (no GPU, no shaders needed): the hostile fixtures of tests/assets/f05, the byte-flip
# and truncation sweeps and ShaderLibrary's pack rule; with the shader library of the `shaders` step also every loose
# entry vs the build's packs. Registered in every tree (build/asan too, where the shaders are not built: there the
# library case is compiled out, not skipped).
add_executable(rhi_shader_pack_tests rhi/test_shader_pack.cpp)
target_link_libraries(rhi_shader_pack_tests PRIVATE engine::rhi nlohmann_json::nlohmann_json doctest::doctest)
target_compile_definitions(rhi_shader_pack_tests PRIVATE ENG_TEST_F05_ASSETS="${PROJECT_SOURCE_DIR}/tests/assets/f05")
if(TARGET shaders AND NOT ENG_ASAN)
    target_compile_definitions(rhi_shader_pack_tests PRIVATE ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}")
    add_dependencies(rhi_shader_pack_tests shaders)
endif()
if(MSVC)
    target_compile_options(rhi_shader_pack_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(rhi_shader_pack_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME unit.rhi.shader_pack COMMAND rhi_shader_pack_tests --no-version=true)
set_tests_properties(unit.rhi.shader_pack PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
if(ENG_ASAN AND MSVC)
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set_tests_properties(unit.rhi.shader_pack PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
endif()

# --- Vulkan SDK against the pinned licence (F8 Task 1) ----------------------------------------------
foreach(case "1.4.341|OK" "1.4.350|WARN" "|WARN")
    string(REPLACE "|" ";" case "${case}")
    list(GET case 0 version)
    list(GET case 1 expect)
    add_test(NAME unit.cmake.vulkan_licence.${expect}_${version}
             COMMAND ${CMAKE_COMMAND} "-DVERSION=${version}" -DTAG=vulkan-sdk-1.4.341.0
                     -P ${PROJECT_SOURCE_DIR}/tests/unit/cmake/vulkan_licence_tag.cmake)
    if(expect STREQUAL "WARN")
        set_tests_properties(unit.cmake.vulkan_licence.${expect}_${version} PROPERTIES
            PASS_REGULAR_EXPRESSION "CMake Warning.*vulkan-sdk-1\\.4\\.341\\.0")
    else()
        set_tests_properties(unit.cmake.vulkan_licence.${expect}_${version} PROPERTIES
            PASS_REGULAR_EXPRESSION "checked" FAIL_REGULAR_EXPRESSION "Warning;Error")
    endif()
endforeach()

# --- facade version (F7 Task 9) ------------------------------------------------------------------
# The version compiled into the library equals the header's and the CMake project's. No GPU. The snapshot of the public
# headers (docs/facade-api.txt) is checked by tests/unit/scripts/test_facade_api.py.
add_executable(facade_version_tests facade/test_version.cpp)
target_link_libraries(facade_version_tests PRIVATE engine::facade)
target_compile_definitions(facade_version_tests PRIVATE ENG_TEST_PROJECT_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(facade_version_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(facade_version_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME unit.facade.version COMMAND facade_version_tests)

# --- window-handle contract (F12 Task 1) ------------------------------------------------------------
# NativeWindow / WindowSystem of the public headers. No GPU, on every platform.
add_executable(window_contract_tests test_window_contract.cpp)
target_link_libraries(window_contract_tests PRIVATE engine::facade doctest::doctest)
if(MSVC)
    target_compile_options(window_contract_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(window_contract_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME unit.facade.window_contract COMMAND window_contract_tests --no-version=true)
set_tests_properties(unit.facade.window_contract PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

# --- touch input (F11 Task 7) ---------------------------------------------------------------------------
# The gestures of the Android window; the source has no Android header, so every platform tests it.
add_executable(touch_input_tests platform/test_touch_input.cpp "${PROJECT_SOURCE_DIR}/engine/platform/android/TouchInput.cpp")
target_link_libraries(touch_input_tests PRIVATE engine::rhi doctest::doctest)
target_include_directories(touch_input_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine")
if(MSVC)
    target_compile_options(touch_input_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(touch_input_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME unit.platform.touch_input COMMAND touch_input_tests --no-version=true)
set_tests_properties(unit.platform.touch_input PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

# --- the viewer's panel on a touch screen (F11 Task 8) --------------------------------------------------------
add_executable(touch_layout_tests platform/test_touch_layout.cpp platform/test_backend_choice.cpp "${PROJECT_SOURCE_DIR}/apps/viewer/TouchLayout.h"
    "${PROJECT_SOURCE_DIR}/apps/viewer/TouchLayout.cpp" "${PROJECT_SOURCE_DIR}/engine/platform/android/TouchInput.cpp")
target_link_libraries(touch_layout_tests PRIVATE engine::rhi doctest::doctest)
target_include_directories(touch_layout_tests PRIVATE "${PROJECT_SOURCE_DIR}/engine" "${PROJECT_SOURCE_DIR}/apps/viewer"
    "${PROJECT_SOURCE_DIR}/apps/android")
if(MSVC)
    target_compile_options(touch_layout_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(touch_layout_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME unit.platform.touch_layout COMMAND touch_layout_tests --no-version=true)
set_tests_properties(unit.platform.touch_layout PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

# --- frame graph (F8 Task 2) ----------------------------------------------------------------------
# On a device that records its calls (renderer/FakeDevice.h): no GPU, no shaders. Registered in every tree (build/asan too).
add_executable(renderer_frame_graph_tests renderer/test_frame_graph.cpp renderer/FakeDevice.h)
target_link_libraries(renderer_frame_graph_tests PRIVATE engine::renderer doctest::doctest)
if(MSVC)
    target_compile_options(renderer_frame_graph_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(renderer_frame_graph_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
add_test(NAME unit.renderer.frame_graph COMMAND renderer_frame_graph_tests --no-version=true)
set_tests_properties(unit.renderer.frame_graph PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

# --- CPU image based lighting (F10 Task 11) ---------------------------------------------------------
# No GPU, no shaders: registered in every tree, the web build too.
add_executable(renderer_ibl_cpu_tests renderer/test_ibl_cpu.cpp)
target_link_libraries(renderer_ibl_cpu_tests PRIVATE engine::renderer doctest::doctest)
if(MSVC)
    target_compile_options(renderer_ibl_cpu_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
endif()
add_test(NAME unit.renderer.ibl_cpu COMMAND renderer_ibl_cpu_tests --no-version=true)
set_tests_properties(unit.renderer.ibl_cpu PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

# --- renderer facade (F3 Task 4) -----------------------------------------------------------------
# renderer_unit_tests links only engine::facade (include/engine/*.h, spec K-D) + nlohmann/json + doctest: no
# engine-internal include path. One ctest entry per backend; an absent backend is exit 77 = ctest Skipped.
if(TARGET shaders)
    # Plan F7 Task 5: every renderer test binary ends with the D3D12 live-object check (renderer/RendererTestMain.h). The
    # report is engine-internal, so it sits behind this library: the facade tests get no engine include path from it.
    add_library(renderer_test_teardown STATIC common/TeardownCheck.h common/TeardownCheck.cpp)
    target_link_libraries(renderer_test_teardown PRIVATE engine::rhi)
    if(ENG_RHI_METAL)
        target_sources(renderer_test_teardown PRIVATE "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.h"
            "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.mm")
        target_include_directories(renderer_test_teardown PRIVATE "${PROJECT_SOURCE_DIR}/apps/common")
        target_link_libraries(renderer_test_teardown PRIVATE "-framework Metal" "-framework Foundation")
    endif()
    if(MSVC)
        target_compile_options(renderer_test_teardown PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    add_executable(renderer_unit_tests renderer/test_facade.cpp renderer/test_lights.cpp renderer/test_teardown.cpp
        renderer/test_set_window.cpp renderer/test_image_size.cpp
        renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_unit_tests PRIVATE renderer_test_teardown engine::facade nlohmann_json::nlohmann_json doctest::doctest)
    # doctest's implementation + main live in test_facade.cpp only (test_lights.cpp shares FacadeTestUtil.h).
    set_source_files_properties(renderer/test_facade.cpp PROPERTIES COMPILE_DEFINITIONS DOCTEST_CONFIG_IMPLEMENT)
    target_compile_definitions(renderer_unit_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_unit_tests shaders)
    if(MSVC)
        target_compile_options(renderer_unit_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    set(renderer_backends ${ENG_BUILT_RHI_BACKENDS})
    if(ENG_RHI_D3D11)
        list(APPEND renderer_backends d3d11-fl10_0) # T0: SM 4.0, skin cbuffer, morph vertex attributes
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.${b} COMMAND renderer_unit_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    if(ENG_RHI_D3D12)
        # Plan F7 Task 5: an object that outlives the device is a validation message: the leaking case (doctest::skip in the
        # source) passes, and the process still exits 4 with the object's name.
        add_test(NAME unit.renderer.live_object.d3d12
                 COMMAND ${CMAKE_COMMAND} -DTOOL=$<TARGET_FILE:renderer_unit_tests> -DEXPECT=4
                         "-DEXPECT_IN_OUTPUT=FAIL: 1 live object(s) at D3D12 device teardown; first: Live ID3D12Fence"
                         "-DARGS=--backend=d3d12|--no-version=true|--no-skip=true|--test-case=an object that outlives*"
                         -P ${PROJECT_SOURCE_DIR}/tests/golden/cli_exit_code.cmake)
        set_tests_properties(unit.renderer.live_object.d3d12 PROPERTIES
            SKIP_REGULAR_EXPRESSION "SKIP: backend d3d12 not available")
    endif()
    if(TEST unit.renderer.d3d11-fl10_0)
        # T0 builds the IBL on the CPU (IblCpu.cpp parallelFor: one thread per hardware thread). PROCESSORS keeps at
        # most two such tests side by side under `ctest -j 8` (f04.t02 review round 3: the long tests ran 2-6x
        # slower when five of them started together).
        set_tests_properties(unit.renderer.d3d11-fl10_0 PROPERTIES PROCESSORS 4)
    endif()

    # Animation through the facade (plan F4 Task 3): the CPU sampler (engine internals) gives the expected poses. ctest
    # names unit.renderer.anim.<backend> (matched by -R unit.renderer).
    add_executable(renderer_animation_tests renderer/test_animation_facade.cpp renderer/test_deform.cpp
        renderer/test_pointer_facade.cpp
        renderer/test_picking_parity.cpp
        renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_animation_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene engine::asset
        nlohmann_json::nlohmann_json doctest::doctest)
    set_source_files_properties(renderer/test_animation_facade.cpp PROPERTIES COMPILE_DEFINITIONS DOCTEST_CONFIG_IMPLEMENT)
    target_compile_definitions(renderer_animation_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_animation_tests shaders)
    if(MSVC)
        target_compile_options(renderer_animation_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.anim.${b} COMMAND renderer_animation_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.anim.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    # Plan F16 Task 5: no GPU, so an entry of its own (the entries above have the backend's name).
    add_test(NAME unit.renderer.picking_parity
             COMMAND renderer_animation_tests --backend=none --no-version=true)
    set_tests_properties(unit.renderer.picking_parity PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    if(ENG_ASAN AND MSVC)
        # The directory of the ASan runtime DLL, as in scene/CMakeLists.txt.
        get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        set_tests_properties(unit.renderer.picking_parity PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endif()
    if(TEST unit.renderer.anim.d3d11-fl10_0)
        set_tests_properties(unit.renderer.anim.d3d11-fl10_0 PROPERTIES PROCESSORS 4) # CPU IBL, see unit.renderer above
    endif()

    # Plan F5 Task 3: the capability resolver without a GPU (caps from docs/caps; engine-internal renderer) and the
    # settings churn / runtime re-resolve through the facade (vulkan and d3d11: every rebuild at FL10_0 would redo the
    # CPU IBL). Both are their own processes: they set cvars at Console in the process-wide registry.
    add_executable(renderer_capability_tests renderer/test_capabilities.cpp)
    target_link_libraries(renderer_capability_tests PRIVATE engine::facade engine::renderer engine::rhi
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_capability_tests PRIVATE ENG_TEST_CAPS_DIR="${PROJECT_SOURCE_DIR}/docs/caps")
    add_executable(renderer_settings_tests renderer/test_settings_churn.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_settings_tests PRIVATE renderer_test_teardown engine::facade nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_settings_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_settings_tests shaders)
    if(MSVC)
        target_compile_options(renderer_capability_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
        target_compile_options(renderer_settings_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    add_test(NAME unit.renderer.capabilities COMMAND renderer_capability_tests --no-version=true)
    set_tests_properties(unit.renderer.capabilities PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.settings.${b} COMMAND renderer_settings_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.settings.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # GpuModel on a recording IDevice: samplers, vertex streams and material constants of hand-made ModelData. No GPU, no
    # shaders. ctest unit.renderer.gpu_model.
    add_executable(renderer_gpu_model_tests renderer/test_gpu_model.cpp)
    target_link_libraries(renderer_gpu_model_tests PRIVATE engine::renderer engine::asset engine::rhi doctest::doctest)
    if(MSVC)
        target_compile_options(renderer_gpu_model_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    add_test(NAME unit.renderer.gpu_model COMMAND renderer_gpu_model_tests --no-version=true)
    set_tests_properties(unit.renderer.gpu_model PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

    # Plan F10 Task 14: the texture units of a material, and the lookup tables in one texture. No GPU. One case loads every
    # file of the glTF-Sample-Assets on 6 threads.
    add_executable(renderer_material_slots_tests renderer/test_material_slots.cpp)
    target_link_libraries(renderer_material_slots_tests PRIVATE engine::renderer engine::asset engine::rhi doctest::doctest)
    target_compile_definitions(renderer_material_slots_tests PRIVATE
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    if(MSVC)
        target_compile_options(renderer_material_slots_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    add_test(NAME unit.renderer.material_slots COMMAND renderer_material_slots_tests --no-version=true)
    set_tests_properties(unit.renderer.material_slots PROPERTIES
        PROCESSORS 6 TIMEOUT 3600
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

    # Plan F6 Task 3: KHR_node_visibility, EXT_mesh_gpu_instancing and emissive strength through the facade (its own
    # process: cvars at Console). ctest unit.renderer.scene_ext.<backend> (vulkan, d3d11, d3d12).
    add_executable(renderer_scene_ext_tests renderer/test_scene_extensions.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_scene_ext_tests PRIVATE renderer_test_teardown engine::facade engine::renderer
        nlohmann_json::nlohmann_json doctest::doctest) # engine::renderer: core/Log.h (the clamp warnings, F6 Task 3)
    target_compile_definitions(renderer_scene_ext_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_scene_ext_tests shaders)
    if(MSVC)
        target_compile_options(renderer_scene_ext_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.scene_ext.${b} COMMAND renderer_scene_ext_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.scene_ext.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F6 Task 7: the transmission pass, KHR_materials_transmission / volume / dispersion (Review Focus 1 / 2), through
    # the facade plus engine internals (Transmission.h settings, ModelRenderer's target). Its own process (cvars at
    # Console). ctest unit.renderer.transmission.<backend> (vulkan, d3d11, d3d12; the hostile case adds D3D11 FL10_0).
    add_executable(renderer_transmission_tests renderer/test_transmission.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_transmission_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene engine::asset
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_transmission_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_transmission_tests shaders)
    if(MSVC)
        target_compile_options(renderer_transmission_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.transmission.${b} COMMAND renderer_transmission_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.transmission.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F8 Task 3: the HDR path (engine/renderer/PostChain.h), through the facade and with engine internals. Its own process
    # (cvars at Console). ctest unit.renderer.post_chain.<backend> (vulkan, d3d11, d3d11-fl10_0, d3d12).
    add_executable(renderer_post_chain_tests renderer/test_post_chain.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_post_chain_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene engine::asset
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_post_chain_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_post_chain_tests shaders)
    if(MSVC)
        target_compile_options(renderer_post_chain_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.post_chain.${b} COMMAND renderer_post_chain_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.post_chain.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F8 Task 4: jitter, the matrices of the camera motion and the history guard (CPU), then the motion vectors of every
    # backend against a CPU rasterizer. ctest unit.renderer.jitter, unit.renderer.velocity.<backend> (its own process: cvars).
    add_executable(renderer_jitter_tests renderer/test_jitter.cpp)
    target_link_libraries(renderer_jitter_tests PRIVATE engine::renderer engine::scene doctest::doctest)
    add_executable(renderer_velocity_tests renderer/test_velocity.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    # engine::ui: the test includes RendererImpl.h, whose Impl has a UI member only with ENG_HAS_PLATFORM_WINDOW (engine_platform).
    target_link_libraries(renderer_velocity_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene engine::ui
        engine::asset nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_velocity_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_velocity_tests shaders)
    if(MSVC)
        target_compile_options(renderer_jitter_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
        target_compile_options(renderer_velocity_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    add_test(NAME unit.renderer.jitter COMMAND renderer_jitter_tests --no-version=true)
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.velocity.${b} COMMAND renderer_velocity_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.velocity.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F8 Task 5: TAA, the reactive mask, FXAA at T0. ctest unit.renderer.taa.<backend> (its own process: cvars).
    add_executable(renderer_taa_tests renderer/test_taa.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_taa_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset golden_core nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_taa_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_taa_tests shaders)
    if(MSVC)
        target_compile_options(renderer_taa_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.taa.${b} COMMAND renderer_taa_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.taa.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F8 Task 6: bloom. ctest unit.renderer.bloom.<backend> (its own process: cvars).
    add_executable(renderer_bloom_tests renderer/test_bloom.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_bloom_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_bloom_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_bloom_tests shaders)
    if(MSVC)
        target_compile_options(renderer_bloom_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.bloom.${b} COMMAND renderer_bloom_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.bloom.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Not in ENG_BUILT_RHI_BACKENDS: only the suites that name them run on them.
    set(eng_web_test_backends)
    if(ENG_RHI_WEBGPU)
        list(APPEND eng_web_test_backends webgpu)
    endif()
    if(ENG_RHI_GLES)
        list(APPEND eng_web_test_backends gles-es320)
    endif()

    # Plan F9 Task 4: FSR1 (engine/renderer/Fsr1.h), against the pattern of the upscaler harness. ctest
    # unit.renderer.fsr1.<backend>.
    add_executable(renderer_fsr1_tests renderer/test_fsr1.cpp renderer/FacadeTestUtil.h
        upscale/UpscaleHarness.h upscale/UpscaleHarness.cpp
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_fsr1_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::upscale
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_fsr1_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_RHI_SHADER_DIR="${ENG_RHI_TEST_SHADER_DIR}" # UpscaleHarness.cpp; not used by these tests
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_fsr1_tests shaders)
    if(MSVC)
        target_compile_options(renderer_fsr1_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    set(_fsr1 ${renderer_backends} ${eng_web_test_backends})
    if(ENG_RHI_GLES)
        list(APPEND _fsr1 gles-es300)
    endif()
    list(REMOVE_DUPLICATES _fsr1)
    foreach(b IN LISTS _fsr1)
        add_test(NAME unit.renderer.fsr1.${b} COMMAND renderer_fsr1_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.fsr1.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F9 Task 8: the upscalers in the renderer, with an exact upscaler in the place of the SDKs. ctest
    # unit.renderer.upscale_pass.<backend>, unit.renderer.prepared_device.
    add_executable(renderer_upscale_pass_tests renderer/test_upscale_pass.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        renderer/FakeDevice.h upscale/Averager.h upscale/UpscaleHarness.h upscale/UpscaleHarness.cpp
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_upscale_pass_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset engine::upscale nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_upscale_pass_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_RHI_SHADER_DIR="${ENG_RHI_TEST_SHADER_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_upscale_pass_tests shaders rhi_test_shaders)
    if(MSVC)
        target_compile_options(renderer_upscale_pass_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.upscale_pass.${b} COMMAND renderer_upscale_pass_tests --backend=${b}
                 --test-suite=renderer.upscale_pass --no-version=true)
        set_tests_properties(unit.renderer.upscale_pass.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    eng_copy_upscaler_dlls(renderer_upscale_pass_tests) # nothing without an SDK
    # The real SDKs of the build through the facade, all in one process: unit.renderer.upscaler_sdks.<backend>. A build without
    # one has these tests too: there `Auto` gives FSR1.
    set(_eng_sdks "")
    foreach(sdk fsr dlss xess)
        if(TARGET eng_sdk_${sdk})
            string(TOUPPER ${sdk} _eng_sdk)
            list(APPEND _eng_sdks ENG_TEST_UPSCALE_${_eng_sdk}=1)
        endif()
    endforeach()
    target_compile_definitions(renderer_upscale_pass_tests PRIVATE ${_eng_sdks})
    foreach(b IN LISTS renderer_backends)
        if(b MATCHES "^(vulkan|d3d11|d3d12)$")
            add_test(NAME unit.renderer.upscaler_sdks.${b} COMMAND renderer_upscale_pass_tests --backend=${b}
                     --test-suite=renderer.upscaler_sdks --no-version=true)
            set_tests_properties(unit.renderer.upscaler_sdks.${b} PROPERTIES
                SKIP_RETURN_CODE 77
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endif()
    endforeach()
    if("vulkan" IN_LIST renderer_backends)
        add_test(NAME unit.renderer.prepared_device COMMAND renderer_upscale_pass_tests --backend=vulkan
                 --test-suite=renderer.prepared_device --no-version=true)
        set_tests_properties(unit.renderer.prepared_device PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endif()

    # Plan F13 Task 11: the real MetalFX. ctest unit.renderer.metalfx.metal.
    if(ENG_RHI_METAL)
        add_executable(renderer_metalfx_tests renderer/test_metalfx.mm renderer/FacadeTestUtil.h upscale/UpscaleHarness.h
            upscale/UpscaleHarness.cpp upscale/UpscaleContract.cpp rhi/MetalNative.h rhi/MetalNative.mm
            common/CrashReport.h common/CrashReport.cpp)
        target_link_libraries(renderer_metalfx_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::upscale
            golden_core nlohmann_json::nlohmann_json doctest::doctest "-framework Metal" "-framework Foundation"
            "-framework QuartzCore" "-framework MetalFX")
        target_compile_definitions(renderer_metalfx_tests PRIVATE
            ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
            ENG_TEST_RHI_SHADER_DIR="${ENG_RHI_TEST_SHADER_DIR}"
            ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
            ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
        add_dependencies(renderer_metalfx_tests shaders rhi_test_shaders)
        add_test(NAME unit.renderer.metalfx.metal COMMAND renderer_metalfx_tests --backend=metal --no-version=true)
        set_tests_properties(unit.renderer.metalfx.metal PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endif()

    # Plan F8 Task 9: diffuse light from spherical harmonics. ctest unit.renderer.ibl_sh.<backend> (its own process: cvars).
    add_executable(renderer_ibl_sh_tests renderer/test_ibl_sh.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_ibl_sh_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_ibl_sh_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_ibl_sh_tests shaders)
    if(MSVC)
        target_compile_options(renderer_ibl_sh_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.ibl_sh.${b} COMMAND renderer_ibl_sh_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.ibl_sh.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F8 Task 10: ambient occlusion from depth. ctest unit.renderer.ssao.<backend> (its own process: cvars).
    add_executable(renderer_ssao_tests renderer/test_ssao.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_ssao_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_ssao_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_ssao_tests shaders)
    if(MSVC)
        target_compile_options(renderer_ssao_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.ssao.${b} COMMAND renderer_ssao_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.ssao.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F8 Task 7: hardware instancing (engine/renderer/InstanceBatches.h). Its own process (cvars at Console).
    # ctest unit.renderer.instancing.<backend> (vulkan, d3d11, d3d11-fl10_0, d3d12).
    add_executable(renderer_instancing_tests renderer/test_instancing.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_instancing_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_instancing_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_instancing_tests shaders)
    if(MSVC)
        target_compile_options(renderer_instancing_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.instancing.${b} COMMAND renderer_instancing_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.instancing.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F8 Task 8: clustered lighting, merged shadow casters (engine/renderer/Clusters.h, Shadows.h). Its own process (cvars at Console).
    # ctest unit.renderer.clusters.<backend> (vulkan, d3d11, d3d11-fl10_0, d3d12).
    add_executable(renderer_cluster_tests renderer/test_clusters.cpp renderer/FacadeTestUtil.h renderer/DirectScene.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_cluster_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_cluster_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_cluster_tests shaders)
    if(MSVC)
        target_compile_options(renderer_cluster_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.clusters.${b} COMMAND renderer_cluster_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.clusters.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F6 Task 8: KHR_materials_variants through the facade (Review Focus 3). Its own process (cvars at Console).
    # ctest unit.renderer.variants.<backend> (vulkan, d3d11, d3d12).
    add_executable(renderer_variant_tests renderer/test_variants.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_variant_tests PRIVATE renderer_test_teardown engine::facade nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_variant_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_variant_tests shaders)
    if(MSVC)
        target_compile_options(renderer_variant_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.variants.${b} COMMAND renderer_variant_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.variants.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F7 Task 7 (Review Focus 4): loadAssetAsync through the facade: frames go on while ABeautifulGame loads, the
    # first frame equals the synchronous path, states and lifetime. Its own process. RUN_SERIAL: it measures frame times.
    # ctest unit.renderer.async.<backend>.
    add_executable(renderer_async_tests renderer/test_async_load.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_async_tests PRIVATE renderer_test_teardown engine::facade nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_async_tests PRIVATE
        ENG_TEST_TIMEOUT_SCALE=${ENG_TEST_TIMEOUT_SCALE}
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_async_tests shaders)
    if(MSVC)
        target_compile_options(renderer_async_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.async.${b} COMMAND renderer_async_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.async.${b} PROPERTIES
            RUN_SERIAL TRUE
            TIMEOUT 2145 # 4 x 536.2 s (d3d12, every core busy with other work; 191 s on a quieter machine)
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F16 Task 6: behaviour graphs through the facade. Its own process (cvars at Console).
    # ctest unit.renderer.interactivity.<backend> (vulkan, d3d11, d3d12).
    add_executable(renderer_interactivity_tests renderer/test_interactivity_facade.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_interactivity_tests PRIVATE renderer_test_teardown engine::facade nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_interactivity_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_interactivity_tests shaders)
    if(MSVC)
        target_compile_options(renderer_interactivity_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.interactivity.${b}
                 COMMAND renderer_interactivity_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.interactivity.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F6 Task 9: the per-extension switches every frame on AnimationPointerUVs (Review Focus 5; on D3D11 FL10_0 too,
    # Review Focus 4), a pointer to a disabled extension's property, reference mode keeping the switches. Its own process
    # (cvars at Console). ctest unit.renderer.material_toggles.<backend> (vulkan, d3d11, d3d12).
    add_executable(renderer_material_toggle_tests renderer/test_material_toggles.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_material_toggle_tests PRIVATE renderer_test_teardown engine::facade nlohmann_json::nlohmann_json
        doctest::doctest)
    target_compile_definitions(renderer_material_toggle_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_material_toggle_tests shaders)
    if(MSVC)
        target_compile_options(renderer_material_toggle_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.material_toggles.${b}
                 COMMAND renderer_material_toggle_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.material_toggles.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()

    # Plan F6b Task 3: KHR_gaussian_splatting. The math (no GPU) against the Python model's values, and the pass through the
    # facade plus engine internals (Review Focus 2, 3, 5; its own process: cvars at Console). ctest
    # unit.renderer.splat_math and unit.renderer.splats.<backend> (vulkan, d3d11, d3d11-fl10_0, d3d12).
    add_executable(renderer_splat_math_tests renderer/test_splat_math.cpp)
    target_link_libraries(renderer_splat_math_tests PRIVATE engine::renderer engine::asset engine::scene
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_splat_math_tests PRIVATE
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/renderer/data")
    add_test(NAME unit.renderer.splat_math COMMAND renderer_splat_math_tests --no-version=true)
    set_tests_properties(unit.renderer.splat_math PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    add_executable(renderer_splat_tests renderer/test_splats.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_splat_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene engine::asset
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_splat_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/renderer/data"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_splat_tests shaders)
    if(MSVC)
        target_compile_options(renderer_splat_math_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
        target_compile_options(renderer_splat_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    # Plan F10 Task 13: the renderer on a device with the limits of a minimum GLES 3.2 one. ctest
    # unit.renderer.limited_device.<backend>, also webgpu and gles-es320.
    add_executable(renderer_limited_device_tests renderer/test_limited_device.cpp renderer/LimitedDevice.h renderer/FacadeTestUtil.h
        renderer/DirectScene.h common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_limited_device_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::scene
        engine::asset nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_limited_device_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_CAPS_DIR="${PROJECT_SOURCE_DIR}/docs/caps"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_limited_device_tests shaders)
    if(MSVC)
        target_compile_options(renderer_limited_device_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b vulkan d3d11 d3d12 ${eng_web_test_backends})
        if(b IN_LIST renderer_backends OR b IN_LIST eng_web_test_backends)
            add_test(NAME unit.renderer.limited_device.${b} COMMAND renderer_limited_device_tests --backend=${b} --no-version=true)
            set_tests_properties(unit.renderer.limited_device.${b} PROPERTIES
                SKIP_RETURN_CODE 77
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endif()
    endforeach()

    # Plan F10 Task 14b: the filter of an environment in fragment passes against the CPU path. ctest unit.renderer.ibl.fragment.<backend>.
    if(ENG_RHI_GLES)
        add_executable(renderer_ibl_fragment_tests renderer/test_ibl_fragment.cpp common/CrashReport.h common/CrashReport.cpp)
        target_link_libraries(renderer_ibl_fragment_tests PRIVATE engine::renderer engine::rhi doctest::doctest)
        target_compile_definitions(renderer_ibl_fragment_tests PRIVATE
            ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
            ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets")
        add_dependencies(renderer_ibl_fragment_tests shaders)
        if(MSVC)
            target_compile_options(renderer_ibl_fragment_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
        endif()
        foreach(b gles-es300 gles-es320)
            add_test(NAME unit.renderer.ibl.fragment.${b} COMMAND renderer_ibl_fragment_tests --backend=${b} --no-version=true)
            set_tests_properties(unit.renderer.ibl.fragment.${b} PROPERTIES
                SKIP_RETURN_CODE 77
                PROCESSORS 4 # the CPU path
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endforeach()
    endif()

    # Plan F10 Task 14: LAYER and TRANS materials with packed slots against D3D11. ctest unit.renderer.packed_materials.<backend>.
    if(ENG_RHI_D3D11 AND (ENG_RHI_WEBGPU OR ENG_RHI_GLES))
        add_executable(renderer_packed_materials_tests renderer/test_packed_materials.cpp renderer/FacadeTestUtil.h
            common/CrashReport.h common/CrashReport.cpp)
        target_link_libraries(renderer_packed_materials_tests PRIVATE renderer_test_teardown engine::facade golden_core
            nlohmann_json::nlohmann_json doctest::doctest)
        target_compile_definitions(renderer_packed_materials_tests PRIVATE
            ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
            ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
            ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
        add_dependencies(renderer_packed_materials_tests shaders)
        if(MSVC)
            target_compile_options(renderer_packed_materials_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
        endif()
        set(_packed ${eng_web_test_backends})
        if(ENG_RHI_GLES)
            list(APPEND _packed gles-es300)
        endif()
        foreach(b IN LISTS _packed)
            add_test(NAME unit.renderer.packed_materials.${b}
                     COMMAND renderer_packed_materials_tests --backend=${b} --no-version=true)
            set_tests_properties(unit.renderer.packed_materials.${b} PROPERTIES
                SKIP_RETURN_CODE 77 TIMEOUT 3600
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endforeach()
    endif()

    # Plan F6b Task 4: the GPU radix sort and the GPU sort keys (engine internals). ctest unit.renderer.splat_sort.<backend>.
    add_executable(renderer_splat_sort_tests renderer/test_splat_sort.cpp common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_splat_sort_tests PRIVATE renderer_test_teardown engine::renderer engine::rhi engine::scene engine::asset
        doctest::doctest)
    target_compile_definitions(renderer_splat_sort_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets")
    add_dependencies(renderer_splat_sort_tests shaders)
    if(MSVC)
        target_compile_options(renderer_splat_sort_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b vulkan d3d11 d3d12 metal ${eng_web_test_backends}) # webgpu, gles-es320: plan F10 Task 13
        if(b IN_LIST renderer_backends OR b IN_LIST eng_web_test_backends)
            add_test(NAME unit.renderer.splat_sort.${b} COMMAND renderer_splat_sort_tests --backend=${b} --no-version=true)
            set_tests_properties(unit.renderer.splat_sort.${b} PROPERTIES
                SKIP_RETURN_CODE 77
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endif()
    endforeach()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.renderer.splats.${b} COMMAND renderer_splat_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.splats.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    if(TEST unit.renderer.splats.d3d11-fl10_0)
        set_tests_properties(unit.renderer.splats.d3d11-fl10_0 PROPERTIES PROCESSORS 4) # CPU IBL, see unit.renderer above
    endif()

    # Plan F5 Task 5: the shadow tile cache (r.Shadow.Cache: cached frames byte-equal to uncached ones) and the point
    # shadow budget (r.Shadow.MaxPointLights: the planner, engine-internal) on Sponza and the K-E reference scene.
    # Its own process (cvars at Console). ctest unit.renderer.shadow.<backend>.
    add_executable(renderer_shadow_tests renderer/test_shadow_cache.cpp renderer/FacadeTestUtil.h
        common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_shadow_tests PRIVATE renderer_test_teardown engine::facade engine::renderer
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_shadow_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_shadow_tests shaders)
    if(MSVC)
        target_compile_options(renderer_shadow_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS ENG_BUILT_RHI_BACKENDS)
        add_test(NAME unit.renderer.shadow.${b} COMMAND renderer_shadow_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.renderer.shadow.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    if(ENG_RHI_D3D11)
        # F5 Task 6 review: the T0 default path. ShadowQuality rows 1 / 2 / 4 enable r.Shadow.Cache and auto-detect
        # clamps T0 to <= 1, so the partial-cache path (LoadOp::Load + tile_clear 'default-t0') runs on T0; the f05 T0
        # golden renders one frame (always the whole-atlas path). The animated reference-scene case on D3D11 FL10_0.
        add_test(NAME unit.renderer.shadow.d3d11-fl10_0
                 COMMAND renderer_shadow_tests --backend=d3d11-fl10_0 --no-version=true
                         "--test-case=animated reference scene*")
        set_tests_properties(unit.renderer.shadow.d3d11-fl10_0 PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|"
            PROCESSORS 4) # T0 builds the IBL on the CPU (see unit.renderer.d3d11-fl10_0)
    endif()

    # Plan F5 Task 4: permutation keys and the packs in use (Vulkan + D3D11 FL10_0 / FL11 + D3D12 in one process: the F5 gate
    # test "a cvar change selects the right permutation", and a render from a packs-only shader dir).
    add_executable(renderer_permutation_tests renderer/test_permutation.cpp common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_permutation_tests PRIVATE renderer_test_teardown engine::facade engine::renderer engine::rhi
        nlohmann_json::nlohmann_json doctest::doctest)
    target_compile_definitions(renderer_permutation_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_permutation_tests shaders)
    if(MSVC)
        target_compile_options(renderer_permutation_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    add_test(NAME unit.renderer.permutation COMMAND renderer_permutation_tests --no-version=true)
    set_tests_properties(unit.renderer.permutation PROPERTIES
        PROCESSORS 4 # FL10_0 scenes build the CPU IBL (see unit.renderer.d3d11-fl10_0)
        TIMEOUT 5425 # 4 x 1356.13 s, as the d3d12 entries below (it has D3D12 cases from plan F7 Task 5 on)
        SKIP_RETURN_CODE 77
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

    # Plan F6 Task 4: the pbr binding budget (no GPU: the packs' reflection, D3D11 per-stage limits, the declared group
    # budgets, the base keys' bindings as at Task 3).
    add_executable(renderer_binding_budget_tests renderer/test_binding_budget.cpp common/CrashReport.h
        common/CrashReport.cpp)
    target_link_libraries(renderer_binding_budget_tests PRIVATE engine::renderer engine::rhi nlohmann_json::nlohmann_json
        doctest::doctest)
    target_compile_definitions(renderer_binding_budget_tests PRIVATE
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/renderer/data")
    add_dependencies(renderer_binding_budget_tests shaders)
    if(MSVC)
        target_compile_options(renderer_binding_budget_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    add_test(NAME unit.renderer.binding_budget COMMAND renderer_binding_budget_tests --no-version=true)
    set_tests_properties(unit.renderer.binding_budget PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")

    # Reference mode (F3 Task 5): the IBL port (CPU vs GPU, engine/renderer internals) and the reference-mode cvars,
    # plus facade renders of degenerate scenes (Review Focus 5). Links the engine-internal renderer library as well.
    add_executable(renderer_reference_tests renderer/test_reference_mode.cpp common/CrashReport.h common/CrashReport.cpp)
    target_link_libraries(renderer_reference_tests PRIVATE renderer_test_teardown engine::facade engine::renderer nlohmann_json::nlohmann_json
        doctest::doctest)
    target_compile_definitions(renderer_reference_tests PRIVATE DOCTEST_CONFIG_IMPLEMENT
        ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
        ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
        ENG_TEST_SAMPLE_MODELS="${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    add_dependencies(renderer_reference_tests shaders)
    if(MSVC)
        target_compile_options(renderer_reference_tests PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
    endif()
    foreach(b IN LISTS renderer_backends)
        add_test(NAME unit.reference.${b} COMMAND renderer_reference_tests --backend=${b} --no-version=true)
        set_tests_properties(unit.reference.${b} PROPERTIES
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    if(TEST unit.reference.d3d11-fl10_0)
        set_tests_properties(unit.reference.d3d11-fl10_0 PROPERTIES PROCESSORS 4) # CPU IBL, see unit.renderer above
    endif()
    # Plan F4 Task 1 carry-over 9: CPU vs GPU prefilter at the default r.IBL.Resolution (doctest::skip in the source,
    # so the unit.reference.* entries above leave it out). Label `slow`: part of the gate; T1 / T2 only (D3D11 T0 has no
    # GPU prefilter), and OpenGL ES at both tiers (plan F10 Task 14b).
    set(prefilter_default_backends ${ENG_BUILT_RHI_BACKENDS})
    if(ENG_RHI_GLES)
        list(APPEND prefilter_default_backends gles-es320 gles-es300)
    endif()
    foreach(b IN LISTS prefilter_default_backends)
        add_test(NAME unit.reference.prefilter_default.${b}
                 COMMAND renderer_reference_tests --backend=${b} --no-version=true --no-skip=true
                         "--test-case=*at the default r.IBL.Resolution*")
        set_tests_properties(unit.reference.prefilter_default.${b} PROPERTIES
            LABELS slow
            TIMEOUT 3600
            PROCESSORS 4
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    # Carry-over 9 evidence (f04.t01 review): the LUT's grazing column, GPU vs CPU float vs float64, per backend and on
    # D3D11 WARP (doctest::skip in the source; label `slow`).
    set(lut_grazing_backends ${ENG_BUILT_RHI_BACKENDS})
    if(ENG_RHI_D3D11)
        list(APPEND lut_grazing_backends d3d11-warp)
    endif()
    foreach(b IN LISTS lut_grazing_backends)
        add_test(NAME unit.reference.lut_grazing.${b}
                 COMMAND renderer_reference_tests --backend=${b} --no-version=true --no-skip=true
                         "--test-case=LUT grazing column*")
        set_tests_properties(unit.reference.lut_grazing.${b} PROPERTIES
            LABELS slow
            TIMEOUT 3600
            PROCESSORS 4
            SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    if(ENG_RHI_D3D12)
        # Plan F7 Task 5: 4 x the time measured in the full `ctest -j 8` (Debug, GPU-based validation, golden drivers of three
        # other lanes on the same CPU): 793.44, 692.97, 779.46, 435.23, 943.86, 476.56 s; transmission 1317.15 s in an
        # earlier run. The other d3d12 entries stay under a quarter of CTest's default (1500 s).
        set_tests_properties(unit.renderer.d3d12 PROPERTIES TIMEOUT 3174)
        set_tests_properties(unit.renderer.settings.d3d12 PROPERTIES TIMEOUT 2772)
        set_tests_properties(unit.renderer.anim.d3d12 PROPERTIES TIMEOUT 3118)
        set_tests_properties(unit.renderer.scene_ext.d3d12 PROPERTIES TIMEOUT 1741)
        set_tests_properties(unit.renderer.material_toggles.d3d12 PROPERTIES TIMEOUT 3776)
        set_tests_properties(unit.renderer.variants.d3d12 PROPERTIES TIMEOUT 1907)
        set_tests_properties(unit.renderer.transmission.d3d12 PROPERTIES TIMEOUT 5269)
        # Plan F8, Batch D review: 4 x 396.84 s, measured with `ctest -j 4` beside the builds of another lane.
        set_tests_properties(unit.renderer.velocity.d3d12 PROPERTIES TIMEOUT 1587)
    endif()

    # Plan F13 Task 8.
    if(NOT MSVC)
        get_property(eng_renderer_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
        list(FILTER eng_renderer_targets INCLUDE REGEX "^renderer_")
        foreach(t IN LISTS eng_renderer_targets)
            target_compile_options(${t} PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endforeach()
    endif()
    if(ENG_RHI_METAL) # label `gpu`: metal.yml runs these one at a time
        get_property(eng_metal_tests DIRECTORY PROPERTY TESTS)
        list(FILTER eng_metal_tests INCLUDE REGEX "^unit\\.(renderer|reference)\\.(.*\\.)?metal$|^unit\\.renderer\\.permutation$")
        foreach(t IN LISTS eng_metal_tests)
            set_property(TEST ${t} APPEND PROPERTY LABELS gpu)
            set_property(TEST ${t} PROPERTY TIMEOUT 900)
        endforeach()
    endif()
endif()

# --- ASan runtime for the RHI and renderer tests (review of the F8 base) ------------------------------
if(ENG_ASAN AND MSVC)
    # As for unit.asset.* above. Last in this file: every unit.rhi.* and unit.renderer.* test exists here.
    get_filename_component(_eng_cl_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_property(_eng_tests DIRECTORY PROPERTY TESTS)
    list(FILTER _eng_tests INCLUDE REGEX "^unit\\.(rhi|renderer)")
    if(_eng_tests)
        set_tests_properties(${_eng_tests} PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_eng_cl_dir}")
    endif()
endif()

# --- audio (F17) ------------------------------------------------------------------------------------
if(ENG_AUDIO)
    add_subdirectory(audio)
endif()

# --- windows on Linux (F12 Tasks 5 to 7) ------------------------------------------------------------
# unit.platform.keys, .uri_list and .wayland_protocol (its compositor is in the test) need no display. The entries with the
# label `window` open real windows: they need an X server (CI: xvfb-run), x11_wm a window manager too (skipped without one), and
# wayland a compositor at WAYLAND_DISPLAY too (CI: weston).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET engine_platform AND ENG_WAYLAND_SERVER_FOUND)
    add_executable(platform_unit_tests
        platform/test_main.cpp
        platform/X11TestClient.h
        platform/test_xkb_keys.cpp
        platform/test_uri_list.cpp
        platform/test_x11_window.cpp
        platform/ScopedVariable.h
        platform/TestCompositor.h
        platform/test_wayland_window.cpp)
    target_link_libraries(platform_unit_tests PRIVATE engine::platform eng_wayland_protocols PkgConfig::ENG_X11
        PkgConfig::ENG_WAYLAND_SERVER doctest::doctest)
    target_compile_options(platform_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    foreach(suite keys uri_list x11 x11_wm wayland wayland_protocol)
        set(needs)
        if(suite STREQUAL "x11_wm")
            set(needs --needs-window-manager)
        endif()
        add_test(NAME unit.platform.${suite}
                 COMMAND platform_unit_tests --no-version=true --test-suite=platform.${suite} ${needs})
        set_tests_properties(unit.platform.${suite} PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77
            FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endforeach()
    # One display, one keyboard focus: not at the same time.
    set_tests_properties(unit.platform.x11 unit.platform.x11_wm unit.platform.wayland PROPERTIES LABELS window RESOURCE_LOCK eng_display)

    # Vulkan swapchains in these windows (Task 7). No shaders, so the job `window` can build it. .hidden needs no display.
    if(ENG_RHI_VULKAN)
        add_executable(rhi_swapchain_tests
            platform/test_main.cpp
            platform/X11TestClient.h
            platform/ScopedVariable.h
            platform/TestCompositor.h
            rhi/test_swapchain_linux.cpp)
        target_link_libraries(rhi_swapchain_tests PRIVATE engine::rhi engine::platform eng_wayland_protocols PkgConfig::ENG_X11
            PkgConfig::ENG_WAYLAND_SERVER doctest::doctest)
        target_compile_options(rhi_swapchain_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
        foreach(suite x11 wayland hidden)
            add_test(NAME unit.rhi.swapchain_linux.${suite}
                     COMMAND rhi_swapchain_tests --no-version=true --test-suite=rhi.swapchain_linux.${suite})
            set_tests_properties(unit.rhi.swapchain_linux.${suite} PROPERTIES TIMEOUT 120
                FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
        endforeach()
        set_tests_properties(unit.rhi.swapchain_linux.x11 unit.rhi.swapchain_linux.wayland
            PROPERTIES LABELS window RESOURCE_LOCK eng_display)
    endif()
endif()

# --- windows on macOS (F13 Task 7) ------------------------------------------------------------------
# unit.platform.keys needs no window. The entries with the label `window` open real ones: one session, one keyboard focus, so
# not at the same time. Where the session cannot open a window they are skipped with the error text.
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" AND TARGET engine_platform AND ENG_RHI_METAL)
    add_executable(platform_unit_tests
        platform/test_cocoa_window.mm
        "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.h"
        "${PROJECT_SOURCE_DIR}/apps/common/MetalValidation.mm")
    target_include_directories(platform_unit_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/common")
    target_link_libraries(platform_unit_tests PRIVATE engine::platform engine::rhi doctest::doctest "-framework Cocoa"
        "-framework Metal" "-framework QuartzCore")
    target_compile_options(platform_unit_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME unit.platform.keys COMMAND platform_unit_tests --no-version=true --test-suite=platform.keys)
    foreach(suite cocoa cocoa_swapchain)
        add_test(NAME unit.platform.${suite}
                 COMMAND platform_unit_tests --no-version=true --test-suite=platform.${suite} --needs-window)
        set_tests_properties(unit.platform.${suite} PROPERTIES SKIP_RETURN_CODE 77 LABELS window RESOURCE_LOCK eng_display)
    endforeach()
    set_tests_properties(unit.platform.keys unit.platform.cocoa unit.platform.cocoa_swapchain PROPERTIES TIMEOUT 120
        FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
endif()

# --- upscalers (F9 Task 3) ----------------------------------------------------------------------------
if(NOT EMSCRIPTEN)
    add_subdirectory(upscale) # after the RHI tests: it uses rhi_test_shaders
endif()

# --- programs in the browser (plan F10 Task 12) ------------------------------------------------------
if(EMSCRIPTEN)
    include("${PROJECT_SOURCE_DIR}/cmake/WebTest.cmake")
    # The harness itself: its own tests with a trivial program, and that program as a CTest entry like the later suites.
    add_executable(web_test_program "${PROJECT_SOURCE_DIR}/tools/webtest/test_program.cpp")
    eng_web_program(web_test_program)
    add_test(NAME web.harness COMMAND "${NODE_JS_EXECUTABLE}" --test "${PROJECT_SOURCE_DIR}/tools/webtest/test_*.mjs")
    set_tests_properties(web.harness PROPERTIES LABELS browser TIMEOUT 1800
        ENVIRONMENT "ENG_WEB_TEST_PROGRAM=$<TARGET_FILE:web_test_program>;ENG_WEB_HEADLESS=$<TARGET_FILE:headless>"
        FAIL_REGULAR_EXPRESSION "tests 0[\r\n]") # a pattern without a match passes in Node
    # The complete RHI suites: the ones of unit.rhi.webgpu, and of unit.rhi.gles-es300 without the cases that
    # rhi/test_main.cpp names with their reasons.
    if(ENG_RHI_WEBGPU)
        set(_web webgpu)
        set(_rhi webgpu)
        set(_pack wgsl)
    else()
        set(_web webgl2)
        set(_rhi gles-es300)
        set(_pack glsl-es300)
    endif()
    # Plan F10 Task 16: the browser viewer as a user has it. It has no skip: without Firefox or a device it fails.
    add_test(NAME web.viewer COMMAND "${NODE_JS_EXECUTABLE}" --test "${PROJECT_SOURCE_DIR}/tests/web/test_files.mjs"
        "${PROJECT_SOURCE_DIR}/tests/web/test_viewer.mjs")
    set_tests_properties(web.viewer PROPERTIES LABELS browser TIMEOUT 1200 ENVIRONMENT "ENG_WEB_SITE=${CMAKE_BINARY_DIR}/site"
        FAIL_REGULAR_EXPRESSION "tests 0[\r\n];skipped [1-9]")
    eng_add_web_test(NAME web.program TARGET web_test_program BACKEND ${_web} ARGS exit 0)
    set(_models "${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models")
    eng_web_program(rhi_unit_tests)
    eng_add_web_test(NAME web.rhi.${_web} TARGET rhi_unit_tests BACKEND ${_web} REQUIRED TIMEOUT 900
        ASSETS "${ENG_SHADER_LIB_DIR}/${_pack}.shaderpack" "${ENG_RHI_TEST_SHADER_DIR}"
            "${PROJECT_SOURCE_DIR}/tests/assets/f02/cube_faces.png" "${PROJECT_SOURCE_DIR}/tests/assets/f03/colorspace"
            "${_models}/TextureLinearInterpolationTest/glTF" "${_models}/FlightHelmet/glTF-KTX-BasisU"
        ARGS --rhi-backend=${_rhi} --no-version=true --no-colors=true)
    set_tests_properties(web.rhi.${_web} PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    if(ENG_RHI_WEBGPU)
        # Plan F10 Task 13: the GPU splat sort and the bit-exact keys of prepare.hlsl. A browser compiler may fuse a * b + c.
        add_executable(renderer_splat_sort_tests renderer/test_splat_sort.cpp common/CrashReport.h common/CrashReport.cpp
            common/TeardownCheck.h common/TeardownCheck.cpp)
        target_link_libraries(renderer_splat_sort_tests PRIVATE engine::renderer engine::rhi engine::scene engine::asset doctest::doctest)
        target_compile_definitions(renderer_splat_sort_tests PRIVATE
            ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
            ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets")
        eng_web_program(renderer_splat_sort_tests)
        eng_add_web_test(NAME web.renderer.splat_sort.webgpu TARGET renderer_splat_sort_tests BACKEND webgpu REQUIRED TIMEOUT 900
            ASSETS "${ENG_SHADER_LIB_DIR}/wgsl.shaderpack" "${PROJECT_SOURCE_DIR}/tests/assets/f06b/many_10k.glb"
            ARGS --backend=webgpu --no-version=true --no-colors=true)
        set_tests_properties(web.renderer.splat_sort.webgpu PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    else()
        # Plan F10 Task 14b: the filter of an environment in fragment passes, as unit.renderer.ibl.fragment.gles-es300.
        add_executable(renderer_ibl_fragment_tests renderer/test_ibl_fragment.cpp common/CrashReport.h common/CrashReport.cpp)
        target_link_libraries(renderer_ibl_fragment_tests PRIVATE engine::renderer engine::rhi doctest::doctest)
        target_compile_definitions(renderer_ibl_fragment_tests PRIVATE
            ENG_TEST_SHADER_LIB_DIR="${ENG_SHADER_LIB_DIR}"
            ENG_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/tests/assets")
        eng_web_program(renderer_ibl_fragment_tests)
        eng_add_web_test(NAME web.renderer.ibl.fragment.webgl2 TARGET renderer_ibl_fragment_tests BACKEND webgl2 REQUIRED TIMEOUT 900
            ASSETS "${ENG_SHADER_LIB_DIR}/glsl-es300.shaderpack" "${PROJECT_SOURCE_DIR}/tests/assets/environments/Cannon_Exterior.hdr"
            ARGS --backend=gles-es300 --no-version=true --no-colors=true)
        set_tests_properties(web.renderer.ibl.fragment.webgl2 PROPERTIES FAIL_REGULAR_EXPRESSION "test cases: +0 \\|")
    endif()
endif()
