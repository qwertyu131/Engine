// OpenGL ES backend (plan F10 Tasks 7 and 8), suite rhi.gles; rhi.caps has the parts that need no context. The shaders are
// GLSL ES text with a reflection written by hand, in the form that shaderc gives them (clip space y negated, combined samplers
// with their units), so each case controls what the backend reads (the suites of rhi.device use the shaders and the reflection
// of shaderc).
#if defined(ENG_RHI_HAS_GLES)
#include "RhiTestEnv.h"
#include "rhi/gles/GlesContext.h"
#include "rhi/gles/GlesContextEgl.h"
#include "rhi/gles/GlesTesting.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__ANDROID__)
#include <EGL/egl.h>
#include <android/native_window.h>
#include <media/NdkImageReader.h>
#endif

using namespace eng::rhi;
using eng::rhi::test::currentBackend;

namespace {

constexpr uint32_t kSize = 64;
using Pixel = std::array<int, 4>;
const Pixel kRed{255, 0, 0, 255}, kGreen{0, 255, 0, 255}, kBlack{0, 0, 0, 255};

// A triangle that covers the target, clockwise in framebuffer space; uv (0, 0) = top left.
const char* const kFullscreenVs = R"(#version 300 es
out vec2 uv;
void main() {
  uv = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  gl_Position = vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
  gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
  gl_Position.y = -gl_Position.y;
}
)";

const std::string kPsHead = "#version 300 es\nprecision highp float;\nlayout(location = 0) out vec4 color;\n";

template <class T>
T ok(eng::Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}

ShaderBlob blob(ShaderStage stage, const char* entry, const std::string& text, std::vector<ReflectedResource> resources = {},
                std::vector<ReflectedVertexInput> inputs = {}) {
    ShaderBlob b;
    b.backend = Backend::GLES;
    b.stage = stage;
    b.entry = entry;
    b.code.assign(text.begin(), text.end());
    b.reflection.stage = stage;
    b.reflection.entry = entry;
    b.reflection.target = "glsl-es300";
    b.reflection.renderTargets = stage == ShaderStage::Fragment ? 1 : 0;
    b.reflection.resources = std::move(resources);
    b.reflection.vertexInputs = std::move(inputs);
    return b;
}

ReflectedResource resource(const char* name, const char* kind, uint32_t space, uint32_t index) {
    ReflectedResource r;
    r.name = name;
    r.kind = kind;
    r.space = space;
    r.index = index;
    return r;
}

// Texture2D <name> (space2) read with SamplerState smp: the uniform <name>_smp. The units are numbered in the order of the
// reflection.
ReflectedResource imageResource(const char* name, uint32_t index) {
    ReflectedResource t = resource(name, "texture", 2, index);
    t.dim = TextureDim::Tex2D;
    t.sample = TextureSample::Float;
    t.glslUnits = {{std::string(name) + "_smp", "smp", index}};
    return t;
}
// Texture2D image (t0, space2) with SamplerState smp (s1, space2).
std::vector<ReflectedResource> imageResources() {
    return {imageResource("image", 0), resource("smp", "sampler", 2, 1)};
}
const std::string kImagePs =
    kPsHead + "in vec2 uv;\nuniform sampler2D image_smp;\nvoid main() { color = texture(image_smp, uv); }\n";
// Red of `first` (unit 0), green and blue of `second` (unit 1).
std::vector<ReflectedResource> pairResources() {
    return {imageResource("first", 0), imageResource("second", 1), resource("smp", "sampler", 2, 2)};
}
const std::string kPairPs = kPsHead + "in vec2 uv;\nuniform sampler2D first_smp;\nuniform sampler2D second_smp;\n"
                                      "void main() { color = vec4(texture(first_smp, uv).r, texture(second_smp, uv).gb, 1); }\n";

struct Rig {
    std::unique_ptr<IDevice> dev;
    ShaderHandle vs;
    ICommandList* cmd = nullptr;
    explicit Rig(void* nativeWindow = nullptr) {
        DeviceDesc dd = currentBackend().desc;
        dd.nativeWindow = nativeWindow;
        dev = ok(createDevice(dd));
        vs = ok(dev->createShader(blob(ShaderStage::Vertex, "VSMain", kFullscreenVs)));
    }
    TextureHandle texture(TextureUsage usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::CopySrc) {
        TextureDesc td;
        td.width = td.height = kSize;
        td.usage = usage;
        td.debugName = "test target";
        return ok(dev->createTexture(td));
    }
    GraphicsPipelineDesc desc(const std::string& ps, std::vector<ReflectedResource> resources = {}) {
        GraphicsPipelineDesc pd;
        pd.vs = vs;
        pd.ps = ok(dev->createShader(blob(ShaderStage::Fragment, "PSMain", ps, std::move(resources))));
        pd.colorFormats = {Format::RGBA8_UNORM};
        pd.debugName = "test pipeline";
        return pd;
    }
    BindGroupHandle textureGroup(PipelineHandle pipeline, std::vector<BindGroupEntry> textures) {
        SamplerDesc sd;
        sd.minFilter = sd.magFilter = sd.mipFilter = Filter::Nearest;
        BindGroupDesc gd;
        gd.pipeline = pipeline;
        gd.space = 2;
        gd.entries = std::move(textures);
        gd.entries.push_back({"smp", ok(dev->createSampler(sd))});
        return ok(dev->createBindGroup(gd));
    }
    BindGroupHandle imageGroup(PipelineHandle pipeline, TextureHandle texture) {
        return textureGroup(pipeline, {{"image", texture}});
    }
    BindGroupHandle pairGroup(PipelineHandle pipeline, TextureHandle first, TextureHandle second) {
        return textureGroup(pipeline, {{"first", first}, {"second", second}});
    }
    // Every pixel `rgba`, the text of a vec4.
    PipelineHandle solid(const std::string& rgba) {
        return ok(dev->createGraphicsPipeline(desc(kPsHead + "void main() { color = vec4(" + rgba + "); }\n")));
    }
    void begin(TextureHandle target, std::array<float, 4> clear = {0, 0, 0, 1}) {
        if (!cmd) {
            cmd = &dev->beginFrame();
        }
        RenderPassDesc rp;
        rp.colors.push_back({target, LoadOp::Clear, StoreOp::Store, {clear[0], clear[1], clear[2], clear[3]}});
        cmd->beginRenderPass(rp);
        cmd->setViewport({0, 0, float(kSize), float(kSize), 0, 1});
        cmd->setScissor({0, 0, kSize, kSize});
    }
    eng::Result<void> submit() {
        cmd = nullptr;
        return dev->submitAndWait();
    }
    // One full-screen triangle.
    void draw(TextureHandle target, PipelineHandle pipeline, BindGroupHandle group = {}) {
        begin(target);
        cmd->setPipeline(pipeline);
        if (group) {
            cmd->setBindGroup(2, group);
        }
        cmd->draw(3, 1, 0, 0);
        cmd->endRenderPass();
    }
    Pixel pixel(TextureHandle t, uint32_t x, uint32_t y) {
        const Image img = ok(dev->readback(t));
        const uint8_t* p = img.rgba8.data() + (size_t(y) * img.width + x) * 4;
        return {p[0], p[1], p[2], p[3]};
    }
};

// A context that has only what debugProcs() asks for: the version, the extension names and the functions of the debug output.
class FakeContext final : public GlesContext {
public:
    FakeContext(int major, int minor, std::vector<const char*> extensions, std::vector<std::string> functions)
        : functions_(std::move(functions)) {
        s_ = {major, minor, std::move(extensions)};
    }
    int version() const override { return 300; } // the cap, not what the context is
    void* proc(const char* name) const override {
        if (std::string_view(name) == "glGetIntegerv") {
            return reinterpret_cast<void*>(getInteger);
        }
        if (std::string_view(name) == "glGetStringi") {
            return reinterpret_cast<void*>(getStringi);
        }
        const auto f = std::ranges::find(functions_, name);
        return f == functions_.end() ? nullptr : const_cast<std::string*>(&*f);
    }
    // The name of the function that debugProcs() took.
    static std::string nameOf(const void* proc) { return proc ? *static_cast<const std::string*>(proc) : "none"; }
    eng::Result<void> checkWindow(const SwapchainDesc&) const override { return {}; }
    eng::Result<void> makeCurrent(void*) override { return {}; }
    std::pair<uint32_t, uint32_t> fitWindow(uint32_t, uint32_t) override { return {}; }
    eng::Result<void> swap(bool) override { return {}; }

private:
    struct State {
        int major, minor;
        std::vector<const char*> extensions;
    };
    static void getInteger(unsigned name, int* v) {
        *v = name == 0x821B ? s_.major : name == 0x821C ? s_.minor : name == 0x821D ? int(s_.extensions.size()) : -1;
    }
    static const unsigned char* getStringi(unsigned, unsigned i) {
        return reinterpret_cast<const unsigned char*>(s_.extensions.at(i));
    }
    static inline State s_;
    std::vector<std::string> functions_;
};

