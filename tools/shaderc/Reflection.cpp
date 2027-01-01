#include "Reflection.h"

#include <spirv_cross.hpp>

#include <algorithm>
#include <cctype>
#include <regex>
#include <set>
#include <string_view>

namespace eng::sc {

char registerClass(const std::string& kind) {
    if (kind == "cbuffer") {
        return 'b';
    }
    if (kind == "sampler") {
        return 's';
    }
    if (kind == "storage_rw") {
        return 'u';
    }
    return 't';
}

namespace {

std::string formatOf(const spirv_cross::SPIRType& t) {
    std::string base;
    switch (t.basetype) {
    case spirv_cross::SPIRType::Float: base = "float32"; break;
    case spirv_cross::SPIRType::Half: base = "float16"; break;
    case spirv_cross::SPIRType::Int: base = "sint32"; break;
    case spirv_cross::SPIRType::UInt: base = "uint32"; break;
    default: base = "unknown"; break;
    }
    return t.vecsize > 1 ? base + "x" + std::to_string(t.vecsize) : base;
}

uint32_t arraySizeOf(const spirv_cross::SPIRType& t) {
    uint32_t n = 1;
    for (uint32_t d : t.array) {
        if (d == 0) {
            return 0; // runtime-sized
        }
        n *= d;
    }
    return n;
}

} // namespace

std::expected<Reflection, std::string> reflectSpirv(const std::vector<uint32_t>& spirv, Stage stage,
                                                    const std::vector<uint32_t>* semantics) {
    try {
        spirv_cross::Compiler comp(spirv);
        const spirv_cross::ShaderResources res = comp.get_shader_resources();
        Reflection out;

        auto add = [&](const spirv_cross::Resource& r, const std::string& kind, bool image = false) {
            Resource x;
            x.spirvId = r.id;
            x.name = comp.get_name(r.id);
            if (x.name.empty()) {
                x.name = r.name;
            }
            x.kind = kind;
            x.image = image;
            x.space = comp.get_decoration(r.id, spv::DecorationDescriptorSet);
            x.index = comp.get_decoration(r.id, spv::DecorationBinding);
            x.arraySize = arraySizeOf(comp.get_type(r.type_id));
            x.isArray = !comp.get_type(r.type_id).array.empty();
            if (kind == "cbuffer") {
                x.sizeBytes = static_cast<uint32_t>(comp.get_declared_struct_size(comp.get_type(r.base_type_id)));
            }
            out.resources.push_back(std::move(x));
        };
        for (const auto& r : res.uniform_buffers) {
            add(r, "cbuffer");
        }
        for (const auto& r : res.separate_images) {
            add(r, "texture");
        }
        for (const auto& r : res.separate_samplers) {
            add(r, "sampler");
        }
        for (const auto& r : res.storage_buffers) {
            const bool readOnly = comp.get_buffer_block_flags(r.id).get(spv::DecorationNonWritable);
            add(r, readOnly ? "storage_ro" : "storage_rw");
        }
        for (const auto& r : res.storage_images) {
            add(r, "storage_rw", true);
        }
        if (!res.sampled_images.empty()) {
            return std::unexpected("combined image samplers are not part of the HLSL binding convention ('" +
                                   res.sampled_images.front().name + "')");
        }
        if (!res.push_constant_buffers.empty()) {
            return std::unexpected("push constants are not supported by the binding convention");
        }
        std::sort(out.resources.begin(), out.resources.end(), [](const Resource& a, const Resource& b) {
            return std::tie(a.space, a.index, a.name) < std::tie(b.space, b.index, b.name);
        });

        if (stage == Stage::Fragment) {
            for (const auto& r : res.stage_outputs) {
                if (comp.has_decoration(r.id, spv::DecorationLocation)) {
                    out.renderTargets =
                        std::max(out.renderTargets, comp.get_decoration(r.id, spv::DecorationLocation) + 1);
                }
            }
        }
        if (stage == Stage::Compute) {
            for (uint32_t i = 0; i < 3; ++i) {
                out.numthreads[i] = comp.get_execution_mode_argument(spv::ExecutionModeLocalSize, i);
            }
        }
        if (stage == Stage::Vertex) {
            std::map<uint32_t, std::string> semanticByLocation;
            if (semantics) {
                spirv_cross::Compiler sem(*semantics);
                for (const auto& r : sem.get_shader_resources().stage_inputs) {
                    if (sem.has_decoration(r.id, spv::DecorationLocation)) {
                        semanticByLocation[sem.get_decoration(r.id, spv::DecorationLocation)] =
                            sem.get_decoration_string(r.id, spv::DecorationUserSemantic);
                    }
                }
            }
            for (const auto& r : res.stage_inputs) {
                if (!comp.has_decoration(r.id, spv::DecorationLocation)) {
                    continue;
                }
                VertexInput v;
                v.location = comp.get_decoration(r.id, spv::DecorationLocation);
                const auto it = semanticByLocation.find(v.location);
                v.semantic = it != semanticByLocation.end() ? it->second : std::string();
                v.format = formatOf(comp.get_type(r.type_id));
                out.vertexInputs.push_back(std::move(v));
            }
            std::sort(out.vertexInputs.begin(), out.vertexInputs.end(),
                      [](const VertexInput& a, const VertexInput& b) { return a.location < b.location; });
        }
        return out;
    } catch (const std::exception& e) {
        return std::unexpected(std::string("SPIR-V reflection failed: ") + e.what());
    }
}

namespace {

// The components of a texture type as DXC writes it in lower case: "texture2d:<float4>", "texture2d" (float4),
// "texture2d:<unorm float>". 0: not one of these, e.g. the name of a typedef.
uint32_t componentsOf(const std::string& userType) {
    static const std::regex type(R"(texture\w+(:<\s*(?:[us]norm\s+)?(?:float|half|uint|int|min\d+(?:float|int|uint))([1-4]?)\s*>)?)");
    std::smatch m;
    if (!std::regex_match(userType, m, type)) {
        return 0;
    }
    return !m[1].matched ? 4 : m[2].length() == 0 ? 1 : static_cast<uint32_t>(m[2].str()[0] - '0');
}

// The variables of the samplers that a depth comparison reads. Neither the type nor a decoration of SPIR-V tells a
// comparison sampler from another one, only the instruction does.
std::set<uint32_t> comparisonSamplers(const std::vector<uint32_t>& spirv) {
    std::map<uint32_t, uint32_t> from; // result of a load -> its variable, of a sampled image -> its sampler
    std::vector<uint32_t> compared;
    for (size_t i = 5; i < spirv.size() && (spirv[i] >> 16) != 0; i += spirv[i] >> 16) { // 5: the header
        const auto word = [&](size_t n) { return i + n < spirv.size() ? spirv[i + n] : 0u; };
        switch (static_cast<spv::Op>(spirv[i] & 0xFFFFu)) {
        case spv::OpLoad: from[word(2)] = word(3); break;
        case spv::OpSampledImage: from[word(2)] = word(4); break;
        case spv::OpImageSampleDrefImplicitLod:
        case spv::OpImageSampleDrefExplicitLod:
        case spv::OpImageSampleProjDrefImplicitLod:
        case spv::OpImageSampleProjDrefExplicitLod:
        case spv::OpImageDrefGather: compared.push_back(word(3)); break;
        default: break;
        }
    }
    std::set<uint32_t> variables;
    for (const uint32_t sampledImage : compared) {
        variables.insert(from[from[sampledImage]]);
    }
    return variables;
}

} // namespace

std::expected<std::optional<SamplerConflict>, std::string>
reflectSampling(Reflection& r, const std::vector<uint32_t>& spirv, const std::vector<uint32_t>& userTypes) {
    try {
        std::map<std::pair<uint32_t, uint32_t>, std::string> typeAt; // the ids of the two modules differ, the bindings do not
        const spirv_cross::Compiler user(userTypes);
        for (const auto& t : user.get_shader_resources().separate_images) {
            typeAt[{user.get_decoration(t.id, spv::DecorationDescriptorSet), user.get_decoration(t.id, spv::DecorationBinding)}] =
                user.get_decoration_string(t.id, spv::DecorationUserTypeGOOGLE);
        }

        spirv_cross::Compiler comp(spirv);
        std::map<uint32_t, Resource*> byId;
        for (Resource& x : r.resources) {
            byId[x.spirvId] = &x;
            if (x.kind != "texture") {
                continue;
            }
            const auto& image = comp.get_type_from_variable(x.spirvId).image;
            if (!image.arrayed && !image.ms) {
                x.dim = image.dim == spv::Dim2D ? "2d" : image.dim == spv::DimCube ? "cube" : "";
            }
            x.userType = typeAt[{x.space, x.index}];
            const auto base = comp.get_type(image.type).basetype;
            const uint32_t components = componentsOf(x.userType);
            if (base == spirv_cross::SPIRType::UInt) {
                x.sample = "uint";
            } else if (components > 0 && (base == spirv_cross::SPIRType::Float || base == spirv_cross::SPIRType::Half)) {
                x.sample = components == 1 ? "unfilterable-float" : "float";
            }
        }

        comp.build_dummy_sampler_for_combined_images(); // required for a texture that is read without a sampler
        comp.build_combined_image_samplers();
        std::map<Resource*, std::pair<std::set<std::string>, std::set<std::string>>> readBy; // unfilterable, other textures
        for (const auto& c : comp.get_combined_image_samplers()) {
            const auto texture = byId.find(c.image_id), sampler = byId.find(c.sampler_id);
            if (texture != byId.end() && sampler != byId.end()) {
                auto& [unfilterable, others] = readBy[sampler->second];
                (texture->second->sample == "unfilterable-float" ? unfilterable : others).insert(texture->second->name);
            }
        }
        const std::set<uint32_t> comparison = comparisonSamplers(spirv);
        std::optional<SamplerConflict> conflict;
        for (Resource& x : r.resources) {
            if (x.kind != "sampler") {
                continue;
            }
            const auto& [unfilterable, others] = readBy[&x];
            x.comparison = comparison.contains(x.spirvId);
            x.nonFiltering = !unfilterable.empty() && others.empty();
            if (!conflict && !unfilterable.empty() && !others.empty()) {
                conflict = SamplerConflict{x.name, *unfilterable.begin(), *others.begin()};
            }
        }
        return conflict;
    } catch (const std::exception& e) {
        return std::unexpected(std::string("reflection of the samplers failed: ") + e.what());
    }
}

std::map<RegisterKey, uint32_t> d3d11FlatRegisters(const Reflection& r, const std::vector<RegisterKey>& extra) {
    std::set<RegisterKey> used;
    for (const Resource& x : r.resources) {
        used.insert({registerClass(x.kind), x.space, x.index});
    }
    std::map<char, uint32_t> next{{'u', r.renderTargets}};
    std::map<RegisterKey, uint32_t> flat;
    auto assign = [&](const RegisterKey& k) {
        if (!flat.contains(k)) {
            flat[k] = next[std::get<0>(k)]++;
        }
    };
    // std::set orders by (class, space, index): reflected registers first, then the extra ones.
    for (const RegisterKey& k : used) {
        assign(k);
    }
    for (const RegisterKey& k : std::set<RegisterKey>(extra.begin(), extra.end())) {
        assign(k);
    }
    return flat;
}

std::vector<RegisterKey> declaredRegisters(const std::string& text) {
    static const std::regex reg(R"(register\s*\(\s*([bBtTsSuU])\s*(\d+)\s*(?:,\s*space\s*(\d+)\s*)?\))");
    std::vector<RegisterKey> out;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), reg); it != std::sregex_iterator(); ++it) {
        const auto& m = *it;
        out.emplace_back(static_cast<char>(std::tolower(static_cast<unsigned char>(m[1].str()[0]))),
                         m[3].matched ? static_cast<uint32_t>(std::stoul(m[3].str())) : 0u,
                         static_cast<uint32_t>(std::stoul(m[2].str())));
    }
    return out;
}

