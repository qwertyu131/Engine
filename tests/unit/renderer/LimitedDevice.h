#pragma once
// A real device that claims less than it has (plan F10 Task 13): caps() is the test's, every other call goes to the device
// below. What the claimed caps forbid is an error, as on a device that has not got it: a shader with more storage buffers
// than its stage allows, a uniform buffer or a texture above the largest size, a format it has not got, a compute pipeline
// without compute shaders, a filterable or renderable use of a format that is not.
#include "rhi/Rhi.h"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace eng::test {

class LimitedDevice final : public rhi::IDevice {
public:
    LimitedDevice(rhi::IDevice& device, rhi::DeviceCaps caps) : d_(device), caps_(std::move(caps)) {}

    uint32_t computePipelines = 0; // created since the start
    int readbackExtra = 0;         // bytes that readbackSubresource gives too many, or too few

    const rhi::DeviceCaps& caps() const override { return caps_; }
    Result<rhi::BufferHandle> createBuffer(const rhi::BufferDesc& desc, std::span<const std::byte> init) override {
        return d_.createBuffer(desc, init);
    }
    Result<void> updateBuffer(rhi::BufferHandle b, std::span<const std::byte> data) override { return d_.updateBuffer(b, data); }
    Result<rhi::TextureHandle> createTexture(const rhi::TextureDesc& desc, std::span<const rhi::SubresourceData> init) override {
        const uint32_t largest = desc.cube ? caps_.maxCubeSize : caps_.maxTexture2D;
        if (std::max(desc.width, desc.height) > largest) {
            return refused(std::format("texture '{}': {} x {}, the largest is {}", desc.debugName, desc.width, desc.height, largest));
        }
        if (!caps_.format(desc.format).sample && !caps_.format(desc.format).render && !caps_.format(desc.format).depth) {
            return refused(std::format("texture '{}': the device has no format {}", desc.debugName, rhi::toString(desc.format)));
        }
        const bool target = (static_cast<uint32_t>(desc.usage) & static_cast<uint32_t>(rhi::TextureUsage::RenderTarget)) != 0;
        if (target && !caps_.format(desc.format).render) {
            return refused(std::format("texture '{}': the format is not renderable", desc.debugName));
        }
        if (desc.format == rhi::Format::RGBA32_FLOAT && !caps_.format(desc.format).filter) {
            // The renderer samples every texture of this format with a linear sampler.
            return refused(std::format("texture '{}': the format is not filterable", desc.debugName));
        }
        return d_.createTexture(desc, init);
    }
    Result<rhi::SamplerHandle> createSampler(const rhi::SamplerDesc& desc) override { return d_.createSampler(desc); }
    Result<rhi::ShaderHandle> createShader(const rhi::ShaderBlob& blob) override {
        const rhi::ShaderStage stage = blob.reflection.stage;
        const auto used = static_cast<uint32_t>(
            std::count_if(blob.reflection.resources.begin(), blob.reflection.resources.end(), [](const rhi::ReflectedResource& r) {
                return r.kind == "storage_ro" || r.kind == "storage_rw";
            }));
        const uint32_t limit = stage == rhi::ShaderStage::Vertex     ? caps_.maxStorageBuffers.vertex
                               : stage == rhi::ShaderStage::Fragment ? caps_.maxStorageBuffers.fragment
                                                                     : caps_.maxStorageBuffers.compute;
        if (used > limit) {
            return refused(std::format("shader entry {}: {} storage buffers, the stage has {}", blob.reflection.entry, used, limit));
        }
        for (const rhi::ReflectedResource& r : blob.reflection.resources) {
            if (r.kind == "cbuffer" && r.sizeBytes > caps_.maxUniformBufferBytes) {
                return refused(std::format("shader entry {}: cbuffer {} has {} bytes", blob.reflection.entry, r.name, r.sizeBytes));
            }
        }
        return d_.createShader(blob);
    }
    Result<rhi::PipelineHandle> createGraphicsPipeline(const rhi::GraphicsPipelineDesc& desc) override {
        return d_.createGraphicsPipeline(desc);
    }
    Result<rhi::PipelineHandle> createComputePipeline(const rhi::ComputePipelineDesc& desc) override {
        ++computePipelines;
        return caps_.computeShaders ? d_.createComputePipeline(desc) : refused("no compute shaders");
    }
    Result<rhi::BindGroupHandle> createBindGroup(const rhi::BindGroupDesc& desc) override { return d_.createBindGroup(desc); }
    rhi::BufferBinding allocTransient(uint64_t size, uint64_t align) override { return d_.allocTransient(size, align); }
    Result<rhi::SwapchainHandle> createSwapchain(const rhi::SwapchainDesc& desc) override { return d_.createSwapchain(desc); }
    Result<rhi::TextureHandle> acquireNextImage(rhi::SwapchainHandle s) override { return d_.acquireNextImage(s); }
    Result<void> resizeSwapchain(rhi::SwapchainHandle s, uint32_t w, uint32_t h) override { return d_.resizeSwapchain(s, w, h); }
    Result<void> setSwapchainVsync(rhi::SwapchainHandle s, bool vsync) override { return d_.setSwapchainVsync(s, vsync); }
    void destroy(rhi::Handle h) override { d_.destroy(h); }
    rhi::ICommandList& beginFrame() override { return d_.beginFrame(); }
    Result<void> submitAndWait() override { return d_.submitAndWait(); }
    Result<void> present(rhi::SwapchainHandle s) override { return d_.present(s); }
    Result<rhi::Image> readback(rhi::TextureHandle t) override { return d_.readback(t); }
    Result<std::vector<std::byte>> readbackSubresource(rhi::TextureHandle t, uint32_t mip, uint32_t layer) override {
        auto r = d_.readbackSubresource(t, mip, layer);
        if (r) {
            r->resize(size_t(int64_t(r->size()) + readbackExtra));
        }
        return r;
    }
    uint32_t validationErrorCount() const override { return d_.validationErrorCount(); }
    rhi::NativeHandles nativeHandles() const override { return d_.nativeHandles(); }
    double gpuFrameMs() const override { return d_.gpuFrameMs(); }

private:
    static std::unexpected<Error> refused(std::string why) { return std::unexpected(Error{2, "limited device: " + std::move(why)}); }

    rhi::IDevice& d_;
    rhi::DeviceCaps caps_;
};

} // namespace eng::test
