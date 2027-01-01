# The OpenGL ES backend of engine_rhi (plan F10 Tasks 7 and 8), added by engine/rhi/CMakeLists.txt when ENG_RHI_GLES is ON.
target_sources(engine_rhi PRIVATE
    GlesContext.h
    GlesContextEgl.h
    GlesProcs.h
    GlesProcs.cpp
    GlesCommon.h
    GlesTesting.h
    GlesDevice.h
    GlesDevice.cpp
    GlesResources.cpp
    GlesPipeline.cpp
    GlesBindGroups.cpp
    GlesCommandList.cpp
    GlesCompute.cpp
    GlesQueries.cpp
    GlesSwapchain.cpp
    GlesDebug.cpp)
# The one platform-specific file: the context.
if(EMSCRIPTEN)
    target_sources(engine_rhi PRIVATE GlesContextWeb.cpp)
    target_link_options(engine_rhi INTERFACE -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sGL_ENABLE_GET_PROC_ADDRESS=1)
elseif(ANDROID)
    target_sources(engine_rhi PRIVATE GlesContextEgl.cpp)
    target_link_libraries(engine_rhi PRIVATE EGL GLESv3 nativewindow) # of the system
else()
    target_sources(engine_rhi PRIVATE GlesContextWgl.cpp)
    target_link_libraries(engine_rhi PRIVATE opengl32 gdi32 user32)
endif()
# Khronos headers (third_party/khronos/README.md); the functions are loaded at run time.
target_include_directories(engine_rhi SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/khronos")
target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_GLES=1)
