#pragma once
// An exact temporal upscaler out of plain RHI passes: the truth-telling stand-in for an SDK in the tests of the harness
// (test_harness.cpp, plan F9 Task 3) and of the renderer (../renderer/test_upscale_pass.cpp, Task 8).
#include "UpscaleHarness.h"

#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#include <array>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace eng::upscale::test {

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}

// Puts every input texel back to where its scene point is in the last frame of the run and averages what falls into an output
// pixel. A pixel without a sample shows the nearest texel of the last input.
class Averager final : public IUpscaler {
public:
    enum class Show : uint8_t {
        Average,
        Inputs, // (depth, motion.x, motion.y, reactive) of the last frame
    };
    // `frames`: the length of the run. The signs are used as an SDK adapter uses them: on the values of Frame.
    Averager(rhi::IDevice& device, const Run& r, Show show = Show::Average, Kind kind = Kind::None)
        : device_(device), signs_(r.signs), frames_(r.frames), show_(show), kind_(kind) {
        using rhi::Format;
        average_ = pipeline("PSAverage", {Format::RGBA16_FLOAT, Format::RGBA16_FLOAT}, true);
        resolve_ = pipeline("PSResolve", {Format::RGBA16_FLOAT}, false);
        inputs_ = pipeline("PSInputs", {Format::RGBA16_FLOAT}, false);
    }
    ~Averager() override {
        freeTextures();
        for (const rhi::PipelineHandle p : {average_, resolve_, inputs_}) {
            device_.destroy(p);
        }
    }

    std::vector<Frame> seen;
    std::string failWith;   // record() returns this error
    bool onlyLast = false;  // no average: every frame starts anew
    bool dropReset = false; // the average starts after a frame with Frame.reset, whose motion means nothing
    Quality configured = Quality::Native;

    Kind kind() const override { return kind_; }
    Result<Size> optimalRenderSize(Quality q, Size output) override { return renderSize(q, output); }
    Result<void> configure(Quality q, Size output) override {
        configured = q;
        if (output == size_) {
            return {};
        }
        size_ = output;
        fresh_ = true;
        freeTextures();
        for (rhi::TextureHandle& t : sums_) {
            rhi::TextureDesc d;
            d.width = output.width;
            d.height = output.height;
            d.format = rhi::Format::RGBA16_FLOAT;
            d.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
            d.debugName = "averager";
            t = must(device_.createTexture(d));
        }
        return {};
    }