// What a swapchain shows its images in: a window that is never shown, the canvas of the test page, or on Android the window of an
// AImageReader, whose images are thrown away.
struct TestWindow {
#ifdef _WIN32
    HWND hwnd;
    explicit TestWindow(int width = 64, int height = 32)
        : hwnd(CreateWindowExW(0, L"STATIC", L"gles test", WS_POPUP, 0, 0, width, height, nullptr, nullptr,
                               GetModuleHandleW(nullptr), nullptr)) {
        REQUIRE(hwnd != nullptr);
    }
    ~TestWindow() { DestroyWindow(hwnd); }
    void* native() const { return hwnd; }
    void resize(uint32_t width, uint32_t height) const {
        SetWindowPos(hwnd, nullptr, 0, 0, int(width), int(height), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
#elif defined(__ANDROID__)
    AImageReader* reader = nullptr;
    ANativeWindow* window = nullptr;
    explicit TestWindow(int width = 64, int height = 32) {
        REQUIRE(AImageReader_newWithUsage(width, height, AIMAGE_FORMAT_RGBA_8888, AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER, 3,
                                          &reader) == AMEDIA_OK);
        // Images that nobody takes would stop eglSwapBuffers. The listener runs on a thread of the reader.
        AImageReader_ImageListener listener{nullptr, [](void*, AImageReader* r) {
                                                AImage* image = nullptr;
                                                while (AImageReader_acquireNextImage(r, &image) == AMEDIA_OK) {
                                                    AImage_delete(image);
                                                }
                                            }};
        REQUIRE(AImageReader_setImageListener(reader, &listener) == AMEDIA_OK);
        REQUIRE(AImageReader_getWindow(reader, &window) == AMEDIA_OK);
    }
    ~TestWindow() { AImageReader_delete(reader); }
    void* native() const { return window; }
    void resize(uint32_t width, uint32_t height) const {
        ANativeWindow_setBuffersGeometry(window, int32_t(width), int32_t(height), WINDOW_FORMAT_RGBA_8888);
    }
#else
    explicit TestWindow(int = 0, int = 0) {}
    void* native() const { return const_cast<char*>("#canvas"); }
    void resize(uint32_t, uint32_t) const {} // the swapchain sets the size of the canvas
#endif
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;
    SwapchainDesc desc(uint32_t width, uint32_t height, Format format = Format::BGRA8_SRGB) const {
        SwapchainDesc sd;
        sd.nativeWindow = native();
        sd.width = width;
        sd.height = height;
        sd.format = format;
        return sd;
    }
};

} // namespace

TEST_SUITE("rhi.caps") {

TEST_CASE("gles: the minimum OpenGL ES 3.2 device has no vertex storage") {
    // shaderc gives fragment blocks the bindings 0..2 and vertex blocks 3..7; `velocity` reads 5 in the vertex stage.
    CHECK_FALSE(vertexStorageUsable({0, 4, 4, 4}, 4));
    CHECK(vertexStorageUsable({16, 16, 16, 48}, 48));
    CHECK(vertexStorageUsable({5, 4, 4, 8}, 8));
    CHECK_FALSE(vertexStorageUsable({4, 4, 4, 8}, 8));
    CHECK_FALSE(vertexStorageUsable({5, 4, 4, 7}, 8));
    CHECK_FALSE(vertexStorageUsable({5, 4, 4, 8}, 7));
}

TEST_CASE("gles: tier 1 needs 3 storage blocks in the fragment stage") {
    CHECK(fragmentStorageUsable({0, 3, 4, 4}));
    CHECK_FALSE(fragmentStorageUsable({16, 2, 16, 96}));
    CHECK_FALSE(fragmentStorageUsable({}));
}

TEST_CASE("gles: a buffer barrier has the bits of the uses that follow, and no others") {
    constexpr uint32_t kVertexAttribArray = 0x1, kUniform = 0x4, kShaderStorage = 0x2000; // GL_*_BARRIER_BIT
    const auto read = BufferState::ShaderRead, write = BufferState::ShaderWrite;
    CHECK(bufferBarrierBits(BufferUsage::Storage, read, read) == 0);
    CHECK(bufferBarrierBits(BufferUsage::Storage, write, read) == kShaderStorage);
    CHECK(bufferBarrierBits(BufferUsage::Storage, write, write) == kShaderStorage);
    CHECK(bufferBarrierBits(BufferUsage::Storage, read, write) == kShaderStorage); // the reads end before the writes start
    const BufferUsage all = BufferUsage::Storage | BufferUsage::Vertex | BufferUsage::Uniform;
    CHECK(bufferBarrierBits(all, write, read) == (kShaderStorage | kVertexAttribArray | kUniform));
    CHECK(bufferBarrierBits(all, write, write) == kShaderStorage);
}

TEST_CASE("gles: debug output is GL_KHR_debug or the core of OpenGL ES 3.2; a function alone does not count") {
    const std::vector<std::string> khr{"glDebugMessageCallbackKHR", "glObjectLabelKHR"};
    const std::vector<std::string> core{"glDebugMessageCallback", "glObjectLabel"};
    std::vector<std::string> both = khr;
    both.insert(both.end(), core.begin(), core.end());
    const auto taken = [](const FakeContext& c) {
        const GlesDebugProcs p = debugProcs(c);
        return FakeContext::nameOf(p.messageCallback) + " " + FakeContext::nameOf(p.objectLabel);
    };
    CHECK(taken({3, 0, {"GL_EXT_a", "GL_KHR_debug"}, both}) == "glDebugMessageCallbackKHR glObjectLabelKHR");
    CHECK(taken({3, 2, {"GL_EXT_a"}, core}) == "glDebugMessageCallback glObjectLabel");
    CHECK(taken({3, 2, {"GL_KHR_debug"}, core}) == "glDebugMessageCallback glObjectLabel"); // the name without the functions
    CHECK(taken({3, 1, {"GL_EXT_a", "GL_KHR_debug_x"}, both}) == "none none"); // some drivers return a function for any name
    CHECK(taken({3, 2, {"GL_KHR_debug"}, {}}) == "none none");
    const Error none = noDebugOutput();
    CHECK(none.exitCode == kExitValidation);
    CHECK(none.message == "validation layer not available: neither GL_KHR_debug nor the debug output of OpenGL ES 3.2");
}

TEST_CASE("gles: the attributes of an EGL context") {
    using Lists = std::vector<std::vector<int>>;
    constexpr int kMajor = 0x3098, kMinor = 0x30FB, kEnd = 0x3038; // EGL_CONTEXT_MAJOR_VERSION = EGL_CONTEXT_CLIENT_VERSION
    const GlesContextDesc plain{.versionCap = 0, .debug = false}, debug{.versionCap = 0, .debug = true};
    const GlesContextDesc capped{.versionCap = 310, .debug = false};
    const std::string khr = "EGL_KHR_image EGL_KHR_create_context EGL_KHR_gl_colorspace";
    const Lists versions{{kMajor, 3, kMinor, 2, kEnd}, {kMajor, 3, kMinor, 1, kEnd}, {kMajor, 3, kMinor, 0, kEnd}};
    CHECK(gles::eglContextAttempts(plain, true, "") == versions);
    CHECK(gles::eglContextAttempts(plain, false, khr) == versions);
    CHECK(gles::eglContextAttempts(capped, true, "") == Lists(versions.begin() + 1, versions.end()));
    CHECK(gles::eglContextAttempts(debug, true, khr).front() == std::vector<int>{kMajor, 3, kMinor, 2, 0x31B0, 1, kEnd}); // _OPENGL_DEBUG
    CHECK(gles::eglContextAttempts(debug, false, khr).front() == std::vector<int>{kMajor, 3, kMinor, 2, 0x30FC, 1, kEnd}); // _FLAGS_KHR
    CHECK(gles::eglContextAttempts(plain, true, "EGL_EXT_create_context_robustness").back() ==
          std::vector<int>{kMajor, 3, kMinor, 0, 0x3138, 0x31BF, kEnd});
    // Without EGL_KHR_create_context, EGL 1.4 has no minor version and no debug flag: the driver gives the highest 3.x that it has.
    const Lists client{{kMajor, 3, kEnd}};
    CHECK(gles::eglContextAttempts(plain, false, "") == client);
    CHECK(gles::eglContextAttempts(debug, false, "EGL_KHR_create_context_no_error") == client);
    // EGL_EXT_create_context_robustness is written against EGL 1.4 and needs no other extension: the reset strategy stays.
    const Lists robustClient{{kMajor, 3, 0x3138, 0x31BF, kEnd}};
    CHECK(gles::eglContextAttempts(plain, false, "EGL_KHR_image EGL_EXT_create_context_robustness") == robustClient);
    CHECK(gles::eglContextAttempts(debug, false, "EGL_KHR_create_context_no_error EGL_EXT_create_context_robustness") == robustClient);
    CHECK(gles::eglContextAttempts(capped, false, "EGL_EXT_create_context_robustness") == robustClient);
    CHECK(gles::eglContextAttempts(plain, false, khr + " EGL_EXT_create_context_robustness").front() ==
          std::vector<int>{kMajor, 3, kMinor, 2, 0x3138, 0x31BF, kEnd});
    CHECK(gles::eglContextAttempts(capped, false, "EGL_KHR_image") == client);
}

} // TEST_SUITE

TEST_SUITE("rhi.gles") {

TEST_CASE("gles: rows are top-down in a render target, a sampled target and a readback") {
    Rig r;
    const PipelineHandle quadrant = ok(r.dev->createGraphicsPipeline(
        r.desc(kPsHead + "void main() { color = vec4(gl_FragCoord.x < 32.0 && gl_FragCoord.y < 32.0 ? 1.0 : 0.0, 0, 0, 1); }\n")));
    const PipelineHandle copy = ok(r.dev->createGraphicsPipeline(r.desc(kImagePs, imageResources())));
    const TextureHandle first = r.texture(), second = r.texture();
    r.draw(first, quadrant);
    r.draw(second, copy, r.imageGroup(copy, first));
    REQUIRE(r.submit());
    for (const TextureHandle t : {first, second}) {
        CHECK(r.pixel(t, 0, 0) == kRed);
        CHECK(r.pixel(t, 0, 63) == kBlack);
        CHECK(r.pixel(t, 63, 0) == kBlack);
    }
}

TEST_CASE("gles: front face, ddy sign and SV_Position.y are as in D3D") {
    Rig r;
    // dFdy and gl_FragCoord.y as shaderc writes ddy and SV_Position.y.
    GraphicsPipelineDesc pd = r.desc(
        kPsHead + "void main() { color = vec4(gl_FragCoord.y / 64.0, dFdy(gl_FragCoord.y) > 0.0 ? 1.0 : 0.0, 0, 1); }\n");
    pd.raster.cull = CullMode::Back;
    const PipelineHandle clockwise = ok(r.dev->createGraphicsPipeline(pd));
    pd.raster.frontFace = FrontFace::CounterClockwise;
    const PipelineHandle counter = ok(r.dev->createGraphicsPipeline(pd));
    const TextureHandle front = r.texture(), back = r.texture();
    r.draw(front, clockwise);
    r.draw(back, counter);
    REQUIRE(r.submit());
    const Pixel p = r.pixel(front, 32, 40);
    CHECK(p[3] == 255);
    CHECK(std::abs(p[0] - 161) <= 2); // (40 + 0.5) / 64
    CHECK(p[1] == 255);
    CHECK(r.pixel(back, 32, 40) == kBlack); // culled
}

TEST_CASE("gles es300 caps") {
    Rig r;
    const DeviceCaps& caps = r.dev->caps();
    CHECK(caps.tier == 0);
    CHECK(caps.apiVersion == "3.0"); // the driver may have made a newer context
    CHECK_FALSE(caps.computeShaders);
    CHECK_FALSE(caps.storageBuffers);
    CHECK(caps.maxBindingsPerStage.texture >= 16);
    CHECK(caps.maxVertexAttributes >= 16);
    CHECK(caps.maxUniformBufferBytes >= 16384);
}

TEST_CASE("gles es320 caps follow the queried limits") {
    Rig r;
    const DeviceCaps& caps = r.dev->caps();
    const auto get = [&](uint32_t name) { return static_cast<uint32_t>(glesInteger(*r.dev, name)); };
    CHECK(caps.tier == 1);
    CHECK(caps.apiVersion == "3.2");
    CHECK(caps.computeShaders);
    CHECK(caps.storageBuffers);
    CHECK(caps.maxStorageBuffers.vertex == get(0x90D6));   // GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS
    CHECK(caps.maxStorageBuffers.fragment == get(0x90DA)); // GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS
    CHECK(caps.maxStorageBuffers.compute == get(0x90DB));  // GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS
    CHECK(caps.maxStorageBuffers.combined == get(0x90DC)); // GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS
    CHECK(caps.maxStorageBuffers.fragment >= 4);           // the minimum of OpenGL ES 3.2
    CHECK(caps.maxStorageBuffers.compute >= 4);
    const uint32_t bindings = get(0x90DD); // GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS
    CHECK(caps.vertexStorageBuffers == vertexStorageUsable(caps.maxStorageBuffers, bindings));
    CHECK(caps.maxBindingsPerStage.storage >= 4);
    CHECK(caps.maxBindingsPerStage.storage <= bindings);
}

TEST_CASE("gles es320 caps: a driver with fewer than 3 fragment storage blocks gives a tier 0 device that keeps the count") {
    DeviceDesc dd = currentBackend().desc;
    dd.glesVersionCap = 0;
    const DeviceCaps all = ok(createDevice(dd))->caps();
    GlesDriverClaims claims;
    for (const uint32_t blocks : {0u, 2u, 3u}) {
        CAPTURE(blocks);
        claims.fragmentStorageBlocks = blocks;
        const DeviceCaps c = ok(createGlesDeviceAs(dd, claims))->caps();
        const bool usable = blocks >= 3;
        CHECK(c.tier == (usable ? 1 : 0));
        CHECK(c.apiVersion == "3.2");
        CHECK(c.computeShaders == usable);
        CHECK(c.storageBuffers == usable);
        CHECK(c.vertexStorageBuffers == (usable && all.vertexStorageBuffers));
        CHECK(c.maxBindingsPerStage.storage == blocks * usable);
        CHECK(c.maxStorageBuffers.fragment == blocks);
        CHECK(c.maxStorageBuffers.compute == all.maxStorageBuffers.compute);
    }
    // 320 is asked for by name: no lower tier in its place.
    dd.glesVersionCap = 320;
    claims.fragmentStorageBlocks = 2;
    const auto named = createGlesDeviceAs(dd, claims);
    REQUIRE_FALSE(named);
    CHECK(named.error().exitCode == kExitNoBackend);
    CHECK(named.error().message.find("2 storage buffers per fragment stage, tier 1 needs 3") != std::string::npos);
    dd.glesVersionCap = 300; // the count of an OpenGL ES 3.0 device is 0, whatever the driver could do
    CHECK((ok(createGlesDeviceAs(dd, claims))->caps().maxStorageBuffers == StorageLimits{}));
}

TEST_CASE("gles es320 caps: docs/caps/gles32-minimum.json is what a driver without extensions has, and no driver has less") {
    std::ifstream in(std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(ENG_TEST_CAPS_DIR))) /
                         "gles32-minimum.json",
                     std::ios::binary);
    const DeviceCaps least = ok(capsFromJson(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>())));
    GlesDriverClaims claims;
    claims.noExtensions = true;
    const auto dev = ok(createGlesDeviceAs(currentBackend().desc, claims));
    const DeviceCaps& c = dev->caps();
    // Without extensions the formats do not depend on the driver.
    REQUIRE(least.formatSupport.size() == allFormats().size());
    for (const Format f : allFormats()) {
        CAPTURE(std::string(toString(f)));
        CHECK((c.format(f) == least.format(f)));
    }
    CHECK((c.backend == least.backend));
    CHECK(c.tier == least.tier);
    CHECK(c.apiVersion == least.apiVersion);
    CHECK(c.maxSamplerAnisotropy == least.maxSamplerAnisotropy);
    CHECK(c.bc == least.bc);
    CHECK(c.bc6h7 == least.bc6h7);
    CHECK(c.etc2 == least.etc2);
    CHECK(c.astc == least.astc);
    CHECK(c.computeShaders == least.computeShaders);
    CHECK(c.storageBuffers == least.storageBuffers);
    CHECK(least.vertexStorageBuffers == vertexStorageUsable(least.maxStorageBuffers, least.maxBindingsPerStage.storage));
    CHECK(fragmentStorageUsable(least.maxStorageBuffers));
    // The numbers are the minimums of the specification: this driver has at least as much.
    CHECK(c.maxTexture2D >= least.maxTexture2D);
    CHECK(c.maxCubeSize >= least.maxCubeSize);
    CHECK(c.maxColorAttachments >= least.maxColorAttachments);
    CHECK(c.maxVertexAttributes >= least.maxVertexAttributes);
    CHECK(c.maxUniformBufferBytes >= least.maxUniformBufferBytes);
    CHECK(c.maxBindingsPerStage.cbuffer >= least.maxBindingsPerStage.cbuffer);
    CHECK(c.maxBindingsPerStage.texture >= least.maxBindingsPerStage.texture);
    CHECK(c.maxBindingsPerStage.sampler >= least.maxBindingsPerStage.sampler);
    CHECK(c.maxBindingsPerStage.storage >= least.maxBindingsPerStage.storage);
    CHECK(c.maxStorageBuffers.vertex >= least.maxStorageBuffers.vertex);
    CHECK(c.maxStorageBuffers.fragment >= least.maxStorageBuffers.fragment);
    CHECK(c.maxStorageBuffers.compute >= least.maxStorageBuffers.compute);
    CHECK(c.maxStorageBuffers.combined >= least.maxStorageBuffers.combined);
    CHECK((c.msaaSampleCounts & least.msaaSampleCounts) == least.msaaSampleCounts);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("gles: version cap 0 is the highest version of the driver, an unknown cap is Error 2") {
    DeviceDesc dd = currentBackend().desc;
    dd.glesVersionCap = 0;
    const int highest = ok(createDevice(dd))->caps().tier;
    CHECK(highest >= (currentBackend().desc.glesVersionCap == 320 ? 1 : 0));
    dd.glesVersionCap = 310;
    const auto unknown = createDevice(dd);
    REQUIRE_FALSE(unknown);
    CHECK(unknown.error().exitCode == kExitUsage);
}

