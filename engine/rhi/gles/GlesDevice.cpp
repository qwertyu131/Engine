// OpenGL ES device (plan F10 Tasks 7 and 8): context, features and caps, frames, readback.
#include "GlesDevice.h"

#include "GlesCommon.h"
#include "core/Assert.h"
#include "core/Log.h"
#include "rhi/gles/GlesTesting.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

namespace eng::rhi::gles {

namespace {

// The bits of the half that has this value. glReadPixels gives a 16-bit float target as 32-bit floats, so every value is exactly
// a half, an infinity or a NaN, and nothing has to be rounded.
uint16_t exactHalf(float value) {
    const uint32_t bits = std::bit_cast<uint32_t>(value);
    const auto sign = static_cast<uint16_t>(bits >> 16 & 0x8000u);
    const int exponent = static_cast<int>(bits >> 23 & 0xFFu) - 127;
    const uint32_t mantissa = bits & 0x7FFFFFu;
    if (exponent > 15) { // infinity, NaN
        return static_cast<uint16_t>(sign | 0x7C00u | (mantissa ? 0x200u | mantissa >> 13 : 0u));
    }
    if (exponent < -14) { // subnormal half: a multiple of 2^-24
        return static_cast<uint16_t>(sign | static_cast<uint32_t>(std::ldexp(std::fabs(value), 24)));
    }
    return static_cast<uint16_t>(sign | static_cast<uint32_t>(exponent + 15) << 10 | mantissa >> 13);
}

uint32_t vendorIdOf(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
    constexpr std::pair<std::string_view, uint32_t> kVendors[] = {
        {"nvidia", 0x10DE}, {"ati ", 0x1002},      {"amd", 0x1002},         {"radeon", 0x1002}, {"intel", 0x8086},
        {"arm", 0x13B5},    {"qualcomm", 0x5143}, {"imagination", 0x1010}, {"apple", 0x106B},  {"microsoft", 0x1414}};
    for (const auto& [name, id] : kVendors) {
        if (text.find(name) != std::string::npos) {
            return id;
        }
    }
    return 0;
}

} // namespace

Result<std::unique_ptr<IDevice>> GlesDevice::create(const DeviceDesc& desc, const GlesDriverClaims& claims) {
    std::unique_ptr<GlesDevice> dev(new GlesDevice());
    if (auto r = dev->init(desc, claims); !r) {
        return std::unexpected(r.error());
    }
    return std::unique_ptr<IDevice>(std::move(dev));
}

Result<void> GlesDevice::init(const DeviceDesc& desc, const GlesDriverClaims& claims) {
    if (desc.glesVersionCap != 0 && desc.glesVersionCap != 300 && desc.glesVersionCap != 320) {
        return std::unexpected(Error{kExitUsage, std::format("gles: glesVersionCap {} is not 0, 300 or 320", desc.glesVersionCap)});
    }
    GlesContextDesc cd;
    cd.versionCap = desc.glesVersionCap;
    cd.debug = desc.validation;
    cd.nativeWindow = desc.nativeWindow;
    auto context = GlesContext::create(cd);
    if (!context) {
        return std::unexpected(context.error());
    }
    context_ = std::move(*context);
    if (desc.glesVersionCap > context_->version()) { // 320 is asked for by name: no lower tier in its place
        return std::unexpected(Error{kExitNoBackend, std::format("gles: OpenGL ES 3.2 is not available, the driver gives {}.{}",
                                                                 context_->version() / 100, context_->version() / 10 % 10)});
    }
    auto procs = loadProcs(*context_);
    if (!procs) {
        return std::unexpected(procs.error());
    }
    gl_ = *procs;
    validation_ = desc.validation;
    readFeatures(claims);
    if (features_.version >= 320 && !features_.storage) { // plan F10 Task 13: the tier 1 shaders do not fit
        const std::string lacks = std::format("{} storage buffers per fragment stage, tier 1 needs {}",
                                              features_.storageBlocks.fragment, kFragmentBlocks);
        if (desc.glesVersionCap == 320) {
            return std::unexpected(Error{kExitNoBackend, "gles: OpenGL ES 3.2 of this device is not usable: " + lacks});
        }
        ENG_LOG_WARN("gles: {}: the device is tier 0", lacks);
    }
    if (validation_ && features_.debugOutput) {
        startDebugOutput();
    }
    GLint alignment = 0;
    gl_.GetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
    GLint storageAlignment = 0;
    if (features_.storage) {
        gl_.GetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &storageAlignment);
    }
    if (const GLint most = std::max(alignment, storageAlignment); most > GLint(kOffsetAlignment)) {
        return std::unexpected(Error{kExitNoBackend, std::format("gles: buffer offsets need {} bytes", most)});
    }
    fillCaps();
    gl_.GenFramebuffers(1, &readFramebuffer_);
    for (FrameTimer& t : timers_) {
        if (features_.timerQuery) {
            gl_.GenQueries(1, &t.query);
        }
    }
    state_.reset(restartIndex_);
    cmdList_ = std::make_unique<GlesCommandList>(*this);
    drainErrors("while the device was made");
    if (auto r = status(); !r) {
        return r;
    }
    const auto* driver = reinterpret_cast<const char*>(gl_.GetString(GL_VERSION));
    ENG_LOG_INFO("gles: OpenGL ES {}, {}, debug output {} (context: {})", caps_.apiVersion, caps_.adapterName,
                 !validation_               ? "off"
                 : features_.debugOutput ? "on"
                                            : "not available, glGetError only",
                 driver ? driver : "");
    return {};
}

