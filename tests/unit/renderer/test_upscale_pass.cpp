// The upscalers in the renderer (plan F9 Task 8): r.Upscaler.*, the order of the passes, the states, what an upscaler gets, the
// fallbacks, the mip bias. The SDKs are replaced by an exact upscaler (../upscale/Averager.h); only the suite
// renderer.upscaler_sdks starts the real ones.
//
//   renderer_upscale_pass_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12|metal [doctest options]
//                               (ctest unit.renderer.upscale_pass.<backend>; the suite renderer.prepared_device needs Vulkan
//                               and is unit.renderer.prepared_device; the suite renderer.upscaler_sdks starts the real SDKs of
//                               the build and is unit.renderer.upscaler_sdks.<backend>; without an SDK only `Auto` is left)
// Its own process: it sets cvars at Console in the process-wide registry and puts the pinned values back.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "../upscale/Averager.h"
#include "DirectScene.h"
#include "FakeDevice.h"
#include "../rhi/MetalNative.h"
#include "RendererTestMain.h"
#include "core/Log.h"
#include "renderer/GpuModel.h"
#include "renderer/Jitter.h"
#include "renderer/RenderSettings.h"
#include "renderer/UpscalePass.h"
#include "upscale/metalfx/MetalFxUpscaler.h"
#if defined(ENG_RHI_HAS_VULKAN)
#include "rhi/vulkan/VkTesting.h"
#endif

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <set>

using namespace facade_test;
using namespace eng::renderer;
namespace up = eng::upscale;
using eng::upscale::test::Averager;
using eng::upscale::test::must;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_upscale_pass_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"},
                                       g_desc);
}

namespace {

bool t0() { return g_desc.d3d11FeatureLevelCap == 0xa000; }

// Sets cvars at Console and puts back the value each had (the pins).
struct Cvars {
    std::vector<std::pair<eng::CVar*, eng::CVarValue>> before;
    Cvars(std::initializer_list<std::pair<const char*, const char*>> values = {}) {
        for (const auto& [name, value] : values) {
            set(name, value);
        }
    }
    void set(const std::string& name, const std::string& value) {
        (void)renderCVars();
        eng::CVar* c = eng::CVarRegistry::get().find(name);
        REQUIRE_MESSAGE(c != nullptr, name);
        before.emplace_back(c, c->value());
        REQUIRE_MESSAGE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console), name << "=" << value);
    }
    ~Cvars() {
        for (auto it = before.rbegin(); it != before.rend(); ++it) {
            (void)it->first->set(it->second, eng::CVarSource::Console);
        }
    }
};

struct Device {
    std::unique_ptr<eng::rhi::IDevice> d;
    explicit Device(std::span<eng::rhi::IVulkanNeeds* const> needs = {}) {
        eng::rhi::DeviceDesc dd;
        dd.vulkanNeeds = needs;
        dd.backend = g_desc.backend;
        dd.warp = g_desc.warp;
        dd.gpuValidation = g_desc.gpuValidation;
        dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
        d = must(eng::rhi::createDevice(dd));
    }
    ~Device() { CHECK(d->validationErrorCount() == 0); }
};

// --- an SDK that is not one: the three providers, as XeSS and spatial MetalFX the Averager -----------------------------------

struct FakeSdk {
    uint32_t probes[6]{}; // by kind
    uint32_t created = 0, alive = 0;
    std::string dlssQuick;      // Provider::quickReason of DLSS
    std::string failConfigure;  // for the quality Balanced
    std::string failRecord;
    std::vector<up::Frame> frames;
    std::vector<up::Size> outputs; // of every configure()
    std::vector<up::Options> options;
    bool extensions = false; // each kind needs a Vulkan device extension of its own
} g_sdk;

class FakeUpscaler final : public up::IUpscaler {
public:
    FakeUpscaler(eng::rhi::IDevice& device, up::Kind kind) : device_(device), averager_(device, run(), Averager::Show::Average, kind) {
        ++g_sdk.created;
        ++g_sdk.alive;
    }
    ~FakeUpscaler() override { --g_sdk.alive; }
    up::Kind kind() const override { return averager_.kind(); }
    bool spatial() const override { return kind() == up::Kind::MetalFx; }
    eng::Result<up::Size> optimalRenderSize(up::Quality q, up::Size output) override { return up::renderSize(q, output); }
    eng::Result<void> configure(up::Quality q, up::Size output) override {
        if (q == up::Quality::Balanced && !g_sdk.failConfigure.empty()) {
            return std::unexpected(eng::Error{3, g_sdk.failConfigure});
        }
        g_sdk.outputs.push_back(output);
        return averager_.configure(q, output);
    }
    eng::Result<void> record(eng::rhi::ICommandList& cmd, const up::Frame& f) override {
        g_sdk.frames.push_back(f);
        // Like an SDK: native commands, through the command list that the renderer hands out.
        eng::rhi::IForeignAccess* const foreign = device_.foreign();
        REQUIRE(foreign != nullptr);
        bool called = false;
        const auto r = foreign->record(cmd, [&](const eng::rhi::ForeignCommands&) -> eng::Result<void> {
            called = true;
            return {};
        });
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        CHECK(called);
        if (!g_sdk.failRecord.empty()) {
            return std::unexpected(eng::Error{5, g_sdk.failRecord});
        }
        if (spatial()) { // no depth and no motion, which the Averager needs
            return clearOutput(cmd, f);
        }
        return averager_.record(cmd, f);
    }

private:
    static eng::Result<void> clearOutput(eng::rhi::ICommandList& cmd, const up::Frame& f) {
        using eng::rhi::ResourceState;
        const eng::rhi::TextureBarrier to{f.output, ResourceState::ComputeWrite, ResourceState::RenderTarget};
        const eng::rhi::TextureBarrier back{f.output, ResourceState::RenderTarget, ResourceState::ComputeWrite};
        eng::rhi::RenderPassDesc rp;
        rp.colors.push_back({f.output, eng::rhi::LoadOp::Clear, eng::rhi::StoreOp::Store, {0.25f, 0.5f, 1.0f, 0.0f}}); // no alpha
        cmd.barrier({&to, 1});
        cmd.beginRenderPass(rp);
        cmd.endRenderPass();
        cmd.barrier({&back, 1});
        return {};
    }
    static up::test::Run run() {
        up::test::Run r;
        r.frames = 1000;
        return r;
    }
    eng::rhi::IDevice& device_;
    Averager averager_;
};

template <up::Kind K>
up::Status fakeProbe(eng::rhi::IDevice&, const up::Options&) {
    ++g_sdk.probes[size_t(K)];
    up::Status s;
    if (K == up::Kind::Xess) {
        s.available = true;
        s.provider = "fake 1.0";
    } else if (K == up::Kind::MetalFx) {
        s = up::metalFxStatus({true, true, false, "fake GPU"}, true);
    } else {
        s.reason = K == up::Kind::Dlss ? "DLSS needs an NVIDIA RTX GPU" : "built without the AMD FSR SDK";
    }
    return s;
}
template <up::Kind K>
eng::Result<std::unique_ptr<up::IUpscaler>> fakeCreate(eng::rhi::IDevice& device, const up::Options& o) {
    g_sdk.options.push_back(o);
    return std::make_unique<FakeUpscaler>(device, K);
}
template <up::Kind K>
eng::rhi::IVulkanNeeds* fakeNeeds() {
    struct Needs final : eng::rhi::IVulkanNeeds {
        std::string_view name() const override { return up::kindName(K); }
        eng::Result<std::vector<std::string>> instanceExtensions() override { return {}; }
        eng::Result<std::vector<std::string>> deviceExtensions(void*, void*) override {
            if (!g_sdk.extensions) {
                return {};
            }
            return std::vector<std::string>{K == up::Kind::Dlss  ? "VK_KHR_synchronization2" // the emulator of Android has it
                                            : K == up::Kind::Fsr ? "VK_EXT_descriptor_indexing"
                                                                 : "VK_KHR_timeline_semaphore"};
        }
        eng::Result<void> patchFeatures(void*, void*, void**) override { return {}; }
    };
    static Needs needs;
    return &needs;
}
template <up::Kind K>
constexpr up::Provider fakeProvider() {
    return {.kind = K, .probe = fakeProbe<K>, .create = fakeCreate<K>, .vulkanNeeds = fakeNeeds<K>};
}

