# The OpenGL ES backend of engine_rhi (plan F10 Tasks 7 and 8), added by engine/rhi/CMakeLists.txt when ENG_RHI_GLES is ON.
target_sources(engine_rhi PRIVATE
    GlesDevice.h
    GlesDevice.cpp)
target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_GLES=1)
