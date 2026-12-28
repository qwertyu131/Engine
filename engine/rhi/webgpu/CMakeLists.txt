# The WebGPU backend of engine_rhi (plan F10 Tasks 9 and 10), added by engine/rhi/CMakeLists.txt when ENG_RHI_WEBGPU is ON.
target_sources(engine_rhi PRIVATE
    WebGpuDevice.h
    WebGpuDevice.cpp)
target_compile_definitions(engine_rhi PUBLIC ENG_RHI_HAS_WEBGPU=1)