struct FakeSdks { // for the length of a test
    std::array<up::Provider, 4> providers{fakeProvider<up::Kind::Fsr>(), fakeProvider<up::Kind::Dlss>(), fakeProvider<up::Kind::Xess>(),
                                          fakeProvider<up::Kind::MetalFx>()};
    explicit FakeSdks(bool metalFx = false) { // without it there are the three of a build that is not for Apple
        g_sdk = {};
        providers[1].quickReason = [](eng::rhi::IDevice&) { return g_sdk.dlssQuick; };
        providers[3].vulkanNeeds = []() -> eng::rhi::IVulkanNeeds* { return nullptr; };
        up::detail::testProviders() = std::span<const up::Provider>(providers).first(metalFx ? 4 : 3);
    }
    ~FakeSdks() {
        up::detail::testProviders() = {};
        CHECK(g_sdk.alive == 0);
    }
};

const eng::UpscalerInfo& info(const std::vector<eng::UpscalerInfo>& all, std::string_view name) {
    const auto it = std::ranges::find(all, name, &eng::UpscalerInfo::name);
    REQUIRE(it != all.end());
    return *it;
}

eng::FrameStats frame(Fixture& f) {
    const auto r = f.r->renderFrame();
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return f.r->frameStats();
}

// The names of a frame of `scene` that are in `wanted`, in the order of the graph.
std::vector<std::string> passes(DirectScene& scene, const std::set<std::string>& wanted) {
    std::vector<std::string> out;
    const auto r = scene.run(0.0, true, {}, [&](FrameGraph& g) {
        for (std::string& n : g.passNames()) {
            if (wanted.count(n) != 0 || n.starts_with("upscale")) {
                out.push_back(std::move(n));
            }
        }
    });
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return out;
}
const std::set<std::string> kPostPasses{"reactive", "taa", "fsr1 easu", "fsr1 rcas", "bloom.down.0", "tonemap"};

int largest(const std::vector<uint8_t>& image) { return *std::ranges::max_element(image); }

} // namespace

