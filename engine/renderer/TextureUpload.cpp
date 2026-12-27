// glTF image -> GPU texture (plan F3 Task 3). See TextureUpload.h.
#include "TextureUpload.h"

#include "core/ParallelFor.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>

namespace eng::renderer {

namespace {

float srgbToLinear(float v) {
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

float linearToSrgb(float v) {
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

// The byte of a linear colour average in [0, 1]: this expression defines it, SrgbTables gives the same result.
uint8_t srgbByte(float linear) {
    return static_cast<uint8_t>(std::lround(std::clamp(linearToSrgb(linear), 0.0f, 1.0f) * 255.0f));
}

// srgbToLinear and srgbByte without std::pow, which took nine tenths of Renderer::instantiate (plan F8 Task 12).
struct SrgbTables {
    static constexpr uint32_t kBuckets = 4096;
    std::array<float, 256> linear;                // of a byte
    std::array<float, 257> first;                 // [k] = the smallest float whose srgbByte is k or more; [256] is never reached
    std::array<uint8_t, kBuckets + 1> bucketByte; // srgbByte(i / kBuckets)

    SrgbTables() {
        for (uint32_t k = 0; k < 256; ++k) {
            linear[k] = srgbToLinear(static_cast<float>(k) / 255.0f);
        }
        first[0] = 0.0f;
        first[256] = 2.0f;
        for (uint32_t k = 1; k < 256; ++k) { // the bits of floats >= 0 are in the order of their values
            uint32_t low = 0, high = std::bit_cast<uint32_t>(1.0f);
            while (low < high) {
                const uint32_t mid = low + (high - low) / 2;
                if (srgbByte(std::bit_cast<float>(mid)) >= k) {
                    high = mid;
                } else {
                    low = mid + 1;
                }
            }
            first[k] = std::bit_cast<float>(low);
        }
        for (uint32_t i = 0; i <= kBuckets; ++i) {
            bucketByte[i] = srgbByte(static_cast<float>(i) / kBuckets);
        }
    }

    uint8_t byte(float average) const {
        const float v = std::clamp(average, 0.0f, 1.0f);
        uint32_t k = bucketByte[static_cast<uint32_t>(v * kBuckets)]; // exact: kBuckets is a power of two
        while (v >= first[k + 1]) {
            ++k;
        }
        return static_cast<uint8_t>(k);
    }
};

// Next mip level of an RGBA8 image: 2 x 2 box filter (an odd edge clamps), colour channels in linear light for sRGB.
std::vector<uint8_t> downsample(const std::vector<uint8_t>& src, uint32_t w, uint32_t h, bool srgb) {
    static const SrgbTables tables;
    static const std::array<float, 256> unorm = [] {
        std::array<float, 256> t;
        for (uint32_t k = 0; k < 256; ++k) {
            t[k] = static_cast<float>(k) / 255.0f;
        }
        return t;
    }();
    const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
    std::vector<uint8_t> dst(size_t(nw) * nh * 4u);
    const float* const colour = srgb ? tables.linear.data() : unorm.data();
    const auto unormByte = [](float average) { // std::lround(average * 255.0f) of a value in [0, 1]
        return static_cast<uint8_t>(static_cast<double>(std::clamp(average, 0.0f, 1.0f) * 255.0f) + 0.5);
    };
    const auto row = [&](uint32_t y) {
        const uint8_t* const top = src.data() + size_t(std::min(h - 1, 2 * y)) * w * 4u;
        const uint8_t* const bottom = src.data() + size_t(std::min(h - 1, 2 * y + 1)) * w * 4u;
        uint8_t* out = dst.data() + size_t(y) * nw * 4u;
        for (uint32_t x = 0; x < nw; ++x, out += 4) {
            const size_t left = size_t(std::min(w - 1, 2 * x)) * 4u, right = size_t(std::min(w - 1, 2 * x + 1)) * 4u;
            // The order of the sum is part of the result (the last bit of a float).
            for (uint32_t c = 0; c < 3; ++c) {
                const float average =
                    (colour[top[left + c]] + colour[top[right + c]] + colour[bottom[left + c]] + colour[bottom[right + c]]) * 0.25f;
                out[c] = srgb ? tables.byte(average) : unormByte(average);
            }
            out[3] = unormByte((unorm[top[left + 3]] + unorm[top[right + 3]] + unorm[bottom[left + 3]] + unorm[bottom[right + 3]]) *
                               0.25f);
        }
    };
    // Blocks of rows of about 16384 texels: a small level stays on this thread.
    const uint32_t rows = std::max(1u, 16384u / nw);
    parallelFor((nh + rows - 1) / rows, [&](uint32_t block) {
        for (uint32_t y = block * rows; y < std::min(nh, (block + 1) * rows); ++y) {
            row(y);
        }
    });
    return dst;
}

} // namespace

asset::TranscodeSupport transcodeSupport(const rhi::DeviceCaps& caps) {
    using rhi::Format;
    const auto both = [&](Format a, Format b) {
        return caps.format(a).sample && caps.format(a).filter && caps.format(b).sample && caps.format(b).filter;
    };
    asset::TranscodeSupport s;
    s.bc7 = caps.bc6h7 && both(Format::BC7_UNORM, Format::BC7_SRGB);
    s.bc1bc3 = caps.bc && both(Format::BC1_UNORM, Format::BC1_SRGB) && both(Format::BC3_UNORM, Format::BC3_SRGB);
    s.astc = caps.astc && both(Format::ASTC_4x4_UNORM, Format::ASTC_4x4_SRGB);
    s.etc2 = caps.etc2 && both(Format::ETC2_RGBA8_UNORM, Format::ETC2_RGBA8_SRGB);
    return s;
}

rhi::Format gpuFormat(asset::TranscodeTarget target, bool srgb) {
    using rhi::Format;
    switch (target) {
    case asset::TranscodeTarget::RGBA8: return srgb ? Format::RGBA8_SRGB : Format::RGBA8_UNORM;
    case asset::TranscodeTarget::BC1: return srgb ? Format::BC1_SRGB : Format::BC1_UNORM;
    case asset::TranscodeTarget::BC3: return srgb ? Format::BC3_SRGB : Format::BC3_UNORM;
    case asset::TranscodeTarget::BC7: return srgb ? Format::BC7_SRGB : Format::BC7_UNORM;
    case asset::TranscodeTarget::ETC2_RGBA8: return srgb ? Format::ETC2_RGBA8_SRGB : Format::ETC2_RGBA8_UNORM;
    case asset::TranscodeTarget::ASTC_4x4: return srgb ? Format::ASTC_4x4_SRGB : Format::ASTC_4x4_UNORM;
    }
    return Format::Unknown;
}

Result<TextureData> prepareTexture(const asset::Image& image, const rhi::DeviceCaps& caps, bool srgbView, bool mips) {
    const std::string name = image.name.empty() ? image.uri : image.name;
    TextureData out;
    out.desc.usage = rhi::TextureUsage::Sampled;
    out.desc.debugName = name;
    if (image.ktx2) {
        const asset::TranscodeTarget target = asset::chooseTranscodeTarget(transcodeSupport(caps), image);
        auto t = asset::transcodeKtx2(image, target);
        if (!t) {
            return std::unexpected(t.error());
        }
        out.desc.format = gpuFormat(t->target, t->srgb);
        out.desc.width = t->levels.front().width;
        out.desc.height = t->levels.front().height;
        out.desc.mipLevels = static_cast<uint32_t>(t->levels.size());
        for (asset::TranscodedLevel& l : t->levels) {
            out.levels.push_back(std::move(l.data));
        }
        return out;
    }
    if (!image.decoded || image.width == 0 || image.height == 0) {
        return std::unexpected(Error{2, std::format("image '{}' has no pixels (not decoded)", name)});
    }
    out.desc.format = srgbView ? rhi::Format::RGBA8_SRGB : rhi::Format::RGBA8_UNORM;
    out.desc.width = image.width;
    out.desc.height = image.height;
    out.levels.push_back(image.rgba8);
    uint32_t w = image.width, h = image.height;
    while (mips && (w > 1 || h > 1)) {
        out.levels.push_back(downsample(out.levels.back(), w, h, srgbView));
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
    }
    out.desc.mipLevels = static_cast<uint32_t>(out.levels.size());
    return out;
}

Result<rhi::TextureHandle> createTexture(rhi::IDevice& device, const TextureData& data) {
    std::vector<rhi::SubresourceData> sub;
    for (const auto& l : data.levels) {
        sub.push_back({std::as_bytes(std::span<const uint8_t>(l)), 0});
    }
    return device.createTexture(data.desc, sub);
}

} // namespace eng::renderer
