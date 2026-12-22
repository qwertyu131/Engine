#include "ShaderLibrary.h"

#include "ShaderPack.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <iterator>
#include <system_error>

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

constexpr ShaderTarget kShaderTargets[] = {{"spirv", "spv", 0}, {"dxbc", "dxbc", 1}, {"dxil", "dxil", 2}};
constexpr Backend kTargetBackends[] = {Backend::Vulkan, Backend::D3D11, Backend::D3D12};
static_assert(std::size(kShaderTargets) == std::size(kTargetBackends));

} // namespace

const ShaderTarget& shaderTarget(Backend backend) {
    switch (backend) {
    case Backend::Vulkan: return kShaderTargets[0];
    case Backend::D3D11: return kShaderTargets[1];
    case Backend::D3D12: return kShaderTargets[2];
    }
    return kShaderTargets[0];
}

std::optional<Backend> backendOfShaderTarget(std::string_view name) {
    for (const Backend b : kTargetBackends) {
        if (shaderTarget(b).name == name) {
            return b;
        }
    }
    return std::nullopt;
}

std::string ShaderLibrary::targetName(Backend backend) {
    return std::string(shaderTarget(backend).name);
}

fs::path ShaderLibrary::blobPath(const fs::path& dir, std::string_view shader, std::string_view entry, Backend backend,
                                 std::string_view key) {
    const std::string target = targetName(backend);
    const std::string ext(shaderTarget(backend).extension);
    return dir / pathFromUtf8(shader) / pathFromUtf8(target) / pathFromUtf8(key) /
           pathFromUtf8(std::string(shader) + "." + std::string(entry) + "." + target + "." + ext);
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

Result<ShaderBlob> ShaderLibrary::load(const fs::path& dir, std::string_view shader, std::string_view entry,
                                       Backend backend, std::string_view key) {
    // Plan F5 Task 4: <dir>/<target>.shaderpack wins when present; an invalid pack is an error, never a fallback.
    const fs::path packPath = dir / pathFromUtf8(targetName(backend) + ".shaderpack");
    std::error_code packEc;
    if (fs::exists(packPath, packEc)) {
        auto pack = cachedPack(packPath);
        if (!pack) {
            return std::unexpected(pack.error());
        }
        if (!(*pack)->entryBytes(shader, entry, key)) {
            return std::unexpected(Error{kExitUsage, "shader not found: " + pathToUtf8(packPath) + ": " +
                                                         std::string(shader) + "." + std::string(entry) + " " +
                                                         std::string(key)});
        }
        return (*pack)->find(shader, entry, key);
    }
    const fs::path blob = blobPath(dir, shader, entry, backend, key);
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
    out.backend = backend;
    out.entry = std::string(entry);
    out.code = std::move(*code);
    out.reflection = std::move(*refl);
    out.stage = out.reflection.stage;
    return out;
}

} // namespace eng::rhi
