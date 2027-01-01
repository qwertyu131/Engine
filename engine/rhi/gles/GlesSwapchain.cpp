// OpenGL ES swapchain (plan F10 Task 8). The back buffer is a texture of the backend, so its rows are top-down and a readback of
// it gives what the other backends give. present() copies it into the framebuffer of the window, whose rows are bottom-up.
//
// The copy is a draw and not glBlitFramebuffer: a blit from an sRGB texture decodes it, and the framebuffer of a window (always
// that of a canvas) stores the numbers as they are, so the picture would be too dark. The shader keeps the bytes for each pair of
// encodings. A window that has another size than the swapchain gets the picture stretched with a linear filter, as with
// DXGI.
#include "GlesCommon.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <cstring>
#include <format>
#include <string_view>

namespace eng::rhi::gles {

namespace {

constexpr std::string_view kCopyVs = R"(#version 300 es
out highp vec2 uv;
void main() {
  uv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  gl_Position = vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
}
)";
constexpr std::string_view kCopyPs = R"(#version 300 es
precision highp float;
uniform highp sampler2D image;
uniform highp int conversion; // 0 none, 1 linear to sRGB, 2 sRGB to linear
in highp vec2 uv;
layout(location = 0) out highp vec4 color;
void main() {
  vec3 c = textureLod(image, uv, 0.0).rgb;
  if (conversion == 1) {
    c = mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, greaterThan(c, vec3(0.0031308)));
  } else if (conversion == 2) {
    c = mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));
  }
  color = vec4(c, 1.0);
}
)";

ShaderBlob copyShader(ShaderStage stage, const char* entry, std::string_view text) {
    ShaderBlob b;
    b.backend = Backend::GLES;
    b.stage = stage;
    b.entry = entry;
    b.code.assign(text.begin(), text.end());
    b.reflection.stage = stage;
    b.reflection.entry = entry;
    b.reflection.target = "glsl-es300";
    return b;
}

bool isSrgb(Format f) {
    return f == Format::RGBA8_SRGB || f == Format::BGRA8_SRGB;
}

Error badHandle(const char* call) {
    return Error{kExitUsage, std::format("gles: {} with an invalid swapchain", call)};
}

} // namespace

Result<SwapchainHandle> GlesDevice::createSwapchain(const SwapchainDesc& desc) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    if (auto r = context_->checkWindow(desc); !r) {
        return std::unexpected(r.error());
    }
    if (!desc.nativeWindow) {
        return std::unexpected(Error{kExitUsage, "gles: createSwapchain without a native window"});
    }
    if (!isSrgb(desc.format) && desc.format != Format::RGBA8_UNORM && desc.format != Format::BGRA8_UNORM) {
        return std::unexpected(Error{kExitUsage, std::format("gles: createSwapchain format {} not supported (RGBA8 / BGRA8 UNORM "
                                                             "or SRGB)",
                                                             toString(desc.format))});
    }
    if (!copyProgram_) {
        const auto vs = createShader(copyShader(ShaderStage::Vertex, "copy to window VS", kCopyVs));
        const auto ps = createShader(copyShader(ShaderStage::Fragment, "copy to window PS", kCopyPs));
        if (!vs || !ps) {
            return std::unexpected(!vs ? vs.error() : ps.error());
        }
        const Shader* const shaders[] = {shaders_.get(vs->id), shaders_.get(ps->id)};
        auto program = link(shaders);
        shaders_.remove(vs->id);
        shaders_.remove(ps->id);
        if (!program) {
            return std::unexpected(program.error());
        }
        copyProgram_ = std::move(*program); // its sampler is unit 0, the initial value
        copyConversion_ = gl_.GetUniformLocation(copyProgram_->name, "conversion");
        gl_.GenSamplers(1, &copySampler_);
        for (const GLenum filter : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) {
            gl_.SamplerParameteri(copySampler_, filter, GL_LINEAR);
        }
        for (const GLenum wrap : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) {
            gl_.SamplerParameteri(copySampler_, wrap, GL_CLAMP_TO_EDGE);
        }
    }
    if (auto r = context_->makeCurrent(desc.nativeWindow); !r) {
        return std::unexpected(r.error());
    }
    window_ = desc.nativeWindow;
    Swapchain sc;
    sc.desc = desc;
    sc.desc.width = sc.desc.height = 0;
    if (desc.width > 0 && desc.height > 0) {
        if (auto r = resizeImage(sc, desc.width, desc.height); !r) {
            return std::unexpected(r.error());
        }
    }
    // A driver may give a window an sRGB framebuffer that nobody asked for.
    GLint encoding = GL_LINEAR;
    state_.framebuffer(0);
    gl_.GetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK, GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &encoding);
    sc.srgbWindow = encoding == GL_SRGB;
    drainErrors("in createSwapchain");
    ENG_LOG_INFO("gles: swapchain {}x{}, {}, the window is {}", sc.desc.width, sc.desc.height, toString(desc.format),
                 sc.srgbWindow ? "sRGB" : "linear");
    return SwapchainHandle{swapchains_.add(std::move(sc))};
}