std::expected<void, std::string> checkBindingConvention(const Reflection& r, const std::vector<RegisterKey>& declared) {
    // One entry per declared register (a register declared twice is two entries), plus reflected
    // resources the declarations did not show; each occupies [index, index + arraySize).
    struct Occupant {
        char cls;
        uint32_t space, index, count;
    };
    std::vector<Occupant> occupants;
    auto countOf = [&](const RegisterKey& k) {
        for (const Resource& x : r.resources) {
            if (RegisterKey(registerClass(x.kind), x.space, x.index) == k) {
                return std::max<uint32_t>(x.arraySize, 1); // unbounded (0): its base binding only
            }
        }
        return 1u;
    };
    std::set<RegisterKey> seen;
    for (const RegisterKey& k : declared) {
        occupants.push_back({std::get<0>(k), std::get<1>(k), std::get<2>(k), countOf(k)});
        seen.insert(k);
    }
    for (const Resource& x : r.resources) {
        const RegisterKey k(registerClass(x.kind), x.space, x.index);
        if (!seen.contains(k)) {
            occupants.push_back({std::get<0>(k), x.space, x.index, std::max<uint32_t>(x.arraySize, 1)});
            seen.insert(k);
        }
    }
    // Report the collision with the lowest (space, index), classes in b t s u order: deterministic.
    auto classOrder = [](char c) { return std::string_view("btsu").find(c); };
    std::sort(occupants.begin(), occupants.end(), [&](const Occupant& a, const Occupant& b) {
        return std::tuple(a.space, a.index, classOrder(a.cls)) < std::tuple(b.space, b.index, classOrder(b.cls));
    });
    for (size_t i = 0; i < occupants.size(); ++i) {
        for (size_t j = i + 1; j < occupants.size(); ++j) {
            const Occupant& a = occupants[i];
            const Occupant& b = occupants[j];
            if (a.space != b.space) {
                break;
            }
            if (b.index < a.index + a.count) {
                return std::unexpected("binding collision in space" + std::to_string(a.space) + ": " +
                                       std::string(1, a.cls) + std::to_string(a.index) + " and " +
                                       std::string(1, b.cls) + std::to_string(b.index));
            }
        }
    }
    return {};
}

