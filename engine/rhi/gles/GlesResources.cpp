// OpenGL ES resources (plan F10 Task 7): format tables, buffers, textures, samplers, the transient ring, framebuffers.
#include "GlesCommon.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace eng::rhi::gles {

// --- formats ----------------------------------------------------------------------------------------

bool isDepthFormat(Format f) {
    return f == Format::D32_FLOAT || f == Format::D24_UNORM_S8_UINT;
}

TexFormat texFormat(Format f) {
    switch (f) {
    case Format::RGBA8_UNORM: return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE};
    case Format::RGBA8_SRGB: return {GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE};
    case Format::BGRA8_UNORM: return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, true};
    case Format::BGRA8_SRGB: return {GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, true};
    case Format::RGBA16_FLOAT: return {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT};
    case Format::RGBA32_FLOAT: return {GL_RGBA32F, GL_RGBA, GL_FLOAT};
    case Format::D32_FLOAT: return {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT};
    case Format::D24_UNORM_S8_UINT: return {GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8};
    case Format::R32_FLOAT: return {GL_R32F, GL_RED, GL_FLOAT};
    case Format::RG32_FLOAT: return {GL_RG32F, GL_RG, GL_FLOAT};
    case Format::RGB32_FLOAT: return {GL_RGB32F, GL_RGB, GL_FLOAT};
    case Format::R32_UINT: return {GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT};
    case Format::RG32_UINT: return {GL_RG32UI, GL_RG_INTEGER, GL_UNSIGNED_INT};
    case Format::RGB32_UINT: return {GL_RGB32UI, GL_RGB_INTEGER, GL_UNSIGNED_INT};
    case Format::RGBA32_UINT: return {GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT};
    case Format::R32_SINT: return {GL_R32I, GL_RED_INTEGER, GL_INT};
    case Format::RGBA32_SINT: return {GL_RGBA32I, GL_RGBA_INTEGER, GL_INT};
    case Format::RGBA16_UINT: return {GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT};
    case Format::RGBA8_UINT: return {GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE};
    case Format::BC1_UNORM: return {GL_COMPRESSED_RGBA_S3TC_DXT1_EXT};
    case Format::BC1_SRGB: return {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT};
    case Format::BC2_UNORM: return {GL_COMPRESSED_RGBA_S3TC_DXT3_EXT};
    case Format::BC2_SRGB: return {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT};
    case Format::BC3_UNORM: return {GL_COMPRESSED_RGBA_S3TC_DXT5_EXT};
    case Format::BC3_SRGB: return {GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT};
    case Format::BC4_UNORM: return {GL_COMPRESSED_RED_RGTC1_EXT};
    case Format::BC5_UNORM: return {GL_COMPRESSED_RED_GREEN_RGTC2_EXT};
    case Format::BC6H_UFLOAT: return {GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_EXT};
    case Format::BC7_UNORM: return {GL_COMPRESSED_RGBA_BPTC_UNORM_EXT};
    case Format::BC7_SRGB: return {GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT};
    case Format::ETC2_RGBA8_UNORM: return {GL_COMPRESSED_RGBA8_ETC2_EAC};
    case Format::ETC2_RGBA8_SRGB: return {GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC};
    case Format::ASTC_4x4_UNORM: return {GL_COMPRESSED_RGBA_ASTC_4x4_KHR};
    case Format::ASTC_4x4_SRGB: return {GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR};
    case Format::R8_UNORM: return {GL_R8, GL_RED, GL_UNSIGNED_BYTE};
    case Format::RG16_FLOAT: return {GL_RG16F, GL_RG, GL_HALF_FLOAT};
    case Format::Unknown: break;
    }
    return {};
}