GlesDevice::~GlesDevice() {
    if (!cmdList_) {
        return; // init failed: nothing was made
    }
    enter();
    // Every object goes through its deleter while the caches are alive.
    cmdList_.reset();
    copyProgram_.reset();
    gl_.DeleteSamplers(1, &copySampler_); // 0: ignored
    swapchains_.clear([](Swapchain&) {});
    bindGroups_.clear([](BindGroup&) {});
    pipelines_.clear([](auto&) {});
    shaders_.clear([](Shader&) {});
    samplers_.clear([](auto&) {});
    textures_.clear([](auto&) {});
    buffers_.clear([](auto&) {});
    forgetVertexArrays();
    for (const auto& [key, name] : framebuffers_) {
        gl_.DeleteFramebuffers(1, &name);
    }
    gl_.DeleteFramebuffers(1, &readFramebuffer_);
    for (const FrameTimer& t : timers_) {
        gl_.DeleteQueries(1, &t.query); // 0: ignored
    }
    if (gl_.DebugMessageCallback) {
        gl_.DebugMessageCallback(nullptr, nullptr);
    }
}

bool GlesDevice::enter() {
    if (auto r = context_->makeCurrent(window_); !r) {
        if (!lost_) {
            ENG_LOG_ERROR("{}", r.error().message);
        }
        lost_ = true;
        return false;
    }
    return true;
}

bool GlesDevice::hasExtension(std::string_view name) const {
    return extensions_.find(" GL_" + std::string(name) + " ") != std::string::npos;
}

void GlesDevice::label(GLenum type, GLuint name, const std::string& text) {
    if (validation_ && gl_.ObjectLabel && !text.empty()) {
        gl_.ObjectLabel(type, name, static_cast<GLsizei>(std::min<size_t>(text.size(), 200)), text.data());
    }
}

// --- features and caps ------------------------------------------------------------------------------