TEST_SUITE("renderer.upscale_pass") {

TEST_CASE("upscale pass: a temporal upscaler replaces TAA and scaling") {
    if (t0()) {
        return; // no motion vectors, no storage textures
    }
    const FakeSdks sdks;
    Device dev;
    DirectScene scene(*dev.d, sample("AlphaBlendModeTest"));
    auto pass = must(UpscalePass::create(*dev.d, std::make_unique<FakeUpscaler>(*dev.d, up::Kind::Xess)));
    scene.upscaler = pass.get();
    scene.settings.upscaler = up::Kind::Xess;
    scene.settings.quality = up::Quality::Performance;
    scene.settings.taa = true;
    scene.settings.bloomQuality = 3;
    CHECK(passes(scene, kPostPasses) == std::vector<std::string>{"reactive", "upscale XeSS", "bloom.down.0", "tonemap"});
    CHECK(scene.renderedAt == FgSize{kSize / 2, kSize / 2});
    CHECK(!pass->takeError());
    REQUIRE(g_sdk.frames.size() == 1);
    CHECK(bool(g_sdk.frames[0].reactive));
    pass.reset();
    scene.close();
}

TEST_CASE("upscale pass: FSR1 keeps TAA") {
    Device dev;
    DirectScene scene(*dev.d, sample("AlphaBlendModeTest"));
    scene.settings.upscaler = up::Kind::Fsr1;
    scene.settings.quality = up::Quality::Performance;
    scene.settings.taa = !t0();
    scene.settings.bloomQuality = 1;
    std::vector<std::string> want{"reactive", "taa", "fsr1 easu", "fsr1 rcas", "bloom.down.0", "tonemap"};
    if (t0()) {
        want.erase(want.begin(), want.begin() + 2);
    }
    CHECK(passes(scene, kPostPasses) == want);
    CHECK(scene.renderedAt == FgSize{kSize / 2, kSize / 2});
    scene.settings.sharpness = 0.0f;
    std::erase(want, "fsr1 rcas");
    CHECK(passes(scene, kPostPasses) == want);
    scene.close();
}

// Plan F13 Task 11: spatial MetalFX is an SDK that takes the place of the scaling only.
TEST_CASE("upscale pass: a spatial SDK keeps TAA and its jitter, and bloom reads the image before it") {
    if (t0()) {
        return;
    }
    const FakeSdks sdks(true);
    Device dev;
    DirectScene scene(*dev.d, sample("AlphaBlendModeTest"));
    auto pass = must(UpscalePass::create(*dev.d, std::make_unique<FakeUpscaler>(*dev.d, up::Kind::MetalFx)));
    CHECK(pass->spatial());
    scene.upscaler = pass.get();
    scene.settings.upscaler = up::Kind::MetalFx;
    scene.settings.spatial = true;
    scene.settings.quality = up::Quality::Performance;
    scene.settings.bloomQuality = 3;
    scene.settings.taa = true;
    CHECK(passes(scene, kPostPasses) == std::vector<std::string>{"reactive", "taa", "upscale MetalFX", "bloom.down.0", "tonemap"});
    CHECK(scene.renderedAt == FgSize{kSize / 2, kSize / 2});
    CHECK(!pass->takeError());
    scene.settings.taa = false; // then nothing asks for motion vectors
    CHECK(passes(scene, kPostPasses) == std::vector<std::string>{"upscale MetalFX", "bloom.down.0", "tonemap"});
    REQUIRE(g_sdk.frames.size() == 2);
    for (const up::Frame& f : g_sdk.frames) {
        CHECK(bool(f.color));
        CHECK(!f.depth);
        CHECK(!f.motion);
        CHECK(!f.reactive);
        CHECK(f.render == up::Size{kSize / 2, kSize / 2});
        CHECK(f.outputSize == up::Size{kSize, kSize});
    }
    pass.reset();
    scene.close();
}

TEST_CASE("upscale pass: spatial MetalFX through the facade") {
    if (t0()) {
        return;
    }
    const FakeSdks sdks(true);
    Cvars cvars{{"r.Upscaler.Mode", "MetalFX"}, {"r.Upscaler.Quality", "Performance"}};
    Fixture f = open(sample("Box"));
    const eng::Image img = render(f);
    CHECK(pixel(img, 5, 5) == pixel(img, 100, 100)); // the colour of the fake
    CHECK(img.rgba8[3] == 255);                      // its alpha does not count
    CHECK(f.r->frameStats().renderWidth == kSize / 2);
    const std::vector<eng::UpscalerInfo> all = f.r->upscalers();
    CHECK(info(all, "MetalFX").active);
    CHECK(info(all, "MetalFX").checked);
    CHECK(info(all, "MetalFX").provider == "MetalFX spatial");
    for (const eng::FeatureStatus& r : f.r->capabilityTable(f.scene)) {
        if (r.feature == "upscaler") {
            CHECK(r.state == eng::FeatureState::Fallback);
            CHECK(r.detail == "MetalFX spatial, Performance (2.0x); temporal scaler not supported by 'fake GPU'");
        }
        CHECK(r.detail != "done by the upscaler: MetalFX");
    }
    cvars.set("r.Upscaler.Mode", "Auto"); // the order of the spec has no MetalFX
    frame(f);
    CHECK(info(f.r->upscalers(), "XeSS").active);
    done(f);
}

TEST_CASE("upscale pass: states") {
    struct Null final : up::IUpscaler { // records nothing
        bool fail = false;
        up::Kind kind() const override { return up::Kind::Dlss; }
        eng::Result<up::Size> optimalRenderSize(up::Quality q, up::Size o) override { return up::renderSize(q, o); }
        eng::Result<void> configure(up::Quality, up::Size) override { return {}; }
        eng::Result<void> record(eng::rhi::ICommandList& cmd, const up::Frame&) override {
            cmd.draw(7, 1, 0, 0);
            return fail ? eng::Result<void>(std::unexpected(eng::Error{5, "no frame"})) : eng::Result<void>{};
        }
    };
    for (const bool fail : {false, true}) {
        CAPTURE(fail);
        eng::test::FakeDevice device;
        TransientPool pool(device);
        auto upscaler = std::make_unique<Null>();
        upscaler->fail = fail;
        auto pass = must(UpscalePass::create(device, std::move(upscaler)));
        const FgSize render = must(pass->configure(up::Quality::Performance, {64, 64}));
        CHECK(render == FgSize{32, 32});
        const eng::rhi::TextureHandle c = device.texture("c"), z = device.texture("z"), m = device.texture("m"), r = device.texture("r");
        eng::rhi::ResourceState cs = eng::rhi::ResourceState::RenderTarget, zs = eng::rhi::ResourceState::DepthWrite, ms = cs, rs = cs;
        FrameGraph graph(device, pool);
        UpscalerInputs in;
        in.color = graph.import("c", c, &cs);
        in.depth = graph.import("z", z, &zs);
        in.motion = graph.import("m", m, &ms);
        in.reactive = graph.import("r", r, &rs);
        in.renderSize = render;
        in.outputSize = {64, 64};
        const FgTexture out = must(pass->addPass(graph, in));
        graph.raw("reader", [](FgContext&) -> eng::Result<void> { return {}; }).read(out).sideEffect();
        REQUIRE(graph.execute(device).has_value());
        std::vector<std::string> want{"barrier c: RenderTarget -> ComputeRead, z: DepthWrite -> ComputeRead, m: RenderTarget -> "
                                      "ComputeRead, r: RenderTarget -> ComputeRead, upscaled color: Undefined -> ComputeWrite",
                                      "draw 7"};
        if (fail) { // the next passes read black
            want.insert(want.end(), {"barrier upscaled color: ComputeWrite -> RenderTarget",
                                     "begin color upscaled color Clear Store (0,0,0,1)", "end",
                                     "barrier upscaled color: RenderTarget -> ComputeWrite"});
        }
        want.push_back("barrier upscaled color: ComputeWrite -> ShaderRead");
        CHECK(device.log == want);
        CHECK(pass->takeError() == (fail ? std::optional<std::string>("no frame") : std::nullopt));
        CHECK(!pass->takeError());
        const auto t = std::ranges::find_if(device.textures, [](const auto& e) { return e.second.debugName == "upscaled color"; });
        REQUIRE(t != device.textures.end());
        CHECK(bool(t->second.format == eng::rhi::Format::RGBA16_FLOAT));
        CHECK(eng::rhi::any(t->second.usage, eng::rhi::TextureUsage::Storage));
        CHECK(eng::rhi::any(t->second.usage, eng::rhi::TextureUsage::CopyDst));
    }
}

// The same on the device: the inputs come as render targets, the next pass samples the output. ~Device looks at the validation
// messages; the Averager starts from ComputeRead and ComputeWrite and goes back to them, as an SDK does.
TEST_CASE("upscale pass: states on the device") {
    if (t0()) {
        return;
    }
    using eng::rhi::Format;
    using eng::rhi::ResourceState;
    using eng::rhi::TextureUsage;
    constexpr FgSize kRender{32, 32}, kOutput{64, 64};
    Device dev;
    TransientPool pool(*dev.d);
    auto post = must(PostChain::create(*dev.d, u8(ENG_TEST_SHADER_LIB_DIR)));
    auto averager = std::make_unique<Averager>(*dev.d, up::test::Run{}, Averager::Show::Average, up::Kind::Dlss);
    Averager& upscaler = *averager;
    auto pass = must(UpscalePass::create(*dev.d, std::move(averager)));
    REQUIRE(must(pass->configure(up::Quality::Performance, kOutput)) == kRender);
    eng::rhi::TextureDesc td = postTexture(kOutput, Format::RGBA32_FLOAT);
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    const eng::rhi::TextureHandle target = must(dev.d->createTexture(td));
    ResourceState state = ResourceState::Undefined;
    for (const char* error : {"", "no frame", ""}) { // after a failure the states are right too
        CAPTURE(error);
        upscaler.failWith = error;
        eng::rhi::ICommandList& cmd = dev.d->beginFrame();
        FrameGraph graph(*dev.d, pool);
        UpscalerInputs in;
        const auto empty = [](FgContext&) -> eng::Result<void> { return {}; };
        const auto input = [&](const char* name, Format format, const std::array<float, 4>& clear = {}) {
            const FgTexture t = graph.create(name, postTexture(kRender, format));
            graph.raster(std::string("write ") + name, empty).color(t, FgLoad::Clear, clear);
            return t;
        };
        in.color = input("c", Format::RGBA16_FLOAT, {0.25f, 0.5f, 1.0f, 1.0f});
        in.motion = input("m", Format::RG16_FLOAT);
        in.reactive = input("r", Format::R8_UNORM);
        eng::rhi::TextureDesc zd = postTexture(kRender, Format::D32_FLOAT);
        zd.usage = TextureUsage::DepthStencil | TextureUsage::Sampled;
        in.depth = graph.create("z", zd);
        graph.raster("write z", empty).depth(in.depth, FgLoad::Clear, 0.0f);
        in.renderSize = kRender;
        in.outputSize = kOutput;
        const FgTexture out = must(pass->addPass(graph, in));
        const FgTexture last = graph.import("target", target, &state, ResourceState::CopySrc, kOutput);
        UpscalerInputs next; // the tonemap pass samples the output
        next.color = out;
        next.renderSize = next.outputSize = kOutput;
        PostSettings settings;
        settings.forceHdr = true;
        FrameParams frame;
        frame.gammaEncode = false;
        frame.tonemap = uint32_t(TonemapOp::None);
        const auto added = post->addPasses(graph, next, last, Format::RGBA32_FLOAT, settings, frame);
        REQUIRE_MESSAGE(added.has_value(), (added ? std::string() : added.error().message));
        REQUIRE(graph.execute(cmd).has_value());
        pool.endFrame();
        REQUIRE(dev.d->submitAndWait().has_value());
        CHECK(pass->takeError().value_or("") == error);
        const std::vector<std::byte> bytes = must(dev.d->readbackSubresource(target, 0, 0));
        REQUIRE(bytes.size() == size_t(kOutput.width) * kOutput.height * 16);
        std::array<float, 3> middle{};
        std::memcpy(middle.data(), bytes.data() + (32 * kOutput.width + 32) * 16, sizeof(middle));
        const bool black = *error != 0;
        CHECK(middle == (black ? std::array<float, 3>{} : std::array<float, 3>{0.25f, 0.5f, 1.0f}));
    }
    dev.d->destroy(target);
}

// The scene of up::test::Pattern::Box as glTF: two unlit quads. One unit is one output pixel, y up, the origin is the top left
// corner of the output.
std::filesystem::path boxScene() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "eng_test_upscale_pass";
    std::filesystem::create_directories(dir);
    const std::string name = "box_" + std::to_string(int(g_desc.backend));
    const auto& b = up::test::kBox;
    std::vector<float> v;
    const auto quad = [&](float x0, float y0, float x1, float y1, float z) {
        v.insert(v.end(), {x0, -y1, z, x1, -y1, z, x1, -y0, z, x0, -y1, z, x1, -y0, z, x0, -y0, z});
    };
    quad(-1000.0f, -1000.0f, 2000.0f, 2000.0f, 0.0f);
    quad(b[0], b[1], b[2], b[3], 1.0f);
    std::ofstream(dir / (name + ".bin"), std::ios::binary).write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4));
    const auto material = [](const std::array<float, 3>& c) {
        return nlohmann::json{{"pbrMetallicRoughness", {{"baseColorFactor", {c[0], c[1], c[2], 1.0f}}}},
                              {"extensions", {{"KHR_materials_unlit", nlohmann::json::object()}}}};
    };
    nlohmann::json doc{{"asset", {{"version", "2.0"}}}, {"scene", 0}, {"extensionsUsed", {"KHR_materials_unlit"}}};
    doc["buffers"] = {{{"byteLength", v.size() * 4}, {"uri", name + ".bin"}}};
    doc["bufferViews"] = {{{"buffer", 0}, {"byteOffset", 0}, {"byteLength", 72}}, {{"buffer", 0}, {"byteOffset", 72}, {"byteLength", 72}}};
    doc["accessors"] = {{{"bufferView", 0}, {"componentType", 5126}, {"count", 6}, {"type", "VEC3"}, {"min", {-1000, -2000, 0}}, {"max", {2000, 1000, 0}}},
                        {{"bufferView", 1}, {"componentType", 5126}, {"count", 6}, {"type", "VEC3"}, {"min", {b[0], -b[3], 1}}, {"max", {b[2], -b[1], 1}}}};
    doc["materials"] = nlohmann::json::array({material(up::test::kPlateColor), material(up::test::kBoxColor)});
    doc["meshes"] = nlohmann::json::array();
    for (int i = 0; i < 2; ++i) {
        doc["meshes"].push_back({{"primitives", nlohmann::json::array({{{"attributes", {{"POSITION", i}}}, {"material", i}}})}});
    }
    doc["nodes"] = {{{"mesh", 0}}, {{"mesh", 1}}};
    doc["scenes"] = {{{"nodes", {0, 1}}}};
    std::ofstream(dir / (name + ".gltf"), std::ios::binary) << doc.dump();
    return dir / (name + ".gltf");
}