AttribFormat attribFormat(Format f) {
    switch (f) {
    case Format::R32_FLOAT: return {1, GL_FLOAT, false, false, "float32"};
    case Format::RG32_FLOAT: return {2, GL_FLOAT, false, false, "float32"};
    case Format::RGB32_FLOAT: return {3, GL_FLOAT, false, false, "float32"};
    case Format::RGBA32_FLOAT: return {4, GL_FLOAT, false, false, "float32"};
    case Format::RG16_FLOAT: return {2, GL_HALF_FLOAT, false, false, "float32"};
    case Format::RGBA16_FLOAT: return {4, GL_HALF_FLOAT, false, false, "float32"};
    case Format::R8_UNORM: return {1, GL_UNSIGNED_BYTE, false, true, "float32"};
    case Format::RGBA8_UNORM: return {4, GL_UNSIGNED_BYTE, false, true, "float32"};
    case Format::R32_UINT: return {1, GL_UNSIGNED_INT, true, false, "uint32"};
    case Format::RG32_UINT: return {2, GL_UNSIGNED_INT, true, false, "uint32"};
    case Format::RGB32_UINT: return {3, GL_UNSIGNED_INT, true, false, "uint32"};
    case Format::RGBA32_UINT: return {4, GL_UNSIGNED_INT, true, false, "uint32"};
    case Format::RGBA16_UINT: return {4, GL_UNSIGNED_SHORT, true, false, "uint32"};
    case Format::RGBA8_UINT: return {4, GL_UNSIGNED_BYTE, true, false, "uint32"};
    case Format::R32_SINT: return {1, GL_INT, true, false, "sint32"};
    case Format::RGBA32_SINT: return {4, GL_INT, true, false, "sint32"};
    default: return {};
    }
}

// --- buffers ----------------------------------------------------------------------------------------

std::shared_ptr<Buffer> GlesDevice::makeBuffer(Buffer desc, std::span<const std::byte> init, const std::string& name) {
    const bool index = any(desc.usage, BufferUsage::Index);
    // WebGL2 fixes at the first binding whether a buffer holds indices. The binding point of indices belongs to the vertex
    // array: the default one takes it.
    const GLenum target = index ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
    if (index) {
        state_.vertexArray(0);
    }
    cmdList_->invalidate();
    const auto size = static_cast<GLsizeiptr>(desc.allocBytes);
    gl_.GenBuffers(static_cast<GLsizei>(desc.copies), desc.names.data());
    for (uint32_t i = 0; i < desc.copies; ++i) {
        gl_.BindBuffer(target, desc.names[i]);
        gl_.BufferData(target, size, init.empty() ? nullptr : init.data(), desc.copies > 1 ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
        label(GL_BUFFER_KHR, desc.names[i], name);
    }
    return {new Buffer(desc), [this](Buffer* b) {
                for (uint32_t i = 0; i < b->copies; ++i) {
                    state_.forgetBuffer(b->names[i]);
                }
                const auto uses = [&](uint64_t v) {
                    return std::find(b->names.begin(), b->names.begin() + b->copies, GLuint(v)) != b->names.begin() + b->copies;
                };
                std::erase_if(vertexArrays_, [&](const auto& v) {
                    // Also drops one whose offset looks like the name: it is made again when it is used.
                    if (std::none_of(v.first.begin() + 1, v.first.end(), uses)) {
                        return false;
                    }
                    state_.forgetVertexArray(v.second);
                    gl_.DeleteVertexArrays(1, &v.second);
                    return true;
                });
                gl_.DeleteBuffers(static_cast<GLsizei>(b->copies), b->names.data());
                delete b;
            }};
}

Result<BufferHandle> GlesDevice::createBuffer(const BufferDesc& desc, std::span<const std::byte> init) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const auto fail = [](const std::string& what) { return std::unexpected(Error{kExitUsage, "gles: " + what}); };
    if (desc.size == 0 || desc.size > INT32_MAX) {
        return fail("createBuffer size must be in [1, 2 GiB)");
    }
    if (init.size() > desc.size) {
        return fail("createBuffer: initial data larger than the buffer");
    }
    if (desc.dynamic && (any(desc.usage, BufferUsage::Index | BufferUsage::CopySrc | BufferUsage::CopyDst) ||
                         !any(desc.usage, BufferUsage::Uniform | BufferUsage::Storage | BufferUsage::Vertex))) {
        return fail("a dynamic buffer must be Uniform, Storage and / or Vertex");
    }
    if (any(desc.usage, BufferUsage::Index) &&
        any(desc.usage, BufferUsage::Vertex | BufferUsage::Uniform | BufferUsage::Storage)) {
        return fail("a buffer for indices can have no other use (WebGL2)");
    }
    if (any(desc.usage, BufferUsage::Storage) && !features_.storage) {
        return fail(std::format("a Storage buffer needs OpenGL ES 3.2, the device has {}", caps_.apiVersion));
    }
    Buffer b;
    b.size = desc.size;
    // Uniform buffers in whole 256-byte blocks: a range that ends at a multiple of 256 stays inside.
    b.allocBytes = any(desc.usage, BufferUsage::Uniform) ? alignUp(desc.size, kOffsetAlignment) : alignUp(desc.size, 4);
    b.usage = desc.usage;
    b.dynamic = desc.dynamic;
    b.hostVisible = desc.hostVisible;
    b.copies = desc.dynamic ? kFramesInFlight : 1;
    std::vector<std::byte> padded;
    if (desc.dynamic || (!init.empty() && init.size() < b.allocBytes)) { // a dynamic buffer starts as zeros
        padded.assign(b.allocBytes, std::byte{0});
        std::copy(init.begin(), init.end(), padded.begin());
        init = padded;
    }
    const auto made = makeBuffer(b, init, desc.debugName);
    drainErrors("in createBuffer");
    if (lost_) {
        return std::unexpected(lostError());
    }
    return BufferHandle{buffers_.add(made)};
}