void GlesDevice::readFeatures(const GlesDriverClaims& claims) {
    GLint count = 0;
    if (!claims.noExtensions) {
        gl_.GetIntegerv(GL_NUM_EXTENSIONS, &count);
    }
    extensions_ = " ";
    for (GLint i = 0; i < count; ++i) {
        const auto* name = reinterpret_cast<const char*>(gl_.GetStringi(GL_EXTENSIONS, GLuint(i)));
        extensions_ += (name ? std::string(name) : std::string()) + " ";
    }
    GlesFeatures& f = features_;
    f.version = context_->version();
    if (f.version >= 320) {
        const auto integer = [&](GLenum name) {
            GLint v = 0;
            gl_.GetIntegerv(name, &v);
            return static_cast<uint32_t>(std::max(0, v));
        };
        f.storageBlocks = {integer(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS), integer(GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS),
                           integer(GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS), integer(GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS)};
        f.storageBlocks.fragment = claims.fragmentStorageBlocks.value_or(f.storageBlocks.fragment);
        f.storageBindings = integer(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS);
        f.compute = f.storage = fragmentStorageUsable(f.storageBlocks);
    }
    if (gl_.GetQueryObjectui64v) {
        GLint bits = 0; // 0: the extension is there, but no clock
        gl_.GetQueryiv(GL_TIME_ELAPSED_EXT, GL_QUERY_COUNTER_BITS_EXT, &bits);
        f.timerQuery = bits > 0;
    }
    f.colorFloat = f.version >= 320 || hasExtension("EXT_color_buffer_float"); // OpenGL ES 3.2, table 8.10
    f.floatBlend = f.colorFloat && hasExtension("EXT_float_blend");
    f.floatLinear = hasExtension("OES_texture_float_linear");
    f.anisotropy = hasExtension("EXT_texture_filter_anisotropic");
    if (hasExtension("EXT_multisampled_render_to_texture") && gl_.FramebufferTexture2DMultisampleEXT &&
        gl_.RenderbufferStorageMultisampleEXT) {
        GLint most = 0;
        gl_.GetIntegerv(GL_MAX_SAMPLES_EXT, &most);
        f.implicitResolve = static_cast<uint32_t>(std::max(0, most));
    }
    f.debugOutput = gl_.DebugMessageCallback != nullptr;
    f.clipControl = hasExtension("EXT_clip_control");
    // Families that a driver may offer under more than one extension name: WebGL has its own, an ES driver of a desktop GPU the
    // ones of the vendor.
    const bool dxt = hasExtension("EXT_texture_compression_s3tc") || hasExtension("WEBGL_compressed_texture_s3tc");
    const bool dxtSrgb = hasExtension("EXT_texture_compression_s3tc_srgb") || hasExtension("NV_sRGB_formats") ||
                         hasExtension("WEBGL_compressed_texture_s3tc_srgb");
    f.bc = dxt && dxtSrgb && hasExtension("EXT_texture_compression_rgtc");
    f.bc6h7 = hasExtension("EXT_texture_compression_bptc");
    f.astc = f.version >= 320 || hasExtension("KHR_texture_compression_astc_ldr") || hasExtension("WEBGL_compressed_texture_astc");
    // ETC2 is a part of OpenGL ES 3.0, but WebGL2 leaves it out where the GPU has none: ask for the list.
    GLint formats = 0;
    gl_.GetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &formats);
    std::vector<GLint> compressed(static_cast<size_t>(std::max(0, formats)) + 1);
    gl_.GetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, compressed.data());
    f.etc2 = std::find(compressed.begin(), compressed.end(), GLint(GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC)) != compressed.end();

    // Before the debug output starts: a context that refuses this capability has it always on.
    gl_.Enable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    restartIndex_ = gl_.GetError() == GL_NO_ERROR;
}

FormatCaps GlesDevice::formatCaps(Format f) const {
    FormatCaps c;
    c.vertex = attribFormat(f).components != 0;
    const TexFormat t = texFormat(f);
    if (t.internal == 0) {
        return c;
    }
    if (isCompressed(f)) {
        const bool etc2 = f == Format::ETC2_RGBA8_UNORM || f == Format::ETC2_RGBA8_SRGB;
        const bool astc = f == Format::ASTC_4x4_UNORM || f == Format::ASTC_4x4_SRGB;
        const bool bc6h7 = f == Format::BC6H_UFLOAT || f == Format::BC7_UNORM || f == Format::BC7_SRGB;
        c.sample = c.filter = etc2 ? features_.etc2 : astc ? features_.astc : bc6h7 ? features_.bc6h7 : features_.bc;
        return c;
    }
    c.sample = true;
    if (isDepthFormat(f)) { // sampled with a nearest filter: OpenGL ES filters depth only with a comparison
        c.depth = true;
        return c;
    }
    const bool half = f == Format::RGBA16_FLOAT || f == Format::RG16_FLOAT;
    const bool full = t.type == GL_FLOAT;
    const bool integer = attribFormat(f).integer;
    c.filter = !integer && (!full || features_.floatLinear);
    c.render = half || full ? features_.colorFloat && t.format != GL_RGB : t.format != GL_RGB_INTEGER;
    c.blend = c.render && !integer && (!full || features_.floatBlend);
    c.mipGen = c.render && c.filter;
    return c;
}