TEST_CASE("upscale pass: the harness and the renderer use the same jitter and motion") {
    if (t0()) {
        return;
    }
    const FakeSdks sdks;
    constexpr uint32_t kFrames = 32; // one jitter cycle
    for (const std::array<float, 2> speed : {std::array<float, 2>{0.0f, 0.0f}, {0.37f, -0.23f}}) {
        CAPTURE(speed[0]);
        up::test::Run r;
        r.quality = up::Quality::Performance;
        r.output = {256, 256};
        r.pixelsPerFrame = speed;
        r.frames = kFrames;
        r.pattern = up::test::Pattern::Box;
        r.reset = true;
        Device dev;
        Averager harness(*dev.d, r);
        harness.dropReset = true; // the first frame of the renderer has no motion: there is no frame before it
        const up::test::ImageF want = must(up::test::run(*dev.d, harness, r));

        DirectScene scene(*dev.d, boxScene(), 256);
        auto averager = std::make_unique<Averager>(*dev.d, r, Averager::Show::Average, up::Kind::Dlss);
        Averager& renderer = *averager;
        renderer.dropReset = true;
        auto pass = must(UpscalePass::create(*dev.d, std::move(averager)));
        scene.upscaler = pass.get();
        scene.settings.upscaler = up::Kind::Dlss;
        scene.settings.quality = r.quality;
        scene.frame.tonemap = uint32_t(TonemapOp::None);
        for (uint32_t i = 0; i < kFrames; ++i) {
            // The pattern moves right and down, so the camera moves left and up.
            const eng::scene::Vec3 eye{128.0f - speed[0] * float(i), -128.0f + speed[1] * float(i), 10.0f};
            scene.frame.view = eng::scene::lookAt(eye, {eye[0], eye[1], 0.0f}, {0.0f, 1.0f, 0.0f});
            scene.frame.proj = eng::scene::orthoRhZo(-128.0f, 128.0f, -128.0f, 128.0f, 0.1f, 100.0f);
            scene.frame.cameraPosition = eye;
            const auto done = scene.run(0.0);
            REQUIRE_MESSAGE(done.has_value(), (done ? std::string() : done.error().message));
            REQUIRE(!pass->takeError());
        }
        REQUIRE(renderer.seen.size() == kFrames);
        REQUIRE(harness.seen.size() == kFrames);
        for (uint32_t i = 0; i < kFrames; ++i) {
            CAPTURE(i);
            CHECK(renderer.seen[i].jitterPixels == harness.seen[i].jitterPixels);
            CHECK(renderer.seen[i].render == harness.seen[i].render);
            CHECK(renderer.seen[i].reset == (i == 0));
        }
        const std::vector<uint8_t> got = scene.image();
        int worst = 0;
        size_t box = 0;
        for (size_t i = 0; i < want.pixels.size(); ++i) {
            for (size_t c = 0; c < 3; ++c) {
                const double display = std::pow(std::clamp(double(want.pixels[i][c]), 0.0, 1.0), 1.0 / 2.2) * 255.0;
                worst = std::max(worst, int(std::ceil(std::abs(display - got[i * 4 + c]) - 0.51)));
            }
            box += want.pixels[i][0] > 0.4f ? 1 : 0;
        }
        CHECK(worst <= 1);
        CHECK(box > 3000); // both show the box
        pass.reset();
        scene.close();
    }
}

TEST_CASE("upscale pass: inputs") {
    if (t0()) {
        return;
    }
    const FakeSdks sdks;
    const Cvars cvars{{"r.Upscaler.Mode", "XeSS"}, {"r.Upscaler.Quality", "Quality"}, {"r.Upscaler.FrameTimeMs", "16.667"}, {"r.Exposure", "2"}};
    Fixture f = open(sample("Box"));
    Cvars changes;
    double time = 0.0;
    const auto next = [&]() -> up::Frame {
        g_sdk.frames.clear();
        f.r->setTime(time += 0.01);
        frame(f);
        REQUIRE(g_sdk.frames.size() == 1);
        return g_sdk.frames[0];
    };
    up::Frame s = next();
    CHECK(s.reset);
    CHECK(s.render == up::renderSize(up::Quality::Quality, {kSize, kSize}));
    CHECK(s.outputSize == up::Size{kSize, kSize});
    CHECK(s.frameMs == doctest::Approx(16.667f));
    CHECK(s.exposure == doctest::Approx(2.0f));
    CHECK(s.yfov == doctest::Approx(f.camera.yfov));
    CHECK(s.znear == doctest::Approx(f.camera.znear));
    CHECK(s.zfar == doctest::Approx(f.camera.zfar));
    CHECK(!s.infiniteFar);
    CHECK(!s.reactive); // an opaque scene
    CHECK(s.jitterPixels == jitterOffset(0, up::jitterPhases(up::Quality::Quality)));
    s = next();
    CHECK(!s.reset);
    CHECK(s.jitterPixels == jitterOffset(1, up::jitterPhases(up::Quality::Quality)));

    changes.set("r.Upscaler.Quality", "Performance");
    s = next();
    CHECK(s.reset);
    CHECK(s.render == up::Size{kSize / 2, kSize / 2});
    CHECK(!next().reset);
    CHECK(g_sdk.created == 1); // configured again, not made again
    changes.set("r.Upscaler.Mode", "None");
    frame(f);
    CHECK(g_sdk.alive == 0);
    changes.set("r.Upscaler.Mode", "XeSS");
    CHECK(next().reset);
    CHECK(!next().reset);
    f.r->resetTemporalHistory();
    CHECK(next().reset);

    eng::Camera infinite = f.camera;
    infinite.zfar = 0.0f;
    f.r->setCamera(infinite);
    s = next();
    CHECK(s.infiniteFar);
    CHECK(s.zfar > 1000.0f * s.znear);

    // Measured: within its limits, whatever this machine does.
    changes.set("r.Upscaler.FrameTimeMs", "0");
    next();
    s = next();
    CHECK(s.frameMs >= 1.0f);
    CHECK(s.frameMs <= 100.0f);

    // An option that this upscaler does not read changes nothing.
    changes.set("r.Upscaler.DLSS.Preset", "Default");
    CHECK(!next().reset);
    done(f);
}

TEST_CASE("upscale pass: r.ScreenPercentage is ignored") {
    const FakeSdks sdks;
    for (const char* mode : {"FSR1", "XeSS"}) {
        if (t0() && std::string(mode) != "FSR1") {
            continue;
        }
        CAPTURE(mode);
        Cvars cvars{{"r.Upscaler.Mode", mode}, {"r.Upscaler.Quality", "Performance"}, {"r.ScreenPercentage", "50"}};
        Fixture f = open(sample("Box"));
        const eng::FrameStats half = frame(f);
        cvars.set("r.ScreenPercentage", "100");
        const eng::FrameStats full = frame(f);
        CHECK(half.renderWidth == kSize / 2);
        CHECK(half.renderHeight == kSize / 2);
        CHECK(full.renderWidth == half.renderWidth);
        CHECK(full.renderHeight == half.renderHeight);
        CHECK(info(f.r->upscalers(), mode).active);
        done(f);
    }
}

// Merge of F9 and F11: the output of an upscaler is the image, not the target (Renderer::setImageSize, plan F11 Task 8).
TEST_CASE("upscale pass: setImageSize sets the output size of the upscaler") {
    const FakeSdks sdks;
    for (const char* mode : {"FSR1", "XeSS"}) {
        if (t0() && std::string(mode) != "FSR1") {
            continue;
        }
        CAPTURE(mode);
        const Cvars cvars{{"r.Upscaler.Mode", mode}, {"r.Upscaler.Quality", "Performance"}};
        Fixture f = open(sample("Box"));
        f.r->setImageSize(kSize / 2, kSize / 4);
        const eng::FrameStats part = frame(f);
        CHECK(part.renderWidth == kSize / 4);
        CHECK(part.renderHeight == kSize / 8);
        CHECK(info(f.r->upscalers(), mode).active);
        if (std::string(mode) == "XeSS") {
            // Once, and never for the target: each configure() is a new history.
            frame(f);
            CHECK(!g_sdk.frames.back().reset);
            CHECK(g_sdk.outputs == std::vector<up::Size>{{kSize / 2, kSize / 4}});
            CHECK(g_sdk.frames.back().outputSize.width == kSize / 2);
            CHECK(g_sdk.frames.back().outputSize.height == kSize / 4);
            CHECK(g_sdk.frames.back().render.width == kSize / 4);
        }
        f.r->setImageSize(0, 0);
        CHECK(frame(f).renderWidth == kSize / 2);
        done(f);
    }
}

