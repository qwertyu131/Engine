#include "UpscaleHarness.h"

#include "renderer/Jitter.h"
#include "rhi/ShaderLibrary.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <tuple>
#include <utility>

namespace eng::upscale::test {

namespace {

using rhi::Format;
using rhi::ResourceState;
using rhi::TextureHandle;
using rhi::TextureUsage;
using Rgba = std::array<float, 4>;
using Float2 = std::array<float, 2>;

// --- the pattern on the CPU ---------------------------------------------------------------------------

// patternAt of shaders/test/upscale_pattern.hlsl, without the mask: change both together.
Rgba patternAt(float x, float y, Pattern pattern, bool lit) {
    if (pattern == Pattern::Constant) {
        return {0.18f, 0.18f, 0.18f, 1.0f};
    }
    if (pattern == Pattern::Box) {
        const bool in = x > kBox[0] && y > kBox[1] && x < kBox[2] && y < kBox[3];
        const std::array<float, 3>& c = in ? kBoxColor : kPlateColor;
        return {c[0], c[1], c[2], 1.0f};
    }
    const bool b = pattern == Pattern::B;
    if (b) {
        std::swap(x, y);
        x += 31.3f;
        y += 17.7f;
    }
    const float tx = x - std::floor(x / 96.0f) * 96.0f, ty = y - std::floor(y / 96.0f) * 96.0f;
    Rgba c;
    if (tx < 48.0f && ty < 48.0f) {
        const float cell = std::floor(tx / 5.37f) + std::floor(ty / 5.37f);
        c = cell - 2.0f * std::floor(cell / 2.0f) > 0.5f ? Rgba{0.9f, 0.7f, 0.4f, 1.0f} : Rgba{0.05f, 0.05f, 0.1f, 1.0f};
    } else if (ty < 48.0f) {
        const float s = (tx + 0.37f * ty) / 6.1f;
        c = s - std::floor(s) < 0.2f ? Rgba{0.8f, 0.9f, 1.0f, 1.0f} : Rgba{0.1f, 0.1f, 0.1f, 1.0f};
    } else if (tx < 48.0f) {
        const float g = tx / 48.0f;
        c = {g, 1.0f - g, 0.3f, 1.0f};
    } else {
        const float dx = tx - 72.3f, dy = ty - 71.7f;
        c = dx * dx + dy * dy < 16.8f ? Rgba{40.0f, 36.0f, 30.0f, 1.0f} : Rgba{0.2f, 0.25f, 0.2f, 1.0f};
        if (lit && std::abs(tx - 56.2f) < 5.1f && std::abs(ty - 87.8f) < 5.1f) {
            c = {2.0f, 1.5f, 0.5f, 1.0f};
        }
    }
    return b ? Rgba{c[2], c[0], c[1], 1.0f} : c;
}

Float2 shiftOf(const Run& r, uint32_t frame) {
    return {r.pixelsPerFrame[0] * float(frame), r.pixelsPerFrame[1] * float(frame)};
}
bool litIn(const Run& r, uint32_t frame) {
    return r.flicker && frame % 2 == 1;
}
uint32_t lastFrame(const Run& r) {
    return std::max(r.frames, 1u) - 1;
}

// --- the GPU side ---------------------------------------------------------------------------------------

struct PatternParams { // the cbuffer of upscale_pattern.hlsl
    float outputSize[2], shift[2];
    float clipOffset[2], depth, pattern;
    float motion[2], lit, unused;
    float solid[4];
};
static_assert(sizeof(PatternParams) == 64);

constexpr float kSolid[4] = {0.2f, 0.4f, 0.6f, 1.0f};
constexpr uint32_t kSolidSize = 8;

float halfToFloat(uint16_t h) {
    const uint32_t sign = uint32_t(h & 0x8000u) << 16, exponent = (h >> 10) & 31u, mantissa = h & 1023u;
    if (exponent == 0) {
        const float f = float(mantissa) * 0x1p-24f;
        return sign ? -f : f;
    }
    return std::bit_cast<float>(sign | (exponent == 31 ? 0x7F800000u : (exponent + 112) << 23) | (mantissa << 13));
}

// The objects of one run, destroyed at its end on every path.
class Session {
public:
    explicit Session(rhi::IDevice& device) : device_(device) {}
    ~Session() {
        for (const rhi::Handle h : owned_) {
            device_.destroy(h);
        }
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Result<ImageF> run(IUpscaler& upscaler, const Run& r);

private:
    Result<TextureHandle> texture(Size size, Format format, TextureUsage usage, const char* name) {
        rhi::TextureDesc d;
        d.width = size.width;
        d.height = size.height;
        d.format = format;
        d.usage = usage;
        d.debugName = name;
        return own(device_.createTexture(d));
    }
    Result<rhi::PipelineHandle> pipeline(const char* vs, const char* ps, std::vector<Format> colors, Format depth);
    // The bind group of PatternParams for `p`, for this frame.
    Result<rhi::BindGroupHandle> params(rhi::PipelineHandle p, const PatternParams& values);
    Result<void> frame(rhi::ICommandList& cmd, IUpscaler& upscaler, const Run& r, uint32_t index);
    void barrier(rhi::ICommandList& cmd, std::span<const TextureHandle> textures, ResourceState from, ResourceState to) {
        std::vector<rhi::TextureBarrier> b;
        for (const TextureHandle t : textures) {
            b.push_back({t, from, to});
        }
        cmd.barrier(std::span<const rhi::TextureBarrier>(b));
    }
    template <class H>
    Result<H> own(Result<H> h) {
        if (h) {
            owned_.push_back(*h);
        }
        return h;
    }

    rhi::IDevice& device_;
    std::vector<rhi::Handle> owned_;
    rhi::PipelineHandle draw_, solid_;
    TextureHandle color_, depth_, motion_, reactive_, output_, after_;
    Size render_;
};

Result<rhi::PipelineHandle> Session::pipeline(const char* vs, const char* ps, std::vector<Format> colors, Format depth) {
    rhi::ShaderHandle shaders[2];
    for (size_t i = 0; i < 2; ++i) {
        const auto blob = rhi::ShaderLibrary::load(rhi::pathFromUtf8(ENG_TEST_RHI_SHADER_DIR), "upscale_pattern", i == 0 ? vs : ps,
                                                   device_.caps().backend, "default");
        if (!blob) {
            return std::unexpected(blob.error());
        }
        const auto s = own(device_.createShader(*blob));
        if (!s) {
            return std::unexpected(s.error());
        }
        shaders[i] = *s;
    }
    rhi::GraphicsPipelineDesc pd;
    pd.vs = shaders[0];
    pd.ps = shaders[1];
    pd.colorFormats = std::move(colors);
    pd.depthFormat = depth;
    pd.depth = {depth != Format::Unknown, depth != Format::Unknown, rhi::CompareOp::Less};
    pd.debugName = ps;
    return own(device_.createGraphicsPipeline(pd));
}

Result<rhi::BindGroupHandle> Session::params(rhi::PipelineHandle p, const PatternParams& values) {
    const rhi::BufferBinding cb = device_.allocTransient(sizeof(values));
    if (!cb.buffer) {
        return std::unexpected(Error{2, "upscale harness: no transient memory"});
    }
    std::memcpy(cb.cpu, &values, sizeof(values));
    return device_.createBindGroup({p, 3, {{"PatternParams", cb}}});
}

Result<void> Session::frame(rhi::ICommandList& cmd, IUpscaler& upscaler, const Run& r, uint32_t index) {
    const Float2 jitter = r.jitter ? renderer::jitterOffset(index, jitterPhases(r.quality)) : Float2{};
    std::array<float, 16> proj{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    renderer::applyJitter(proj, jitter, {render_.width, render_.height});
    const Float2 shift = shiftOf(r, index);
    PatternParams p{};
    p.outputSize[0] = float(r.output.width);
    p.outputSize[1] = float(r.output.height);
    p.shift[0] = shift[0];
    p.shift[1] = shift[1];
    p.clipOffset[0] = proj[12];
    p.clipOffset[1] = proj[13];
    p.depth = kPlaneDepth;
    p.pattern = float(r.pattern);
    p.motion[0] = r.pixelsPerFrame[0] / float(r.output.width);
    p.motion[1] = r.pixelsPerFrame[1] / float(r.output.height);
    p.lit = litIn(r, index) ? 1.0f : 0.0f;
    std::copy(std::begin(kSolid), std::end(kSolid), p.solid);

    const TextureHandle colors[] = {color_, motion_, reactive_};
    const TextureHandle inputs[] = {color_, motion_, reactive_, depth_};
    const ResourceState before = index == 0 ? ResourceState::Undefined : ResourceState::ComputeRead;
    barrier(cmd, colors, before, ResourceState::RenderTarget);
    barrier(cmd, {&depth_, 1}, before, ResourceState::DepthWrite);
    const auto group = params(draw_, p);
    if (!group) {
        return std::unexpected(group.error());
    }
    rhi::RenderPassDesc rp;
    for (const TextureHandle t : colors) {
        rp.colors.push_back({t, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}});
    }
    rp.depth = {depth_, rhi::LoadOp::Clear, rhi::StoreOp::Store, 1.0f};
    cmd.beginRenderPass(rp);
    cmd.setViewport({0, 0, float(render_.width), float(render_.height), 0, 1});
    cmd.setScissor({0, 0, render_.width, render_.height});
    cmd.setPipeline(draw_);
    cmd.setBindGroup(3, *group);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    device_.destroy(*group);
    barrier(cmd, colors, ResourceState::RenderTarget, ResourceState::ComputeRead);
    barrier(cmd, {&inputs[3], 1}, ResourceState::DepthWrite, ResourceState::ComputeRead);
    barrier(cmd, {&output_, 1}, index == 0 ? ResourceState::Undefined : ResourceState::ComputeWrite, ResourceState::ComputeWrite);

    Frame f;
    f.color = color_;
    f.depth = depth_;
    f.motion = motion_;
    f.reactive = r.reactiveMask ? reactive_ : TextureHandle{};
    f.output = output_;
    f.jitterPixels = jitter;
    f.render = render_;
    f.outputSize = r.output;
    f.znear = kZnear;
    f.zfar = kZfar;
    f.yfov = kYfov;
    f.frameMs = kFrameMs;
    f.reset = r.reset && index == 0;
    if (auto done = upscaler.record(cmd, f); !done) {
        return done;
    }

    // The draw after the upscaler, as bloom would be in the renderer.
    const auto solid = params(solid_, p);
    if (!solid) {
        return std::unexpected(solid.error());
    }
    // The pass after the upscaler reads the output in the same command list, as in a renderer: an SDK may have written it in
    // another stage than ComputeWrite has.
    barrier(cmd, {&output_, 1}, ResourceState::ComputeWrite, ResourceState::ShaderRead);
    barrier(cmd, {&output_, 1}, ResourceState::ShaderRead, ResourceState::ComputeWrite);
    barrier(cmd, {&after_, 1}, index == 0 ? ResourceState::Undefined : ResourceState::RenderTarget, ResourceState::RenderTarget);
    rhi::RenderPassDesc ap;
    ap.colors.push_back({after_, rhi::LoadOp::Clear, rhi::StoreOp::Store, {0, 0, 0, 0}});
    cmd.beginRenderPass(ap);
    cmd.setViewport({0, 0, float(kSolidSize), float(kSolidSize), 0, 1});
    cmd.setScissor({0, 0, kSolidSize, kSolidSize});
    cmd.setPipeline(solid_);
    cmd.setBindGroup(3, *solid);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    device_.destroy(*solid);
    return {};
}

Result<ImageF> Session::run(IUpscaler& upscaler, const Run& r) {
    const auto size = upscaler.optimalRenderSize(r.quality, r.output);
    if (!size) {
        return std::unexpected(size.error());
    }
    render_ = *size;
    if (auto done = upscaler.configure(r.quality, r.output); !done) {
        return std::unexpected(done.error());
    }
    // The usage flags of the renderer (PostPass.cpp, Passes.cpp); the output also those of Upscaler.h Frame::output, and
    // CopySrc to be read here.
    constexpr TextureUsage kTarget = TextureUsage::RenderTarget | TextureUsage::Sampled;
    constexpr TextureUsage kDepth = TextureUsage::DepthStencil | TextureUsage::Sampled;
    constexpr TextureUsage kOutput = kTarget | TextureUsage::Storage | TextureUsage::CopyDst | TextureUsage::CopySrc;
    const auto keep = [](auto& to, auto from, Error& error) {
        if (from) {
            to = *from;
        } else {
            error = from.error();
        }
        return from.has_value();
    };
    Error error;
    if (!keep(draw_, pipeline("VSPattern", "PSPattern", {Format::RGBA16_FLOAT, Format::RG16_FLOAT, Format::R8_UNORM}, Format::D32_FLOAT),
              error) ||
        !keep(solid_, pipeline("VSFull", "PSSolid", {Format::RGBA8_UNORM}, Format::Unknown), error) ||
        !keep(color_, texture(render_, Format::RGBA16_FLOAT, kTarget, "harness color"), error) ||
        !keep(depth_, texture(render_, Format::D32_FLOAT, kDepth, "harness depth"), error) ||
        !keep(motion_, texture(render_, Format::RG16_FLOAT, kTarget, "harness motion"), error) ||
        !keep(reactive_, texture(render_, Format::R8_UNORM, kTarget, "harness reactive"), error) ||
        !keep(output_, texture(r.output, Format::RGBA16_FLOAT, kOutput, "harness output"), error) ||
        !keep(after_, texture({kSolidSize, kSolidSize}, Format::RGBA8_UNORM, kTarget | TextureUsage::CopySrc, "harness after"), error)) {
        return std::unexpected(error);
    }
    for (uint32_t i = 0; i <= lastFrame(r); ++i) {
        rhi::ICommandList& cmd = device_.beginFrame();
        const auto recorded = frame(cmd, upscaler, r, i);
        const auto submitted = device_.submitAndWait(); // also after an error: the frame is open
        if (!recorded) {
            return std::unexpected(recorded.error());
        }
        if (!submitted) {
            return std::unexpected(submitted.error());
        }
    }
    const auto after = device_.readback(after_);
    if (!after) {
        return std::unexpected(after.error());
    }
    for (size_t i = 0; i < after->rgba8.size(); ++i) {
        if (std::abs(float(after->rgba8[i]) - 255.0f * kSolid[i % 4]) > 1.0f) {
            return std::unexpected(Error{4, "upscale harness: the quad drawn after the upscaler has a wrong colour"});
        }
    }
    const auto bytes = device_.readbackSubresource(output_, 0, 0);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    ImageF out{r.output.width, r.output.height, {}};
    out.pixels.resize(size_t(out.width) * out.height);
    std::vector<std::array<uint16_t, 4>> half(out.pixels.size());
    std::memcpy(half.data(), bytes->data(), std::min(bytes->size(), half.size() * sizeof(half[0])));
    for (size_t i = 0; i < half.size(); ++i) {
        std::ranges::transform(half[i], out.pixels[i].begin(), halfToFloat);
    }
    return out;
}

} // namespace

Result<ImageF> run(rhi::IDevice& device, IUpscaler& upscaler, const Run& r) {
    return Session(device).run(upscaler, r);
}

ImageF sampled(const Run& r, uint32_t frame, Size size, std::array<float, 2> jitterPixels) {
    ImageF out{size.width, size.height, {}};
    out.pixels.reserve(size_t(size.width) * size.height);
    const Float2 shift = shiftOf(r, frame);
    const float sx = float(r.output.width) / float(size.width), sy = float(r.output.height) / float(size.height);
    for (uint32_t y = 0; y < size.height; ++y) {
        for (uint32_t x = 0; x < size.width; ++x) {
            out.pixels.push_back(patternAt((float(x) + 0.5f - jitterPixels[0]) * sx - shift[0],
                                           (float(y) + 0.5f - jitterPixels[1]) * sy - shift[1], r.pattern, litIn(r, frame)));
        }
    }
    return out;
}

ImageF truth(const Run& r) {
    constexpr uint32_t kGrid = 8; // 8 x 8 samples per pixel
    const uint32_t frame = lastFrame(r);
    const Float2 shift = shiftOf(r, frame);
    const bool lit = litIn(r, frame);
    ImageF out{r.output.width, r.output.height, {}};
    out.pixels.reserve(size_t(out.width) * out.height);
    for (uint32_t y = 0; y < out.height; ++y) {
        for (uint32_t x = 0; x < out.width; ++x) {
            Rgba sum{};
            for (uint32_t s = 0; s < kGrid * kGrid; ++s) {
                const Rgba c = patternAt(float(x) + (float(s % kGrid) + 0.5f) / kGrid - shift[0],
                                         float(y) + (float(s / kGrid) + 0.5f) / kGrid - shift[1], r.pattern, lit);
                for (size_t i = 0; i < 4; ++i) {
                    sum[i] += c[i];
                }
            }
            for (float& v : sum) {
                v /= float(kGrid * kGrid);
            }
            out.pixels.push_back(sum);
        }
    }
    return out;
}

ImageF bilinear(const Run& r) {
    const Size size = renderSize(r.quality, r.output);
    const ImageF in = sampled(r, lastFrame(r), size, {});
    ImageF out{r.output.width, r.output.height, {}};
    out.pixels.reserve(size_t(out.width) * out.height);
    const auto axis = [](uint32_t i, uint32_t n, uint32_t from) { // the two texels and the weight of the second
        const float p = std::clamp((float(i) + 0.5f) / float(n) * float(from) - 0.5f, 0.0f, float(from - 1));
        const uint32_t a = static_cast<uint32_t>(p);
        return std::tuple(a, std::min(a + 1, from - 1), p - float(a));
    };
    for (uint32_t y = 0; y < out.height; ++y) {
        const auto [y0, y1, fy] = axis(y, out.height, size.height);
        for (uint32_t x = 0; x < out.width; ++x) {
            const auto [x0, x1, fx] = axis(x, out.width, size.width);
            Rgba c;
            for (size_t i = 0; i < 4; ++i) {
                c[i] = std::lerp(std::lerp(in.at(x0, y0)[i], in.at(x1, y0)[i], fx), std::lerp(in.at(x0, y1)[i], in.at(x1, y1)[i], fx), fy);
            }
            out.pixels.push_back(c);
        }
    }
    return out;
}

double rms(const ImageF& a, const ImageF& b) {
    constexpr uint32_t kBorder = 16;
    constexpr double kInfinite = std::numeric_limits<double>::infinity();
    if (a.width != b.width || a.height != b.height || a.width <= 2 * kBorder || a.height <= 2 * kBorder) {
        return kInfinite;
    }
    const auto tonemap = [](float v) { // an upscaler may undershoot 0
        const double x = std::max(double(v), 0.0);
        return x / (1.0 + x);
    };
    double sum = 0.0;
    for (uint32_t y = kBorder; y < a.height - kBorder; ++y) {
        for (uint32_t x = kBorder; x < a.width - kBorder; ++x) {
            for (size_t c = 0; c < 3; ++c) {
                const float va = a.at(x, y)[c], vb = b.at(x, y)[c];
                if (!std::isfinite(va) || !std::isfinite(vb)) {
                    return kInfinite;
                }
                const double d = tonemap(va) - tonemap(vb);
                sum += d * d;
            }
        }
    }
    return std::sqrt(sum / (3.0 * (a.width - 2 * kBorder) * (a.height - 2 * kBorder)));
}

} // namespace eng::upscale::test
