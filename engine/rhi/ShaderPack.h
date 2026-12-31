#pragma once
// Versioned offline shader pack (plan F5 Task 4, spec 5.4): one file per runtime target, written by
// scripts/pack_shaders.py from the loose library (ShaderLibrary.h layout) and read here with bounds checks.
//
// Format v1, little-endian (the pack_shaders.py docstring is the reference):
//   header (32)      "ENGSPACK", u32 version = 1, u32 entryCount (<= 4096), u32 target (0 spirv, 1 dxbc,
//                    2 dxil, 3 wgsl, 4 glsl-es300, 5 glsl-es320, 6 msl: ShaderLibrary.h shaderTargets()),
//                    u32 stringTableOffset (= 32 + 48 * entryCount), u64 fileSize (= the file's size)
//   entries (48 each) u32 shaderName, entryName, keyName (offsets from the string table start), u32 stage
//                    (0 vs, 1 fs, 2 cs), u64 blobOffset, u64 blobSize, u64 reflOffset (= blobOffset + blobSize),
//                    u32 reflSize, u32 reserved = 0
//   string table     NUL-terminated UTF-8 names (<= 255 bytes), up to the first entry's data
//   data             per entry: blob, reflection JSON, u64 FNV-1a 64 of blob + reflection; regions inside fileSize,
//                    never overlapping; (shader, entry, key) unique.
// Every violation (Review Focus 1: truncation, bad magic / version / target, an offset or size past the end,
// overlapping entries, a count over 4096, a name not NUL-terminated or over 255 bytes, a duplicate, a checksum
// mismatch, a non-zero reserved field) is Error{2, "<name>: <reason>"}; the file is read once into memory.
#include "ShaderLibrary.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace eng::rhi {

class ShaderPack {
public:
    static Result<ShaderPack> open(const std::filesystem::path& path);
    static Result<ShaderPack> fromBytes(std::vector<std::byte> bytes, std::string_view name);

    // Error{2, "not in pack: <shader>.<entry> <key>"} when absent; the reflection is parsed from the entry's JSON
    // (ShaderLibrary parseShaderReflection: Error{2, "invalid shader reflection ..."}).
    Result<ShaderBlob> find(std::string_view shader, std::string_view entry, std::string_view key) const;

    // The raw bytes of an entry (byte-equality checks against the loose library).
    struct EntryBytes {
        std::span<const std::byte> blob;
        std::span<const std::byte> reflection;
        ShaderStage stage = ShaderStage::Vertex;
    };
    Result<EntryBytes> entryBytes(std::string_view shader, std::string_view entry, std::string_view key) const;

    std::string_view target() const; // ShaderTarget::name of the header's target field
    size_t size() const;             // entries
    const std::string& name() const { return name_; }

private:
    struct Index {
        ShaderStage stage;
        uint64_t blobOffset, blobSize, reflOffset;
        uint32_t reflSize;
    };
    std::vector<std::byte> bytes_;
    std::string name_;
    const ShaderTarget* target_ = &shaderTarget(Backend::Vulkan); // of the header's target field; static storage
    std::map<std::tuple<std::string, std::string, std::string>, Index, std::less<>> index_;
};

} // namespace eng::rhi