    Result<void> record(rhi::ICommandList& cmd, const Frame& f) override {
        if (!failWith.empty()) {
            return std::unexpected(Error{5, failWith});
        }
        const bool first = std::exchange(fresh_, false);
        seen.push_back(f);
        std::vector<rhi::TextureHandle> inputs = {f.color, f.depth, f.motion};
        if (f.reactive) {
            inputs.push_back(f.reactive);
        }
        barrier(cmd, inputs, rhi::ResourceState::ComputeRead, rhi::ResourceState::ShaderRead);
        const float left = float(frames_ - seen.size());
        const float params[8] = {float(f.render.width),
                                 float(f.render.height),
                                 float(f.outputSize.width),
                                 float(f.outputSize.height),
                                 f.jitterPixels[0] * signs_.jitter,
                                 f.jitterPixels[1] * signs_.jitter,
                                 signs_.motion * left,
                                 0.0f};
        const rhi::BufferBinding cb = device_.allocTransient(sizeof(params));
        REQUIRE(cb.buffer);
        std::memcpy(cb.cpu, params, sizeof(params));

        const std::vector<rhi::TextureHandle> sums(sums_.begin(), sums_.end());
        barrier(cmd, sums, first ? rhi::ResourceState::Undefined : rhi::ResourceState::ShaderRead, rhi::ResourceState::RenderTarget);
        const bool dropped = dropReset && std::exchange(afterReset_, f.reset);
        const rhi::LoadOp load = first || onlyLast || f.reset || dropped ? rhi::LoadOp::Clear : rhi::LoadOp::Load;
        draw(cmd, average_, sums, load, f.outputSize, {{"AverageParams", cb}, {"colorTexture", f.color}, {"motionTexture", f.motion}});
        barrier(cmd, sums, rhi::ResourceState::RenderTarget, rhi::ResourceState::ShaderRead);

        barrier(cmd, {f.output}, rhi::ResourceState::ComputeWrite, rhi::ResourceState::RenderTarget);
        if (show_ == Show::Average) {
            draw(cmd, resolve_, {f.output}, rhi::LoadOp::Clear, f.outputSize,
                 {{"AverageParams", cb}, {"colorTexture", f.color}, {"sumTexture", sums_[0]}, {"countTexture", sums_[1]}});
        } else {
            draw(cmd, inputs_, {f.output}, rhi::LoadOp::Clear, f.outputSize,
                 {{"AverageParams", cb}, {"depthTexture", f.depth}, {"motionTexture", f.motion},
                  {"reactiveTexture", f.reactive ? f.reactive : f.depth}});
        }
        barrier(cmd, {f.output}, rhi::ResourceState::RenderTarget, rhi::ResourceState::ComputeWrite);
        barrier(cmd, inputs, rhi::ResourceState::ShaderRead, rhi::ResourceState::ComputeRead);
        return {};
    }

private:
    rhi::PipelineHandle pipeline(const char* ps, std::vector<rhi::Format> formats, bool add) {
        const auto shader = [&](const char* entry) {
            return must(device_.createShader(must(rhi::ShaderLibrary::load(rhi::pathFromUtf8(ENG_TEST_RHI_SHADER_DIR), "upscale_pattern",
                                                                           entry, device_.caps().backend, "default"))));
        };
        rhi::GraphicsPipelineDesc pd;
        pd.vs = shader("VSFull");
        pd.ps = shader(ps);
        pd.blend.assign(formats.size(), {add, add}); // the shader writes alpha 0: a sum
        pd.colorFormats = std::move(formats);
        pd.debugName = ps;
        const rhi::PipelineHandle p = must(device_.createGraphicsPipeline(pd));
        device_.destroy(pd.vs);
        device_.destroy(pd.ps);
        return p;
    }
    static void barrier(rhi::ICommandList& cmd, const std::vector<rhi::TextureHandle>& textures, rhi::ResourceState from, rhi::ResourceState to) {
        std::vector<rhi::TextureBarrier> b;
        for (const rhi::TextureHandle t : textures) {
            b.push_back({t, from, to});
        }
        cmd.barrier(std::span<const rhi::TextureBarrier>(b));
    }
    void draw(rhi::ICommandList& cmd, rhi::PipelineHandle p, const std::vector<rhi::TextureHandle>& targets, rhi::LoadOp load, Size size,
              std::vector<rhi::BindGroupEntry> entries) {
        rhi::RenderPassDesc rp;
        for (const rhi::TextureHandle t : targets) {
            rp.colors.push_back({t, load, rhi::StoreOp::Store, {0, 0, 0, 0}});
        }
        const rhi::BindGroupHandle group = must(device_.createBindGroup({p, 3, std::move(entries)}));
        cmd.beginRenderPass(rp);
        cmd.setViewport({0, 0, float(size.width), float(size.height), 0, 1});
        cmd.setScissor({0, 0, size.width, size.height});
        cmd.setPipeline(p);
        cmd.setBindGroup(3, group);
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        device_.destroy(group);
    }
    void freeTextures() {
        for (rhi::TextureHandle& t : sums_) {
            if (t) {
                device_.destroy(t);
            }
            t = {};
        }
    }

    rhi::IDevice& device_;
    TestSigns signs_;
    uint32_t frames_;
    Show show_;
    Kind kind_;
    Size size_;
    bool fresh_ = true;       // the sums are new textures
    bool afterReset_ = false; // the last frame had Frame.reset
    rhi::PipelineHandle average_, resolve_, inputs_;
    std::array<rhi::TextureHandle, 2> sums_{}; // sum of the samples, their number
};

} // namespace eng::upscale::test
