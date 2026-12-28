// .shaderpack reader (plan F5 Task 4). See ShaderPack.h; scripts/pack_shaders.py writes the format.
#include "ShaderPack.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <span>
#include <system_error>

namespace eng::rhi {

namespace {

constexpr char kMagic[8] = {'E', 'N', 'G', 'S', 'P', 'A', 'C', 'K'};
constexpr uint32_t kVersion = 1;
constexpr size_t kHeaderSize = 32;
constexpr size_t kEntrySize = 48;
constexpr uint32_t kMaxEntries = 4096;
constexpr size_t kMaxName = 255;

uint32_t rd32(const std::vector<std::byte>& b, size_t at) {
    uint8_t v[4];
    std::memcpy(v, b.data() + at, 4);
    return uint32_t(v[0]) | uint32_t(v[1]) << 8 | uint32_t(v[2]) << 16 | uint32_t(v[3]) << 24;
}

uint64_t rd64(const std::vector<std::byte>& b, size_t at) {
    return uint64_t(rd32(b, at)) | uint64_t(rd32(b, at + 4)) << 32;
}

uint64_t fnv1a64(std::span<const std::byte> a, std::span<const std::byte> b) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (const std::span<const std::byte> s : {a, b}) {
        for (const std::byte c : s) {
            h ^= uint64_t(c);
            h *= 0x100000001B3ull;
        }
    }
    return h;
}

// [off, off + size) inside [0, limit), without overflow.
bool inside(uint64_t off, uint64_t size, uint64_t limit) {
    return off <= limit && size <= limit - off;
}

const ShaderTarget* targetOfPackId(uint32_t id) {
    const std::span<const ShaderTarget> targets = shaderTargets();
    return id < targets.size() ? &targets[id] : nullptr;
}

std::string knownTargets() {
    std::string s;
    for (const ShaderTarget& t : shaderTargets()) {
        s += std::format("{}{} {}", s.empty() ? "" : ", ", t.packId, t.name);
    }
    return s;
}

} // namespace

Result<ShaderPack> ShaderPack::open(const std::filesystem::path& path) {
    const std::string name = pathToUtf8(path);
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return std::unexpected(Error{kExitUsage, name + ": not a readable file"});
    }
    const uintmax_t size = std::filesystem::file_size(path, ec);
    if (ec) {
        return std::unexpected(Error{kExitUsage, name + ": cannot read the size: " + ec.message()});
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::unexpected(Error{kExitUsage, name + ": cannot open"});
    }
    std::vector<std::byte> bytes(static_cast<size_t>(size));
    if (size && !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) {
        return std::unexpected(Error{kExitUsage, name + ": cannot read"});
    }
    return fromBytes(std::move(bytes), name);
}

