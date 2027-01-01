// Texture upload and readback (plan F13 Task 5). Every upload is a command buffer of its own that is committed at once: an
// upload inside a frame runs before the frame, whose command buffer is committed at its end.
#include "MtlCommon.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace eng::rhi::metal {

namespace {

// Row pitch and offset of a texture-buffer copy. Assumed to be enough on every GPU; the API
// validation of the paravirtual device and of the simulator accepts it.
constexpr uint64_t kCopyAlignment = 256;

uint64_t alignUp(uint64_t v) {
    return (v + kCopyAlignment - 1) / kCopyAlignment * kCopyAlignment;
}

struct Footprint {
    uint32_t width, height; // texels
    uint32_t rows;          // rows of texels or blocks
    uint64_t rowBytes, pitch;
    uint64_t bytes() const { return pitch * rows; }
    MTLSize size() const { return MTLSizeMake(width, height, 1); }
};

Footprint footprint(const TextureDesc& d, uint32_t mip) {
    Footprint f;
    f.width = std::max(1u, d.width >> mip);
    f.height = std::max(1u, d.height >> mip);
    f.rows = subresourceRows(d.format, f.height);
    f.rowBytes = subresourceRowBytes(d.format, f.width);
    f.pitch = alignUp(f.rowBytes);
    return f;
}

} // namespace

Result<void> MetalDevice::waitUploads() {
    while (!uploads_.empty()) {
        const id<MTLCommandBuffer> commands = uploads_.front().commands;
        uploads_.pop_front();
        if (auto r = finish(commands, "upload"); !r) {
            return r;
        }
    }
    stagingHead_ = 0;
    return {};
}

Result<void> MetalDevice::finishCompletedUploads() {
    while (!uploads_.empty() && uploads_.front().commands.status >= MTLCommandBufferStatusCompleted) {
        const id<MTLCommandBuffer> done = uploads_.front().commands;
        uploads_.pop_front();
        if (auto r = finish(done, "upload"); !r) {
            return r;
        }
    }
    return {};
}

Result<MetalDevice::Staging> MetalDevice::stagingRange(uint64_t size) {
    if (size > kStagingRingBytes) {
        id<MTLBuffer> own = [device_ newBufferWithLength:size options:MTLResourceStorageModeShared];
        if (!own) {
            return std::unexpected(creationFailed("newBufferWithLength (staging)", nil));
        }
        return Staging{own, 0, false};
    }
    const auto oldestInRing = [&] {
        return std::find_if(uploads_.begin(), uploads_.end(), [](const Upload& u) { return u.end > u.begin; });
    };
    for (;;) {
        if (auto r = finishCompletedUploads(); !r) {
            return std::unexpected(r.error());
        }
        const auto oldest = oldestInRing();
        if (oldest == uploads_.end()) {
            stagingHead_ = 0;
            return Staging{stagingRing_, 0, true};
        }
        // Used: [tail, head), or [tail, end) + [0, head) after a wrap. The head never reaches the tail from behind.
        const uint64_t tail = oldest->begin;
        if (stagingHead_ > tail) {
            if (stagingHead_ + size <= kStagingRingBytes) {
                return Staging{stagingRing_, stagingHead_, true};
            }
            if (size < tail) {
                return Staging{stagingRing_, 0, true};
            }
        } else if (stagingHead_ + size < tail) {
            return Staging{stagingRing_, stagingHead_, true};
        }
        [uploads_.front().commands waitUntilCompleted];
    }
}

Result<void> MetalDevice::uploadTexture(const Texture& t, std::span<const SubresourceData> init) {
    const TextureDesc& d = t.desc;
    uint64_t total = 0;
    for (size_t i = 0; i < init.size(); ++i) {
        const Footprint f = footprint(d, static_cast<uint32_t>(i % d.mipLevels));
        const uint64_t source = init[i].rowPitch ? init[i].rowPitch : f.rowBytes;
        if (source < f.rowBytes || init[i].data.size() < source * (f.rows - 1) + f.rowBytes) {
            return std::unexpected(
                Error{kExitUsage, std::format("metal: createTexture: initial subresource {} has {} bytes with row pitch {}, "
                                              "it needs {} rows of {} bytes",
                                              i, init[i].data.size(), source, f.rows, f.rowBytes)});
        }
        total += f.bytes();
    }
    auto staging = stagingRange(total);
    if (!staging) {
        return std::unexpected(staging.error());
    }
    id<MTLCommandBuffer> commands = [queue_ commandBuffer];
    commands.label = @"upload";
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    uint64_t offset = staging->offset;
    for (size_t i = 0; i < init.size(); ++i) {
        const auto mip = static_cast<uint32_t>(i % d.mipLevels);
        const Footprint f = footprint(d, mip);
        const uint64_t source = init[i].rowPitch ? init[i].rowPitch : f.rowBytes;
        auto* to = static_cast<std::byte*>(staging->buffer.contents) + offset;
        for (uint32_t y = 0; y < f.rows; ++y) {
            std::memcpy(to + y * f.pitch, init[i].data.data() + y * source, f.rowBytes);
        }
        [blit copyFromBuffer:staging->buffer
                   sourceOffset:offset
              sourceBytesPerRow:f.pitch
            sourceBytesPerImage:f.bytes()
                     sourceSize:f.size()
                      toTexture:t.texture
               destinationSlice:i / d.mipLevels
               destinationLevel:mip
              destinationOrigin:MTLOriginMake(0, 0, 0)];
        offset += f.bytes();
    }
    [blit endEncoding];
    [commands commit];
    if (staging->inRing) {
        stagingHead_ = offset;
        uploads_.push_back({commands, staging->offset, offset});
    } else {
        uploads_.push_back({commands, 0, 0});
    }
    return {};
}