void GlesDevice::fillCaps() {
    const auto integer = [&](GLenum name) {
        GLint v = 0;
        gl_.GetIntegerv(name, &v);
        return static_cast<uint32_t>(std::max(0, v));
    };
    const auto text = [&](GLenum name) {
        const auto* s = reinterpret_cast<const char*>(gl_.GetString(name));
        return std::string(s ? s : "");
    };
    DeviceCaps& c = caps_;
    c.backend = Backend::GLES;
    c.tier = features_.compute ? 1 : 0;
    c.apiVersion = std::format("{}.{}", features_.version / 100, features_.version / 10 % 10);
    c.adapterName = text(GL_RENDERER);
    c.vendorId = vendorIdOf(text(GL_VENDOR) + " " + c.adapterName);
    for (const char* name : {"llvmpipe", "softpipe", "SwiftShader", "Microsoft Basic Render"}) {
        c.software = c.software || c.adapterName.find(name) != std::string::npos;
    }
    c.maxTexture2D = integer(GL_MAX_TEXTURE_SIZE);
    c.maxCubeSize = integer(GL_MAX_CUBE_MAP_TEXTURE_SIZE);
    c.maxColorAttachments = std::min({kMaxColorTargets, integer(GL_MAX_COLOR_ATTACHMENTS), integer(GL_MAX_DRAW_BUFFERS)});
    c.maxVertexAttributes = integer(GL_MAX_VERTEX_ATTRIBS);
    c.maxUniformBufferBytes = integer(GL_MAX_UNIFORM_BLOCK_SIZE);
    if (features_.anisotropy) {
        GLfloat v = 1;
        gl_.GetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &v);
        c.maxSamplerAnisotropy = std::clamp(static_cast<uint32_t>(v), 1u, 16u);
    }
    c.maxBindingsPerStage.cbuffer = std::min(integer(GL_MAX_VERTEX_UNIFORM_BLOCKS), integer(GL_MAX_FRAGMENT_UNIFORM_BLOCKS));
    // A texture unit holds a texture and its sampler. The shaders are made for 16 units per stage (ReflectedResource::glslUnits).
    c.maxBindingsPerStage.texture = c.maxBindingsPerStage.sampler =
        std::min({16u, integer(GL_MAX_TEXTURE_IMAGE_UNITS), integer(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS)});
    c.maxStorageBuffers = features_.storageBlocks; // also of an OpenGL ES 3.2 driver that has too few for tier 1
    if (features_.compute) {
        c.maxBindingsPerStage.cbuffer = std::min(c.maxBindingsPerStage.cbuffer, integer(GL_MAX_COMPUTE_UNIFORM_BLOCKS));
        // The numbers of the blocks are fixed in the shader texts: the bindings limit a stage too.
        const StorageLimits& s = features_.storageBlocks;
        c.computeShaders = c.storageBuffers = true;
        c.vertexStorageBuffers = vertexStorageUsable(s, features_.storageBindings);
        c.maxBindingsPerStage.storage = std::min({s.fragment, s.compute, features_.storageBindings,
                                                  c.vertexStorageBuffers ? s.vertex : UINT32_MAX});
    }
    c.timestampQueries = features_.timerQuery;
    for (const Format f : allFormats()) {
        c.formatSupport.emplace_back(f, formatCaps(f));
    }
    c.bc = features_.bc;
    c.bc6h7 = features_.bc6h7;
    c.etc2 = features_.etc2;
    c.astc = features_.astc;
    c.msaaSampleCounts = sampleCounts(Format::RGBA8_UNORM) & sampleCounts(Format::D32_FLOAT);
}

uint32_t GlesDevice::sampleCounts(Format f) const {
    uint32_t mask = 1;
    if (!multisampleFormat(f) || !(caps_.format(f).render || caps_.format(f).depth)) {
        return mask;
    }
    std::array<GLint, 16> counts{}; // WebGL2 has no GL_NUM_SAMPLE_COUNTS; the unused ones stay 0
    gl_.GetInternalformativ(GL_RENDERBUFFER, texFormat(f).internal, GL_SAMPLES, GLsizei(counts.size()), counts.data());
    for (const GLint n : counts) {
        mask |= n > 0 && std::has_single_bit(static_cast<uint32_t>(n)) ? static_cast<uint32_t>(n) : 0u;
    }
    return mask;
}

