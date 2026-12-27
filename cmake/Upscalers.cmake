# Optional upscaler SDKs (plan F9 Task 1; docs/upscaler-sdks.md): AMD FSR SDK, NVIDIA DLSS, Intel XeSS. Windows only.
#
# Options ENG_UPSCALE_FSR, ENG_UPSCALE_DLSS, ENG_UPSCALE_XESS:
#   AUTO  on when scripts/fetch_upscaler_sdks.py --verify accepts the fetched files (only the preset win-msvc-sdk sets it)
#   ON    the configure fails without them
#   OFF   the files are not even looked at (default, so that a fetch never changes an existing build directory)
# Configure again after a fetch.
#
# Contract for the users: the interface target eng_sdk_<fsr|dlss|xess> exists exactly when that SDK is on, so ask with
# if(TARGET eng_sdk_dlss). It carries the include directories and, for DLSS, the import library of the configuration (built
# for the dynamic C runtime). Its property ENG_DLLS lists the DLLs that belong next to the executable.
# eng_copy_upscaler_dlls(<target>) copies them there after each link; call it in the directory that defines the target. It
# does nothing without an SDK. No DLL is installed or packaged.

if(NOT DEFINED ENG_UPSCALER_SDK_ROOT)
    set(ENG_UPSCALER_SDK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/tools/upscalers")
endif()
if(NOT DEFINED ENG_UPSCALER_SDK_LOCK)
    set(ENG_UPSCALER_SDK_LOCK "${CMAKE_CURRENT_LIST_DIR}/../scripts/upscaler_sdks.lock.json")
endif()
cmake_path(NORMAL_PATH ENG_UPSCALER_SDK_ROOT)
set(ENG_UPSCALER_SDK_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/../scripts/fetch_upscaler_sdks.py")

# <sdk>: ON, "not fetched" or "not verified" in `out_state`, what the script says in `out_text`.
function(eng_check_upscaler_sdk sdk out_state out_text)
    set(${out_text} "${sdk}: not fetched" PARENT_SCOPE)
    set(${out_state} "not fetched" PARENT_SCOPE)
    if(NOT WIN32 OR NOT IS_DIRECTORY "${ENG_UPSCALER_SDK_ROOT}/${sdk}")
        return()
    endif()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${ENG_UPSCALER_SDK_SCRIPT}" --verify --sdk ${sdk}
                            --root "${ENG_UPSCALER_SDK_ROOT}" --lock "${ENG_UPSCALER_SDK_LOCK}"
                    RESULT_VARIABLE result OUTPUT_VARIABLE text ERROR_VARIABLE text)
    string(STRIP "${text}" text)
    set(${out_text} "${text}" PARENT_SCOPE)
    if(result EQUAL 0)
        set(${out_state} "ON" PARENT_SCOPE)
    elseif(NOT text STREQUAL "${sdk}: not fetched")
        set(${out_state} "not verified" PARENT_SCOPE)
    endif()
endfunction()

function(eng_upscaler_sdks)
    file(READ "${ENG_UPSCALER_SDK_LOCK}" lock)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ENG_UPSCALER_SDK_LOCK}")
    set(summary "")
    foreach(sdk IN ITEMS fsr dlss xess)
        string(TOUPPER "ENG_UPSCALE_${sdk}" option)
        set(${option} OFF CACHE STRING "Upscaler SDK ${sdk}: AUTO (on when fetched), ON, OFF")
        set_property(CACHE ${option} PROPERTY STRINGS AUTO ON OFF)
        string(TOUPPER "${${option}}" value)
        if(NOT value MATCHES "^(AUTO|ON|OFF)$")
            message(FATAL_ERROR "${option}=${${option}}: AUTO, ON or OFF is expected")
        endif()
        if(value STREQUAL "OFF")
            list(APPEND summary "${sdk} OFF")
            continue()
        endif()
        eng_check_upscaler_sdk(${sdk} state text)
        list(APPEND summary "${sdk} ${state}")
        if(state STREQUAL "ON")
            add_library(eng_sdk_${sdk} INTERFACE)
            continue()
        endif()
        if(value STREQUAL "ON")
            string(JSON licence GET "${lock}" ${sdk} licence)
            string(JSON licence_url GET "${lock}" ${sdk} licenceUrl)
            message(FATAL_ERROR "${option}=ON, but the SDK is not usable (${text}). Its licence is ${licence_url} and the "
                                "SDK is for Windows only. If you accept the licence, run:\n"
                                "  python scripts/fetch_upscaler_sdks.py --sdk ${sdk} --accept-license ${licence}")
        endif()
        if(state STREQUAL "not verified")
            message(WARNING "The upscaler SDK ${sdk} is left out: ${text}")
        endif()
    endforeach()
    list(JOIN summary ", " summary)
    message(STATUS "upscalers: ${summary}")

    set(root "${ENG_UPSCALER_SDK_ROOT}")
    if(TARGET eng_sdk_fsr)
        # The directories keep their upstream positions, so that relative includes between them resolve.
        target_include_directories(eng_sdk_fsr SYSTEM INTERFACE "${root}/fsr/include/api/include"
                                                                "${root}/fsr/include/upscalers/include")
        set_target_properties(eng_sdk_fsr PROPERTIES ENG_DLLS
            "${root}/fsr/bin/amd_fidelityfx_loader_dx12.dll;${root}/fsr/bin/amd_fidelityfx_upscaler_dx12.dll;${root}/fsr/bin/amd_fidelityfx_loader_vk.dll;${root}/fsr/bin/amd_fidelityfx_upscaler_vk.dll")
    endif()
    if(TARGET eng_sdk_dlss)
        target_include_directories(eng_sdk_dlss SYSTEM INTERFACE "${root}/dlss/include")
        target_link_libraries(eng_sdk_dlss INTERFACE
            "${root}/dlss/lib/nvsdk_ngx_d$<$<CONFIG:Debug>:_dbg>.lib")
        # The release DLL. The development DLL (--with-dev-dll) draws a watermark and is never copied.
        set_target_properties(eng_sdk_dlss PROPERTIES ENG_DLLS "${root}/dlss/bin/nvngx_dlss.dll")
    endif()
    if(TARGET eng_sdk_xess)
        target_include_directories(eng_sdk_xess SYSTEM INTERFACE "${root}/xess/include") # no import library: loaded at run time
        set_target_properties(eng_sdk_xess PROPERTIES ENG_DLLS "${root}/xess/bin/libxess.dll")
    endif()
endfunction()

eng_upscaler_sdks()

# Copies the DLLs of every SDK that is on next to the executable `target`; its property ENG_COPIED_DLLS lists them.
function(eng_copy_upscaler_dlls target)
    set(all "")
    foreach(sdk IN ITEMS fsr dlss xess)
        if(TARGET eng_sdk_${sdk})
            get_target_property(dlls eng_sdk_${sdk} ENG_DLLS)
            list(APPEND all ${dlls})
        endif()
    endforeach()
    set_target_properties(${target} PROPERTIES ENG_COPIED_DLLS "${all}")
    get_target_property(type ${target} TYPE)
    if(all AND type STREQUAL "EXECUTABLE")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${all} "$<TARGET_FILE_DIR:${target}>" VERBATIM)
    endif()
endfunction()