Result<void> GlesDevice::resizeImage(Swapchain& sc, uint32_t width, uint32_t height) {
    TextureDesc td;
    td.width = width;
    td.height = height;
    td.format = sc.desc.format;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::CopySrc;
    td.debugName = "swapchain back buffer";
    const auto image = createTexture(td, {});
    if (!image) {
        return std::unexpected(image.error());
    }
    if (sc.image) {
        textures_.remove(sc.image.id);
    }
    sc.image = *image;
    sc.desc.width = width;
    sc.desc.height = height;
    return {};
}

Result<TextureHandle> GlesDevice::acquireNextImage(SwapchainHandle handle) {
    ENG_ASSERT_MSG(recording_, "acquireNextImage outside beginFrame / present");
    const Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(badHandle("acquireNextImage"));
    }
    return sc->image; // null while the size is 0
}

Result<void> GlesDevice::resizeSwapchain(SwapchainHandle handle, uint32_t width, uint32_t height) {
    ENG_ASSERT_MSG(!recording_, "resizeSwapchain inside a frame");
    Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(badHandle("resizeSwapchain"));
    }
    if (width == 0 || height == 0 || (sc->desc.width == width && sc->desc.height == height)) {
        return {}; // minimised: nothing to do, rendering skips
    }
    return resizeImage(*sc, width, height);
}

Result<void> GlesDevice::setSwapchainVsync(SwapchainHandle handle, bool vsync) {
    Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(badHandle("setSwapchainVsync"));
    }
    sc->desc.vsync = vsync; // for the next present
    return {};
}

Result<std::pair<uint32_t, uint32_t>> GlesDevice::copyToWindow(const Swapchain& sc) {
    if (auto r = context_->makeCurrent(sc.desc.nativeWindow); !r) {
        return std::unexpected(r.error());
    }
    window_ = sc.desc.nativeWindow;
    const auto size = sc.image ? context_->fitWindow(sc.desc.width, sc.desc.height) : std::pair{0u, 0u};
    if (size.first == 0 || size.second == 0) {
        return std::pair{0u, 0u};
    }
    state_.framebuffer(0);
    state_.program(copyProgram_->name);
    const bool from = isSrgb(sc.desc.format);
    gl_.Uniform1i(copyConversion_, from == sc.srgbWindow ? 0 : from ? 1 : 2);
    state_.vertexArray(0);
    state_.texture(0, GL_TEXTURE_2D, textures_.get(sc.image.id)->get()->name);
    // The texture's own state is nearest: the same bytes in a window of the same size.
    state_.sampler(0, size == std::pair{sc.desc.width, sc.desc.height} ? 0 : copySampler_);
    for (const GLenum off : {GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST, GL_SCISSOR_TEST}) {
        state_.enable(off, false);
    }
    state_.colorMask(true);
    state_.viewport({0, 0, static_cast<float>(size.first), static_cast<float>(size.second), 0, 1});
    gl_.DrawArraysInstanced(GL_TRIANGLES, 0, 3, 1);
    cmdList_->invalidate();
    return size;
}

Result<void> GlesDevice::present(SwapchainHandle handle) {
    if (lost_ || !enter()) {
        recording_ = false;
        return std::unexpected(lostError());
    }
    if (!recording_) {
        return std::unexpected(Error{kExitUsage, "gles: present without beginFrame"});
    }
    const Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(badHandle("present"));
    }
    flushTransient();
    recording_ = false;
    const auto size = copyToWindow(*sc);
    endTimer();
    if (!size) {
        return std::unexpected(size.error());
    }
    drainErrors("in the frame");
    if (size->first > 0) {
        if (auto r = context_->swap(sc->desc.vsync); !r) {
            return r;
        }
    } else {
        gl_.Flush();
    }
    checkReset();
    return frameStatus();
}

Result<Image> GlesDevice::windowImage(SwapchainHandle handle) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const auto size = copyToWindow(*swapchains_.get(handle.id));
    if (!size) {
        return std::unexpected(size.error());
    }
    Image img;
    img.width = size->first;
    img.height = size->second;
    const size_t row = size_t(img.width) * 4;
    std::vector<uint8_t> rows(row * img.height); // bottom-up
    gl_.PixelStorei(GL_PACK_ALIGNMENT, 1);
    gl_.ReadPixels(0, 0, GLsizei(img.width), GLsizei(img.height), GL_RGBA, GL_UNSIGNED_BYTE, rows.data());
    img.rgba8.resize(rows.size());
    for (size_t y = 0; y < img.height; ++y) {
        std::memcpy(img.rgba8.data() + y * row, rows.data() + (img.height - 1 - y) * row, row);
    }
    return img;
}

} // namespace eng::rhi::gles