TEST_CASE("gles: createSwapchain without a window, with an unknown format or window system; invalid handles: exit 2") {
    const TestWindow window;
    Rig r(window.native());
    IDevice& dev = *r.dev;
    SwapchainDesc sd = window.desc(16, 16);
    sd.nativeWindow = nullptr;
    const auto noWindow = dev.createSwapchain(sd);
    REQUIRE_FALSE(noWindow);
    CHECK(noWindow.error().exitCode == kExitUsage);
    const auto format = dev.createSwapchain(window.desc(16, 16, Format::RGBA16_FLOAT));
    REQUIRE_FALSE(format);
    CHECK(format.error().exitCode == kExitUsage);
    CHECK(format.error().message.find("RGBA16_FLOAT") != std::string::npos);
    sd = window.desc(16, 16);
    sd.windowSystem = WindowSystem::Xcb;
    const auto system = dev.createSwapchain(sd);
    REQUIRE_FALSE(system);
    CHECK(system.error().exitCode == kExitUsage);
#ifdef _WIN32
    CHECK(system.error().message == "gles: createSwapchain needs a Win32 window, got xcb");
#elif defined(__ANDROID__)
    CHECK(system.error().message == "gles: createSwapchain needs an ANativeWindow, got xcb");
#endif
    CHECK(dev.resizeSwapchain({}, 1, 1).error().exitCode == kExitUsage);
    CHECK(dev.setSwapchainVsync({}, false).error().exitCode == kExitUsage);
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(0, 0)));
    const auto outside = dev.present(sc); // no beginFrame
    REQUIRE_FALSE(outside);
    CHECK(outside.error().exitCode == kExitUsage);
    dev.beginFrame();
    CHECK(dev.acquireNextImage({}).error().exitCode == kExitUsage);
    CHECK(dev.present({}).error().exitCode == kExitUsage);
    CHECK(dev.submitAndWait().has_value()); // the frame is still open
    CHECK(dev.validationErrorCount() == 0);
}

