#pragma once
// Reflection of a compiled shader, one JSON schema for all targets (plan F1 Task 2/3):
// {"stage","entry","target","resources":[{"name","kind","space","index","arraySize","sizeBytes"?,
//   "targetBinding":{...}}],"vertexInputs":[{"location","semantic","format"}],"pushConstants":null}
#include "Targets.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace eng::sc {

// GLSL ES (plan F10): a combined sampler uniform and its texture unit.
struct GlslUnit {
    std::string uniform; // name in the text; "<name>[<i>]" for an element of an array
    std::string sampler; // HLSL name; empty: the texture is read without one (Load)
    uint32_t unit = 0;   // dense per stage
};

struct Resource {
    std::string name;
    std::string kind; // cbuffer | texture | sampler | storage_ro | storage_rw
    uint32_t space = 0;
    uint32_t index = 0;
    uint32_t arraySize = 1; // 0 = unbounded
    bool isArray = false;   // declared as an array, also of one element
    std::optional<uint32_t> sizeBytes;
    uint32_t spirvId = 0; // variable id in the SPIR-V module it was reflected from
    bool image = false;   // storage_rw: RWTexture (storage image) rather than a RWStructuredBuffer
    nlohmann::json targetBinding = nlohmann::json::object();
    // GLSL ES targets only (plan F10 Task 3), see toJson.
    std::vector<GlslUnit> glslUnits;   // texture: one entry per unit that reads it
    std::optional<uint32_t> glslBlock; // cbuffer, storage_ro, storage_rw
    // Web targets only (plan F10 Task 4), see reflectSampling and toJson.
    std::string dim;                  // texture: 2d | cube; empty: another dimension
    std::string sample;               // texture: float | unfilterable-float | uint; empty: another or an unknown type
    std::string userType;             // texture: the HLSL type as DXC records it, e.g. texture2d:<float4>
    std::optional<bool> nonFiltering; // sampler: every texture that it reads is unfilterable
    bool comparison = false;          // sampler: a comparison sampler (SampleCmp, GatherCmp); not in the JSON
};

struct VertexInput {
    uint32_t location = 0;
    std::string semantic; // HLSL semantic, e.g. POSITION, TEXCOORD0
    std::string format;   // float32x3, sint32x4, ...
};

struct Reflection {
    std::vector<Resource> resources; // sorted by (space, index, name)
    std::vector<VertexInput> vertexInputs;
    uint32_t renderTargets = 0; // fragment stage: highest SV_Target location + 1
    std::array<uint32_t, 3> numthreads{}; // compute stage
};

// D3D register class of a resource kind: b (cbuffer), t (texture, storage_ro), s (sampler), u (storage_rw).
char registerClass(const std::string& kind);

// Reflects a DXC SPIR-V module (set = HLSL space, binding = HLSL register index).
// `semantics` (optional): the same entry compiled with -fspv-reflect; provides the HLSL semantics of
// the vertex inputs.
std::expected<Reflection, std::string> reflectSpirv(const std::vector<uint32_t>& spirv, Stage stage,
                                                    const std::vector<uint32_t>* semantics);

// The unfilterable texture and the filterable one that one sampler reads: no bind group layout of WebGPU allows both.
struct SamplerConflict {
    std::string sampler, unfilterable, filterable;
};

// How the textures and samplers are bound (plan F10 Task 4): fills dim, sample, userType, nonFiltering and comparison. `spirv` is the
// module that `r` was reflected from. SPIR-V has no component count of a texture, so `userTypes` is the same entry compiled
// with -fspv-reflect. A float texture with one channel (depth, SSAO) is unfilterable, one with more is filterable.
// Returns the first conflict in resource order; its sampler has nonFiltering = false.
std::expected<std::optional<SamplerConflict>, std::string>
reflectSampling(Reflection& r, const std::vector<uint32_t>& spirv, const std::vector<uint32_t>& userTypes);

// D3D11 (SM5 has no register spaces): per register class, the reflected resources sorted by
// (space, index) get slots 0..n-1. `extra` are further declared registers (unused ones; only the direct
// FXC path sees them); they get the slots after the reflected ones. Pixel-shader UAVs share the slot
// range of the render targets (D3D11 OMSetRenderTargetsAndUnorderedAccessViews), so `u` slots of a
// fragment shader start at r.renderTargets.
using RegisterKey = std::tuple<char, uint32_t, uint32_t>; // class, space, index
std::map<RegisterKey, uint32_t> d3d11FlatRegisters(const Reflection& r, const std::vector<RegisterKey>& extra = {});

// Every register(<c><i>[, space<S>]) declared in preprocessed HLSL, in source order (duplicates kept).
std::vector<RegisterKey> declaredRegisters(const std::string& preprocessedHlsl);

// Binding convention (plan F1 Global Constraints): within one space the index is unique across
// b/t/s/u, because Vulkan/WGSL bind (set = space, binding = index).
// Checks the declared registers (all of them, also the ones this entry does not use) plus the ranges of
// reflected resource arrays. Error: "binding collision in space<S>: <c><i> and <c><j>".
std::expected<void, std::string> checkBindingConvention(const Reflection& r, const std::vector<RegisterKey>& declared);

// Binding convention: every resource the entry uses is declared with an explicit register(). DXC would
// otherwise assign one silently (and a plain cbuffer / loose global gets b0 in space0). Checked on the
// DXC-preprocessed source: the reflected name must be declared as `<name>[...] : register(`. Error:
// "resource <name> has no explicit register() (binding convention)".
std::expected<void, std::string> checkExplicitRegisters(const Reflection& r, const std::string& preprocessedHlsl);

// Pixel shaders also get "renderTargets"; Compiler adds "dxbcPath" (cross | direct) and "shaderModel"
// ("4_0" for TIER=0, else "5_0"; plan F2 Task 7) for the dxbc target.
// GLSL ES targets (plan F10 Task 3): textures get "glslUnits":[{"uniform","sampler","unit"}], the others "glslBlock":
//   cbuffer        number among the uniform blocks of this stage; the text has no binding. The backend numbers the blocks of
//                  the linked program (block name "type_<name>") and calls glUniformBlockBinding
//   storage block  the binding in the text: fragment 0..2, vertex 3..7, compute from 0
//   storage image  the image unit in the text, from 0; compute shaders only
// The msl target of a compute shader has "numthreads":[x,y,z] (plan F13 Task 6): Metal wants the thread group size at every
// dispatch. The other targets do not record it, so their files stay as they were.
// Web targets (GLSL ES and WGSL, plan F10 Task 4): textures get "dim":"2d"|"cube" and
// "sample":"float"|"unfilterable-float"|"uint", samplers "nonFiltering":bool. WGSL textures always have both fields; on the
// GLSL ES targets a type without a word has no field.
nlohmann::json toJson(const Reflection& r, Stage stage, const std::string& entry, Target target);

} // namespace eng::sc