Result<void> GlesDevice::updateBuffer(BufferHandle handle, std::span<const std::byte> data) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const auto fail = [](const std::string& what) { return std::unexpected(Error{kExitUsage, "gles: updateBuffer " + what}); };
    const auto* held = buffers_.tryGet(handle.id);
    if (!held) {
        return fail("of an unknown buffer");
    }
    Buffer& b = **held;
    if (!b.dynamic) {
        return fail("of a buffer without BufferDesc::dynamic");
    }
    if (!recording_) {
        return fail("outside a frame (call it after beginFrame)");
    }
    if (b.updatedFrame == frame_) {
        return fail("called twice for one buffer in one frame");
    }
    if (data.size() > b.size) {
        return fail(std::format("of {} bytes into a {}-byte buffer", data.size(), b.size));
    }
    std::vector<std::byte> bytes(b.allocBytes); // the bytes after the data read as 0
    std::copy(data.begin(), data.end(), bytes.begin());
    b.current = (b.current + 1) % b.copies; // the frame in flight keeps the other copy
    b.updatedFrame = frame_;
    gl_.BindBuffer(GL_ARRAY_BUFFER, b.name());
    gl_.BufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytes.size()), bytes.data());
    cmdList_->invalidate();
    return {};
}

BufferBinding GlesDevice::allocTransient(uint64_t size, uint64_t align) {
    if (!recording_) {
        ENG_LOG_ERROR("gles: allocTransient outside beginFrame / submit");
        return {};
    }
    if (!ring_) {
        if (!enter()) {
            return {};
        }
        Buffer b;
        b.size = b.allocBytes = kTransientRingBytes;
        b.usage = BufferUsage::Uniform;
        b.copies = kFramesInFlight;
        b.current = static_cast<uint32_t>(frame_ % kFramesInFlight);
        ring_ = BufferHandle{buffers_.add(makeBuffer(b, {}, "transient ring"))};
        ringShadow_.assign(kTransientRingBytes, std::byte{0});
    }
    const uint64_t offset = alignUp(ringUsed_, std::max(align, kOffsetAlignment));
    const uint64_t padded = alignUp(size, kOffsetAlignment);
    if (size == 0 || offset + padded > kTransientRingBytes) {
        ENG_LOG_ERROR("gles: allocTransient({}) does not fit the {}-byte frame ring", size, kTransientRingBytes);
        return {};
    }
    ringUsed_ = offset + padded;
    return BufferBinding{ring_, offset, size, ringShadow_.data() + offset};
}