TEST_CASE("gles: the window gets the bytes of the back buffer, in every swapchain format, after a resize and without vsync") {
    Format format = Format::BGRA8_SRGB;
    SUBCASE("BGRA8_SRGB") {}
    SUBCASE("BGRA8_UNORM") { format = Format::BGRA8_UNORM; }
    SUBCASE("RGBA8_SRGB") { format = Format::RGBA8_SRGB; }
    SUBCASE("RGBA8_UNORM") { format = Format::RGBA8_UNORM; }
    const std::string formatName = toString(format);
    CAPTURE(formatName);
    const TestWindow window;
    Rig r(window.native());
    IDevice& dev = *r.dev;
    // A ramp that reaches every 8-bit value, another one from top to bottom, and a blue that changes with the frame.
    ReflectedResource params = resource("Params", "cbuffer", 3, 0);
    params.sizeBytes = 16;
    GraphicsPipelineDesc pd = r.desc(kPsHead + "layout(std140) uniform type_Params { vec4 value; } Params;\n"
                                               "void main() { vec2 p = floor(gl_FragCoord.xy);\n"
                                               "  color = vec4(p.x / 255.0, p.y * Params.value.y, Params.value.z, 1.0); }\n",
                                     {params});
    pd.colorFormats = {format};
    const PipelineHandle pipeline = ok(dev.createGraphicsPipeline(pd));
    const bool srgb = format == Format::BGRA8_SRGB || format == Format::RGBA8_SRGB;
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(256, 32, format)));
    struct Step {
        uint32_t width, height;
        bool vsync;
        float blue;
    };
    for (const Step& step : {Step{256, 32, true, 0.2f}, Step{100, 50, true, 0.5f}, Step{256, 40, false, 0.9f}}) {
        CAPTURE(step.width);
        CAPTURE(step.vsync);
        window.resize(step.width, step.height);
        REQUIRE(dev.resizeSwapchain(sc, step.width, step.height));
        REQUIRE(dev.setSwapchainVsync(sc, step.vsync));
        for (int frame = 0; frame < 3; ++frame) {
            ICommandList& cmd = dev.beginFrame();
            const TextureHandle image = ok(dev.acquireNextImage(sc));
            REQUIRE(image);
            CHECK((ok(dev.acquireNextImage(sc)) == image)); // the same until present
            const float value[4] = {0, 1.0f / float(step.height), step.blue, 0};
            const BufferBinding u = dev.allocTransient(16);
            REQUIRE(u.cpu != nullptr);
            std::memcpy(u.cpu, value, 16);
            const BindGroupHandle group = ok(dev.createBindGroup({pipeline, 3, {{"Params", u}}}));
            RenderPassDesc rp;
            rp.colors.push_back({image, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
            cmd.beginRenderPass(rp);
            cmd.setViewport({0, 0, float(step.width), float(step.height), 0, 1});
            cmd.setScissor({0, 0, step.width, step.height});
            cmd.setPipeline(pipeline);
            cmd.setBindGroup(3, group);
            cmd.draw(3, 1, 0, 0);
            cmd.endRenderPass();
            dev.destroy(group);
            const Image shown = ok(windowImage(dev, sc)); // what present() is about to show
            const Image drawn = ok(dev.readback(image));
            const auto presented = dev.present(sc);
            REQUIRE_MESSAGE(presented.has_value(), (presented ? std::string() : presented.error().message));
            REQUIRE(drawn.width == step.width);
            REQUIRE(drawn.height == step.height);
            REQUIRE(shown.width == step.width);
            REQUIRE(shown.height == step.height);
            size_t different = 0;
            for (size_t i = 0; i < drawn.rgba8.size(); ++i) {
                different += i % 4 != 3 && drawn.rgba8[i] != shown.rgba8[i] ? 1u : 0u; // a window has no alpha
            }
            CHECK(different == 0);
            // The back buffer has its rows top-down and the encoding of its format.
            const uint8_t* top = drawn.rgba8.data();
            const uint8_t* bottom = top + size_t(step.width) * (step.height - 1) * 4;
            CHECK(top[1] == 0);
            CHECK(bottom[1] > 200);
            CHECK(std::abs(int(top[51 * 4]) - (srgb ? 124 : 51)) <= 1); // 0.2
        }
    }
    dev.beginFrame();
    REQUIRE(dev.submitAndWait());
    CHECK((dev.gpuFrameMs() > 0.0) == dev.caps().timestampQueries); // of a presented frame: the last one has no work
    CHECK(dev.validationErrorCount() == 0);
    dev.destroy(sc);
}

TEST_CASE("gles: a swapchain of size 0 has no image until it is resized") {
    const TestWindow window;
    Rig r(window.native());
    IDevice& dev = *r.dev;
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(0, 0)));
    dev.beginFrame();
    CHECK_FALSE(ok(dev.acquireNextImage(sc)));
    CHECK(dev.present(sc));
    REQUIRE(dev.resizeSwapchain(sc, 0, 20)); // minimised: nothing changes
    REQUIRE(dev.setSwapchainVsync(sc, false));
    REQUIRE(dev.resizeSwapchain(sc, 64, 32));
    dev.beginFrame();
    CHECK(ok(dev.acquireNextImage(sc)));
    CHECK(dev.present(sc));
    dev.beginFrame();
    CHECK(dev.submitAndWait());
    CHECK(dev.validationErrorCount() == 0);
}

TEST_CASE("gles: a GL error makes present() Error 4") {
    const TestWindow window;
    Rig r(window.native());
    IDevice& dev = *r.dev;
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(64, 32)));
    dev.beginFrame();
    injectGlError(dev);
    const auto presented = dev.present(sc);
    REQUIRE_FALSE(presented);
    CHECK(presented.error().exitCode == kExitValidation);
    CHECK(dev.validationErrorCount() == 1);
    dev.destroy(sc);
}

TEST_CASE("gles: a frame after present() and a frame between those of another device draw as before") {
    const TestWindow window;
    Rig r(window.native());
    const PipelineHandle copy = ok(r.dev->createGraphicsPipeline(r.desc(kImagePs, imageResources())));
    const PipelineHandle green = r.solid("0, 1, 0, 1");
    const TextureHandle source = r.texture(), target = r.texture();
    const BindGroupHandle group = r.imageGroup(copy, source);
    const SwapchainHandle sc = ok(r.dev->createSwapchain(window.desc(64, 32)));
    Rig other; // its context is current now
    const PipelineHandle red = other.solid("1, 0, 0, 1");
    const TextureHandle otherTarget = other.texture();
    for (int frame = 0; frame < 3; ++frame) {
        CAPTURE(frame);
        r.draw(source, green);
        other.draw(otherTarget, red); // inside the frame of the first device
        r.draw(target, copy, group);
        if (frame == 1) {
            REQUIRE(ok(r.dev->acquireNextImage(sc)));
            r.cmd = nullptr;
            REQUIRE(r.dev->present(sc));
        } else {
            REQUIRE(r.submit());
        }
        REQUIRE(other.submit());
        CHECK(r.pixel(target, 9, 9) == kGreen);
        CHECK(other.pixel(otherTarget, 9, 9) == kRed);
    }
}

