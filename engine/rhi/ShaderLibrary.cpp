#include "ShaderLibrary.h"

#include "ShaderPack.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace eng::rhi {

fs::path pathFromUtf8(std::string_view utf8) {
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string pathToUtf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

namespace {

constexpr ShaderTarget kShaderTargets[] = {
    {"spirv", "spv", 0, Backend::Vulkan},      {"dxbc", "dxbc", 1, Backend::D3D11},
    {"dxil", "dxil", 2, Backend::D3D12},       {"wgsl", "wgsl", 3, Backend::WebGPU},
    {"glsl-es300", "glsl", 4, Backend::GLES}, {"glsl-es320", "glsl", 5, Backend::GLES},
    {"msl", "metallib", 6, Backend::Metal}};
constexpr ShaderTarget kGlesWithoutTier = {"", "", UINT32_MAX, Backend::GLES};

} // namespace

std::span<const ShaderTarget> shaderTargets() {
    return kShaderTargets;
}

const ShaderTarget& shaderTarget(Backend backend, int tier) {
    return backend == Backend::GLES ? kShaderTargets[tier <= 0 ? 4 : 5] : shaderTarget(backend);
}

const ShaderTarget& shaderTarget(Backend backend) {
    switch (backend) {
    case Backend::Vulkan: return kShaderTargets[0];
    case Backend::D3D11: return kShaderTargets[1];
    case Backend::D3D12: return kShaderTargets[2];
    case Backend::GLES: return kGlesWithoutTier;
    case Backend::WebGPU: return kShaderTargets[3];
    case Backend::Metal: return kShaderTargets[6];
    }
    return kShaderTargets[0];
}

std::optional<Backend> backendOfShaderTarget(std::string_view name) {
    for (const ShaderTarget& t : kShaderTargets) {
        if (t.name == name) {
            return t.backend;
        }
    }
    return std::nullopt;
}

std::string tierKey(const DeviceCaps& caps, std::string_view key) {
    return std::string(key) + (caps.tier == 0 ? "-t0" : "");
}

std::string singleBuildKey(const DeviceCaps& caps, std::string_view key) {
    return caps.backend == Backend::GLES ? tierKey(caps, key) : std::string(key);
}

std::string ShaderLibrary::targetName(Backend backend) {
    return std::string(shaderTarget(backend).name);
}

fs::path ShaderLibrary::blobPath(const fs::path& dir, std::string_view shader, std::string_view entry,
                                 const ShaderTarget& target, std::string_view key) {
    const std::string name(target.name);
    return dir / pathFromUtf8(shader) / pathFromUtf8(name) / pathFromUtf8(key) /
           pathFromUtf8(std::string(shader) + "." + std::string(entry) + "." + name + "." + std::string(target.extension));
}

fs::path ShaderLibrary::blobPath(const fs::path& dir, std::string_view shader, std::string_view entry, Backend backend,
                                 std::string_view key) {
    return blobPath(dir, shader, entry, shaderTarget(backend), key);
}

namespace {

std::expected<std::vector<uint8_t>, Error> readAll(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) {
        return std::unexpected(Error{kExitUsage, "shader not found: " + pathToUtf8(p)});
    }
    std::ifstream in(p, std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        return std::unexpected(Error{kExitUsage, "cannot read shader " + pathToUtf8(p)});
    }
    return bytes;
}

ShaderStage stageOf(const std::string& s) {
    return s == "vs" ? ShaderStage::Vertex : s == "fs" ? ShaderStage::Fragment : ShaderStage::Compute;
}

// The value of an optional reflection member (RhiTypes.h ReflectedResource); an unknown word throws.
template <typename E, size_t N>
E enumOf(const nlohmann::json& resource, const char* field, const std::pair<const char*, E> (&words)[N], E absent) {
    const auto it = resource.find(field);
    if (it == resource.end()) {
        return absent;
    }
    const std::string word = it->get<std::string>();
    for (const auto& [name, value] : words) {
        if (word == name) {
            return value;
        }
    }
    throw std::runtime_error(std::string("unknown ") + field + " '" + word + "'");
}

// Plan F5 Task 4: one open ShaderPack per file, reopened when its size or write time changes.
Result<std::shared_ptr<const ShaderPack>> cachedPack(const fs::path& path) {
    struct Entry {
        uintmax_t size = 0;
        fs::file_time_type time;
        std::shared_ptr<const ShaderPack> pack;
    };
    static std::mutex mutex;
    static std::map<fs::path, Entry> cache;
    std::error_code ec1, ec2;
    const uintmax_t size = fs::file_size(path, ec1);
    const fs::file_time_type time = fs::last_write_time(path, ec2);
    std::lock_guard lock(mutex);
    if (auto it = cache.find(path); it != cache.end() && !ec1 && !ec2 && it->second.size == size &&
                                    it->second.time == time) {
        return it->second.pack;
    }
    cache.erase(path);
    auto pack = ShaderPack::open(path);
    if (!pack) {
        return std::unexpected(pack.error());
    }
    auto shared = std::make_shared<const ShaderPack>(std::move(*pack));
    if (!ec1 && !ec2) {
        cache[path] = Entry{size, time, shared};
    }
    return shared;
}

} // namespace

