// Foreign access of the D3D11 backend (plan F9 Task 2, Foreign.h). The immediate context has no fence per frame, so a
// deferred release waits for an event query behind the frame that was open.
#include "D3D11Common.h"

#include "core/Log.h"

#include <algorithm>
#include <iterator>
#include <thread>
#include <utility>

namespace eng::rhi::d3d11 {

Result<ForeignTexture> D3D11Foreign::texture(TextureHandle texture) {
    const Texture* t = dev_.textures_.tryGet(texture.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "d3d11: foreign access to an unknown texture"});
    }
    ForeignTexture f;
    f.d3d11 = static_cast<ID3D11Resource*>(t->texture.Get());
    f.width = t->desc.width;
    f.height = t->desc.height;
    f.storage = any(t->desc.usage, TextureUsage::Storage);
    return f;
}

Result<void> D3D11Foreign::record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) {
    D3D11CommandList& list = *dev_.cmdList_;
    if (&cmd.target() != &list || !dev_.recording_ || list.inRenderPass_) {
        return std::unexpected(Error{kExitUsage, "d3d11: foreign commands need the open frame, outside a render pass"});
    }
    list.begin(); // ClearState: no view of a texture stays bound where the native code binds another one
    ForeignCommands c;
    c.d3d11Context = static_cast<ID3D11DeviceContext*>(dev_.context_.Get());
    auto r = record(c);
    list.begin();
    list.foreignRecorded_ = true;
    dev_.drainMessages();
    return r;
}

void D3D11Foreign::defer(std::function<void()> release) {
    dev_.releases_.push_back({dev_.frameSerial_, nullptr, std::move(release)});
    if (!dev_.recording_) {
        dev_.closeReleases();
    }
}

std::string D3D11Foreign::vulkanNeedsMissing(std::string_view) const {
    return "not a Vulkan device";
}

bool D3D11CommandList::drawWithoutPipeline() {
    if (foreignRecorded_) {
        dev_.reportValidation("draw without a pipeline (setPipeline first); draw skipped");
    }
    return foreignRecorded_;
}

void D3D11Device::closeReleases() {
    ComPtr<ID3D11Query> done;
    for (Release& r : releases_) {
        if (r.done) {
            continue;
        }
        if (!done) {
            const D3D11_QUERY_DESC qd{D3D11_QUERY_EVENT, 0};
            if (const HRESULT hr = device_->CreateQuery(&qd, &done); FAILED(hr)) {
                ENG_LOG_ERROR("{}", hrError("CreateQuery (deferred release)", hr).message);
                return; // the device is gone
            }
            context_->End(done.Get());
        }
        r.done = done;
    }
}

void D3D11Device::runReleases(uint64_t lastFrame) {
    const auto due = std::stable_partition(releases_.begin(), releases_.end(), [&](const Release& r) { return r.frame > lastFrame; });
    // Out of the list first: a release may defer again.
    std::vector<Release> run(std::make_move_iterator(due), std::make_move_iterator(releases_.end()));
    releases_.erase(due, releases_.end());
    for (Release& r : run) {
        // Usually finished long ago. A removed device ends the wait: GetData fails then.
        while (r.done && context_->GetData(r.done.Get(), nullptr, 0, 0) == S_FALSE) {
            std::this_thread::yield();
        }
        r.fn();
    }
}

} // namespace eng::rhi::d3d11