#if defined(_WIN32) || defined(__ANDROID__) // more than one window, and windows with a size of their own
TEST_CASE("gles: a window that has another size than the swapchain gets the picture stretched, an empty one nothing") {
    Rig r;
    IDevice& dev = *r.dev;
    const TestWindow window(2 * kSize, 3 * kSize);
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(kSize, kSize, Format::RGBA8_UNORM)));
    const PipelineHandle quadrant = ok(dev.createGraphicsPipeline(
        r.desc(kPsHead + "void main() { color = vec4(gl_FragCoord.x < 32.0 && gl_FragCoord.y < 32.0 ? 1.0 : 0.0, 0, 0, 1); }\n")));
    const auto frame = [&] {
        r.cmd = &dev.beginFrame();
        r.draw(ok(dev.acquireNextImage(sc)), quadrant);
        r.cmd = nullptr;
        Image shown = ok(windowImage(dev, sc));
        REQUIRE(dev.present(sc));
        return shown;
    };
    const Image shown = frame();
    REQUIRE(shown.width == 2 * kSize);
    REQUIRE(shown.height == 3 * kSize);
    // Filtered linearly, as DXGI does; at the border of the window the last texel goes on.
    const auto share = [](uint32_t i, uint32_t scale) { // of the red half, in the position of pixel i between two texels
        return std::clamp(32.0 - ((i + 0.5) / scale - 0.5), 0.0, 1.0);
    };
    double worst = 0;
    for (uint32_t y = 0; y < shown.height; ++y) {
        for (uint32_t x = 0; x < shown.width; ++x) {
            worst = std::max(worst, std::abs(shown.rgba8[(size_t(y) * shown.width + x) * 4] - 255 * share(x, 2) * share(y, 3)));
        }
    }
    CHECK(worst <= 2);
#ifdef _WIN32
    window.resize(0, 0); // as a minimised window; Android has none: 0 x 0 is the size that the window was made with
    CHECK(frame().width == 0);
#endif
    CHECK(dev.validationErrorCount() == 0);
    dev.destroy(sc); // before its window
}

TEST_CASE("gles: two windows, and a window that is made after another one was destroyed") {
    Rig r;
    IDevice& dev = *r.dev;
    const TestWindow first(64, 32);
    const SwapchainHandle a = ok(dev.createSwapchain(first.desc(64, 32)));
    for (int i = 0; i < 4; ++i) { // Windows may give a destroyed window's handle out again
        CAPTURE(i);
        const TestWindow second(32, 32);
        const SwapchainHandle b = ok(dev.createSwapchain(second.desc(32, 32)));
        for (const auto& [sc, green] : {std::pair{a, 0.0f}, std::pair{b, 1.0f}, std::pair{a, 0.0f}}) {
            ICommandList& cmd = dev.beginFrame();
            RenderPassDesc rp;
            rp.colors.push_back({ok(dev.acquireNextImage(sc)), LoadOp::Clear, StoreOp::Store, {1, green, 0, 1}});
            cmd.beginRenderPass(rp);
            cmd.endRenderPass();
            const Image shown = ok(windowImage(dev, sc));
            CHECK(shown.width == (green > 0 ? 32u : 64u));
            CHECK(shown.rgba8[0] == 255);
            CHECK(shown.rgba8[1] == (green > 0 ? 255 : 0));
            REQUIRE(dev.present(sc));
        }
        dev.destroy(b);
    }
    CHECK(dev.validationErrorCount() == 0);
}

TEST_CASE("gles: the context and what was drawn outlive the window, also while there is no window") {
    // An app on Android that leaves the screen loses its window and gets another one later.
    std::unique_ptr<TestWindow> window = std::make_unique<TestWindow>(kSize, kSize);
    Rig r(window->native());
    IDevice& dev = *r.dev;
    const PipelineHandle green = r.solid("0, 1, 0, 1"), copy = ok(dev.createGraphicsPipeline(r.desc(kImagePs, imageResources())));
    const TextureHandle kept = r.texture(), target = r.texture();
    const BindGroupHandle group = r.imageGroup(copy, kept);
    r.draw(kept, green);
    REQUIRE(r.submit());
    for (int i = 0; i < 3; ++i) {
        CAPTURE(i);
        const SwapchainHandle sc = ok(dev.createSwapchain(window->desc(kSize, kSize, Format::RGBA8_UNORM)));
        r.cmd = &dev.beginFrame();
        r.begin(ok(dev.acquireNextImage(sc)));
        r.cmd->endRenderPass();
        r.cmd = nullptr;
        REQUIRE(dev.present(sc));
        dev.destroy(sc);
        window.reset();
        r.draw(target, copy, group); // without a window
        REQUIRE(r.submit());
        CHECK(r.pixel(target, 9, 9) == kGreen);
        window = std::make_unique<TestWindow>(kSize, kSize);
    }
    CHECK(dev.validationErrorCount() == 0);
}
#endif

TEST_CASE("gles: a GL error makes submitAndWait fail with exit 4") {
    Rig r;
    r.dev->beginFrame();
    injectGlError(*r.dev);
    const auto s = r.dev->submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == kExitValidation);
    CHECK(r.dev->validationErrorCount() == 1); // the debug message and glGetError are one error
}

TEST_CASE("gles: a compute pipeline on ES 3.0 is Error 2") {
    Rig r;
    ShaderBlob b = blob(ShaderStage::Compute, "CSMain", "#version 320 es\nlayout(local_size_x = 1) in;\nvoid main() {}\n");
    b.reflection.target = "glsl-es320";
    ComputePipelineDesc desc;
    desc.cs = ok(r.dev->createShader(b));
    const auto p = r.dev->createComputePipeline(desc);
    REQUIRE_FALSE(p);
    CHECK(p.error().exitCode == kExitUsage);
}

TEST_CASE("gles: a buffer for indices and another use is Error 2") {
    Rig r;
    BufferDesc d;
    d.size = 16;
    d.usage = BufferUsage::Index | BufferUsage::Vertex;
    const auto b = r.dev->createBuffer(d);
    REQUIRE_FALSE(b);
    CHECK(b.error().exitCode == kExitUsage);
}

TEST_CASE("gles: a shader that does not compile and a pair that does not link are errors that name the shaders") {
    Rig r;
    const auto broken =
        r.dev->createShader(blob(ShaderStage::Fragment, "PSBroken", kPsHead + "void main() { color = nothing; }\n"));
    REQUIRE_FALSE(broken);
    CHECK(broken.error().exitCode == kExitValidation);
    CHECK(broken.error().message.find("PSBroken") != std::string::npos);
    const auto pair =
        r.dev->createGraphicsPipeline(r.desc(kPsHead + "in vec3 missing;\nvoid main() { color = vec4(missing, 1); }\n"));
    REQUIRE_FALSE(pair);
    CHECK(pair.error().exitCode == kExitValidation);
    CHECK(pair.error().message.find("VSMain") != std::string::npos);
    CHECK(pair.error().message.find("PSMain") != std::string::npos);
}

TEST_CASE("gles: base vertex, first instance and vertex buffer offsets select the right elements") {
    Rig r;
    // Attribute COLOR0 per vertex, TINT0 per instance; every vertex of the full-screen triangle has one colour.
    const std::string text = R"(#version 300 es
layout(location = 0) in vec4 in_color;
layout(location = 1) in vec4 in_tint;
layout(location = 2) in uint in_corner;
out vec4 vary;
void main() {
  vec2 uv = vec2(float((in_corner << 1u) & 2u), float(in_corner & 2u));
  gl_Position = vec4(uv.x * 2.0 - 1.0, uv.y * 2.0 - 1.0, 0.0, 1.0);
  vary = in_color * in_tint;
}
)";
    GraphicsPipelineDesc pd = r.desc(kPsHead + "in vec4 vary;\nvoid main() { color = vary; }\n");
    pd.vs = ok(r.dev->createShader(blob(ShaderStage::Vertex, "VSMesh", text, {},
                                        {{0, "COLOR0", "float32x4"}, {1, "TINT0", "float32x4"}, {2, "CORNER0", "uint32"}})));
    pd.vertexLayout.buffers = {{20, false}, {16, true}};
    pd.vertexLayout.attributes = {{"COLOR0", Format::RGBA32_FLOAT, 0, 0}, {"TINT0", Format::RGBA32_FLOAT, 1, 0},
                                  {"CORNER0", Format::R32_UINT, 0, 16}};
    const PipelineHandle pipeline = ok(r.dev->createGraphicsPipeline(pd));

    struct Vertex {
        float color[4];
        uint32_t corner;
    };
    std::vector<Vertex> vertices; // three meshes: black, black, white
    for (int mesh = 0; mesh < 3; ++mesh) {
        for (uint32_t corner = 0; corner < 3; ++corner) {
            const float c = mesh == 2 ? 1.0f : 0.0f;
            vertices.push_back({{c, c, c, 1}, corner});
        }
    }
    const float tints[3][4] = {{0, 0, 0, 1}, {1, 0, 0, 1}, {0, 1, 0, 1}};
    const uint32_t indices[] = {9, 9, 9, 0, 1, 2};
    const auto buffer = [&](auto data, BufferUsage usage) {
        BufferDesc bd;
        bd.size = data.size_bytes();
        bd.usage = usage;
        return ok(r.dev->createBuffer(bd, std::as_bytes(data)));
    };
    const BufferHandle vb = buffer(std::span(vertices), BufferUsage::Vertex);
    const BufferHandle ib = buffer(std::span(indices), BufferUsage::Index);
    const BufferHandle tb = buffer(std::span(tints), BufferUsage::Vertex);
    const TextureHandle red = r.texture(), green = r.texture(), offset = r.texture();
    const auto draw = [&](TextureHandle target, uint64_t vertexOffset, int32_t baseVertex, uint32_t firstInstance) {
        r.begin(target);
        r.cmd->setPipeline(pipeline);
        r.cmd->setVertexBuffer(0, vb, vertexOffset);
        r.cmd->setVertexBuffer(1, tb, 0);
        r.cmd->setIndexBuffer(ib, IndexType::Uint32, 0);
        r.cmd->drawIndexed(3, 1, 3, baseVertex, firstInstance);
        r.cmd->endRenderPass();
    };
    draw(red, 0, 6, 1);
    draw(green, 0, 6, 2);
    draw(offset, 3 * sizeof(Vertex), 3, 1);
    REQUIRE(r.submit());
    CHECK(r.pixel(red, 5, 60) == kRed);
    CHECK(r.pixel(green, 5, 60) == kGreen);
    CHECK(r.pixel(offset, 5, 60) == kRed);
}