Result<ShaderReflection> parseShaderReflection(std::span<const uint8_t> json, std::string_view entry,
                                               std::string_view where) {
    ShaderReflection r;
    try {
        const nlohmann::json j = nlohmann::json::parse(json.begin(), json.end());
        r.stage = stageOf(j.at("stage").get<std::string>());
        r.entry = j.at("entry").get<std::string>();
        r.target = j.at("target").get<std::string>();
        r.dxbcPath = j.value("dxbcPath", std::string());
        r.shaderModel = j.value("shaderModel", std::string());
        r.renderTargets = j.value("renderTargets", 0u);
        if (const auto n = j.find("numthreads"); n != j.end()) {
            if (!n->is_array() || n->size() != 3) {
                throw std::runtime_error("numthreads is not an array of 3");
            }
            r.numthreads = n->get<std::array<uint32_t, 3>>();
        }
        for (const auto& jr : j.at("resources")) {
            ReflectedResource x;
            x.name = jr.at("name").get<std::string>();
            x.kind = jr.at("kind").get<std::string>();
            x.space = jr.at("space").get<uint32_t>();
            x.index = jr.at("index").get<uint32_t>();
            x.arraySize = jr.at("arraySize").get<uint32_t>();
            x.sizeBytes = jr.value("sizeBytes", 0u);
            const auto& tb = jr.at("targetBinding");
            if (tb.contains("set")) {
                x.set = tb.at("set").get<uint32_t>();
                x.binding = tb.at("binding").get<uint32_t>();
            }
            if (tb.contains("register")) {
                const std::string reg = tb.at("register").get<std::string>();
                if (reg.size() < 2) {
                    throw std::runtime_error("bad register '" + reg + "'");
                }
                x.registerClass = reg[0];
                x.registerSlot = static_cast<uint32_t>(std::stoul(reg.substr(1)));
            }
            x.mslIndex = tb.value("mslIndex", 0u);
            x.dim = enumOf(jr, "dim", {std::pair{"2d", TextureDim::Tex2D}, std::pair{"cube", TextureDim::Cube}},
                           TextureDim::Unknown);
            x.sample = enumOf(jr, "sample",
                              {std::pair{"float", TextureSample::Float},
                               std::pair{"unfilterable-float", TextureSample::UnfilterableFloat},
                               std::pair{"uint", TextureSample::Uint}},
                              TextureSample::Unknown);
            x.nonFiltering = jr.value("nonFiltering", false);
            x.glslBlock = jr.value("glslBlock", -1);
            if (const auto units = jr.find("glslUnits"); units != jr.end()) {
                if (!units->is_array()) {
                    throw std::runtime_error("glslUnits is not an array");
                }
                for (const auto& ju : *units) {
                    x.glslUnits.push_back({ju.at("uniform").get<std::string>(), ju.at("sampler").get<std::string>(),
                                           ju.at("unit").get<uint32_t>()});
                }
            }
            r.resources.push_back(std::move(x));
        }
        for (const auto& jv : j.at("vertexInputs")) {
            r.vertexInputs.push_back({jv.at("location").get<uint32_t>(), jv.at("semantic").get<std::string>(),
                                      jv.at("format").get<std::string>()});
        }
        if (r.entry != entry) {
            throw std::runtime_error("entry is '" + r.entry + "'");
        }
    } catch (const std::exception& e) {
        return std::unexpected(Error{kExitUsage, "invalid shader reflection " + std::string(where) + ": " + e.what()});
    }
    return r;
}

namespace {

Result<ShaderBlob> loadTarget(const fs::path& dir, std::string_view shader, std::string_view entry,
                              const ShaderTarget& target, std::string_view key) {
    // Plan F5 Task 4: <dir>/<target>.shaderpack wins when present; an invalid pack is an error, never a fallback.
    const fs::path packPath = dir / pathFromUtf8(std::string(target.name) + ".shaderpack");
    std::error_code packEc;
    if (fs::exists(packPath, packEc)) {
        auto pack = cachedPack(packPath);
        if (!pack) {
            return std::unexpected(pack.error());
        }
        if ((*pack)->target() != target.name) {
            return std::unexpected(Error{kExitUsage, pathToUtf8(packPath) + ": holds the target " +
                                                         std::string((*pack)->target()) + ", the " +
                                                         toString(target.backend) + " backend needs " +
                                                         std::string(target.name)});
        }
        if (!(*pack)->entryBytes(shader, entry, key)) {
            return std::unexpected(Error{kExitUsage, "shader not found: " + pathToUtf8(packPath) + ": " +
                                                         std::string(shader) + "." + std::string(entry) + " " +
                                                         std::string(key)});
        }
        return (*pack)->find(shader, entry, key);
    }
    const fs::path blob = ShaderLibrary::blobPath(dir, shader, entry, target, key);
    fs::path reflPath = blob;
    reflPath.replace_extension(".refl.json");
    auto code = readAll(blob);
    if (!code) {
        return std::unexpected(code.error());
    }
    auto reflBytes = readAll(reflPath);
    if (!reflBytes) {
        return std::unexpected(reflBytes.error());
    }
    auto refl = parseShaderReflection(*reflBytes, entry, pathToUtf8(reflPath));
    if (!refl) {
        return std::unexpected(refl.error());
    }
    ShaderBlob out;
    out.backend = target.backend;
    out.entry = std::string(entry);
    out.code = std::move(*code);
    out.reflection = std::move(*refl);
    out.stage = out.reflection.stage;
    return out;
}

} // namespace

Result<ShaderBlob> ShaderLibrary::load(const fs::path& dir, std::string_view shader, std::string_view entry,
                                       const DeviceCaps& caps, std::string_view key) {
    return loadTarget(dir, shader, entry, shaderTarget(caps.backend, caps.tier), key);
}

Result<ShaderBlob> ShaderLibrary::load(const fs::path& dir, std::string_view shader, std::string_view entry,
                                       Backend backend, std::string_view key) {
    if (backend == Backend::GLES) {
        return std::unexpected(Error{kExitUsage, "gles: the shader target depends on the tier"});
    }
    return loadTarget(dir, shader, entry, shaderTarget(backend), key);
}

} // namespace eng::rhi
