// The asset functions of eng::Renderer (plan F7 Task 7): loading, release, information.
#include "RendererImpl.h"

#include "asset/Extensions.h"
#include "asset/GltfLoader.h"

#include <algorithm>
#include <format>

namespace eng {

Result<AssetHandle> Renderer::loadAsset(const std::filesystem::path& path) {
    Impl& m = *impl_;
    Impl::Asset a;
    const std::string src = u8(path);
    a.info.source = src;
    if (src.rfind("builtin:", 0) == 0) {
        const auto names = scenes::sceneNames();
        if (std::find(names.begin(), names.end(), std::string_view(src)) == names.end()) {
            return std::unexpected(Error{2, "unknown scene " + src});
        }
        a.builtin = src;
        a.info.builtin = true;
        a.info.sceneCount = 1;
    } else {
        std::vector<asset::Diagnostic> diags;
        auto model = asset::loadGltf(path, asset::loadOptionsFromCVars(), &diags);
        for (const asset::Diagnostic& d : diags) {
            a.info.messages.push_back((d.level == asset::Diagnostic::Warning ? "[warning] " : "[info] ") + d.message);
            if (d.level == asset::Diagnostic::Warning) {
                ENG_LOG_WARN("{}: {}", src, d.message);
            }
        }
        if (!model) {
            return std::unexpected(model.error());
        }
        a.info.sceneCount = static_cast<uint32_t>(model->scenes.size());
        a.info.defaultScene = model->defaultScene;
        a.info.extensionsUsed = model->extensionsUsed;
        a.info.materialVariants = model->variants; // plan F6 Task 8
        for (const std::string& name : model->extensionsUsed) {
            const asset::ExtensionInfo e = asset::extensionInfo(name);
            ExtensionStatus st;
            st.name = name;
            st.loaded = e.status == asset::ExtensionInfo::Status::Supported;
            st.note = e.status == asset::ExtensionInfo::Status::Supported ? std::string(e.purpose)
                      : e.status == asset::ExtensionInfo::Status::LaterPhase
                          ? std::format("{}, supported from {}", e.purpose, e.phase)
                          : std::string("unknown extension, ignored");
            a.info.extensions.push_back(std::move(st));
        }
        a.model = std::make_unique<asset::ModelData>(std::move(*model));
        a.usage = renderer::assetUsage(*a.model); // plan F5 Task 3: once per asset
    }
    const uint32_t id = m.nextAsset++;
    m.assets[id] = std::move(a);
    return AssetHandle{id};
}

const AssetInfo* Renderer::assetInfo(AssetHandle asset) const {
    auto it = impl_->assets.find(asset.id);
    return it == impl_->assets.end() ? nullptr : &it->second.info;
}

void Renderer::releaseAsset(AssetHandle handle) {
    Impl& m = *impl_;
    if (!m.assets.count(handle.id)) {
        return;
    }
    std::vector<uint32_t> owned;
    for (const auto& [id, s] : m.scenes) {
        if (s.asset == handle.id) {
            owned.push_back(id);
        }
    }
    for (const uint32_t id : owned) {
        destroyScene(SceneHandle{id});
    }
    m.assets.erase(handle.id);
}

} // namespace eng