TEST_CASE("gles: transient ranges and the copies of dynamic buffers hold what each draw and each frame wrote") {
    Rig r;
    ReflectedResource params = resource("Params", "cbuffer", 3, 0);
    params.sizeBytes = 16;
    ReflectedResource frame = resource("Frame", "cbuffer", 0, 0);
    frame.sizeBytes = 16;
    const std::string ps = kPsHead + "layout(std140) uniform type_Params { vec4 value; } Params;\n"
                                     "layout(std140) uniform type_Frame { vec4 value; } Frame;\n"
                                     "in vec2 vary;\n"
                                     "void main() { color = vec4(Params.value.x, Frame.value.x, vary.x, 1.0); }\n";
    GraphicsPipelineDesc pd = r.desc(ps, {params, frame});
    pd.vs = ok(r.dev->createShader(blob(ShaderStage::Vertex, "VSStream",
                                        "#version 300 es\nlayout(location = 0) in vec2 blue;\nout vec2 vary;\nvoid main() {\n"
                                        "  vary = blue;\n  gl_Position = vec4(float((gl_VertexID << 1) & 2) * 2.0 - 1.0,\n"
                                        "                     float(gl_VertexID & 2) * 2.0 - 1.0, 0.0, 1.0);\n}\n",
                                        {}, {{0, "BLUE0", "float32x2"}})));
    pd.vertexLayout.buffers = {{8, false}};
    pd.vertexLayout.attributes = {{"BLUE0", Format::RG32_FLOAT, 0, 0}};
    const PipelineHandle pipeline = ok(r.dev->createGraphicsPipeline(pd));
    BufferDesc bd;
    bd.size = 16;
    bd.usage = BufferUsage::Uniform;
    bd.dynamic = true;
    const BufferHandle uniform = ok(r.dev->createBuffer(bd));
    bd.size = 24;
    bd.usage = BufferUsage::Vertex;
    const BufferHandle stream = ok(r.dev->createBuffer(bd));
    BindGroupDesc fg;
    fg.pipeline = pipeline;
    fg.space = 0;
    fg.entries = {{"Frame", BufferBinding{uniform, 0, 16}}};
    const BindGroupHandle frameGroup = ok(r.dev->createBindGroup(fg));
    const TextureHandle targets[] = {r.texture(), r.texture()};
    for (int f = 0; f < 5; ++f) {
        CAPTURE(f);
        r.cmd = &r.dev->beginFrame();
        const bool update = f != 3; // the fourth frame keeps the contents of the third
        const float shown = static_cast<float>(update ? f : f - 1) / 5.0f;
        if (update) {
            const std::array<float, 4> u{shown, 0, 0, 0};
            const std::array<float, 6> v{shown, 0, shown, 0, shown, 0};
            REQUIRE(r.dev->updateBuffer(uniform, std::as_bytes(std::span(u))));
            REQUIRE(r.dev->updateBuffer(stream, std::as_bytes(std::span(v))));
            CHECK_FALSE(r.dev->updateBuffer(uniform, std::as_bytes(std::span(u)))); // once per frame
        }
        for (int i = 0; i < 2; ++i) {
            const BufferBinding t = r.dev->allocTransient(16);
            REQUIRE(t.cpu != nullptr);
            const float red = i ? 1.0f : 0.2f;
            std::memcpy(t.cpu, &red, sizeof(red));
            BindGroupDesc gd;
            gd.pipeline = pipeline;
            gd.space = 3;
            gd.entries = {{"Params", t}};
            const BindGroupHandle group = ok(r.dev->createBindGroup(gd));
            r.begin(targets[i]);
            r.cmd->setPipeline(pipeline);
            r.cmd->setBindGroup(0, frameGroup);
            r.cmd->setBindGroup(3, group);
            r.cmd->setVertexBuffer(0, stream, 0);
            r.cmd->draw(3, 1, 0, 0);
            r.cmd->endRenderPass();
            r.dev->destroy(group);
        }
        REQUIRE(r.submit());
        const int level = static_cast<int>(shown * 255.0f + 0.5f);
        CHECK(r.pixel(targets[0], 20, 20) == Pixel{51, level, level, 255});
        CHECK(r.pixel(targets[1], 20, 20) == Pixel{255, level, level, 255});
    }
}

TEST_CASE("gles: updateBuffer outside a frame, of a buffer that is not dynamic and of too many bytes, and a dynamic Index "
          "buffer are Error 2") { // the contract case of test_dynamic_buffer.cpp needs a storage buffer for its rig
    Rig r;
    const std::array<float, 4> value{1, 2, 3, 4};
    const std::array<float, 8> tooMuch{};
    const auto bytes = std::as_bytes(std::span(value));
    BufferDesc bd;
    bd.size = 16;
    bd.usage = BufferUsage::Uniform;
    const BufferHandle fixed = ok(r.dev->createBuffer(bd, bytes));
    bd.dynamic = true;
    const BufferHandle dynamic = ok(r.dev->createBuffer(bd));
    bd.usage = BufferUsage::Index;
    const auto index = r.dev->createBuffer(bd);
    REQUIRE_FALSE(index);
    CHECK(index.error().exitCode == kExitUsage);
    const auto refused = [&](BufferHandle buffer, std::span<const std::byte> data, const char* why) {
        CAPTURE(why);
        const auto u = r.dev->updateBuffer(buffer, data);
        REQUIRE_FALSE(u);
        CHECK(u.error().exitCode == kExitUsage);
        CHECK(u.error().message.find(why) != std::string::npos);
    };
    refused(dynamic, bytes, "outside a frame");
    r.dev->beginFrame();
    refused(fixed, bytes, "without BufferDesc::dynamic");
    refused(dynamic, std::as_bytes(std::span(tooMuch)), "of 32 bytes into a 16-byte buffer");
    CHECK(r.dev->updateBuffer(dynamic, bytes)); // the refused ones do not count as the update of the frame
    REQUIRE(r.submit());
    refused(dynamic, bytes, "outside a frame");
    CHECK(r.dev->validationErrorCount() == 0);
}

TEST_CASE("gles: straight and premultiplied blending") {
    Rig r;
    GraphicsPipelineDesc pd = r.desc(kPsHead + "void main() { color = vec4(0.25, 0, 0, 0.5); }\n");
    const PipelineHandle green = r.solid("0, 1, 0, 1");
    pd.blend = {{true, true}};
    const PipelineHandle premultiplied = ok(r.dev->createGraphicsPipeline(pd));
    pd.blend = {{true, false}};
    const PipelineHandle straight = ok(r.dev->createGraphicsPipeline(pd));
    for (const auto& [pipeline, red] : {std::pair{premultiplied, 64}, std::pair{straight, 32}}) {
        const TextureHandle target = r.texture();
        r.begin(target);
        for (const PipelineHandle p : {green, pipeline}) {
            r.cmd->setPipeline(p);
            r.cmd->draw(3, 1, 0, 0);
        }
        r.cmd->endRenderPass();
        REQUIRE(r.submit());
        const Pixel p = r.pixel(target, 1, 1);
        CHECK(std::abs(p[0] - red) <= 1);
        CHECK(std::abs(p[1] - 128) <= 1);
        CHECK(p[2] == 0);
        CHECK(p[3] == 255);
    }
}