TEST_CASE("upscale pass: a failing upscaler does not stop the renderer") {
    if (t0()) {
        return;
    }
    const FakeSdks sdks;
    Cvars cvars{{"r.Upscaler.Mode", "XeSS"}, {"r.Upscaler.Quality", "Performance"}};
    Fixture f = open(sample("Box"));
    cvars.set("r.Upscaler.Mode", "None");
    const eng::Image native = render(f);
    cvars.set("r.Upscaler.Mode", "XeSS");
    render(f);
    CHECK(info(f.r->upscalers(), "XeSS").active);

    g_sdk.failRecord = "result -5";
    const eng::Image broken = render(f); // black, and the frame is valid
    CHECK(largest(broken.rgba8) == 255); // alpha
    CHECK(pixel(broken, 5, 5) == std::array<int, 3>{0, 0, 0});
    std::vector<eng::UpscalerInfo> all = f.r->upscalers();
    CHECK(!info(all, "XeSS").available);
    CHECK(info(all, "XeSS").reason == "XeSS failed: result -5");
    CHECK(g_sdk.alive == 0);

    const eng::Image after = render(f); // without it, as r.Upscaler.Mode = None
    CHECK(after.rgba8 == native.rgba8);
    all = f.r->upscalers();
    CHECK(!info(all, "XeSS").active);
    CHECK(info(all, "XeSS").reason == "XeSS failed: result -5");
    CHECK(g_sdk.created == 1); // it is not tried again
    done(f);
}

TEST_CASE("upscale pass: a size or quality that the upscaler refuses") {
    if (t0()) {
        return;
    }
    const FakeSdks sdks;
    g_sdk.failConfigure = "no such size";
    Cvars cvars{{"r.Upscaler.Mode", "XeSS"}, {"r.Upscaler.Quality", "Balanced"}};
    Fixture f = open(sample("Box"));
    CHECK(frame(f).renderWidth == kSize);
    CHECK(info(f.r->upscalers(), "XeSS").reason == "XeSS failed: no such size");
    CHECK(frame(f).renderWidth == kSize);
    CHECK(g_sdk.created == 1);
    cvars.set("r.Upscaler.Quality", "Performance"); // that one works
    CHECK(frame(f).renderWidth == kSize / 2);
    CHECK(info(f.r->upscalers(), "XeSS").available);
    done(f);
}

TEST_CASE("an explicit mode that is off behaves as None; Auto takes the next one") {
    const FakeSdks sdks;
    Cvars cvars{{"r.Upscaler.Mode", "FSR"}, {"r.Upscaler.Quality", "Performance"}, {"r.ScreenPercentage", "75"}};
    Fixture f = open(sample("Box"));
    CHECK(frame(f).renderWidth == kSize * 3 / 4); // r.ScreenPercentage counts
    for (const eng::FeatureStatus& r : f.r->capabilityTable(f.scene)) {
        if (r.feature == "upscaler") {
            CHECK(r.state == eng::FeatureState::Off);
            CHECK(r.detail == "built without the AMD FSR SDK");
        }
    }
    if (!t0()) {
        cvars.set("r.Upscaler.Mode", "Auto");
        CHECK(frame(f).renderWidth == kSize / 2);
        const std::vector<eng::UpscalerInfo> all = f.r->upscalers();
        CHECK(info(all, "XeSS").active);
        CHECK(info(all, "XeSS").provider == "fake 1.0");
        g_sdk.failRecord = "gone";
        frame(f);
        CHECK(frame(f).renderWidth == kSize / 2); // FSR1 is left
        CHECK(info(f.r->upscalers(), "FSR1").active);
    }
    done(f);
}

TEST_CASE("DLSS is probed only when the mode or the host asks for it") {
    const FakeSdks sdks;
    Cvars cvars{{"r.Upscaler.Mode", "None"}};
    Fixture f = open(sample("Box"));
    frame(f);
    (void)f.r->capabilityTable(f.scene);
    CHECK(g_sdk.probes[size_t(up::Kind::Fsr)] + g_sdk.probes[size_t(up::Kind::Xess)] == 0); // nothing is started for None
    std::vector<eng::UpscalerInfo> all = f.r->upscalers();
    REQUIRE(all.size() == 5);
    CHECK(info(all, "DLSS").reason == "not checked");
    CHECK(!info(all, "DLSS").checked);
    CHECK(!info(all, "DLSS").available);
    CHECK(info(all, "FSR").checked);
    CHECK(info(all, "FSR").reason == "built without the AMD FSR SDK");
    CHECK(info(all, "XeSS").available);
    CHECK(info(all, "FSR1").available);
    CHECK(info(all, "FSR1").provider == "FSR 1.0.2");
    CHECK(info(all, "MetalFX").reason == // none of the three fakes answers for it
          (g_desc.backend == eng::rhi::Backend::Metal ? "not checked" : "MetalFX exists only on Apple platforms"));
    cvars.set("r.Upscaler.Mode", "FSR1");
    frame(f);
    cvars.set("r.Upscaler.Mode", "FSR");
    frame(f);
    (void)f.r->upscalers();
    CHECK(g_sdk.probes[size_t(up::Kind::Dlss)] == 0);
    cvars.set("r.Upscaler.Mode", "None");
    g_sdk.dlssQuick = "nvngx_dlss.dll not found next to the executable"; // known without asking NVIDIA
    all = f.r->upscalers();
    CHECK(info(all, "DLSS").checked);
    CHECK(info(all, "DLSS").reason == g_sdk.dlssQuick);
    CHECK(g_sdk.probes[size_t(up::Kind::Dlss)] == 0);
    done(f);

    g_sdk.dlssQuick.clear();
    Fixture g = open(sample("Box"));
    all = g.r->upscalers(true); // the host asks
    CHECK(info(all, "DLSS").checked);
    CHECK(info(all, "DLSS").reason == "DLSS needs an NVIDIA RTX GPU");
    (void)g.r->upscalers(true);
    CHECK(g_sdk.probes[size_t(up::Kind::Dlss)] == 1);
    done(g);
    CHECK(info(g.r->upscalers(true), "DLSS").reason == "DLSS needs an NVIDIA RTX GPU"); // after finish()

    cvars.set("r.Upscaler.Mode", "DLSS");
    Fixture h = open(sample("Box"));
    CHECK(info(h.r->upscalers(), "DLSS").checked);
    CHECK(g_sdk.probes[size_t(up::Kind::Dlss)] == 2);
    done(h);
}

TEST_CASE("the end of a renderer probes nothing") {
    const FakeSdks sdks;
    for (const char* mode : {"None", "FSR1"}) {
        CAPTURE(mode);
        const Cvars cvars{{"r.Upscaler.Mode", mode}, {"r.Upscaler.Quality", "Performance"}};
        Fixture f = open(sample("Box"));
        frame(f);
        done(f);
        CHECK(std::ranges::count(g_sdk.probes, 0u) == 6);
        const std::vector<eng::UpscalerInfo> all = f.r->upscalers(true); // what was known at the end
        CHECK(info(all, "FSR1").available);
        CHECK(info(all, "XeSS").reason == "not checked");
        CHECK(!info(all, "XeSS").checked);
        CHECK(std::ranges::count(g_sdk.probes, 0u) == 6);
    }
}

TEST_CASE("another version of FSR gets a new chance") {
    if (t0()) {
        return;
    }
    FakeSdks sdks;
    sdks.providers[0].probe = [](eng::rhi::IDevice&, const up::Options& o) {
        ++g_sdk.probes[size_t(up::Kind::Fsr)];
        up::Status s;
        s.available = o.fsrVersion == "Analytic";
        (s.available ? s.provider : s.reason) = s.available ? "FSR 3.1.6" : "FSR failed to start: no such version";
        return s;
    };
    Cvars cvars{{"r.Upscaler.Mode", "FSR"}, {"r.Upscaler.Quality", "Performance"}, {"r.Upscaler.FSR.Version", "2"}};
    Fixture f = open(sample("Box"));
    CHECK(frame(f).renderWidth == kSize);
    CHECK(info(f.r->upscalers(), "FSR").reason == "FSR failed to start: no such version");
    const uint32_t probes = g_sdk.probes[size_t(up::Kind::Fsr)];
    frame(f);
    cvars.set("r.Upscaler.DLSS.Preset", "Default"); // not of FSR
    frame(f);
    CHECK(g_sdk.probes[size_t(up::Kind::Fsr)] == probes);
    cvars.set("r.Upscaler.FSR.Version", "Analytic");
    CHECK(frame(f).renderWidth == kSize / 2);
    CHECK(info(f.r->upscalers(), "FSR").active);
    done(f);
}

