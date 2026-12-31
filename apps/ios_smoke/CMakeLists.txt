# ios_smoke (plan F13 Task 10): the engine in an app for iPhone and iPad. It renders a bundled model through the public facade
# into a CAMetalLayer, checks pixels at several sizes and ends. Not signed; see scripts/ci/build_ios.sh.
set(ENG_IOS_SMOKE_MODEL "${PROJECT_SOURCE_DIR}/tests/assets/glTF-Sample-Assets/Models/BoxTextured/glTF-Binary/BoxTextured.glb"
    CACHE FILEPATH "The .glb that ios_smoke bundles; its colour checks are for BoxTextured")
if(NOT EXISTS "${ENG_IOS_SMOKE_MODEL}")
    message(FATAL_ERROR "ios_smoke: ${ENG_IOS_SMOKE_MODEL} is missing (python3 scripts/fetch_assets.py --only sample-assets)")
endif()

set(common "${PROJECT_SOURCE_DIR}/apps/common")
add_executable(ios_smoke MACOSX_BUNDLE main.mm "${common}/MetalValidation.h" "${common}/MetalValidation.mm")
target_include_directories(ios_smoke PRIVATE "${common}")
target_link_libraries(ios_smoke PRIVATE engine::facade "-framework UIKit" "-framework QuartzCore" "-framework Metal"
    "-framework Foundation")
target_compile_options(ios_smoke PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(ENG_AUDIO) # plan F17 Task 12: it is linked and answers; the app opens no device
    target_link_libraries(ios_smoke PRIVATE engine::audio)
    target_compile_definitions(ios_smoke PRIVATE ENG_SMOKE_AUDIO=1)
endif()
set_target_properties(ios_smoke PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/ios_smoke" # <config>/ios_smoke.app
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER org.example.engine.ios-smoke
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER org.example.engine.ios-smoke
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2") # iPhone and iPad

add_dependencies(ios_smoke shaders)
add_custom_command(TARGET ios_smoke POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy "${ENG_SHADER_LIB_DIR}/msl.shaderpack" "$<TARGET_BUNDLE_CONTENT_DIR:ios_smoke>/msl.shaderpack"
    COMMAND "${CMAKE_COMMAND}" -E copy "${ENG_IOS_SMOKE_MODEL}" "$<TARGET_BUNDLE_CONTENT_DIR:ios_smoke>/scene.glb"
    VERBATIM)
