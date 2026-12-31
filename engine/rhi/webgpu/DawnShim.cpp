// eng_webgpu_dawn.dll: Dawn as a DLL with a C interface (CMakeLists.txt). Dawn's C++ types stay inside this file.
#include "DawnShim.h"

#include <dawn/native/DawnNative.h>

#include <windows.h>

#include <string>
#include <string_view>

// Dawn opens dxcompiler.dll (every shader) and d3dcompiler_47.dll (an adapter without shader model 6) only in the directories
// that it is given: without them requestDevice fails with "DynamicLib.Open: dxcompiler.dll Windows Error: 87".
WGPUInstance engDawnCreateInstance(const WGPUInstanceDescriptor* descriptor) {
    char system[MAX_PATH] = {};
    std::string systemDir(system, GetSystemDirectoryA(system, MAX_PATH));
    systemDir += '\\';
    std::string_view paths[] = {ENG_DAWN_DXC_DIR, systemDir};
    dawn::native::DawnInstanceDescriptor dawnDesc;
    dawnDesc.additionalRuntimeSearchPaths = paths;
    WGPUInstanceDescriptor desc = *descriptor;
    dawnDesc.nextInChain = reinterpret_cast<const wgpu::ChainedStruct*>(desc.nextInChain);
    desc.nextInChain = reinterpret_cast<WGPUChainedStruct*>(static_cast<wgpu::ChainedStruct*>(&dawnDesc));
    return wgpuCreateInstance(&desc);
}