// The mask is a flag of the context of XeSS: with and without it in turn would drop the history each time.
TEST_CASE("upscale pass: once there is a mask, every frame has one") {
    struct Null final : up::IUpscaler {
        up::Kind kind() const override { return up::Kind::Xess; }
        eng::Result<up::Size> optimalRenderSize(up::Quality q, up::Size o) override { return up::renderSize(q, o); }
        eng::Result<void> configure(up::Quality, up::Size) override { return {}; }
        eng::Result<void> record(eng::rhi::ICommandList&, const up::Frame& f) override {
            masks.push_back(f.reactive);
            return {};
        }
        std::vector<eng::rhi::TextureHandle> masks;
    };
    eng::test::FakeDevice device;
    TransientPool pool(device);
    auto upscaler = std::make_unique<Null>();
    const Null& seen = *upscaler;
    auto pass = must(UpscalePass::create(device, std::move(upscaler)));
    const eng::rhi::TextureHandle c = device.texture("c"), z = device.texture("z"), m = device.texture("m"), r = device.texture("r");
    const auto run = [&](bool mask) {
        eng::rhi::ResourceState cs = eng::rhi::ResourceState::RenderTarget, zs = eng::rhi::ResourceState::DepthWrite, ms = cs, rs = cs;
        FrameGraph graph(device, pool);
        UpscalerInputs in;
        in.color = graph.import("c", c, &cs);
        in.depth = graph.import("z", z, &zs);
        in.motion = graph.import("m", m, &ms);
        if (mask) {
            in.reactive = graph.import("r", r, &rs);
        }
        in.renderSize = {32, 32};
        in.outputSize = {64, 64};
        const FgTexture out = must(pass->addPass(graph, in));
        graph.raw("reader", [](FgContext&) -> eng::Result<void> { return {}; }).read(out).sideEffect();
        device.log.clear();
        REQUIRE(graph.execute(device).has_value());
        pool.endFrame();
        return seen.masks.back();
    };
    const auto cleared = [&] { return std::ranges::count(device.log, "begin color no reactive Clear Store (0,0,0,0)"); };
    REQUIRE(pass->configure(up::Quality::Performance, {64, 64}).has_value());
    CHECK(!run(false)); // an opaque scene never pays for it
    CHECK(cleared() == 0);
    CHECK(run(true) == r);
    CHECK(cleared() == 0);
    const eng::rhi::TextureHandle zero = run(false); // the BLEND node was hidden
    CHECK(bool(zero));
    CHECK(!(zero == r));
    CHECK(cleared() == 1);
    CHECK(run(true) == r);
    REQUIRE(pass->configure(up::Quality::Quality, {64, 64}).has_value()); // a new history anyway
    CHECK(!run(false));
}

TEST_CASE("the options of the cvars") {
    if (t0()) {
        return;
    }
    const FakeSdks sdks;
    Cvars cvars{{"r.Upscaler.Mode", "XeSS"}, {"r.Upscaler.Sharpness", "0.7"}, {"r.Upscaler.DLSS.Preset", "Default"}, {"r.Upscaler.FSR.Version", "2"}};
    Fixture f = open(sample("Box"));
    frame(f);
    REQUIRE(g_sdk.options.size() == 1);
    CHECK(g_sdk.options[0].sharpness == doctest::Approx(0.7f));
    CHECK(g_sdk.options[0].dlssPreset == "Default");
    CHECK(g_sdk.options[0].fsrVersion == "2");
    done(f);
}

TEST_CASE("mip bias: 0 makes the samplers of today") {
    std::vector<eng::asset::Diagnostic> diags;
    const auto model = must(eng::asset::loadGltf(sample("DamagedHelmet"), eng::asset::LoadOptions{}, &diags));
    eng::test::FakeDevice device;
    device.resources = true;
    auto gpu = must(GpuModel::create(device, model, diags));
    const auto today = device.samplers;
    REQUIRE(!today.empty());
    for (const auto& [id, desc] : today) {
        CHECK(desc.mipLodBias == 0.0f);
    }
    CHECK(must(gpu->setMipBias(0.0f)) == false);
    CHECK(device.samplers.size() == today.size());
    const eng::rhi::SamplerHandle plain = gpu->material(0).samplers[0];
    CHECK(gpu->biased(plain).id == plain.id);

    const auto biased = [&](float bias) { // the living samplers that are not of today
        std::map<uint32_t, eng::rhi::SamplerDesc> more;
        for (const auto& [id, desc] : device.samplers) {
            if (today.count(id) == 0) {
                CHECK(desc.mipLodBias == bias);
                more[id] = desc;
            }
        }
        CHECK(more.size() == today.size());
        return more;
    };
    CHECK(must(gpu->setMipBias(-1.0f)));
    const auto one = biased(-1.0f);
    CHECK(one.count(gpu->biased(plain).id) == 1);
    CHECK(gpu->material(0).samplers[0].id == plain.id); // the shadow maps go on with it
    CHECK(must(gpu->setMipBias(-1.0f)) == false);
    CHECK(must(gpu->setMipBias(-0.5f)));
    for (const auto& [id, desc] : biased(-0.5f)) { // new ones; the old ones are gone
        CHECK(one.count(id) == 0);
    }
    CHECK(must(gpu->setMipBias(0.0f)));
    CHECK(device.samplers.size() == today.size());
    CHECK(must(gpu->setMipBias(-1.0f)));
    gpu.reset();
    CHECK(device.samplers.empty());
}

TEST_CASE("mip bias: on the device, with MASK materials and shadows") {
    if (g_desc.backend == eng::rhi::Backend::Metal && !eng::rhi::test::metalSamplerBias()) {
        MESSAGE("NOT RUN: no MTLSamplerDescriptor.lodBias before macOS 26");
        return;
    }
    Device dev;
    DirectScene scene(*dev.d, sample("AlphaBlendModeTest"));
    scene.settings.forceHdr = true;
    const std::vector<uint8_t> today = scene.render();
    scene.settings.upscaler = up::Kind::Fsr1;
    scene.settings.quality = up::Quality::Performance;
    scene.settings.mipBiasScale = 0.0f;
    const std::vector<uint8_t> off = scene.render();
    scene.settings.mipBiasScale = 1.0f; // log2(1 / 2)
    const std::vector<uint8_t> on = scene.render();
    CHECK(maxDifference(off, on) > 4);
    scene.settings.quality = up::Quality::Quality;
    (void)scene.render();
    scene.settings.quality = up::Quality::Performance;
    CHECK(scene.render() == on);
    scene.settings.mipBiasScale = 0.0f;
    CHECK(scene.render() == off);
    scene.settings.mipBiasScale = 1.0f;
    (void)scene.render();
    scene.settings.upscaler = up::Kind::None;
    CHECK(scene.render() == today);
    scene.settings.forceHdr = false; // the direct path takes the bias away too
    (void)scene.render();
    scene.close();
}

TEST_CASE("reference mode: no upscaler") {
    const FakeSdks sdks;
    // Reference mode sets its values at Code; so the mode is set below that here, as by --cvar. (Console outranks it.)
    eng::CVarRegistry& registry = eng::CVarRegistry::get();
    const auto picture = [&](const char* mode) {
        eng::CVar* const c = registry.find("r.Upscaler.Mode");
        REQUIRE(c != nullptr);
        registry.reset("r.Upscaler.Mode"); // the source too
        REQUIRE(registry.set("r.Upscaler.Mode", mode, eng::CVarSource::CommandLine));
        Fixture f = open(sample("DamagedHelmet"));
        const eng::Image img = render(f);
        CHECK(f.r->frameStats().renderWidth == kSize);
        CHECK(!info(f.r->upscalers(), "FSR1").active);
        CHECK(c->getString() == "None");
        done(f);
        return img.rgba8;
    };
    const Cvars cvars{{"r.ReferenceMode", "1"}, {"r.Upscaler.Quality", "Performance"}};
    CHECK(picture("FSR1") == picture("None"));
    CHECK(g_sdk.probes[size_t(up::Kind::Dlss)] == 0);
}