Result<std::vector<std::byte>> MetalDevice::readSubresource(const Texture& t, uint32_t mip, uint32_t layer) {
    if (deviceLost_) {
        return std::unexpected(deviceLost());
    }
    const Footprint f = footprint(t.desc, mip);
    id<MTLBuffer> buffer = [device_ newBufferWithLength:f.bytes() options:MTLResourceStorageModeShared];
    if (!buffer) {
        return std::unexpected(creationFailed("newBufferWithLength (readback)", nil));
    }
    id<MTLCommandBuffer> commands = [queue_ commandBuffer];
    commands.label = @"readback";
    id<MTLBlitCommandEncoder> blit = [commands blitCommandEncoder];
    [blit copyFromTexture:t.texture
                     sourceSlice:layer
                     sourceLevel:mip
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:f.size()
                        toBuffer:buffer
               destinationOffset:0
          destinationBytesPerRow:f.pitch
        destinationBytesPerImage:f.bytes()];
    [blit endEncoding];
    [commands commit];
    const uint32_t before = validationErrors_;
    if (auto r = finish(commands, "readback"); !r) {
        return std::unexpected(r.error());
    }
    if (validationErrors_ != before) {
        return std::unexpected(validationError());
    }
    std::vector<std::byte> out(f.rowBytes * f.rows);
    const auto* from = static_cast<const std::byte*>(buffer.contents);
    for (uint32_t y = 0; y < f.rows; ++y) {
        std::memcpy(out.data() + y * f.rowBytes, from + y * f.pitch, f.rowBytes);
    }
    return out;
}

Result<std::vector<std::byte>> MetalDevice::readbackSubresource(TextureHandle handle, uint32_t mip, uint32_t layer) {
    @autoreleasepool {
        if (recording_) {
            return std::unexpected(
                Error{kExitUsage, "metal: readbackSubresource during an open frame (call submitAndWait first)"});
        }
        const Texture* t = textures_.get(handle.id);
        if (!t) {
            return std::unexpected(Error{kExitUsage, "metal: readbackSubresource of an invalid texture handle"});
        }
        const TextureDesc& d = t->desc;
        if (d.sampleCount != 1) {
            return std::unexpected(multisampleReadback("metal"));
        }
        if (mip >= d.mipLevels || layer >= d.arrayLayers) {
            return std::unexpected(
                Error{kExitUsage, std::format("metal: readbackSubresource: mip {} / layer {} out of range ({} mips, {} layers)",
                                              mip, layer, d.mipLevels, d.arrayLayers)});
        }
        if (isCompressed(d.format) || caps_.format(d.format).depth) {
            return std::unexpected(
                Error{kExitUsage, std::format("metal: readbackSubresource of {}: uncompressed colour formats only",
                                              toString(d.format))});
        }
        if (!any(d.usage, TextureUsage::CopySrc)) {
            return std::unexpected(Error{kExitUsage, "metal: readbackSubresource needs TextureUsage::CopySrc"});
        }
        if (!t->written) {
            return std::unexpected(Error{kExitUsage, "metal: readbackSubresource of a texture that was never written"});
        }
        return readSubresource(*t, mip, layer);
    }
}

Result<Image> MetalDevice::readback(TextureHandle handle) {
    if (!recording_) {
        if (const Texture* t = textures_.get(handle.id)) {
            const Format f = t->desc.format;
            if (f != Format::RGBA8_UNORM && f != Format::RGBA8_SRGB && f != Format::BGRA8_UNORM && f != Format::BGRA8_SRGB) {
                return std::unexpected(Error{kExitUsage, std::format("metal: readback of {} not supported", toString(f))});
            }
        }
    }
    auto bytes = readbackSubresource(handle, 0, 0);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    const TextureDesc& d = textures_.get(handle.id)->desc;
    Image img;
    img.width = d.width;
    img.height = d.height;
    img.rgba8.resize(bytes->size());
    std::memcpy(img.rgba8.data(), bytes->data(), bytes->size());
    if (d.format == Format::BGRA8_UNORM || d.format == Format::BGRA8_SRGB) {
        for (size_t i = 0; i < img.rgba8.size(); i += 4) {
            std::swap(img.rgba8[i], img.rgba8[i + 2]);
        }
    }
    return img;
}

} // namespace eng::rhi::metal
