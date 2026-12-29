#pragma once
// generateMips and the blit of a swapchain on WebGPU (plan F10 Task 10): the shaders of the D3D12 backend
// (d3d12/mip_downsample.hlsl) in WGSL. One level from the previous one, one layer per draw. A bilinear sample at the centre of
// the target texel is the exact 2 x 2 box average for even source sizes, and the texel itself for equal sizes.

namespace eng::rhi::webgpu {

inline constexpr char kMipWgsl[] = R"(
@group(0) @binding(0) var sourceLevel : texture_2d<f32>; // one mip, one layer
@group(0) @binding(1) var linearClamp : sampler;

struct VSOutput {
  @builtin(position) position : vec4<f32>,
  @location(0) uv : vec2<f32>,
}

@vertex fn VSMain(@builtin(vertex_index) vertexId : u32) -> VSOutput {
  var o : VSOutput;
  o.uv = vec2<f32>(f32((vertexId << 1u) & 2u), f32(vertexId & 2u)); // (0, 0), (2, 0), (0, 2)
  o.position = vec4<f32>(o.uv * vec2<f32>(2.0, -2.0) + vec2<f32>(-1.0, 1.0), 0.0, 1.0);
  return o;
}

@fragment fn PSMain(input : VSOutput) -> @location(0) vec4<f32> {
  return textureSampleLevel(sourceLevel, linearClamp, input.uv, 0.0);
}
)";

} // namespace eng::rhi::webgpu