TEST_CASE("vulkan: None and FSR1 pass no needs") {
    const auto names = [](up::Mode mode, bool prepare) {
        std::vector<std::string> out;
        for (eng::rhi::IVulkanNeeds* n : upscalerNeeds(mode, prepare)) {
            out.emplace_back(n->name());
        }
        return out;
    };
    const std::vector<std::string> all{"FSR", "DLSS", "XeSS"};
    {
        const FakeSdks sdks;
        for (const up::Mode mode : {up::Mode::None, up::Mode::Fsr1, up::Mode::MetalFx}) {
            CHECK(names(mode, false).empty()); // createDevice without needs: the device of F8
            CHECK(names(mode, true) == all);
        }
        CHECK(names(up::Mode::Dlss, false) == std::vector<std::string>{"DLSS"});
        CHECK(names(up::Mode::Fsr, false) == std::vector<std::string>{"FSR"});
        CHECK(names(up::Mode::Xess, false) == std::vector<std::string>{"XeSS"});
        CHECK(names(up::Mode::Auto, false) == all);
        CHECK(g_sdk.probes[size_t(up::Kind::Dlss)] == 0);
    }
    for (const up::Mode mode : {up::Mode::None, up::Mode::Fsr1, up::Mode::MetalFx}) { // the real providers
        CHECK(upscalerNeeds(mode, false).empty());
    }
#if defined(ENG_RHI_HAS_VULKAN)
    if (g_desc.backend != eng::rhi::Backend::Vulkan) {
        return;
    }
    // The arguments of vkCreateInstance and vkCreateDevice. Those of a device without needs are written down in
    // tests/unit/rhi/test_foreign.cpp ("vulkan needs: none = the old create infos").
    const auto record = [](std::optional<up::Mode> mode) {
        std::vector<eng::rhi::IVulkanNeeds*> needs;
        if (mode) {
            needs = upscalerNeeds(*mode, false);
        }
        const Device dev(needs);
        return eng::rhi::vk::createRecord(*dev.d);
    };
    const eng::rhi::vk::CreateRecord plain = record(std::nullopt);
    CHECK(!plain.deviceExtensions.empty());
    const auto same = [&](up::Mode mode) {
        const eng::rhi::vk::CreateRecord r = record(mode);
        CHECK(r.layers == plain.layers);
        CHECK(r.instanceExtensions == plain.instanceExtensions);
        CHECK(r.deviceExtensions == plain.deviceExtensions);
        CHECK(r.features == plain.features);
    };
    for (const up::Mode mode : {up::Mode::None, up::Mode::Fsr1, up::Mode::MetalFx}) {
        same(mode); // the real providers
    }
    const FakeSdks sdks;
    g_sdk.extensions = true;
    for (const up::Mode mode : {up::Mode::None, up::Mode::Fsr1, up::Mode::MetalFx}) {
        same(mode);
    }
    std::vector<std::string> more = record(up::Mode::Dlss).deviceExtensions; // its own, not those of FSR and XeSS
    for (const std::string& e : plain.deviceExtensions) {
        REQUIRE(std::erase(more, e) == 1);
    }
    CHECK(more == std::vector<std::string>{"VK_KHR_synchronization2"});
#endif
}

// One texel of 1000 on grey 0.1, Performance: what bloom makes of it. EASU works on compressed colours and takes most of the
// light of such a texel away, so bloom reads the image before FSR1 (PostChain.cpp). The Catmull-Rom filter of
// r.ScreenPercentage does the same, and stays as it was accepted in F8.
TEST_CASE("bloom after FSR1 keeps the light of a small highlight") {
    constexpr uint32_t kOutput = 256;
    Device dev;
    TransientPool pool(*dev.d);
    auto post = must(PostChain::create(*dev.d, u8(ENG_TEST_SHADER_LIB_DIR)));
    const auto light = [&](uint32_t render, up::Kind upscaler) { // the sum of what bloom adds, in output pixels
        std::vector<std::array<float, 4>> texels(size_t(render) * render, {0.1f, 0.1f, 0.1f, 1.0f});
        const uint32_t scale = kOutput / render, spot = 2 / scale; // the spot is 2 x 2 output pixels
        for (uint32_t y = 0; y < spot; ++y) {
            for (uint32_t x = 0; x < spot; ++x) {
                texels[size_t(render / 2 + y) * render + render / 2 + x] = {1000.0f, 1000.0f, 1000.0f, 1.0f};
            }
        }
        eng::rhi::TextureDesc td = postTexture({render, render}, eng::rhi::Format::RGBA32_FLOAT);
        td.usage = eng::rhi::TextureUsage::Sampled;
        const eng::rhi::SubresourceData data{std::as_bytes(std::span(texels)), 0};
        const auto source = must(dev.d->createTexture(td, {&data, 1}));
        td = postTexture({kOutput, kOutput}, eng::rhi::Format::RGBA32_FLOAT);
        td.usage = eng::rhi::TextureUsage::RenderTarget | eng::rhi::TextureUsage::CopySrc;
        const auto target = must(dev.d->createTexture(td));
        eng::rhi::ResourceState from = eng::rhi::ResourceState::ShaderRead, to = eng::rhi::ResourceState::Undefined;
        eng::rhi::ICommandList& cmd = dev.d->beginFrame();
        FrameGraph graph(*dev.d, pool);
        UpscalerInputs in;
        in.color = graph.import("picture", source, &from, std::nullopt, {render, render});
        in.renderSize = {render, render};
        in.outputSize = {kOutput, kOutput};
        PostSettings settings;
        settings.forceHdr = true;
        settings.upscaler = upscaler;
        settings.bloomQuality = 3;
        settings.bloomIntensity = 1.0f; // bloom alone
        settings.catmullRom = true;
        FrameParams frame;
        frame.gammaEncode = false;
        frame.tonemap = uint32_t(TonemapOp::None);
        const FgTexture out = graph.import("target", target, &to, eng::rhi::ResourceState::CopySrc, {kOutput, kOutput});
        const auto added = post->addPasses(graph, in, out, eng::rhi::Format::RGBA32_FLOAT, settings, frame);
        REQUIRE_MESSAGE(added.has_value(), (added ? std::string() : added.error().message));
        REQUIRE(graph.execute(cmd).has_value());
        pool.endFrame();
        REQUIRE(dev.d->submitAndWait().has_value());
        const std::vector<std::byte> bytes = must(dev.d->readbackSubresource(target, 0, 0));
        std::vector<std::array<float, 4>> result(size_t(kOutput) * kOutput);
        REQUIRE(bytes.size() == result.size() * 16);
        std::memcpy(result.data(), bytes.data(), bytes.size());
        dev.d->destroy(source);
        dev.d->destroy(target);
        double sum = 0.0;
        for (const auto& p : result) {
            sum += double(p[1]) - 0.1;
        }
        return sum;
    };
    const double native = light(kOutput, up::Kind::None), scaled = light(kOutput / 2, up::Kind::None),
                 fsr1 = light(kOutput / 2, up::Kind::Fsr1);
    MESSAGE("bloom of a 2 x 2 highlight of 1000: native " << native << ", Catmull-Rom " << scaled << ", FSR1 " << fsr1);
    CHECK(fsr1 > 0.5 * native);
    CHECK(fsr1 < 2.0 * native);
    post.reset();
    pool.clear();
    REQUIRE(dev.d->submitAndWait().has_value());
}

} // TEST_SUITE

TEST_SUITE("renderer.prepared_device") {

TEST_CASE("prepared device: it has what every SDK of the build needs") {
    const std::vector<eng::rhi::IVulkanNeeds*> needs = upscalerNeeds(up::Mode::None, true);
    const Device dev(needs);
    for (eng::rhi::IVulkanNeeds* const n : needs) {
        CAPTURE(std::string(n->name()));
        CHECK(dev.d->foreign()->vulkanNeedsMissing(n->name()) == "");
    }
}

// The real providers: the device gets what the SDKs of this build need, and no SDK is started.
TEST_CASE("prepared device: same pixels") {
    REQUIRE(bool(g_desc.backend == eng::rhi::Backend::Vulkan));
    const auto picture = [](bool prepare) {
        const bool before = std::exchange(g_desc.prepareUpscalers, prepare);
        Fixture f = open(sample("DamagedHelmet"));
        g_desc.prepareUpscalers = before;
        const eng::Image img = render(f);
        CHECK(!info(f.r->upscalers(), "DLSS").available);
        done(f);
        return img.rgba8;
    };
    CHECK(picture(true) == picture(false));
}

} // TEST_SUITE

