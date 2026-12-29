#pragma once
// An rhi::IDevice without a GPU (plan F8 Task 2): it records the command-list calls as text and counts live textures, for
// tests of code that only orders commands. A texture is named by its debugName. What the frame graph does not use fails.
#include "rhi/Rhi.h"

#include <format>
#include <map>
#include <string>
#include <vector>

namespace eng::test {

inline const char* stateName(rhi::ResourceState s) {
    switch (s) {
    case rhi::ResourceState::Undefined: return "Undefined";
    case rhi::ResourceState::RenderTarget: return "RenderTarget";
    case rhi::ResourceState::DepthWrite: return "DepthWrite";
    case rhi::ResourceState::ShaderRead: return "ShaderRead";
    case rhi::ResourceState::CopySrc: return "CopySrc";
    case rhi::ResourceState::CopyDst: return "CopyDst";
    case rhi::ResourceState::Present: return "Present";
    case rhi::ResourceState::ComputeRead: return "ComputeRead";
    case rhi::ResourceState::ComputeWrite: return "ComputeWrite";
    }
    return "?";
}

class FakeDevice final : public rhi::IDevice, public rhi::ICommandList {
public:
    // The calls since the last clear():
    //   "barrier a: X -> Y, b: X -> Y"   one barrier() call
    //   "begin color a Clear Store (r,g,b,a); depth b Load DontCare 1"
    //   "end", "draw <n>"
    std::vector<std::string> log;
    std::map<uint32_t, rhi::TextureDesc> textures; // alive
    uint32_t created = 0;
    bool failTextures = false; // createTexture gives Error{5}
    bool resources = false;    // also buffers and samplers, for GpuModel
    std::map<uint32_t, rhi::SamplerDesc> samplers; // alive; the ids rise

    std::string name(rhi::TextureHandle t) const {
        const auto it = textures.find(t.id);
        return it == textures.end() ? std::format("#{}", t.id) : it->second.debugName;
    }
    rhi::TextureHandle texture(const std::string& debugName) {
        rhi::TextureDesc d;
        d.debugName = debugName;
        return *createTexture(d);
    }

    // ICommandList
    void barrier(std::span<const rhi::TextureBarrier> barriers) override {
        std::string s = "barrier";
        for (size_t i = 0; i < barriers.size(); ++i) {
            s += std::format("{} {}: {} -> {}", i ? "," : "", name(barriers[i].texture), stateName(barriers[i].before),
                             stateName(barriers[i].after));
        }
        log.push_back(s);
    }
    void barrier(std::span<const rhi::BufferBarrier>) override { log.push_back("buffer barrier"); }
    void beginRenderPass(const rhi::RenderPassDesc& d) override {
        static constexpr const char* kLoad[] = {"Load", "Clear", "DontCare"};
        static constexpr const char* kStore[] = {"Store", "DontCare"};
        std::string s = "begin";
        for (const rhi::ColorAttachment& c : d.colors) {
            s += std::format(" color {} {} {}", name(c.texture), kLoad[int(c.load)], kStore[int(c.store)]);
            if (c.load == rhi::LoadOp::Clear) {
                s += std::format(" ({},{},{},{})", c.clear[0], c.clear[1], c.clear[2], c.clear[3]);
            }
        }
        if (d.depth.texture) {
            s += std::format(" depth {} {} {}", name(d.depth.texture), kLoad[int(d.depth.load)], kStore[int(d.depth.store)]);
            if (d.depth.load == rhi::LoadOp::Clear) {
                s += std::format(" ({})", d.depth.clearDepth);
            }
        }
        log.push_back(s);
    }
    void endRenderPass() override { log.push_back("end"); }
    void setPipeline(rhi::PipelineHandle) override {}
    void setBindGroup(uint32_t, rhi::BindGroupHandle) override {}
    void setVertexBuffer(uint32_t, rhi::BufferHandle, uint64_t) override {}
    void setIndexBuffer(rhi::BufferHandle, rhi::IndexType, uint64_t) override {}
    void setViewport(const rhi::Viewport&) override {}
    void setScissor(const rhi::Rect&) override {}
    void draw(uint32_t vertices, uint32_t, uint32_t, uint32_t) override { log.push_back(std::format("draw {}", vertices)); }
    void drawIndexed(uint32_t indices, uint32_t, uint32_t, int32_t, uint32_t) override {
        log.push_back(std::format("draw {}", indices));
    }
    void dispatch(uint32_t, uint32_t, uint32_t) override { log.push_back("dispatch"); }
    void generateMips(rhi::TextureHandle t) override { log.push_back("mips " + name(t)); }

    // IDevice
    const rhi::DeviceCaps& caps() const override { return caps_; }
    Result<rhi::TextureHandle> createTexture(const rhi::TextureDesc& d, std::span<const rhi::SubresourceData> = {}) override {
        if (failTextures) {
            return std::unexpected(Error{5, "fake device: no texture"});
        }
        ++created;
        textures[++next_] = d;
        return rhi::TextureHandle{next_};
    }
    void destroy(rhi::Handle h) override {
        if (h.type == rhi::HandleType::Texture) {
            textures.erase(h.id);
        }
        if (h.type == rhi::HandleType::Sampler) {
            samplers.erase(h.id);
        }
    }
    rhi::ICommandList& beginFrame() override { return *this; }
    Result<void> submitAndWait() override { return {}; }
    uint32_t validationErrorCount() const override { return 0; }
    rhi::NativeHandles nativeHandles() const override { return {}; }
    double gpuFrameMs() const override { return 0.0; }
    Result<rhi::BufferHandle> createBuffer(const rhi::BufferDesc&, std::span<const std::byte> = {}) override {
        if (!resources) {
            return none();
        }
        return rhi::BufferHandle{++next_};
    }
    Result<void> updateBuffer(rhi::BufferHandle, std::span<const std::byte>) override { return none(); }
    Result<rhi::SamplerHandle> createSampler(const rhi::SamplerDesc& d) override {
        if (!resources) {
            return none();
        }
        samplers[++next_] = d;
        return rhi::SamplerHandle{next_};
    }
    Result<rhi::ShaderHandle> createShader(const rhi::ShaderBlob&) override { return none(); }
    Result<rhi::PipelineHandle> createGraphicsPipeline(const rhi::GraphicsPipelineDesc&) override { return none(); }
    Result<rhi::PipelineHandle> createComputePipeline(const rhi::ComputePipelineDesc&) override { return none(); }
    Result<rhi::BindGroupHandle> createBindGroup(const rhi::BindGroupDesc&) override { return none(); }
    rhi::BufferBinding allocTransient(uint64_t, uint64_t) override { return {}; }
    Result<rhi::SwapchainHandle> createSwapchain(const rhi::SwapchainDesc&) override { return none(); }
    Result<rhi::TextureHandle> acquireNextImage(rhi::SwapchainHandle) override { return none(); }
    Result<void> resizeSwapchain(rhi::SwapchainHandle, uint32_t, uint32_t) override { return none(); }
    Result<void> setSwapchainVsync(rhi::SwapchainHandle, bool) override { return none(); }
    Result<void> present(rhi::SwapchainHandle) override { return none(); }
    Result<rhi::Image> readback(rhi::TextureHandle) override { return none(); }
    Result<std::vector<std::byte>> readbackSubresource(rhi::TextureHandle, uint32_t, uint32_t) override { return none(); }

private:
    static std::unexpected<Error> none() { return std::unexpected(Error{2, "fake device"}); }

    rhi::DeviceCaps caps_;
    uint32_t next_ = 0;
};

} // namespace eng::test