Result<ShaderPack> ShaderPack::fromBytes(std::vector<std::byte> bytes, std::string_view name) {
    const auto fail = [&](std::string reason) { return std::unexpected(Error{kExitUsage, std::format("{}: {}", name, reason)}); };
    const uint64_t n = bytes.size();
    if (n < kHeaderSize) {
        return fail(std::format("truncated header ({} bytes < {})", n, kHeaderSize));
    }
    if (std::memcmp(bytes.data(), kMagic, 8) != 0) {
        return fail("bad magic (not ENGSPACK)");
    }
    const uint32_t version = rd32(bytes, 8), count = rd32(bytes, 12), target = rd32(bytes, 16);
    const uint32_t stringTable = rd32(bytes, 20);
    const uint64_t fileSize = rd64(bytes, 24);
    if (version != kVersion) {
        return fail(std::format("unsupported version {} (expected {})", version, kVersion));
    }
    const ShaderTarget* const shaderTargetOfPack = targetOfPackId(target);
    if (!shaderTargetOfPack) {
        return fail(std::format("unknown target {} ({})", target, knownTargets()));
    }
    if (count > kMaxEntries) {
        return fail(std::format("entry count {} > {}", count, kMaxEntries));
    }
    if (fileSize != n) {
        return fail(std::format("file size {} != the header's {} (truncated or extended)", n, fileSize));
    }
    const uint64_t tableEnd = kHeaderSize + uint64_t(count) * kEntrySize;
    if (stringTable != tableEnd || !inside(0, tableEnd, n)) {
        return fail(std::format("string table offset {} past the end or not after the entry table ({})", stringTable,
                                tableEnd));
    }
    // The string table ends where the first entry's data starts.
    uint64_t stringEnd = n;
    struct Raw {
        uint32_t names[3];
        uint32_t stage;
        uint64_t blobOffset, blobSize, reflOffset;
        uint32_t reflSize;
    };
    std::vector<Raw> raw(count);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t at = kHeaderSize + size_t(i) * kEntrySize;
        Raw& r = raw[i];
        r.names[0] = rd32(bytes, at);
        r.names[1] = rd32(bytes, at + 4);
        r.names[2] = rd32(bytes, at + 8);
        r.stage = rd32(bytes, at + 12);
        r.blobOffset = rd64(bytes, at + 16);
        r.blobSize = rd64(bytes, at + 24);
        r.reflOffset = rd64(bytes, at + 32);
        r.reflSize = rd32(bytes, at + 40);
        if (rd32(bytes, at + 44) != 0) {
            return fail(std::format("entry {}: reserved field is not 0", i));
        }
        if (r.stage > 2) {
            return fail(std::format("entry {}: unknown stage {}", i, r.stage));
        }
        // blob, reflection (right after the blob), then the 8-byte checksum: all inside the file.
        if (!inside(r.blobOffset, r.blobSize, n) || r.reflOffset != r.blobOffset + r.blobSize ||
            !inside(r.reflOffset, uint64_t(r.reflSize) + 8, n)) {
            return fail(std::format("entry {}: blob / reflection offset or size past the end of the file ({} bytes)", i,
                                    n));
        }
        stringEnd = std::min(stringEnd, r.blobOffset);
    }
    if (stringEnd < stringTable) {
        return fail(std::format("entry data starts at {}, inside the header / entry table (overlap)", stringEnd));
    }
    // Entry data regions: sorted, they must not overlap.
    std::vector<std::pair<uint64_t, uint64_t>> regions;
    regions.reserve(count);
    for (const Raw& r : raw) {
        regions.emplace_back(r.blobOffset, r.reflOffset + r.reflSize + 8);
    }
    std::sort(regions.begin(), regions.end());
    for (size_t i = 1; i < regions.size(); ++i) {
        if (regions[i].first < regions[i - 1].second) {
            return fail(std::format("entry data regions overlap at offset {}", regions[i].first));
        }
    }
    const auto readName = [&](uint32_t i, uint32_t rel, std::string& out) -> Result<void> {
        const uint64_t at = uint64_t(stringTable) + rel;
        if (at >= stringEnd) {
            return std::unexpected(Error{kExitUsage, std::format("{}: entry {}: name offset {} past the end of the string "
                                                                 "table",
                                                                 name, i, rel)});
        }
        const auto* first = reinterpret_cast<const char*>(bytes.data() + at);
        const auto* last = reinterpret_cast<const char*>(bytes.data() + stringEnd);
        const char* nul = std::find(first, last, '\0');
        if (nul == last) {
            return std::unexpected(Error{kExitUsage, std::format("{}: entry {}: name at {} is not NUL-terminated", name, i,
                                                                 rel)});
        }
        if (size_t(nul - first) > kMaxName) {
            return std::unexpected(Error{kExitUsage, std::format("{}: entry {}: name at {} is longer than {} bytes", name,
                                                                 i, rel, kMaxName)});
        }
        if (nul == first) {
            return std::unexpected(Error{kExitUsage, std::format("{}: entry {}: empty name", name, i)});
        }
        out.assign(first, nul);
        return {};
    };
    ShaderPack pack;
    for (uint32_t i = 0; i < count; ++i) {
        const Raw& r = raw[i];
        std::string names[3];
        for (int k = 0; k < 3; ++k) {
            if (auto ok = readName(i, r.names[k], names[k]); !ok) {
                return std::unexpected(ok.error());
            }
        }
        const std::span<const std::byte> blob(bytes.data() + r.blobOffset, r.blobSize);
        const std::span<const std::byte> refl(bytes.data() + r.reflOffset, r.reflSize);
        if (rd64(bytes, size_t(r.reflOffset + r.reflSize)) != fnv1a64(blob, refl)) {
            return fail(std::format("entry {} ({}.{} {}): checksum mismatch", i, names[0], names[1], names[2]));
        }
        Index idx{static_cast<ShaderStage>(r.stage), r.blobOffset, r.blobSize, r.reflOffset, r.reflSize};
        auto key = std::make_tuple(names[0], names[1], names[2]);
        if (!pack.index_.emplace(std::move(key), idx).second) {
            return fail(std::format("duplicate entry {}.{} {}", names[0], names[1], names[2]));
        }
    }
    pack.bytes_ = std::move(bytes);
    pack.name_ = std::string(name);
    pack.target_ = shaderTargetOfPack;
    return pack;
}

Result<ShaderPack::EntryBytes> ShaderPack::entryBytes(std::string_view shader, std::string_view entry,
                                                      std::string_view key) const {
    const auto it = index_.find(std::make_tuple(std::string(shader), std::string(entry), std::string(key)));
    if (it == index_.end()) {
        return std::unexpected(Error{kExitUsage, std::format("not in pack: {}.{} {}", shader, entry, key)});
    }
    const Index& i = it->second;
    return EntryBytes{std::span<const std::byte>(bytes_.data() + i.blobOffset, i.blobSize),
                      std::span<const std::byte>(bytes_.data() + i.reflOffset, i.reflSize), i.stage};
}

Result<ShaderBlob> ShaderPack::find(std::string_view shader, std::string_view entry, std::string_view key) const {
    auto e = entryBytes(shader, entry, key);
    if (!e) {
        return std::unexpected(e.error());
    }
    auto refl = parseShaderReflection(
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(e->reflection.data()), e->reflection.size()), entry,
        std::format("{}: {}.{} {}", name_, shader, entry, key));
    if (!refl) {
        return std::unexpected(refl.error());
    }
    ShaderBlob out;
    out.backend = target_->backend;
    out.entry = std::string(entry);
    out.code.resize(e->blob.size());
    if (!e->blob.empty()) {
        std::memcpy(out.code.data(), e->blob.data(), e->blob.size());
    }
    out.reflection = std::move(*refl);
    out.stage = out.reflection.stage;
    return out;
}

std::string_view ShaderPack::target() const {
    return target_->name;
}

size_t ShaderPack::size() const {
    return index_.size();
}

} // namespace eng::rhi
