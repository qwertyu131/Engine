#include "Multisample.h"

#include <bit>
#include <utility>

namespace eng::rhi {

namespace {

std::string samplesText(uint32_t n) {
    return std::to_string(n) + (n == 1 ? " sample" : " samples");
}

std::string named(std::string_view name) {
    return name.empty() ? std::string() : " '" + std::string(name) + "'";
}

} // namespace

bool multisampleFormat(Format f) {
    switch (f) {
    case Format::R8_UNORM:
    case Format::RGBA8_UNORM:
    case Format::RGBA8_SRGB:
    case Format::BGRA8_UNORM:
    case Format::BGRA8_SRGB:
    case Format::RG16_FLOAT:
    case Format::RGBA16_FLOAT:
    case Format::D32_FLOAT:
    case Format::D24_UNORM_S8_UINT:
        return true;
    default:
        return false;
    }
}

Result<void> checkSampleCount(uint32_t count, uint32_t possible, std::string_view what) {
    if (std::has_single_bit(count) && (possible & count) != 0) {
        return {};
    }
    std::string m = std::string(what) + ": " + samplesText(count) + ", possible are ";
    bool first = true;
    for (uint32_t n = 1; n != 0; n <<= 1) {
        if ((possible & n) != 0) {
            m += (first ? "" : ", ") + std::to_string(n);
            first = false;
        }
    }
    return std::unexpected(Error{kExitUsage, std::move(m)});
}

Result<void> checkTextureSamples(const TextureDesc& desc, bool initialData, uint32_t possible, std::string_view backend) {
    if (desc.sampleCount == 1) {
        return {};
    }
    const std::string what = std::string(backend) + ": createTexture" + named(desc.debugName);
    if (auto r = checkSampleCount(desc.sampleCount, possible, what + " (" + toString(desc.format) + ")"); !r) {
        return r;
    }
    const char* wrong = desc.mipLevels != 1                       ? "more than one mip level"
                        : desc.arrayLayers != 1 || desc.cube      ? "more than one layer"
                        : initialData                             ? "initial data"
                        : desc.usage != TextureUsage::RenderTarget && desc.usage != TextureUsage::DepthStencil
                            ? "a usage other than only RenderTarget or only DepthStencil"
                            : nullptr;
    if (wrong) {
        return std::unexpected(
            Error{kExitUsage, what + ": a texture with " + samplesText(desc.sampleCount) + " cannot have " + wrong});
    }
    return {};
}

Result<void> checkPipelineSamples(const GraphicsPipelineDesc& desc, const std::function<uint32_t(Format)>& possible,
                                  std::string_view backend) {
    if (desc.sampleCount == 1) {
        return {};
    }
    uint32_t counts = ~0u;
    std::string formats;
    const auto add = [&](Format f) {
        if (f != Format::Unknown) {
            counts &= possible(f);
            formats += (formats.empty() ? "" : ", ") + std::string(toString(f));
        }
    };
    for (const Format f : desc.colorFormats) {
        add(f);
    }
    add(desc.depthFormat);
    if (formats.empty()) {
        counts = 1;
        formats = "no attachment";
    }
    return checkSampleCount(desc.sampleCount, counts,
                            std::string(backend) + ": createGraphicsPipeline" + named(desc.debugName) + " (" + formats + ")");
}

Error multisampleReadback(std::string_view backend) {
    return Error{kExitUsage, std::string(backend) + ": readback of a texture with several samples: resolve it first"};
}

bool PassSamples::refuse(std::string message) {
    if (!error_) {
        error_ = Error{kExitUsage, std::move(message)};
    }
    return false;
}

bool PassSamples::begin(const RenderPassDesc& desc, const Lookup& lookup, std::string_view backend) {
    state_ = State::Refused;
    samples_ = 1;
    const auto what = [&] { return std::string(backend) + ": render pass: "; };
    const TextureDesc* first = nullptr;
    const auto sameCount = [&](const TextureDesc* d) {
        if (!d) {
            return true;
        }
        if (!first) {
            first = d;
            samples_ = d->sampleCount;
            return true;
        }
        return d->sampleCount == samples_ ||
               refuse(what() + "attachment" + named(first->debugName) + " has " + samplesText(samples_) + ", attachment" +
                      named(d->debugName) + " has " + samplesText(d->sampleCount));
    };
    for (const ColorAttachment& c : desc.colors) {
        const TextureDesc* color = lookup(c.texture).desc;
        if (!sameCount(color)) {
            return false;
        }
        if (!c.resolve || !color) {
            continue;
        }
        const AttachmentSamples to = lookup(c.resolve);
        const char* wrong = color->sampleCount == 1 ? "the attachment has one sample"
                            : !to.desc              ? "unknown texture"
                            : to.swapchain          ? "a swapchain image"
                            : to.desc->sampleCount != 1 ? "it has several samples"
                            : !any(to.desc->usage, TextureUsage::RenderTarget) ? "no usage RenderTarget"
                            : to.desc->format != color->format                      ? "it has another format"
                            : to.desc->width != color->width || to.desc->height != color->height ? "it has another size"
                                                                                                 : nullptr;
        if (wrong) {
            return refuse(what() + "attachment" + named(color->debugName) + " cannot resolve into texture" +
                          named(to.desc ? std::string_view(to.desc->debugName) : std::string_view()) + ": " + wrong);
        }
    }
    if (desc.depth.texture && !sameCount(lookup(desc.depth.texture).desc)) {
        return false;
    }
    state_ = State::Open;
    return true;
}

bool PassSamples::draw(uint32_t pipelineSamples, std::string_view pipelineName, std::string_view backend) {
    if (state_ != State::Open) {
        return state_ == State::Closed;
    }
    return pipelineSamples == samples_ ||
           refuse(std::string(backend) + ": draw: pipeline" + named(pipelineName) + " has " + samplesText(pipelineSamples) +
                  ", the render pass has " + samplesText(samples_));
}

std::optional<Error> PassSamples::take() {
    return std::exchange(error_, std::nullopt);
}

} // namespace eng::rhi
