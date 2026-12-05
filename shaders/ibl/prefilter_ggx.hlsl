// GGX prefilter of one cube face / mip (plan F3 Task 5): glTF-Sample-Renderer v1.1.0 ibl_filtering.frag with
// u_distribution = cGGX, as iblSampler.cubeMapToGGX (ibl_sampler.js) runs it per level: roughness = level /
// (mipmapLevels - 1), u_sampleCount = ggxSampleCount, u_width = textureSize (the mip-0 edge at every level).
// Plan F6 Task 5: PSCharlie is the same pass as cubeMapToSheen runs it (u_distribution = cCharlie). The distribution is
// a compile-time constant per entry point, not the uniform: a run-time distribution changed the FXC / DXC code of the
// GGX path (measured on the GGX LUT: f06 CompareBaseColor.vulkan render hash), and every F3-F5 render depends on it.
// Port and constants: ibl_filtering.hlsli; CPU twin: engine/renderer/IblCpu.cpp.
#define IBL_FILTER_CUBE 1
#include "ibl_filtering.hlsli"

float4 PSMain(FullscreenOut input) : SV_Target0
{
    return filterMain(input.position, cGGX);
}

float4 PSCharlie(FullscreenOut input) : SV_Target0
{
    return filterMain(input.position, cCharlie);
}