#ifndef ENG_TEST_UPSCALE_FSR // tests/unit/CMakeLists.txt: 1 for each SDK of the build
#define ENG_TEST_UPSCALE_FSR 0
#endif
#ifndef ENG_TEST_UPSCALE_DLSS
#define ENG_TEST_UPSCALE_DLSS 0
#endif
#ifndef ENG_TEST_UPSCALE_XESS
#define ENG_TEST_UPSCALE_XESS 0
#endif
TEST_SUITE("renderer.upscaler_sdks") {

// The provider of a build without the SDK of K.
template <up::Kind K>
constexpr up::Provider absentProvider() {
    return {.kind = K,
            .probe = [](eng::rhi::IDevice&, const up::Options&) {
                up::Status s;
                s.reason = up::reason::builtWithout(K);
                return s;
            },
            .create = [](eng::rhi::IDevice&, const up::Options&) -> eng::Result<std::unique_ptr<up::IUpscaler>> {
                return std::unexpected(eng::Error{2, up::reason::builtWithout(K)});
            },
            .vulkanNeeds = []() -> eng::rhi::IVulkanNeeds* { return nullptr; }};
}

// Plan F9 Task 10, decision D11: with the real SDKs of this build, then without DLSS, then without FSR as well, then without any.
TEST_CASE("Auto takes the first upscaler that works here") {
    struct Restore {
        ~Restore() { up::detail::testProviders() = {}; }
    } restore;
    const std::span<const up::Provider> real = up::providers();
    REQUIRE(real.size() == 3);
    std::array<up::Provider, 3> providers{real[0], real[1], real[2]};
    REQUIRE(bool(providers[0].kind == up::Kind::Fsr && providers[1].kind == up::Kind::Dlss && providers[2].kind == up::Kind::Xess));
    const bool d3d11 = g_desc.backend == eng::rhi::Backend::D3D11;
    bool has[] = {ENG_TEST_UPSCALE_FSR && !d3d11, ENG_TEST_UPSCALE_DLSS != 0, ENG_TEST_UPSCALE_XESS && !d3d11};
    Cvars cvars{{"r.Upscaler.Mode", "Auto"}, {"r.Upscaler.Quality", "Performance"}, {"r.Upscaler.FrameTimeMs", "16.667"}};
    g_desc.prepareUpscalers = true;
    g_desc.gpuValidation = false; // as in the next case
    const auto check = [&](const char* without) {
        CAPTURE(std::string(without));
        up::detail::testProviders() = providers;
        const std::string expected = has[1] ? "DLSS" : has[0] ? "FSR" : has[2] ? "XeSS" : "FSR1";
        Fixture f = open(sample("Box"));
        CHECK(frame(f).renderWidth == kSize / 2);
        for (const eng::UpscalerInfo& u : f.r->upscalers()) {
            CHECK_MESSAGE(u.active == (u.name == expected), u.name << " " << u.provider << u.reason);
        }
        MESSAGE("Auto without ", std::string(without), ": ", expected);
        done(f);
    };
    check("nothing");
    providers[1] = absentProvider<up::Kind::Dlss>();
    has[1] = false;
    check("DLSS");
    providers[0] = absentProvider<up::Kind::Fsr>();
    has[0] = false;
    check("DLSS and FSR");
    providers[2] = absentProvider<up::Kind::Xess>();
    has[2] = false;
    check("any SDK");
}

#if ENG_TEST_UPSCALE_FSR || ENG_TEST_UPSCALE_DLSS || ENG_TEST_UPSCALE_XESS

// Every SDK of the build in one renderer, one after the other and back. DLSS makes NVIDIA's driver contact NVIDIA
// (decision D14 of the plan), so this is one case and one process for each backend. The images are judged by
// scripts/upscaler_check.py; here they only have to look like the native one.
TEST_CASE("the real SDKs through the facade") {
    std::vector<std::string> warnings; // of our side of FSR and XeSS: their debug checkers write to the log
    eng::log::setSink([&](eng::log::Level level, std::string_view text) {
        std::printf("[%s] %s\n", std::string(eng::log::levelName(level)).c_str(), std::string(text).c_str());
        if (level >= eng::log::Level::Warn) {
            warnings.emplace_back(text);
        }
    });
    struct Restore {
        ~Restore() { eng::log::setSink({}); }
    } restore;
    const bool d3d11 = g_desc.backend == eng::rhi::Backend::D3D11;
    struct Sdk {
        const char* mode;
        std::string reason; // why it is off
    };
    const Sdk all[] = {
#if ENG_TEST_UPSCALE_FSR
        {"FSR", d3d11 ? "the AMD FSR SDK 2.4 has no D3D11 backend" : ""},
#endif
#if ENG_TEST_UPSCALE_DLSS
        {"DLSS", ""},
#endif
#if ENG_TEST_UPSCALE_XESS
        {"XeSS", d3d11 ? "XeSS on D3D11 needs an Intel Arc GPU" : ""},
#endif
    };
    Cvars cvars{{"r.Upscaler.Mode", "None"}, {"r.Upscaler.Quality", "Performance"}, {"r.Upscaler.FrameTimeMs", "16.667"}};
    g_desc.prepareUpscalers = true;
    g_desc.gpuValidation = false; // it would instrument the shaders of the SDKs (Global Constraints of the plan)
    Fixture f = open(sample("AlphaBlendModeTest")); // with a reactive mask
    // The saturated colour of open() is out of the range of the tonemap operator, and the HDR path does not give it back (F8).
    REQUIRE(f.r->settings().set("r.Background.Color", "0.2,0.4,0.3"));
    f.camera.znear = 0.1f; // the debug checker of FSR calls the one of the fit camera too low
    f.r->setCamera(f.camera);
    const eng::Image native = render(f);
    const auto difference = [&](const eng::Image& image) { // mean of the colour channels; the alpha of an upscaler counts as 1
        double sum = 0;
        for (size_t i = 0; i < image.rgba8.size(); ++i) {
            sum += i % 4 == 3 ? 0 : std::abs(int(image.rgba8[i]) - int(native.rgba8[i]));
        }
        return sum / double(image.rgba8.size() / 4 * 3);
    };
    for (int round = 0; round < 2; ++round) {
        for (const Sdk& sdk : all) {
            CAPTURE(round);
            CAPTURE(std::string(sdk.mode));
            cvars.set("r.Upscaler.Mode", sdk.mode);
            for (int i = 0; i < 31; ++i) {
                frame(f);
            }
            const eng::Image image = render(f);
            const std::vector<eng::UpscalerInfo> infos = f.r->upscalers();
            const eng::UpscalerInfo& now = info(infos, sdk.mode);
            CHECK(now.reason == sdk.reason);
            CHECK(now.active == sdk.reason.empty());
            CHECK(now.provider.starts_with(sdk.reason.empty() ? sdk.mode : ""));
            CHECK(f.r->frameStats().renderWidth == (sdk.reason.empty() ? kSize / 2 : kSize));
            const double off = difference(image);
            MESSAGE(sdk.mode, ": ", now.provider, now.reason, ", mean difference from native ", off);
            CHECK(off < 6.0);
            cvars.set("r.Upscaler.Quality", "Quality"); // another size while frames are in flight
            frame(f);
            frame(f);
            cvars.set("r.Upscaler.Quality", "Performance");
        }
    }
    // Plan F9 Task 9: 20 changes of the mode for each SDK, with frames in flight. Each change makes or releases its context.
    cvars.set("r.Upscaler.Mode", "None");
    for (const Sdk& sdk : all) {
        CAPTURE(std::string(sdk.mode));
        for (int change = 0; change < 20; ++change) {
            CAPTURE(change);
            const bool on = change % 2 == 0;
            cvars.set("r.Upscaler.Mode", on ? sdk.mode : "None");
            frame(f);
            CHECK(frame(f).renderWidth == (on && sdk.reason.empty() ? kSize / 2 : kSize));
        }
    }
    CHECK(render(f).rgba8 == native.rgba8);
    done(f);
    for (const std::string& w : warnings) {
        const bool expected = w.starts_with("r.Upscaler.Mode: ") || // the reasons above
                              w.starts_with("vulkan validation: caused by the shaders of the AMD FSR SDK");
        CHECK_MESSAGE(expected, w);
    }
}

// A built-in scene draws straight into the target: no upscaler, and none is started for it.
TEST_CASE("a built-in scene is the same with every mode") {
    std::vector<std::string> lines;
    eng::log::setSink([&](eng::log::Level, std::string_view text) { lines.emplace_back(text); });
    struct Restore {
        ~Restore() { eng::log::setSink({}); }
    } restore;
    Cvars cvars{{"r.Upscaler.Mode", "None"}, {"r.Upscaler.Quality", "Performance"}};
    for (const std::string_view scene : eng::Renderer::builtinScenes()) {
        CAPTURE(std::string(scene));
        cvars.set("r.Upscaler.Mode", "None");
        Fixture f = open(std::filesystem::path(scene));
        const eng::Image none = render(f);
        CHECK(largest(none.rgba8) > 0);
        for (const char* mode : {"FSR1", "FSR", "DLSS", "XeSS"}) {
            CAPTURE(std::string(mode));
            cvars.set("r.Upscaler.Mode", mode);
            CHECK(render(f).rgba8 == none.rgba8);
        }
        cvars.set("r.Upscaler.Mode", "None"); // done() asks for the state of the upscalers
        done(f);
    }
    for (const std::string& line : lines) {
        CHECK_MESSAGE(!line.starts_with("r.Upscaler.Mode: "), line);
    }
}

#endif

} // TEST_SUITE