// --- frames -----------------------------------------------------------------------------------------

ICommandList& GlesDevice::beginFrame() {
    ENG_ASSERT_MSG(!recording_, "beginFrame while a frame is open");
    enter();
    recording_ = true;
    ++frame_;
    ringUsed_ = ringFlushed_ = 0;
    if (ring_) {
        buffers_.get(ring_.id)->get()->current = static_cast<uint32_t>(frame_ % kFramesInFlight);
    }
    state_.reset(restartIndex_);
    cmdList_->begin();
    readTimers();
    beginTimer();
    return *cmdList_;
}

Result<void> GlesDevice::submitAndWait() {
    if (lost_ || !enter()) {
        recording_ = false;
        return std::unexpected(lostError());
    }
    flushTransient();
    recording_ = false;
    endTimer();
    gl_.Finish();
    readTimers();
    drainErrors("in the frame", true);
    checkReset();
    return frameStatus();
}

bool GlesDevice::isSwapchainImage(TextureHandle h) {
    bool found = false;
    swapchains_.forEach([&](const Swapchain& sc) { found = found || sc.image == h; });
    return found;
}

Result<void> GlesDevice::frameStatus() {
    const std::optional<Error> samples = cmdList_->samples_.take();
    if (auto r = status(); !r) {
        return r;
    }
    if (samples) {
        return std::unexpected(*samples);
    }
    return {};
}

void GlesDevice::destroy(Handle h) {
    enter();
    cmdList_->invalidate();
    switch (h.type) {
    case HandleType::Buffer: buffers_.remove(h.id); break;
    case HandleType::Swapchain:
        if (const auto sc = swapchains_.remove(h.id)) {
            if (sc->image) {
                textures_.remove(sc->image.id);
            }
            window_ = nullptr; // it may be destroyed after this
            enter();
        }
        break;
    case HandleType::Texture: textures_.remove(h.id); break;
    case HandleType::Shader: shaders_.remove(h.id); break;
    case HandleType::Pipeline: pipelines_.remove(h.id); break;
    case HandleType::Sampler: samplers_.remove(h.id); break;
    case HandleType::BindGroup: bindGroups_.remove(h.id); break;
    default: ENG_ASSERT_MSG(false, "destroy: unknown handle type"); break;
    }
}

NativeHandles GlesDevice::nativeHandles() const {
    NativeHandles h;
    h.backend = Backend::GLES;
    return h;
}

// --- readback ---------------------------------------------------------------------------------------

Result<std::vector<std::byte>> GlesDevice::readPixels(const Texture& t, uint32_t mip, uint32_t layer, GLenum format, GLenum type,
                                                      uint32_t texelBytes) {
    const uint32_t w = std::max(1u, t.desc.width >> mip), h = std::max(1u, t.desc.height >> mip);
    const GLenum target = t.desc.cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer : GL_TEXTURE_2D;
    std::vector<std::byte> out(size_t(w) * h * texelBytes);
    state_.framebuffer(readFramebuffer_);
    gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, t.name, GLint(mip));
    const GLenum complete = gl_.CheckFramebufferStatus(GL_FRAMEBUFFER);
    if (complete == GL_FRAMEBUFFER_COMPLETE) {
        gl_.PixelStorei(GL_PACK_ALIGNMENT, 1);
        gl_.ReadPixels(0, 0, GLsizei(w), GLsizei(h), format, type, out.data()); // row 0 is the top row (GlesCommon.h)
    }
    gl_.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, target, 0, 0);
    drainErrors("in a readback", true);
    if (auto r = status(); !r) {
        return std::unexpected(r.error());
    }
    if (complete != GL_FRAMEBUFFER_COMPLETE) {
        return std::unexpected(Error{kExitUsage, std::format("gles: {} cannot be read back (framebuffer status 0x{:04x})",
                                                             toString(t.desc.format), complete)});
    }
    return out;
}

