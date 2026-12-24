#pragma once
// CPU deformer (plan F4 Task 4): the T0 fallback for primitives the shader paths cannot draw exactly (Deform.h
// planDeform -> Cpu), and r.Deform.ForceCpu on any tier (parity tests). It computes, in mesh space, what the vertex
// stage of shaders/pbr/pbr.hlsl computes before the node's world matrix:
//   morph   (morph.hlsli)  position / normal / tangent.xyz / uv0 / uv1 / COLOR_0 += sum_t w_t * delta_t,
//                          then COLOR_0 clamped to [0, 1];
//   skin    (skin.hlsli)   S = sum of the 8 influences w_i * J[2 j_i] (identity when the weights sum to 0), N likewise
//                          with the joint normal matrices J[2 j_i + 1]; position = S * position, normal = N3 * normal,
//                          tangent.xyz = S3 * tangent.xyz (the SKIN0 shader then normalizes, as it does after skinning).
// The result is a PbrVertex stream drawn with the SKIN0 MORPH0 pipeline.
#include "GpuModel.h"
#include "asset/ModelData.h"
#include "scene/Math.h"

#include <span>

namespace eng::renderer {

// The undeformed stream-0 vertices of `prim` with the shader's defaults for missing attributes (GpuModel.h: NORMAL
// +Z for points / lines, TANGENT (1, 0, 0, 1), TEXCOORD 0, COLOR_0 white). out.size() == prim.vertexCount.
// `material` = the material the primitive is drawn with (its own or the selected variant's; nullptr = the default one):
// uv0 / uv1 are the UV sets it samples (uvStreams), and generated tangents follow its normal-texture UV set
// (asset::tangentsFor).
void baseVertices(const asset::Primitive& prim, std::span<PbrVertex> out, const asset::Material* material = nullptr);

// Morph then skin, as the shader. joints: SceneInstance layout ([2 j] joint matrix, [2 j + 1] joint normal matrix;
// empty = no skin); weights: one per morph target (missing = 0). out.size() == prim.vertexCount.
void deformCpu(const asset::Primitive& prim, std::span<const scene::Mat4> joints, std::span<const float> weights,
               std::span<PbrVertex> out, const asset::Material* material = nullptr);

} // namespace eng::renderer
