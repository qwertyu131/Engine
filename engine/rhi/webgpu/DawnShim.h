#pragma once
// The one addition of eng_webgpu_dawn.dll to the C API of Dawn (engine/rhi/webgpu/CMakeLists.txt): wgpuCreateInstance with the
// directories in which Dawn finds the DirectX compilers. webgpu.h has no such field.
#include <webgpu/webgpu.h>

extern "C" WGPUInstance engDawnCreateInstance(const WGPUInstanceDescriptor* descriptor);
