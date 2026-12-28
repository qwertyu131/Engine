// EXT_lights_image_based (plan F8 Task 9): the root's lights and the light of each scene. What is read here is the file's
// content as it is: the encoding of the specular texels and the scale of the coefficients are the renderer's business.
#include "Internal.h"

#include <bit>
#include <cmath>
#include <format>

namespace eng::asset::detail {

namespace {

constexpr const char* kName = "EXT_lights_image_based";

const nlohmann::json* member(const nlohmann::json* object, const char* key) {
    if (!object || !object->is_object()) {
        return nullptr;
    }
    const auto it = object->find(key);
    return it == object->end() ? nullptr : &*it;
}
const nlohmann::json* extension(const nlohmann::json& object) {
    return member(member(&object, "extensions"), kName);
}

// `n` finite numbers.
bool readNumbers(const nlohmann::json& in, std::span<float> out) {
    if (!in.is_array() || in.size() != out.size()) {
        return false;
    }
    for (size_t i = 0; i < out.size(); ++i) {
        if (!in[i].is_number()) {
            return false;
        }
        out[i] = in[i].get<float>();
        if (!std::isfinite(out[i])) {
            return false;
        }
    }
    return true;
}

// An integer in [0, end), or -1.
int readIndex(const nlohmann::json* in, size_t end) {
    if (!in || !in->is_number_unsigned() || in->get<uint64_t>() >= end) {
        return -1;
    }
    return static_cast<int>(in->get<uint64_t>());
}

Result<ImageBasedLight> readLight(const nlohmann::json& in, const std::string& what, size_t imageCount) {
    const auto bad = [&](const std::string& why) { return std::unexpected(fail(what + ": " + why)); };
    if (!in.is_object()) {
        return bad("not an object");
    }
    ImageBasedLight o;
    if (const auto* name = member(&in, "name"); name && name->is_string()) {
        o.name = name->get<std::string>();
    }
    if (const auto* v = member(&in, "intensity")) {
        o.intensity = v->is_number() ? v->get<float>() : -1.0f;
        if (!std::isfinite(o.intensity) || o.intensity < 0) {
            return bad("intensity is not a finite number of at least 0");
        }
    }
    if (const auto* v = member(&in, "rotation")) {
        if (!readNumbers(*v, o.rotation)) {
            return bad("rotation is not 4 finite numbers");
        }
        const float l = std::sqrt(o.rotation[0] * o.rotation[0] + o.rotation[1] * o.rotation[1] +
                                  o.rotation[2] * o.rotation[2] + o.rotation[3] * o.rotation[3]);
        if (!std::isfinite(l) || l < 1e-6f) {
            return bad("rotation is not a unit quaternion");
        }
        for (float& x : o.rotation) {
            x /= l;
        }
    }
    const auto* sh = member(&in, "irradianceCoefficients");
    if (!sh || !sh->is_array() || sh->size() != o.irradiance.size()) {
        return bad("irradianceCoefficients is not 9 x 3 finite numbers");
    }
    for (size_t i = 0; i < o.irradiance.size(); ++i) {
        if (!readNumbers((*sh)[i], o.irradiance[i])) {
            return bad("irradianceCoefficients is not 9 x 3 finite numbers");
        }
    }
    constexpr size_t kMaxSize = 4096; // every backend can make such a cube
    const int size = readIndex(member(&in, "specularImageSize"), kMaxSize + 1);
    if (size < 1 || !std::has_single_bit(static_cast<uint32_t>(size))) {
        return bad(std::format("specularImageSize is not a power of two up to {}", kMaxSize));
    }
    o.specularSize = static_cast<uint32_t>(size);
    const auto* mips = member(&in, "specularImages");
    const auto most = static_cast<size_t>(std::bit_width(o.specularSize));
    if (!mips || !mips->is_array() || mips->empty() || mips->size() > most) {
        return bad(std::format("specularImages is not a list of 1 to {} mips", most));
    }
    for (size_t mip = 0; mip < mips->size(); ++mip) {
        const nlohmann::json& faces = (*mips)[mip];
        std::array<int, 6> images{};
        if (!faces.is_array() || faces.size() != images.size()) {
            return bad(std::format("specularImages: mip {} does not have 6 faces", mip));
        }
        for (size_t face = 0; face < images.size(); ++face) {
            images[face] = readIndex(&faces[face], imageCount);
            if (images[face] < 0) {
                return bad(std::format("specularImages: mip {} face {}: no such image", mip, face));
            }
        }
        o.specular.push_back(images);
    }
    return o;
}

Result<void> readLights(const Context& c, ModelData& m) {
    const nlohmann::json* root = extension(c.json);
    const nlohmann::json* lights = member(root, "lights");
    if (root) {
        if (!lights || !lights->is_array() || lights->empty()) {
            return std::unexpected(fail(std::format("{}: no lights", kName)));
        }
        for (size_t i = 0; i < lights->size(); ++i) {
            auto light = readLight((*lights)[i], std::format("{} light {}", kName, i), c.asset.images.size());
            if (!light) {
                return std::unexpected(light.error());
            }
            m.imageBasedLights.push_back(std::move(*light));
        }
    }
    return {};
}

Result<void> readScenes(const Context& c, ModelData& m) {
    const nlohmann::json* scenes = member(&c.json, "scenes");
    for (size_t i = 0; i < m.scenes.size() && scenes && i < scenes->size(); ++i) {
        if (const nlohmann::json* of = extension((*scenes)[i])) {
            const int light = readIndex(member(of, "light"), m.imageBasedLights.size());
            if (light < 0) {
                return std::unexpected(fail(std::format("scene {}: {}: no such light", i, kName)));
            }
            m.scenes[i].imageBasedLight = light;
        }
    }
    return {};
}

Result<void> checkImages(const ModelData& m) {
    for (size_t i = 0; i < m.imageBasedLights.size(); ++i) {
        const ImageBasedLight& light = m.imageBasedLights[i];
        for (size_t mip = 0; mip < light.specular.size(); ++mip) {
            const uint32_t size = light.specularSize >> mip;
            for (const int index : light.specular[mip]) {
                const Image& image = m.images[static_cast<size_t>(index)];
                if (!image.decoded || image.width != size || image.height != size) {
                    return std::unexpected(fail(std::format("{} light {}: mip {}: image {} is {}, not {} x {}", kName, i, mip, index,
                                                            image.decoded ? std::format("{} x {}", image.width, image.height)
                                                                          : std::string("not decoded"),
                                                            size, size)));
                }
            }
        }
    }
    return {};
}

// A bad light is an error only in a file that needs the extension.
Result<void> settle(const Context& c, ModelData& m, const Result<void>& r) {
    if (r) {
        return {};
    }
    for (const std::string& name : m.extensionsRequired) {
        if (name == kName) {
            return r;
        }
    }
    c.warn(r.error().message + ": loaded without image-based lights");
    m.imageBasedLights.clear();
    for (Scene& s : m.scenes) {
        s.imageBasedLight = -1;
    }
    return {};
}

} // namespace

Result<void> readImageBasedLights(const Context& c, ModelData& m) {
    return settle(c, m, readLights(c, m));
}

Result<void> readSceneLights(const Context& c, ModelData& m) {
    const bool dropped = m.imageBasedLights.empty() && extension(c.json); // reported already
    if (dropped) {
        return {};
    }
    const Result<void> images = checkImages(m);
    return settle(c, m, images ? readScenes(c, m) : images);
}

} // namespace eng::asset::detail