TEST_CASE("gles: an attribute whose type is not the shader's is Error 2, and so is blending that differs per target") {
    Rig r;
    GraphicsPipelineDesc pd = r.desc(kPsHead + "void main() { color = vec4(1); }\n");
    pd.blend = {{true, false}, {}};
    pd.colorFormats = {Format::RGBA8_UNORM, Format::RGBA8_UNORM};
    const auto mixed = r.dev->createGraphicsPipeline(pd);
    REQUIRE_FALSE(mixed);
    CHECK(mixed.error().exitCode == kExitUsage);
    pd.colorFormats = {Format::RGBA8_UNORM};
    pd.blend.clear();
    pd.vs = ok(r.dev->createShader(blob(ShaderStage::Vertex, "VSJoints",
                                        "#version 300 es\nlayout(location = 0) in uvec4 j;\n"
                                        "void main() { gl_Position = vec4(j); }\n",
                                        {}, {{0, "JOINTS0", "uint32x4"}})));
    pd.vertexLayout.buffers = {{16, false}};
    pd.vertexLayout.attributes = {{"JOINTS0", Format::RGBA32_FLOAT, 0, 0}};
    const auto type = r.dev->createGraphicsPipeline(pd);
    REQUIRE_FALSE(type);
    CHECK(type.error().exitCode == kExitUsage);
    CHECK(type.error().message.find("JOINTS0") != std::string::npos);
}

TEST_CASE("gles: a draw without its bind group and a draw that samples its own target are skipped and reported") {
    Rig r;
    const PipelineHandle copy = ok(r.dev->createGraphicsPipeline(r.desc(kImagePs, imageResources())));
    const TextureHandle target = r.texture();
    r.draw(target, copy);
    CHECK_FALSE(r.submit());
    CHECK(r.dev->validationErrorCount() == 1);
    r.draw(target, copy, r.imageGroup(copy, target));
    CHECK_FALSE(r.submit());
    CHECK(r.dev->validationErrorCount() == 2);
}

TEST_CASE("gles: a draw that samples its own target is skipped and reported also when an earlier pass bound the group") {
    // A device with an error gives no readback, so the last target is the back buffer: windowImage() reads the window.
    const TestWindow window(kSize, kSize);
    Rig r(window.native());
    const SwapchainHandle sc = ok(r.dev->createSwapchain(window.desc(kSize, kSize, Format::RGBA8_UNORM)));
    const PipelineHandle copy = ok(r.dev->createGraphicsPipeline(r.desc(kImagePs, imageResources())));
    const TextureHandle a = r.texture(), b = r.texture();
    r.draw(b, r.solid("0, 1, 0, 1"));
    r.draw(a, copy, r.imageGroup(copy, b));
    // Pipeline and group stay set over the passes of a frame.
    r.begin(b, {1, 0, 0, 1});
    r.cmd->draw(3, 1, 0, 0);
    r.cmd->endRenderPass();
    CHECK(r.dev->validationErrorCount() == 1);
    r.begin(ok(r.dev->acquireNextImage(sc)));
    r.cmd->draw(3, 1, 0, 0); // another target: drawn
    r.cmd->endRenderPass();
    CHECK(r.dev->validationErrorCount() == 1);
    const Image shown = ok(windowImage(*r.dev, sc));
    REQUIRE(shown.width == kSize);
    const uint8_t* p = shown.rgba8.data() + (size_t(9) * kSize + 9) * 4;
    CHECK((Pixel{p[0], p[1], p[2], 255} == kRed)); // `b`: cleared by its pass and not drawn
    const auto s = r.submit();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == kExitValidation);
    CHECK(s.error().message.find("attachment of the open pass") != std::string::npos);
    r.dev->destroy(sc);
}

TEST_CASE("gles: generateMips after a draw in the same frame makes the levels of its own texture") {
    Rig r;
    TextureDesc td;
    td.width = td.height = 16;
    td.mipLevels = 5;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::GenerateMips | TextureUsage::CopySrc |
               TextureUsage::CopyDst;
    const std::vector<std::byte> white(16 * 16 * 4, std::byte{255}), black(8 * 8 * 4, std::byte{0});
    std::vector<SubresourceData> init(td.mipLevels, SubresourceData{black});
    init[0].data = white;
    const TextureHandle first = ok(r.dev->createTexture(td, init)), second = ok(r.dev->createTexture(td, init));
    const PipelineHandle pair = ok(r.dev->createGraphicsPipeline(r.desc(kPairPs, pairResources())));
    r.draw(r.texture(), pair, r.pairGroup(pair, first, second)); // leaves unit 1 active, `first` at unit 0
    r.cmd->generateMips(first);
    REQUIRE(r.submit());
    for (uint32_t mip = 1; mip < td.mipLevels; ++mip) {
        CAPTURE(mip);
        const auto isAll = [&](TextureHandle t, std::byte value) {
            return std::ranges::all_of(ok(r.dev->readbackSubresource(t, mip, 0)), [&](std::byte b) { return b == value; });
        };
        CHECK(isAll(first, std::byte{255}));
        CHECK(isAll(second, std::byte{0}));
    }
    CHECK(r.dev->validationErrorCount() == 0);
}

TEST_CASE("gles: a texture that has the GL name of a destroyed one is bound and rendered to in the same frame") {
    Rig r;
    const auto boundName = [&] { return glesInteger(*r.dev, 0x8069); }; // GL_TEXTURE_BINDING_2D: createTexture leaves it bound
    const PipelineHandle pair = ok(r.dev->createGraphicsPipeline(r.desc(kPairPs, pairResources())));
    const PipelineHandle red = r.solid("1, 0, 0, 1"), green = r.solid("0, 1, 0, 1"), blue = r.solid("0, 0, 1, 1");
    const TextureHandle before = r.texture(), after = r.texture(), keep = r.texture();
    TextureHandle source = r.texture();
    const int name = boundName();
    const BindGroupHandle keepGroup = r.pairGroup(pair, keep, keep);
    r.draw(keep, red);
    r.draw(source, green);
    r.draw(before, pair, r.pairGroup(pair, keep, source)); // `source` is at unit 1: createTexture uses unit 0 only
    r.cmd->setBindGroup(2, keepGroup);                     // the list lets `source` go, unit 1 still has it
    r.dev->destroy(source);
    bool reused = false;
    for (int i = 0; i < 64 && !reused; ++i) {
        source = r.texture();
        reused = boundName() == name;
    }
    // Without it the case shows nothing about the caches. OpenGL ES does not promise it: the drivers of the gate do it, another
    // one (F11) may need more tries or an entry in kNotRun (test_main.cpp).
    REQUIRE(reused);
    r.draw(source, blue);
    r.draw(after, pair, r.pairGroup(pair, keep, source));
    REQUIRE(r.submit());
    CHECK(r.pixel(before, 9, 9) == Pixel{255, 255, 0, 255});
    CHECK(r.pixel(after, 9, 9) == Pixel{255, 0, 255, 255});
}

TEST_CASE("gles: a texture that is destroyed in the frame that samples it is drawn, and so is the one made after it") {
    Rig r;
    const PipelineHandle copy = ok(r.dev->createGraphicsPipeline(r.desc(kImagePs, imageResources())));
    const PipelineHandle red = r.solid("1, 0, 0, 1"), green = r.solid("0, 1, 0, 1");
    const TextureHandle target = r.texture();
    TextureHandle source = r.texture();
    r.draw(source, red);
    r.draw(target, copy, r.imageGroup(copy, source));
    r.dev->destroy(source); // in the open frame
    source = r.texture();
    r.draw(source, green);
    REQUIRE(r.submit());
    CHECK(r.pixel(target, 9, 9) == kRed);
    r.draw(target, copy, r.imageGroup(copy, source));
    REQUIRE(r.submit());
    CHECK(r.pixel(target, 9, 9) == kGreen);
}

TEST_CASE("gles: a clear of an integer target stores the whole numbers of the clear colour") {
    Rig r;
    const TextureHandle colour = r.texture();
    for (const Format format : {Format::R32_UINT, Format::RG32_UINT, Format::RGBA32_UINT, Format::RGBA16_UINT,
                                Format::RGBA8_UINT, Format::R32_SINT, Format::RGBA32_SINT}) {
        const std::string formatName = toString(format);
        CAPTURE(formatName);
        REQUIRE(r.dev->caps().format(format).render);
        TextureDesc td;
        td.width = td.height = kSize;
        td.format = format;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        const TextureHandle numbers = ok(r.dev->createTexture(td));
        RenderPassDesc rp; // next to a target of another kind
        rp.colors.push_back({colour, LoadOp::Clear, StoreOp::Store, {0, 1, 0, 1}});
        rp.colors.push_back({numbers, LoadOp::Clear, StoreOp::Store, {7, -5, 200, 300}});
        ICommandList& cmd = r.dev->beginFrame();
        cmd.beginRenderPass(rp);
        cmd.endRenderPass();
        REQUIRE(r.submit());
        const bool isSigned = format == Format::R32_SINT || format == Format::RGBA32_SINT;
        // As D3D: a number outside the range of the format is the nearest one inside.
        const int64_t want[4] = {7, isSigned ? -5 : 0, 200, format == Format::RGBA8_UINT ? 255 : 300};
        const auto bytes = ok(r.dev->readbackSubresource(numbers, 0, 0));
        const bool one = format == Format::R32_UINT || format == Format::R32_SINT;
        const size_t components = one ? 1 : format == Format::RG32_UINT ? 2 : 4;
        const size_t size = bytes.size() / (size_t(kSize) * kSize * components);
        size_t wrong = 0;
        for (size_t i = 0; i < bytes.size() / size; ++i) {
            uint32_t v = 0; // little endian
            std::memcpy(&v, bytes.data() + i * size, size);
            wrong += (isSigned ? int64_t(int32_t(v)) : int64_t(v)) != want[i % components] ? 1u : 0u;
        }
        CHECK(wrong == 0);
        CHECK(r.pixel(colour, 63, 63) == kGreen);
    }
    CHECK(r.dev->validationErrorCount() == 0);
}

