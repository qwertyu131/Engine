#include "DeviceCaps.h"

#include <nlohmann/json.hpp>

#include <limits>
#include <stdexcept>

namespace eng::rhi {

const FormatCaps& DeviceCaps::format(Format f) const {
    static const FormatCaps kNone;
    for (const auto& [format, caps] : formatSupport) {
        if (format == f) {
            return caps;
        }
    }
    return kNone;
}

void forEachCapsField(const DeviceCaps& c, const std::function<void(std::string_view, const CapsValue&)>& fn) {
    auto num = [&](std::string_view name, uint64_t v) { fn(name, CapsValue(static_cast<int64_t>(v))); };
    auto flag = [&](std::string_view name, bool v) { fn(name, CapsValue(v)); };
    fn("backend", CapsValue(std::string(toString(c.backend))));
    fn("tier", CapsValue(static_cast<int64_t>(c.tier)));
    fn("apiVersion", CapsValue(c.apiVersion));
    fn("adapterName", CapsValue(c.adapterName));
    num("vendorId", c.vendorId);
    flag("software", c.software);
    num("maxTexture2D", c.maxTexture2D);
    num("maxCubeSize", c.maxCubeSize);
    num("maxColorAttachments", c.maxColorAttachments);
    num("maxVertexAttributes", c.maxVertexAttributes);
    num("maxUniformBufferBytes", c.maxUniformBufferBytes);
    num("maxSamplerAnisotropy", c.maxSamplerAnisotropy);
    num("maxBindingsPerStage.cbuffer", c.maxBindingsPerStage.cbuffer);
    num("maxBindingsPerStage.texture", c.maxBindingsPerStage.texture);
    num("maxBindingsPerStage.sampler", c.maxBindingsPerStage.sampler);
    num("maxBindingsPerStage.storage", c.maxBindingsPerStage.storage);
    flag("computeShaders", c.computeShaders);
    flag("storageBuffers", c.storageBuffers);
    flag("vertexStorageBuffers", c.vertexStorageBuffers);
    for (const auto& [format, caps] : c.formatSupport) {
        fn(std::string("formatSupport.") + toString(format), CapsValue(caps));
    }
    flag("bc", c.bc);
    flag("bc6h7", c.bc6h7);
    flag("etc2", c.etc2);
    flag("astc", c.astc);
    num("msaaSampleCounts", c.msaaSampleCounts);
    flag("float16", c.float16);
    flag("waveOps", c.waveOps);
    flag("rayTracing", c.rayTracing);
    flag("bindless", c.bindless);
    flag("timestampQueries", c.timestampQueries);
    num("maxStorageBuffers.vertex", c.maxStorageBuffers.vertex);
    num("maxStorageBuffers.fragment", c.maxStorageBuffers.fragment);
    num("maxStorageBuffers.compute", c.maxStorageBuffers.compute);
    num("maxStorageBuffers.combined", c.maxStorageBuffers.combined);
}

StorageLimits uniformStorageLimits(const DeviceCaps& c) {
    const uint32_t n = c.maxBindingsPerStage.storage;
    StorageLimits s;
    s.vertex = c.vertexStorageBuffers ? n : 0;
    s.fragment = c.storageBuffers ? n : 0;
    s.compute = c.computeShaders ? n : 0;
    s.combined = s.vertex > std::numeric_limits<uint32_t>::max() - s.fragment ? std::numeric_limits<uint32_t>::max()
                                                                            : s.vertex + s.fragment;
    return s;
}

std::string toString(const FormatCaps& f) {
    std::string s;
    auto add = [&](bool on, const char* name) {
        if (on) {
            s += (s.empty() ? "" : " ");
            s += name;
        }
    };
    add(f.sample, "sample");
    add(f.filter, "filter");
    add(f.render, "render");
    add(f.blend, "blend");
    add(f.depth, "depth");
    add(f.vertex, "vertex");
    add(f.mipGen, "mipgen");
    return s.empty() ? "-" : s;
}

std::string capsToJson(const DeviceCaps& caps, std::string_view note) {
    nlohmann::ordered_json j = nlohmann::ordered_json::object();
    forEachCapsField(caps, [&](std::string_view name, const CapsValue& v) {
        nlohmann::ordered_json* node = &j;
        std::string_view rest = name;
        for (size_t dot = rest.find('.'); dot != std::string_view::npos; dot = rest.find('.')) {
            node = &(*node)[std::string(rest.substr(0, dot))];
            rest.remove_prefix(dot + 1);
        }
        nlohmann::ordered_json& leaf = (*node)[std::string(rest)];
        if (const bool* b = std::get_if<bool>(&v)) {
            leaf = *b;
        } else if (const int64_t* i = std::get_if<int64_t>(&v)) {
            leaf = *i;
        } else if (const std::string* str = std::get_if<std::string>(&v)) {
            leaf = *str;
        } else {
            const FormatCaps& f = std::get<FormatCaps>(v);
            leaf = {{"sample", f.sample}, {"filter", f.filter}, {"render", f.render},
                    {"blend", f.blend},   {"depth", f.depth},   {"vertex", f.vertex}, {"mipGen", f.mipGen}};
        }
    });
    if (!note.empty()) {
        j["note"] = std::string(note);
    }
    return j.dump(2) + "\n";
}

} // namespace eng::rhi

