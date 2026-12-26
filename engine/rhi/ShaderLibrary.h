#pragma once
// Loose shaderc outputs as written by the `shaders` build step (scripts/compile_shaders.py --library,
// plan F2 Task 2), or (plan F5 Task 4) the packed <dir>/<target>.shaderpack (ShaderPack.h, scripts/pack_shaders.py).
//
//   <dir>/<shader>/<target>/<key>/<shader>.<entry>.<target>.<ext>      (spirv: .spv, dxbc: .dxbc, dxil: .dxil)
//   <dir>/<shader>/<target>/<key>/<shader>.<entry>.<target>.refl.json
//
// target = spirv (Backend::Vulkan), dxbc (Backend::D3D11) or dxil (Backend::D3D12); key = permutation key, e.g.
// T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0 (pbr since plan F6 Task 4), or "default" for a shader without permutations. Paths are UTF-8 safe.
#include "Types.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace eng::rhi {

// The shader target of a backend (plan F7 Task 1): the only place that maps one to the other. name = the directory and
// .shaderpack stem, extension = the blob file's, packId = the .shaderpack header's target field (scripts/pack_shaders.py
// TARGETS).
struct ShaderTarget {
    std::string_view name, extension;
    uint32_t packId;
};
const ShaderTarget& shaderTarget(Backend backend); // spirv/spv/0, dxbc/dxbc/1, dxil/dxil/2
std::optional<Backend> backendOfShaderTarget(std::string_view name);

class ShaderLibrary {
public:
    // Plan F5 Task 4: when <dir>/<target>.shaderpack exists it is used (opened once per file and cached; reopened when
    // its size or time changes): an entry it lacks is Error{2, "shader not found: <pack path>: <shader>.<entry> <key>"},
    // and a pack that fails to open is its Error{2} (never a silent fallback to loose files). Otherwise the loose files:
    // Error{2, "shader not found: <path>"} if the blob or its reflection is missing;
    // Error{2, "invalid shader reflection <path>: ..."} if the JSON does not match the schema.
    static Result<ShaderBlob> load(const std::filesystem::path& dir, std::string_view shader, std::string_view entry,
                                   Backend backend, std::string_view key);

    static std::string targetName(Backend backend); // shaderTarget(backend).name
    static std::filesystem::path blobPath(const std::filesystem::path& dir, std::string_view shader,
                                          std::string_view entry, Backend backend, std::string_view key);
};

// The reflection JSON of shaderc (<shader>.<entry>.<target>.refl.json) for `entry`: Error{2, "invalid shader reflection
// <where>: ..."} when it does not match the schema or names another entry. Shared by the loose files and ShaderPack.
Result<ShaderReflection> parseShaderReflection(std::span<const uint8_t> json, std::string_view entry,
                                               std::string_view where);

// UTF-8 <-> path (never path::string(): the Windows ANSI codepage mangles non-ASCII paths).
std::filesystem::path pathFromUtf8(std::string_view utf8);
std::string pathToUtf8(const std::filesystem::path& p);

} // namespace eng::rhi