std::expected<void, std::string> checkExplicitRegisters(const Reflection& r, const std::string& text) {
    for (const Resource& x : r.resources) {
        std::string escaped;
        for (const char c : x.name) {
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
                escaped += '\\';
            }
            escaped += c;
        }
        // `cbuffer Name : register(`, `Texture2D Name[4] : register(`, `ConstantBuffer<T> Name : register(`.
        const std::regex decl("(^|[^A-Za-z0-9_])" + escaped + R"(\s*(\[[^\]]*\]\s*)*:\s*register\s*\()");
        if (!std::regex_search(text, decl)) {
            return std::unexpected("resource " + x.name + " has no explicit register() (binding convention)");
        }
    }
    return {};
}

nlohmann::json toJson(const Reflection& r, Stage stage, const std::string& entry, Target target) {
    nlohmann::json j;
    j["stage"] = toString(stage);
    j["entry"] = entry;
    j["target"] = toString(target);
    j["resources"] = nlohmann::json::array();
    for (const Resource& x : r.resources) {
        nlohmann::json e{{"name", x.name},   {"kind", x.kind},           {"space", x.space},
                         {"index", x.index}, {"arraySize", x.arraySize}, {"targetBinding", x.targetBinding}};
        if (x.sizeBytes) {
            e["sizeBytes"] = *x.sizeBytes;
        }
        for (const GlslUnit& u : x.glslUnits) {
            e["glslUnits"].push_back({{"uniform", u.uniform}, {"sampler", u.sampler}, {"unit", u.unit}});
        }
        if (x.glslBlock) {
            e["glslBlock"] = *x.glslBlock;
        }
        if (!x.dim.empty()) {
            e["dim"] = x.dim;
        }
        if (!x.sample.empty()) {
            e["sample"] = x.sample;
        }
        if (x.nonFiltering) {
            e["nonFiltering"] = *x.nonFiltering;
        }
        j["resources"].push_back(std::move(e));
    }
    j["vertexInputs"] = nlohmann::json::array();
    for (const VertexInput& v : r.vertexInputs) {
        j["vertexInputs"].push_back({{"location", v.location}, {"semantic", v.semantic}, {"format", v.format}});
    }
    j["pushConstants"] = nullptr;
    if (stage == Stage::Fragment) {
        // Highest SV_Target + 1: D3D11 pixel-shader UAV slots start here (UAVStartSlot, plan F2 Task 4).
        j["renderTargets"] = r.renderTargets;
    }
    if (stage == Stage::Compute && target == Target::MSL) {
        j["numthreads"] = r.numthreads;
    }
    return j;
}

} // namespace eng::sc
