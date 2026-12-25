#pragma once
// glTF 2.0 loader (plan F3 Task 2): .gltf (external / data-URI buffers and images) and .glb -> ModelData.
//
// Errors (Result error, exit code 2, never a crash, hang or out-of-bounds read; Review Focus 1):
//   - unreadable / truncated / malformed files, a bad GLB container, invalid JSON;
//   - an accessor, buffer view, sparse index or vertex index out of range; counts and offsets are checked with
//     overflow-safe 64-bit arithmetic before anything is allocated;
//   - a data-URI that is not valid base64, an image that cannot be decoded;
//   - spec §7.2: an unknown extension in extensionsRequired -> "unsupported required extension <name>"; a known
//     later-phase one -> "<name> is supported from F<n>".
// Animations and skins (plan F4 Task 2, exit 2; the glTF-Validator rejects each): sampler input not SCALAR, input
// times negative or not strictly increasing, a non-finite input / output value, a channel output of the wrong type
// ("<path> output must be VEC3|VEC4|SCALAR") or element count ("output has <N> elements, expected <M>", M = keys x
// (CUBICSPLINE ? 3 : 1) x (weights ? morph targets of the node's mesh : 1)), a JOINTS_0 / 1 index (any weight) >=
// the skin's joint count, a KHR_animation_pointer pointer without a leading '/' or with a '~' escape other
// than ~0 / ~1. Channel targets come from the raw JSON target.path; a channel with neither a node nor a pointer is
// ignored (info).
// Material extensions, KHR_texture_transform, KHR_materials_variants, KHR_node_visibility, EXT_mesh_gpu_instancing
// (plan F6 Task 2, Materials.cpp): a value the pinned glTF-Validator rejects is exit 2 (a factor outside its schema
// range, ior in (0, 1), attenuationDistance <= 0, a texture / variant / material index out of range, a variant mapped
// twice in one primitive, an extension texture's TEXCOORD_n >= 4 the primitive lacks, a non-boolean visible); a value
// it accepts but that cannot render as written is a warning with a safe value (retroreflectionFactor outside [0, 1]
// clamped, iridescence thickness minimum > maximum, a texture-transform scale with a 0 component, a huge rotation
// reduced modulo 2 pi, instancing attributes of different counts or over r.Asset.MaxInstances: the first instances).
// Diagnostics (Warning / Info, Extensions.cpp): an unknown extension in extensionsUsed is a warning and ignored;
// a known later-phase one is parsed and ignored with an info message; caps exceeded (MaxTextureSize downscales,
// MaxVertices drops the primitive) are warnings.
#include "ModelData.h"
#include "core/JobSystem.h"
#include "core/Result.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace eng::asset {

struct LoadOptions {
    uint32_t maxTextureSize = 8192;      // r.Asset.MaxTextureSize: larger images are downscaled (warning)
    uint64_t maxVertices = 16u << 20;    // r.Asset.MaxVertices: a larger primitive is dropped (warning)
    uint64_t maxFileBytes = 2ull << 30;  // r.Asset.MaxFileBytes: a larger file (.gltf / .glb / .bin / image) is refused
    bool generateTangents = true;        // MikkTSpace for primitives with a normal map and no TANGENT
    // Plan F4 Task 2 caps (warnings, the asset still loads):
    uint64_t maxAnimationKeys = 1u << 20; // r.Asset.MaxAnimationKeys: a sampler with more keys is dropped with its channels
    uint32_t maxJoints = 4096;            // r.Asset.MaxJoints: a skin with more joints is ignored (nodes draw unskinned)
    uint32_t maxMorphTargets = 256;       // r.Asset.MaxMorphTargets: a primitive keeps its first targets
    // Plan F6 Task 2 (Review Focus 1): r.Asset.MaxInstances: an EXT_mesh_gpu_instancing node keeps its first N instances.
    uint32_t maxInstances = 65536;
    // Plan F6b Task 1: r.Asset.MaxSplats: a KHR_gaussian_splatting primitive keeps its first N splats.
    uint32_t maxSplats = 4194304;
    // Plan F7 Task 7: null = not cancellable. Checked after the files are read and between images, primitives and
    // animations; a cancelled load returns Error{2, "load cancelled"}.
    const jobs::CancelToken* cancel = nullptr;
};

struct Diagnostic {
    enum Level { Info, Warning } level;
    std::string message;
};

// `diags` may be null. Errors have exitCode 2.
Result<ModelData> loadGltf(const std::filesystem::path& path, const LoadOptions& options, std::vector<Diagnostic>* diags);

// r.Asset.MaxTextureSize / r.Asset.MaxVertices / r.Asset.MaxFileBytes / r.Asset.MaxAnimationKeys / r.Asset.MaxJoints /
// r.Asset.MaxMorphTargets / r.Asset.MaxInstances / r.Asset.MaxSplats (registered on first use, CVarFlags::None).
// MaxFileBytes is in MiB (an int cvar). The facade (Task 4) passes this to loadGltf.
LoadOptions loadOptionsFromCVars();

} // namespace eng::asset