void GlesDevice::flushTransient() {
    if (ringUsed_ == ringFlushed_) {
        return;
    }
    gl_.BindBuffer(GL_ARRAY_BUFFER, buffers_.get(ring_.id)->get()->name());
    gl_.BufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(ringFlushed_), static_cast<GLsizeiptr>(ringUsed_ - ringFlushed_),
                      ringShadow_.data() + ringFlushed_);
    ringFlushed_ = ringUsed_;
}

// --- textures ---------------------------------------------------------------------------------------

Result<TextureHandle> GlesDevice::createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const auto fail = [](const std::string& what) { return std::unexpected(Error{kExitUsage, "gles: createTexture: " + what}); };
    const char* name = toString(desc.format);
    if (desc.width == 0 || desc.height == 0 || desc.mipLevels == 0 || desc.arrayLayers == 0) {
        return fail("zero dimension");
    }
    const uint32_t limit = desc.cube ? caps_.maxCubeSize : caps_.maxTexture2D;
    if (std::max(desc.width, desc.height) > limit) {
        return fail(std::format("{}x{} is above the limit of {}", desc.width, desc.height, limit));
    }
    if (desc.arrayLayers != (desc.cube ? 6u : 1u)) {
        return fail(std::format("{} layers: only 2D textures and cubes are supported", desc.arrayLayers));
    }
    if (any(desc.usage, TextureUsage::Storage)) {
        return fail("Storage textures are not supported");
    }
    const FormatCaps& support = caps_.format(desc.format);
    const bool compressed = isCompressed(desc.format);
    if (!support.sample) {
        return fail(std::format("{} is not supported by this device", name));
    }
    if (compressed && any(desc.usage, TextureUsage::RenderTarget | TextureUsage::DepthStencil)) {
        return fail(std::format("{} can only be sampled", name));
    }
    if (compressed && (desc.width % 4 != 0 || desc.height % 4 != 0)) {
        return fail(std::format("{} needs a base level whose size is a multiple of 4 ({}x{})", name, desc.width, desc.height));
    }
    if ((any(desc.usage, TextureUsage::RenderTarget) && !support.render) ||
        (any(desc.usage, TextureUsage::DepthStencil) && !support.depth)) {
        return fail(std::format("{} cannot be an attachment on this device", name));
    }
    if (any(desc.usage, TextureUsage::GenerateMips)) {
        if (!any(desc.usage, TextureUsage::RenderTarget) || !any(desc.usage, TextureUsage::Sampled)) {
            return fail("GenerateMips needs RenderTarget | Sampled");
        }
        if (!support.mipGen) {
            return fail(std::format("{} has no mip generation on this device (FormatCaps::mipGen)", name));
        }
    }
    if (!init.empty()) {
        if (support.depth) {
            return fail(std::format("no initial data for {}", name));
        }
        if (init.size() != size_t(desc.mipLevels) * desc.arrayLayers) {
            return fail(std::format("{} initial subresources, the texture has {} (mips x layers)", init.size(),
                                    desc.mipLevels * desc.arrayLayers));
        }
        for (size_t i = 0; i < init.size(); ++i) {
            const uint32_t mip = static_cast<uint32_t>(i % desc.mipLevels);
            const uint32_t w = std::max(1u, desc.width >> mip), h = std::max(1u, desc.height >> mip);
            const uint32_t rowBytes = subresourceRowBytes(desc.format, w), rows = subresourceRows(desc.format, h);
            const uint32_t pitch = init[i].rowPitch ? init[i].rowPitch : rowBytes;
            if (pitch < rowBytes || init[i].data.size() < size_t(pitch) * (rows - 1) + rowBytes) {
                return fail(std::format("initial data of subresource {} is too small ({} bytes for {}x{})", i,
                                        init[i].data.size(), w, h));
            }
        }
    }

    if (auto r = checkTextureSamples(desc, !init.empty(), sampleCounts(desc.format), "gles"); !r) {
        return std::unexpected(r.error());
    }
    if (desc.sampleCount > 1) {
        return createMultisampled(desc);
    }
    Texture t;
    t.desc = desc;
    t.format = texFormat(desc.format);
    t.target = desc.cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    t.filterable = support.filter;
    cmdList_->invalidate();
    gl_.GenTextures(1, &t.name);
    state_.textureToEdit(t.target, t.name);
    gl_.TexStorage2D(t.target, static_cast<GLsizei>(desc.mipLevels), t.format.internal, static_cast<GLsizei>(desc.width),
                     static_cast<GLsizei>(desc.height));
    // Used when no sampler object is bound, for a shader that loads texels: any format is complete with these.
    gl_.TexParameteri(t.target, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
    gl_.TexParameteri(t.target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl_.TexParameteri(t.target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl_.TexParameteri(t.target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl_.PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    std::vector<std::byte> tight;
    for (size_t i = 0; i < init.size(); ++i) {
        const uint32_t mip = static_cast<uint32_t>(i % desc.mipLevels), layer = static_cast<uint32_t>(i / desc.mipLevels);
        const uint32_t w = std::max(1u, desc.width >> mip), h = std::max(1u, desc.height >> mip);
        const uint32_t rowBytes = subresourceRowBytes(desc.format, w), rows = subresourceRows(desc.format, h);
        const uint32_t pitch = init[i].rowPitch ? init[i].rowPitch : rowBytes;
        const std::byte* data = init[i].data.data();
        if (pitch != rowBytes || t.format.bgra) {
            tight.resize(size_t(rowBytes) * rows);
            for (uint32_t y = 0; y < rows; ++y) {
                std::memcpy(tight.data() + size_t(y) * rowBytes, data + size_t(y) * pitch, rowBytes);
            }
            for (size_t p = 0; t.format.bgra && p < tight.size(); p += 4) {
                std::swap(tight[p], tight[p + 2]);
            }
            data = tight.data();
        }
        const GLenum face = desc.cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer : GL_TEXTURE_2D;
        if (compressed) {
            gl_.CompressedTexSubImage2D(face, GLint(mip), 0, 0, GLsizei(w), GLsizei(h), t.format.internal,
                                        static_cast<GLsizei>(rowBytes * rows), data);
        } else {
            gl_.TexSubImage2D(face, GLint(mip), 0, 0, GLsizei(w), GLsizei(h), t.format.format, t.format.type, data);
        }
    }
    label(GL_TEXTURE, t.name, desc.debugName);
    const std::shared_ptr<const Texture> held(new Texture(std::move(t)), [this](const Texture* p) {
        state_.forgetTexture(p->name);
        eraseFramebuffers(p->name, false);
        gl_.DeleteTextures(1, &p->name);
        delete p;
    });
    drainErrors("in createTexture");
    if (lost_) {
        return std::unexpected(lostError());
    }
    return TextureHandle{textures_.add(held)};
}

void GlesDevice::eraseFramebuffers(GLuint name, bool renderbuffer) {
    std::erase_if(framebuffers_, [&](const auto& f) {
        for (size_t i = 0; i < f.first.size(); i += 3) { // name, level, layer
            if (f.first[i] == name && (f.first[i + 1] == kRenderbufferLevel) == renderbuffer) {
                state_.forgetFramebuffer(f.second);
                gl_.DeleteFramebuffers(1, &f.second);
                return true;
            }
        }
        return false;
    });
}

// Plan F11 Task 11. The storage comes with the first render pass.
Result<TextureHandle> GlesDevice::createMultisampled(const TextureDesc& desc) {
    Texture t;
    t.desc = desc;
    t.format = texFormat(desc.format);
    const std::shared_ptr<const Texture> held(new Texture(std::move(t)), [this](const Texture* p) {
        for (const GLuint name : {p->buffers.blit, p->buffers.implicit}) {
            if (name != 0) {
                eraseFramebuffers(name, true);
                gl_.DeleteRenderbuffers(1, &name);
            }
        }
        delete p;
    });
    return TextureHandle{textures_.add(held)};
}

GLuint GlesDevice::renderbuffer(const Texture& t, bool implicit) {
    GLuint& name = implicit ? t.buffers.implicit : t.buffers.blit;
    if (name == 0) {
        gl_.GenRenderbuffers(1, &name);
        gl_.BindRenderbuffer(GL_RENDERBUFFER, name);
        const auto storage = implicit ? gl_.RenderbufferStorageMultisampleEXT : gl_.RenderbufferStorageMultisample;
        storage(GL_RENDERBUFFER, static_cast<GLsizei>(t.desc.sampleCount), t.format.internal, static_cast<GLsizei>(t.desc.width),
                static_cast<GLsizei>(t.desc.height));
        label(GL_RENDERBUFFER, name, t.desc.debugName);
    }
    return name;
}

bool GlesDevice::canResolveImplicitly(const RenderPassDesc& desc) {
    if (desc.colors.size() != 1 || !desc.colors[0].resolve || desc.colors[0].load == LoadOp::Load ||
        desc.colors[0].store == StoreOp::Store) {
        return false;
    }
    if (desc.depth.texture && (desc.depth.load == LoadOp::Load || desc.depth.store == StoreOp::Store)) {
        return false;
    }
    const auto* t = textures_.tryGet(desc.colors[0].texture.id);
    return t && (*t)->desc.sampleCount <= features_.implicitResolve;
}

GLuint GlesDevice::framebuffer(const RenderPassDesc& desc, bool& implicit) {
    implicit = implicit && canResolveImplicitly(desc);
    struct Attachment {
        const Texture* texture;
        GLuint name;
        uint32_t level, layer;
    };
    std::vector<Attachment> colors;
    std::vector<uint32_t> key;
    const auto add = [&](const Texture* t, uint32_t level, uint32_t layer) {
        Attachment a{t, t->name, level, layer};
        if (t->desc.sampleCount > 1) {
            a.name = renderbuffer(*t, implicit);
            a.level = kRenderbufferLevel;
        }
        key.insert(key.end(), {a.name, a.level, a.layer});
        return a;
    };
    for (const ColorAttachment& c : desc.colors) {
        const Texture* t = textures_.get(c.texture.id)->get();
        if (implicit) {
            colors.push_back(add(textures_.get(c.resolve.id)->get(), kImplicitLevel + t->desc.sampleCount, 0));
        } else {
            colors.push_back(add(t, c.mipLevel, c.arrayLayer));
        }
    }
    const Texture* depth = desc.depth.texture ? textures_.get(desc.depth.texture.id)->get() : nullptr;
    const Attachment depthAt = depth ? add(depth, 0, UINT32_MAX) : Attachment{}; // no colour attachment has this layer
    if (const auto it = framebuffers_.find(key); it != framebuffers_.end()) {
        state_.framebuffer(it->second);
        return it->second;
    }
    GLuint name = 0;
    gl_.GenFramebuffers(1, &name);
    state_.framebuffer(name);
    const auto attach = [&](GLenum attachment, const Attachment& a) {
        const GLenum target = a.texture->desc.cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + (a.layer == UINT32_MAX ? 0 : a.layer)
                                                   : GL_TEXTURE_2D;
        if (a.level == kRenderbufferLevel) {
            gl_.FramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, a.name);
        } else if (a.level >= kImplicitLevel) {
            gl_.FramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER, attachment, target, a.name, 0,
                                                   static_cast<GLsizei>(a.level - kImplicitLevel));
        } else {
            gl_.FramebufferTexture2D(GL_FRAMEBUFFER, attachment, target, a.name, GLint(a.level));
        }
    };
    std::vector<GLenum> buffers;
    for (size_t i = 0; i < colors.size(); ++i) {
        buffers.push_back(GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(i));
        attach(buffers.back(), colors[i]);
    }
    if (depth) {
        attach(depth->desc.format == Format::D32_FLOAT ? GL_DEPTH_ATTACHMENT : GL_DEPTH_STENCIL_ATTACHMENT, depthAt);
    }
    if (buffers.empty()) {
        buffers.push_back(GL_NONE);
    }
    gl_.DrawBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
    if (const GLenum status = gl_.CheckFramebufferStatus(GL_FRAMEBUFFER); status != GL_FRAMEBUFFER_COMPLETE) {
        state_.forgetFramebuffer(name);
        gl_.DeleteFramebuffers(1, &name);
        if (implicit) { // the driver has the extension but not for these formats: resolve with a blit from now on
            features_.implicitResolve = 0;
            return framebuffer(desc, implicit);
        }
        reportValidation(std::format("beginRenderPass: the framebuffer is not complete (status 0x{:04x})", status));
        return 0;
    }
    framebuffers_.emplace(std::move(key), name);
    return name;
}

// --- samplers ---------------------------------------------------------------------------------------

Result<SamplerHandle> GlesDevice::createSampler(const SamplerDesc& desc) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    // Rhi.h SamplerDesc::maxAnisotropy: an anisotropic sampler is linear in all three filters.
    const uint32_t anisotropy = std::clamp(desc.maxAnisotropy, 1u, caps_.maxSamplerAnisotropy);
    const bool minLinear = desc.minFilter == Filter::Linear || anisotropy > 1;
    const bool magLinear = desc.magFilter == Filter::Linear || anisotropy > 1;
    const bool mipLinear = desc.mipFilter == Filter::Linear || anisotropy > 1;
    const auto make = [&](bool linearMips) {
        const auto wrap = [](AddressMode m) {
            return m == AddressMode::Repeat ? GL_REPEAT : m == AddressMode::ClampToEdge ? GL_CLAMP_TO_EDGE : GL_MIRRORED_REPEAT;
        };
        GLuint name = 0;
        gl_.GenSamplers(1, &name);
        gl_.SamplerParameteri(name, GL_TEXTURE_MIN_FILTER,
                              minLinear ? (linearMips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST)
                                        : (linearMips ? GL_NEAREST_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST));
        gl_.SamplerParameteri(name, GL_TEXTURE_MAG_FILTER, magLinear ? GL_LINEAR : GL_NEAREST);
        gl_.SamplerParameteri(name, GL_TEXTURE_WRAP_S, wrap(desc.addressU));
        gl_.SamplerParameteri(name, GL_TEXTURE_WRAP_T, wrap(desc.addressV));
        gl_.SamplerParameteri(name, GL_TEXTURE_WRAP_R, wrap(desc.addressW));
        gl_.SamplerParameterf(name, GL_TEXTURE_MIN_LOD, 0.0f);
        gl_.SamplerParameterf(name, GL_TEXTURE_MAX_LOD, desc.maxLod);
        if (anisotropy > 1) {
            gl_.SamplerParameterf(name, GL_TEXTURE_MAX_ANISOTROPY_EXT, static_cast<GLfloat>(anisotropy));
        }
        return name;
    };
    auto* s = new Sampler;
    s->linear = minLinear || magLinear;
    s->linearMips = mipLinear;
    s->name = make(mipLinear);
    s->oneLevel = mipLinear && !s->linear ? make(false) : 0;
    const std::shared_ptr<const Sampler> held(s, [this](const Sampler* p) {
        for (const GLuint name : {p->name, p->oneLevel}) {
            if (name) {
                state_.forgetSampler(name);
                gl_.DeleteSamplers(1, &name);
            }
        }
        delete p;
    });
    drainErrors("in createSampler");
    return SamplerHandle{samplers_.add(held)};
}

} // namespace eng::rhi::gles