namespace eng::rhi {

namespace {

struct CapsJsonError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

const nlohmann::json& member(const nlohmann::json& obj, std::string_view name) {
    if (!obj.is_object()) {
        throw CapsJsonError("expected an object around '" + std::string(name) + "'");
    }
    const auto it = obj.find(std::string(name));
    if (it == obj.end()) {
        throw CapsJsonError("missing field '" + std::string(name) + "'");
    }
    return *it;
}

bool boolean(const nlohmann::json& obj, std::string_view name) {
    const nlohmann::json& v = member(obj, name);
    if (!v.is_boolean()) {
        throw CapsJsonError("field '" + std::string(name) + "' is not a boolean");
    }
    return v.get<bool>();
}

std::string text(const nlohmann::json& obj, std::string_view name) {
    const nlohmann::json& v = member(obj, name);
    if (!v.is_string()) {
        throw CapsJsonError("field '" + std::string(name) + "' is not a string");
    }
    return v.get<std::string>();
}

uint64_t number(const nlohmann::json& obj, std::string_view name, uint64_t max) {
    const nlohmann::json& v = member(obj, name);
    if (!v.is_number_integer()) {
        throw CapsJsonError("field '" + std::string(name) + "' is not an integer");
    }
    if (v.is_number_unsigned()) {
        const uint64_t u = v.get<uint64_t>();
        if (u <= max) {
            return u;
        }
    } else {
        const int64_t i = v.get<int64_t>();
        if (i >= 0 && static_cast<uint64_t>(i) <= max) {
            return static_cast<uint64_t>(i);
        }
    }
    throw CapsJsonError("field '" + std::string(name) + "' is out of range");
}

uint32_t u32(const nlohmann::json& obj, std::string_view name) {
    return static_cast<uint32_t>(number(obj, name, std::numeric_limits<uint32_t>::max()));
}

} // namespace

Result<DeviceCaps> capsFromJson(std::string_view json) {
    try {
        const nlohmann::json j = nlohmann::json::parse(json.begin(), json.end());
        if (!j.is_object()) {
            throw CapsJsonError("the document is not an object");
        }
        DeviceCaps c;
        const std::string backend = text(j, "backend");
        bool known = false;
        for (const Backend b : {Backend::Vulkan, Backend::D3D11, Backend::D3D12, Backend::GLES, Backend::WebGPU,
                                Backend::Metal}) {
            if (backend == toString(b)) {
                c.backend = b;
                known = true;
            }
        }
        if (!known) {
            throw CapsJsonError("unknown backend '" + backend + "'");
        }
        c.tier = static_cast<int>(number(j, "tier", 2));
        c.apiVersion = text(j, "apiVersion");
        c.adapterName = text(j, "adapterName");
        c.vendorId = u32(j, "vendorId");
        c.software = boolean(j, "software");
        c.maxTexture2D = u32(j, "maxTexture2D");
        c.maxCubeSize = u32(j, "maxCubeSize");
        c.maxColorAttachments = u32(j, "maxColorAttachments");
        c.maxVertexAttributes = u32(j, "maxVertexAttributes");
        c.maxUniformBufferBytes = number(j, "maxUniformBufferBytes", std::numeric_limits<int64_t>::max());
        c.maxSamplerAnisotropy = u32(j, "maxSamplerAnisotropy");
        const nlohmann::json& b = member(j, "maxBindingsPerStage");
        c.maxBindingsPerStage = {u32(b, "cbuffer"), u32(b, "texture"), u32(b, "sampler"), u32(b, "storage")};
        c.computeShaders = boolean(j, "computeShaders");
        c.storageBuffers = boolean(j, "storageBuffers");
        c.vertexStorageBuffers = boolean(j, "vertexStorageBuffers");
        const nlohmann::json& formats = member(j, "formatSupport");
        if (!formats.is_object()) {
            throw CapsJsonError("field 'formatSupport' is not an object");
        }
        for (const auto& [name, f] : formats.items()) {
            Format format = Format::Unknown;
            for (const Format candidate : allFormats()) {
                if (name == toString(candidate)) {
                    format = candidate;
                }
            }
            if (format == Format::Unknown) {
                throw CapsJsonError("unknown format '" + name + "'");
            }
            if (!f.is_object()) {
                throw CapsJsonError("formatSupport." + name + " is not an object");
            }
            for (const auto& [prev, unused] : c.formatSupport) {
                if (prev == format) {
                    throw CapsJsonError("duplicate format '" + name + "'");
                }
            }
            c.formatSupport.emplace_back(format, FormatCaps{boolean(f, "sample"), boolean(f, "filter"),
                                                            boolean(f, "render"), boolean(f, "blend"),
                                                            boolean(f, "depth"), boolean(f, "vertex"),
                                                            boolean(f, "mipGen")});
        }
        c.bc = boolean(j, "bc");
        c.bc6h7 = boolean(j, "bc6h7");
        c.etc2 = boolean(j, "etc2");
        c.astc = boolean(j, "astc");
        c.msaaSampleCounts = u32(j, "msaaSampleCounts");
        c.float16 = boolean(j, "float16");
        c.waveOps = boolean(j, "waveOps");
        c.rayTracing = boolean(j, "rayTracing");
        c.bindless = boolean(j, "bindless");
        c.timestampQueries = boolean(j, "timestampQueries");
        // Plan F10 Task 2: the one field that older files (docs/caps) may lack.
        if (j.contains("maxStorageBuffers")) {
            const nlohmann::json& s = member(j, "maxStorageBuffers");
            c.maxStorageBuffers = {u32(s, "vertex"), u32(s, "fragment"), u32(s, "compute"), u32(s, "combined")};
        } else {
            c.maxStorageBuffers = uniformStorageLimits(c);
        }
        return c;
    } catch (const std::exception& e) {
        return std::unexpected(Error{kExitUsage, std::string("caps JSON: ") + e.what()});
    }
}

} // namespace eng::rhi
