// The asset functions of eng::Renderer (plan F7 Task 7): loading, release, information.
#include "RendererImpl.h"

#include "asset/Extensions.h"
#include "asset/GltfLoader.h"
#include "core/Progress.h"

#include <algorithm>
#include <format>

namespace eng {

namespace {

// r.Interactivity.* at the time of the load call. The parse runs on any thread: it reads no cvar and logs nothing.
struct GraphSettings {
    bool enabled = interactivity::enabledFromCVars();
    interactivity::Limits limits = interactivity::limitsFromCVars();
};

ParsedGraph parseGraph(const asset::ModelData& model, const GraphSettings& settings) {
    ParsedGraph out;
    if (!model.interactivityProblem.empty()) { // a loader warning already
        out.off = "invalid graph: " + model.interactivityProblem;
    } else if (model.interactivityJson.empty()) {
        out.off = "the asset has no behaviour graph";
    } else if (!settings.enabled) {
        out.off = "r.Interactivity.Enable was 0 when the asset was loaded";
    } else {
        interactivity::ParseResult parsed = interactivity::parseInteractivity(model.interactivityJson, settings.limits);
        out.graph = std::move(parsed.graph);
        if (!out.graph) {
            out.off = "invalid graph: " + parsed.problems.front();
            out.problems = std::move(parsed.problems);
        }
    }
    return out;
}

} // namespace

void Renderer::Impl::publish(Asset& a, Result<asset::LoadedAsset> loaded, ParsedGraph parsed) {
    if (!loaded) {
        a.state = AssetState::Failed;
        a.error = std::move(loaded.error());
        return;
    }
    for (const asset::Diagnostic& d : loaded->diagnostics) {
        a.info.messages.push_back((d.level == asset::Diagnostic::Warning ? "[warning] " : "[info] ") + d.message);
        if (d.level == asset::Diagnostic::Warning) {
            ENG_LOG_WARN("{}: {}", a.info.source, d.message);
        }
    }
    asset::ModelData& model = loaded->model;
    a.info.sceneCount = static_cast<uint32_t>(model.scenes.size());
    a.info.defaultScene = model.defaultScene;
    a.info.extensionsUsed = model.extensionsUsed;
    a.info.materialVariants = model.variants; // plan F6 Task 8
    for (const std::string& name : model.extensionsUsed) {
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
    a.model = std::make_unique<asset::ModelData>(std::move(model));
    a.usage = renderer::assetUsage(*a.model); // plan F5 Task 3: once per asset
    // Plan F16 Task 6: the behaviour graph, parsed once per asset.
    a.graph = std::move(parsed.graph);
    a.usage.graphOff = std::move(parsed.off);
    for (const std::string& problem : parsed.problems) {
        a.info.messages.push_back("[warning] KHR_interactivity: " + problem);
        ENG_LOG_WARN("{}: KHR_interactivity: {}", a.info.source, problem);
    }
    a.state = AssetState::Ready;
}

void Renderer::Impl::pollAssets() {
    if (!loader) {
        return;
    }
    if (jobs->workerCount() == 0) { // one load at most per call, on this thread (plan F10 Task 16)
        const ProgressScope progress(desc.onProgress);
        jobs->pump(0.0);
    }
    for (asset::AsyncLoader::Done& d : loader->poll()) {
        for (auto& [id, a] : assets) {
            if (a.state == AssetState::Loading && a.ticket == d.ticket) {
                publish(a, std::move(d.result), std::move(*a.parsed));
                a.parsed.reset();
                break;
            }
        }
    }
}

void Renderer::Impl::cancelLoads() {
    loader.reset();
    jobs.reset();
    for (auto& [id, a] : assets) {
        if (a.state == AssetState::Loading) {
            a.state = AssetState::Failed;
            a.error = Error{2, "load cancelled"};
        }
    }
}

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
        asset::LoadedAsset loaded;
        auto model = asset::loadGltf(path, asset::loadOptionsFromCVars(), &loaded.diagnostics);
        if (!model) {
            for (const asset::Diagnostic& d : loaded.diagnostics) {
                if (d.level == asset::Diagnostic::Warning) {
                    ENG_LOG_WARN("{}: {}", src, d.message);
                }
            }
            return std::unexpected(model.error());
        }
        loaded.model = std::move(*model);
        ParsedGraph graph = parseGraph(loaded.model, GraphSettings{});
        Impl::publish(a, std::move(loaded), std::move(graph));
    }
    const uint32_t id = m.nextAsset++;
    m.assets[id] = std::move(a);
    return AssetHandle{id};
}

Result<AssetHandle> Renderer::loadAssetAsync(const std::filesystem::path& path) {
    Impl& m = *impl_;
    if (m.finished) {
        return std::unexpected(Error{2, "loadAssetAsync after finish()"});
    }
    const std::string src = u8(path);
    if (src.rfind("builtin:", 0) == 0) {
        return loadAsset(path); // no file: Ready at once
    }
    if (!m.loader) {
        m.jobs = std::make_unique<jobs::JobSystem>();
        m.loader = std::make_unique<asset::AsyncLoader>(*m.jobs);
    }
    Impl::Asset a;
    a.info.source = src;
    a.state = AssetState::Loading;
    a.parsed = std::make_shared<ParsedGraph>(); // the job holds it too: a released asset may go first
    a.ticket = m.loader->start(path, asset::loadOptionsFromCVars(),
                               [parsed = a.parsed, settings = GraphSettings{}](const asset::ModelData& model) {
                                   *parsed = parseGraph(model, settings);
                               });
    const uint32_t id = m.nextAsset++;
    m.assets[id] = std::move(a);
    return AssetHandle{id};
}

AssetStatus Renderer::assetStatus(AssetHandle asset) const {
    const auto it = impl_->assets.find(asset.id);
    return it == impl_->assets.end() ? AssetStatus{} : AssetStatus{it->second.state, it->second.error};
}

void Renderer::pollAssets() {
    impl_->pollAssets();
}

Result<void> Renderer::waitForAsset(AssetHandle asset) {
    Impl& m = *impl_;
    const auto it = m.assets.find(asset.id);
    if (it == m.assets.end()) {
        return std::unexpected(Error{2, std::format("waitForAsset: unknown asset {}", asset.id)});
    }
    Impl::Asset& a = it->second;
    if (a.state == AssetState::Loading) {
        auto loaded = m.loader->wait(a.ticket); // before `parsed` is read: the worker writes it
        Impl::publish(a, std::move(loaded), std::move(*a.parsed));
        a.parsed.reset();
    }
    if (a.state == AssetState::Failed) {
        return std::unexpected(*a.error);
    }
    return {};
}

const AssetInfo* Renderer::assetInfo(AssetHandle asset) const {
    auto it = impl_->assets.find(asset.id);
    return it == impl_->assets.end() || it->second.state != AssetState::Ready ? nullptr : &it->second.info;
}

void Renderer::releaseAsset(AssetHandle handle) {
    Impl& m = *impl_;
    const auto it = m.assets.find(handle.id);
    if (it == m.assets.end()) {
        return;
    }
    if (it->second.state == AssetState::Loading) {
        m.loader->cancel(it->second.ticket); // plan F7 Task 7: its result is dropped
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