TEST_CASE("gles: a clear does not obey the scissor, the colour mask or the depth mask of the draw before it") {
    Rig r;
    GraphicsPipelineDesc pd = r.desc(kPsHead + "void main() { color = vec4(1, 0, 0, 1); }\n");
    pd.depthFormat = Format::D32_FLOAT;
    pd.depth = {true, false, CompareOp::Less}; // the triangle is at depth 0
    const PipelineHandle colour = ok(r.dev->createGraphicsPipeline(pd));
    pd.colorFormats.clear();
    const PipelineHandle depthOnly = ok(r.dev->createGraphicsPipeline(pd));
    const TextureHandle target = r.texture();
    TextureDesc dd;
    dd.width = dd.height = kSize;
    dd.format = Format::D32_FLOAT;
    dd.usage = TextureUsage::DepthStencil;
    const TextureHandle depth = ok(r.dev->createTexture(dd));
    r.cmd = &r.dev->beginFrame();
    const auto pass = [&](PipelineHandle pipeline, float clearDepth, Rect scissor) {
        RenderPassDesc rp;
        rp.colors.push_back({target, LoadOp::Clear, StoreOp::Store, {0, 1, 0, 1}});
        rp.depth = {depth, LoadOp::Clear, StoreOp::Store, clearDepth};
        r.cmd->beginRenderPass(rp);
        r.cmd->setViewport({0, 0, float(kSize), float(kSize), 0, 1});
        r.cmd->setScissor(scissor);
        r.cmd->setPipeline(pipeline);
        r.cmd->draw(3, 1, 0, 0);
        r.cmd->endRenderPass();
    };
    pass(colour, 0.0f, {0, 0, kSize, kSize}); // 0 < 0 is false: nothing is drawn
    pass(depthOnly, 0.0f, {0, 0, 4, 4});
    pass(colour, 1.0f, {0, 0, 8, 8});
    REQUIRE(r.submit());
    CHECK(r.pixel(target, 2, 2) == kRed);
    CHECK(r.pixel(target, 60, 60) == kGreen);
}

#if defined(ENG_RHI_HAS_D3D11)
TEST_CASE("gles: the mips of an sRGB texture are those of D3D11") {
    TextureDesc td;
    td.width = td.height = 16;
    td.mipLevels = 5;
    td.format = Format::RGBA8_SRGB;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::GenerateMips | TextureUsage::CopySrc |
               TextureUsage::CopyDst;
    std::vector<std::byte> texels(16 * 16 * 4);
    uint32_t seed = 7;
    for (std::byte& b : texels) {
        seed = seed * 1664525u + 1013904223u;
        b = std::byte(seed >> 24);
    }
    std::vector<SubresourceData> init; // the first bytes serve as contents of the small levels
    for (uint32_t mip = 0; mip < td.mipLevels; ++mip) {
        const size_t size = 16u >> mip;
        init.push_back({std::span(texels).first(size * size * 4)});
    }
    const auto chain = [&](const DeviceDesc& desc) {
        const auto dev = ok(createDevice(desc));
        const TextureHandle t = ok(dev->createTexture(td, init));
        dev->beginFrame().generateMips(t);
        REQUIRE(dev->submitAndWait());
        std::vector<std::byte> out;
        for (uint32_t mip = 1; mip < td.mipLevels; ++mip) {
            const auto level = ok(dev->readbackSubresource(t, mip, 0));
            out.insert(out.end(), level.begin(), level.end());
        }
        return out;
    };
    DeviceDesc d3d11;
    d3d11.backend = Backend::D3D11;
    const auto want = chain(d3d11), got = chain(currentBackend().desc);
    REQUIRE(want.size() == got.size());
    int worst = 0;
    for (size_t i = 0; i < want.size(); ++i) {
        worst = std::max(worst, std::abs(int(want[i]) - int(got[i])));
    }
    MESSAGE("largest difference: " << worst << " / 255");
    CHECK(worst <= 1);
}
#endif

#if defined(__ANDROID__)
TEST_CASE("gles: a lost EGL context is exit 5 with its name, any other EGL error has the exit code of the call") {
    // No program can make a driver lose its context.
    const eng::Error lost = gles::eglFailure(kExitUsage, "eglSwapBuffers", EGL_CONTEXT_LOST);
    CHECK(lost.exitCode == kExitDeviceLost);
    CHECK(lost.message == "gles: eglSwapBuffers failed (EGL_CONTEXT_LOST)");
    const eng::Error bad = gles::eglFailure(kExitUsage, "eglCreateWindowSurface", EGL_BAD_NATIVE_WINDOW);
    CHECK(bad.exitCode == kExitUsage);
    CHECK(bad.message == "gles: eglCreateWindowSurface failed (EGL_BAD_NATIVE_WINDOW)");
    CHECK(gles::eglFailure(kExitUsage, "x", 7).message == "gles: x failed (0x0007)");
}
#endif

#if defined(__EMSCRIPTEN__)
TEST_CASE("gles: a page can make any number of devices, one after the other, and the first one stays alive") {
    // A browser takes the oldest context away when a page has too many.
    Rig r;
    const PipelineHandle green = r.solid("0, 1, 0, 1");
    const TextureHandle target = r.texture();
    for (int i = 0; i < 70; ++i) {
        CAPTURE(i);
        ok(createDevice(currentBackend().desc));
    }
    r.draw(target, green);
    REQUIRE(r.submit());
    CHECK(r.pixel(target, 9, 9) == kGreen);
}

TEST_CASE("gles: a swapchain needs the canvas that the device was made with") {
    Rig r; // without DeviceDesc::nativeWindow
    const TestWindow window;
    const auto sc = r.dev->createSwapchain(window.desc(16, 16));
    REQUIRE_FALSE(sc);
    CHECK(sc.error().exitCode == kExitUsage);
    CHECK(sc.error().message.find("DeviceDesc::nativeWindow") != std::string::npos);
    CHECK(r.dev->validationErrorCount() == 0);
}
#endif

} // TEST_SUITE

#if defined(ENG_RHI_HAS_D3D11) && defined(ENG_RHI_HAS_D3D12)
TEST_SUITE("rhi.cross.gles") {

TEST_CASE("a clear of an integer target: OpenGL ES = D3D11 = D3D12, also for fractions and numbers outside the format") {
    const auto cleared = [](Backend backend, Format format, const std::array<float, 4>& c) {
        DeviceDesc dd;
        dd.backend = backend;
        const auto dev = ok(createDevice(dd));
        TextureDesc td;
        td.width = td.height = 4;
        td.format = format;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        const TextureHandle t = ok(dev->createTexture(td));
        ICommandList& cmd = dev->beginFrame();
        const TextureBarrier toRt{t, ResourceState::Undefined, ResourceState::RenderTarget};
        cmd.barrier({&toRt, 1});
        RenderPassDesc rp;
        rp.colors.push_back({t, LoadOp::Clear, StoreOp::Store, {c[0], c[1], c[2], c[3]}});
        cmd.beginRenderPass(rp);
        cmd.endRenderPass();
        const auto submitted = dev->submitAndWait();
        REQUIRE_MESSAGE(submitted.has_value(), (submitted ? std::string() : submitted.error().message));
        return ok(dev->readbackSubresource(t, 0, 0));
    };
    // Not compared: numbers that no 32-bit integer has. For 1e20 D3D11 and D3D12 stored 0 or the least number (NVIDIA 621.40),
    // the OpenGL ES backend the greatest one.
    for (const Format format : {Format::RGBA32_UINT, Format::RGBA16_UINT, Format::RGBA8_UINT, Format::RGBA32_SINT}) {
        const std::string formatName = toString(format);
        CAPTURE(formatName);
        for (const std::array<float, 4>& c : {std::array{7.0f, -5.0f, 200.0f, 300.0f}, std::array{1.9f, -1.9f, 70000.0f, 2e9f}}) {
            CAPTURE(c[0]);
            const auto gles = cleared(Backend::GLES, format, c);
            const auto text = [](const std::vector<std::byte>& bytes) { // the first texel
                std::string t;
                for (size_t i = 0; i < bytes.size() / 16; ++i) {
                    t += std::to_string(std::to_integer<int>(bytes[i])) + " ";
                }
                return t;
            };
            CHECK(text(gles) == text(cleared(Backend::D3D11, format, c)));
            CHECK(text(gles) == text(cleared(Backend::D3D12, format, c)));
        }
    }
}

} // TEST_SUITE
#endif
#endif // ENG_RHI_HAS_GLES
