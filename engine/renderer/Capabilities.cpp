// Capability resolver (plan F5 Task 3). See Capabilities.h; the rows are in CapabilityTable.cpp.
#include "Capabilities.h"
#include "GpuModel.h"

#include "scene/Animation.h"

#include <algorithm>

namespace eng::renderer {

namespace {

void addOnce(std::vector<std::string>& list, const std::string& v) {
    if (std::find(list.begin(), list.end(), v) == list.end()) {
        list.push_back(v);
    }
}

} // namespace

AssetUsage assetUsage(const asset::ModelData& model) {
    AssetUsage u;
    u.extensionsUsed = model.extensionsUsed;
    u.variants = model.variants; // plan F6 Task 8
    u.skins = !model.skins.empty();
    for (const asset::Mesh& m : model.meshes) {
        for (const asset::Primitive& p : m.primitives) {
            u.morphs = u.morphs || !p.targets.empty();
        }
    }
    for (const asset::Material& m : model.materials) {
        u.alphaBlend = u.alphaBlend || m.alphaMode == asset::AlphaMode::Blend;
        u.alphaMask = u.alphaMask || m.alphaMode == asset::AlphaMode::Mask;
    }
    // Plan F6 Task 4 review: the drawn materials' extension sets (the group drop, CapabilityTable.cpp groupDrop).
    std::vector<char> drawn(model.materials.size(), 0);
    const auto mark = [&](int i) {
        if (i >= 0 && static_cast<size_t>(i) < drawn.size()) {
            drawn[static_cast<size_t>(i)] = 1;
        }
    };
    for (const asset::Mesh& m : model.meshes) {
        for (const asset::Primitive& p : m.primitives) {
            mark(p.material);
            for (const int v : p.variantMaterials) {
                mark(v);
            }
        }
    }
    for (size_t i = 0; i < drawn.size(); ++i) {
        if (drawn[i]) {
            const asset::Material& m = model.materials[i];
            u.materialExtensions.push_back(materialExtBits(m, MaterialSettings{}) | (m.unlit ? kUsageUnlit : 0u));
        }
    }
    for (const asset::Image& i : model.images) {
        u.ktx2 = u.ktx2 || i.ktx2;
    }
    for (const asset::Light& l : model.lights) {
        switch (l.type) {
        case asset::Light::Type::Directional: ++u.directionalLights; break;
        case asset::Light::Type::Spot: ++u.spotLights; break;
        case asset::Light::Type::Point: ++u.pointLights; break;
        }
    }
    // KHR_animation_pointer (plan F4 Task 5, ModelRenderer::reportPointers): the animated property kinds and the
    // extensions whose pointers render from a later phase, over every animation (the active set changes at run time).
    using Kind = scene::PointerTarget::Kind;
    const scene::ChannelTargets targets = scene::channelTargets(model);
    for (size_t ai = 0; ai < model.animations.size(); ++ai) {
        const asset::Animation& a = model.animations[ai];
        for (size_t ci = 0; ci < a.channels.size(); ++ci) {
            if (a.channels[ci].path != asset::AnimationChannel::Path::Pointer) {
                continue;
            }
            u.pointer = true;
            const scene::PointerTarget& t = targets[ai][ci];
            if (t.kind == Kind::Unsupported) {
                continue;
            }
            if (t.kind == Kind::Off) {
                addOnce(u.pointerOffExtensions, t.extension);
                continue;
            }
            addOnce(u.pointerKinds, t.kind <= Kind::MeshWeights                 ? "node"
                                    : t.kind <= Kind::MaterialUvScale           ? "material"
                                    : t.kind <= Kind::LightSpotOuter            ? "light"
                                                                                : "camera");
        }
    }
    return u;
}

const char* featureStateName(FeatureState s) {
    return s == FeatureState::On ? "ON" : s == FeatureState::Fallback ? "FALLBACK" : "OFF";
}

} // namespace eng::renderer