Result<Image> GlesDevice::readback(TextureHandle handle) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const auto* held = textures_.get(handle.id);
    if (!held) {
        return std::unexpected(Error{kExitUsage, "gles: readback of an invalid texture handle"});
    }
    const Texture& t = **held;
    if (t.desc.sampleCount != 1) {
        return std::unexpected(multisampleReadback("gles"));
    }
    if (t.format.internal != GL_RGBA8 && t.format.internal != GL_SRGB8_ALPHA8) {
        return std::unexpected(Error{kExitUsage, std::format("gles: readback of {} not supported", toString(t.desc.format))});
    }
    auto pixels = readPixels(t, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, 4); // a BGRA texture too is stored as RGBA
    if (!pixels) {
        return std::unexpected(pixels.error());
    }
    Image img;
    img.width = t.desc.width;
    img.height = t.desc.height;
    img.rgba8.resize(pixels->size());
    std::memcpy(img.rgba8.data(), pixels->data(), pixels->size());
    return img;
}

Result<std::vector<std::byte>> GlesDevice::readbackSubresource(TextureHandle handle, uint32_t mip, uint32_t layer) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const auto* held = textures_.get(handle.id);
    if (!held) {
        return std::unexpected(Error{kExitUsage, "gles: readbackSubresource of an invalid texture handle"});
    }
    const Texture& t = **held;
    const TextureDesc& d = t.desc;
    if (d.sampleCount != 1) {
        return std::unexpected(multisampleReadback("gles"));
    }
    if (mip >= d.mipLevels || layer >= d.arrayLayers) {
        return std::unexpected(Error{kExitUsage, std::format("gles: readbackSubresource mip {} layer {} out of range "
                                                             "({} mips, {} layers)",
                                                             mip, layer, d.mipLevels, d.arrayLayers)});
    }
    if (!caps_.format(d.format).render) { // glReadPixels needs a framebuffer; also: compressed, depth
        return std::unexpected(
            Error{kExitUsage, std::format("gles: readbackSubresource of {} not supported", toString(d.format))});
    }
    // The pairs that every ES 3.0 implementation reads: four components as bytes, floats or 32-bit integers.
    const bool isFloat = t.format.type == GL_FLOAT || t.format.type == GL_HALF_FLOAT;
    const AttribFormat a = attribFormat(d.format);
    const bool isInteger = a.integer;
    const GLenum type = isFloat ? GL_FLOAT : !isInteger ? GL_UNSIGNED_BYTE : a.type == GL_INT ? GL_INT : GL_UNSIGNED_INT;
    const uint32_t readBytes = type == GL_UNSIGNED_BYTE ? 1 : 4;
    auto read = readPixels(t, mip, layer, isInteger ? GL_RGBA_INTEGER : GL_RGBA, type, 4 * readBytes);
    if (!read) {
        return read;
    }
    const GLenum f = t.format.format;
    const uint32_t components = f == GL_RED || f == GL_RED_INTEGER ? 1 : f == GL_RG || f == GL_RG_INTEGER ? 2 : 4;
    const uint32_t bytes = formatBytes(d.format) / components; // of one component in the texture
    const size_t texels = read->size() / (4 * readBytes);
    std::vector<std::byte> out(texels * formatBytes(d.format));
    for (size_t i = 0; i < texels; ++i) {
        for (uint32_t k = 0; k < components; ++k) {
            const std::byte* src = read->data() + (i * 4 + (t.format.bgra && k < 3 ? 2 - k : k)) * readBytes;
            std::byte* dst = out.data() + (i * components + k) * bytes;
            if (t.format.type == GL_HALF_FLOAT) {
                float value = 0;
                std::memcpy(&value, src, sizeof(value));
                const uint16_t half = exactHalf(value);
                std::memcpy(dst, &half, sizeof(half));
            } else {
                std::memcpy(dst, src, bytes); // a smaller integer is the low bytes of the 32-bit one
            }
        }
    }
    return out;
}

} // namespace eng::rhi::gles

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createGlesDevice(const DeviceDesc& desc) {
    return gles::GlesDevice::create(desc, {});
}

Result<std::unique_ptr<IDevice>> createGlesDeviceAs(const DeviceDesc& desc, const GlesDriverClaims& claims) {
    return gles::GlesDevice::create(desc, claims);
}

} // namespace eng::rhi
