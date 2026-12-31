// The GPU splat sort (plan F6b Task 4): SplatSorter against sortByKey, and the keys of shaders/splat/prepare.hlsl against
// splatKey, bit for bit. Buffers are read back through shaders/test/buffer_view.hlsl (the RHI reads back textures only).
//
//   renderer_splat_sort_tests --backend=vulkan|d3d11|d3d12|webgpu|gles-es320 [doctest options]  (ctest unit.renderer.splat_sort.<backend>)
#define DOCTEST_CONFIG_IMPLEMENT
#include "../common/CrashReport.h"
#include "../common/TeardownCheck.h"
#include "asset/GltfLoader.h"
#include "renderer/SplatMath.h"
#include "renderer/SplatSort.h"
#include "renderer/Splats.h"
#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"
#include "scene/Scene.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <random>
#include <set>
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

#include <d3dcompiler.h>
#endif

using namespace eng::rhi;
using eng::renderer::kSplatNoKey;
using eng::renderer::sortByKey;
using eng::renderer::SplatSorter;

namespace {

Backend g_backend = Backend::Vulkan;
constexpr int kGlesVersion = 320; // of a GLES device

std::filesystem::path u8(std::string_view s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}
std::filesystem::path shaderDir() {
    return u8(ENG_TEST_SHADER_LIB_DIR);
}

template <class T>
T must(eng::Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}
void must(eng::Result<void> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
}

struct Bench { // a device plus the view pipeline
    std::unique_ptr<IDevice> dev;
    PipelineHandle view;
    static constexpr uint32_t kWidth = 1000;

    Bench() {
        DeviceDesc dd;
        dd.backend = g_backend;
        dd.glesVersionCap = kGlesVersion;
        dev = must(createDevice(dd));
        GraphicsPipelineDesc pd;
        pd.vs = shader("buffer_view", "VSMain");
        pd.ps = shader("buffer_view", "PSMain");
        pd.colorFormats = {Format::RGBA8_UNORM};
        pd.raster.cull = CullMode::None;
        view = must(dev->createGraphicsPipeline(pd));
    }
    ShaderHandle shader(const char* name, const char* entry) {
        return must(dev->createShader(must(ShaderLibrary::load(shaderDir(), name, entry, dev->caps(), "default"))));
    }
    BufferHandle buffer(const std::vector<uint32_t>& v) {
        BufferDesc bd;
        bd.size = std::max<uint64_t>(v.size(), 1) * 4;
        bd.usage = BufferUsage::Storage;
        bd.debugName = "splat sort test";
        return must(dev->createBuffer(bd, std::as_bytes(std::span(v))));
    }
    // Records the view of the first `count` elements (buffer in ShaderRead).
    TextureHandle show(ICommandList& cmd, BufferHandle b, uint32_t count) {
        const uint32_t h = (count + kWidth - 1) / kWidth;
        TextureDesc td;
        td.width = kWidth;
        td.height = h;
        td.format = Format::RGBA8_UNORM;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        const TextureHandle t = must(dev->createTexture(td));
        const TextureBarrier toRt{t, ResourceState::Undefined, ResourceState::RenderTarget};
        cmd.barrier({&toRt, 1});
        RenderPassDesc rp;
        rp.colors.push_back({t, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 0}});
        cmd.beginRenderPass(rp);
        cmd.setViewport({0, 0, float(kWidth), float(h), 0, 1});
        cmd.setScissor({0, 0, kWidth, h});
        cmd.setPipeline(view);
        struct {
            uint32_t params[4];
            float color[4];
        } data{{kWidth, count, 0, 0}, {}};
        const BufferBinding cb = dev->allocTransient(sizeof(data));
        REQUIRE(cb.buffer);
        std::memcpy(cb.cpu, &data, sizeof(data));
        BufferBinding values;
        values.buffer = b;
        BindGroupDesc gd;
        gd.pipeline = view;
        gd.space = 3;
        gd.entries = {{"ViewParams", cb}, {"viewValues", values}};
        const BindGroupHandle g = must(dev->createBindGroup(gd));
        cmd.setBindGroup(3, g);
        cmd.draw(3, 1, 0, 0);
        dev->destroy(g);
        cmd.endRenderPass();
        const TextureBarrier toCopy{t, ResourceState::RenderTarget, ResourceState::CopySrc};
        cmd.barrier({&toCopy, 1});
        return t;
    }
    std::vector<uint32_t> read(TextureHandle t, uint32_t count) {
        const Image img = must(dev->readback(t));
        std::vector<uint32_t> out(count);
        REQUIRE(img.rgba8.size() >= size_t(count) * 4);
        std::memcpy(out.data(), img.rgba8.data(), size_t(count) * 4);
        dev->destroy(t);
        return out;
    }
};

size_t mismatches(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    REQUIRE(a.size() == b.size());
    size_t n = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        n += a[i] != b[i];
    }
    return n;
}

// keys / values with [first, first + count) sorted by sortByKey.
void sortRange(std::vector<uint32_t>& keys, std::vector<uint32_t>& values, uint32_t first, uint32_t count) {
    const std::vector<uint32_t> k(keys.begin() + first, keys.begin() + first + count);
    const std::vector<uint32_t> v(values.begin() + first, values.begin() + first + count);
    std::vector<uint32_t> order(count);
    sortByKey(k, order);
    for (uint32_t i = 0; i < count; ++i) {
        keys[first + i] = k[order[i]];
        values[first + i] = v[order[i]];
    }
}

} // namespace

int main(int argc, char** argv) {
    eng::test::installCrashReport();
    std::vector<char*> args;
    std::string backend;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            backend = argv[i] + 10;
        } else {
            args.push_back(argv[i]);
        }
    }
    if (backend != "vulkan" && backend != "d3d11" && backend != "d3d12" && backend != "webgpu" && backend != "gles-es320") {
        std::printf("usage: renderer_splat_sort_tests --backend=vulkan|d3d11|d3d12|webgpu|gles-es320 [doctest options]\n");
        return 2;
    }
    g_backend = backend == "vulkan"   ? Backend::Vulkan
                : backend == "d3d11"  ? Backend::D3D11
                : backend == "d3d12"  ? Backend::D3D12
                : backend == "webgpu" ? Backend::WebGPU
                                      : Backend::GLES;
    {
        DeviceDesc dd;
        dd.backend = g_backend;
        dd.glesVersionCap = kGlesVersion;
        auto d = createDevice(dd);
        if (!d) {
            std::printf("%s: backend %s: %s\n", d.error().exitCode == 3 ? "SKIP" : "FAIL", backend.c_str(),
                        d.error().message.c_str());
            return d.error().exitCode == 3 ? 77 : 1;
        }
        if (!(*d)->caps().computeShaders) {
            std::printf("SKIP: backend %s without compute shaders\n", backend.c_str());
            return 77;
        }
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    const int rc = ctx.run();
    if (const eng::test::LiveObjects live = eng::test::liveObjects(); live.count > 0) { // as RendererTestMain.h
        std::printf("FAIL: %u live object(s) at D3D12 device teardown; first: %s\n", live.count, live.first.c_str());
        return rc != 0 ? rc : kExitValidation;
    }
    return rc;
}

TEST_SUITE("renderer.splat_sort") {

TEST_CASE("the GPU order equals sortByKey: 1 to 1,000,000 elements, five key patterns") {
    Bench b;
    auto sorter = must(SplatSorter::create(*b.dev, shaderDir()));
    std::mt19937 rng(4);
    for (const uint32_t n : {1u, 1023u, 1024u, 1025u, 65537u, 1000000u}) {
        for (const char* pattern : {"random", "equal", "ascending", "descending", "no key"}) {
            CAPTURE(n);
            CAPTURE(pattern);
            std::vector<uint32_t> keys(n), values(n);
            for (uint32_t i = 0; i < n; ++i) {
                values[i] = i;
                keys[i] = pattern[0] == 'r'   ? (i % 5 == 4 ? keys[i - 4] : uint32_t(rng())) // some ties
                          : pattern[0] == 'e' ? 0x3F800000u
                          : pattern[0] == 'a' ? i * 4000u
                          : pattern[0] == 'd' ? 0xFFFFFFFFu - i * 4000u
                                              : (i % 3 == 0 ? uint32_t(rng()) : kSplatNoKey);
            }
            const BufferHandle k = b.buffer(keys), v = b.buffer(values);
            ICommandList& cmd = b.dev->beginFrame();
            must(sorter->record(cmd, k, v, 0, n));
            const TextureHandle tk = b.show(cmd, k, n), tv = b.show(cmd, v, n);
            must(b.dev->submitAndWait());
            sortRange(keys, values, 0, n);
            CHECK(mismatches(b.read(tk, n), keys) == 0);
            CHECK(mismatches(b.read(tv, n), values) == 0);
            b.dev->destroy(k);
            b.dev->destroy(v);
        }
    }
    CHECK(b.dev->validationErrorCount() == 0);
}

TEST_CASE("ten sorts of neighbouring ranges in one frame leave the elements between them alone") {
    Bench b;
    auto sorter = must(SplatSorter::create(*b.dev, shaderDir()));
    must(sorter->reserve(1000)); // grows to 7,000 inside the frame
    std::mt19937 rng(5);
    constexpr uint32_t n = 60000;
    std::vector<uint32_t> keys(n), values(n);
    for (uint32_t i = 0; i < n; ++i) {
        keys[i] = rng() >> (i % 2 ? 0 : 24);
        values[i] = rng();
    }
    const BufferHandle k = b.buffer(keys), v = b.buffer(values);
    ICommandList& cmd = b.dev->beginFrame();
    uint32_t first = 13;
    for (uint32_t i = 0; i < 10; ++i) {
        const uint32_t count = i == 3 ? 0 : i == 5 ? 1 : 700 + i * 700;
        must(sorter->record(cmd, k, v, first, count));
        sortRange(keys, values, first, count);
        first += count + (i % 3); // gaps of 0, 1 and 2 elements
    }
    REQUIRE(first <= n);
    const TextureHandle tk = b.show(cmd, k, n), tv = b.show(cmd, v, n);
    must(b.dev->submitAndWait());
    CHECK(mismatches(b.read(tk, n), keys) == 0);
    CHECK(mismatches(b.read(tv, n), values) == 0);
    CHECK(b.dev->validationErrorCount() == 0);
}

TEST_CASE("reserve: more than 4,194,304 elements is an error") {
    Bench b;
    auto sorter = must(SplatSorter::create(*b.dev, shaderDir()));
    const auto r = sorter->reserve(eng::renderer::kMaxSortElements + 1);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
}

TEST_CASE("prepare.hlsl: the keys of many_10k equal splatKey bit for bit, 5 cameras, a non-uniform world matrix") {
    Bench b;
    auto model = eng::asset::loadGltf(u8(ENG_TEST_ASSET_DIR) / "f06b" / "many_10k.glb", eng::asset::LoadOptions{}, nullptr);
    REQUIRE(model.has_value());
    auto inst = eng::scene::instantiate(*model, -1);
    REQUIRE(inst.has_value());
    REQUIRE(inst->draws.size() == 1);
    eng::scene::Mat4& world = inst->draws[0].world;
    const float rows[3][4] = {{1.3f, 0.21f, -0.4f, 0.37f}, {-0.17f, 0.6f, 0.05f, -1.21f}, {0.31f, -0.09f, 2.1f, 0.113f}};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            world.at(r, c) = rows[r][c];
        }
    }
    auto splats = must(eng::renderer::SplatRenderer::create(*b.dev, shaderDir(), Format::RGBA8_UNORM, *model, *inst));
    splats->resize(64, 64);
    const eng::asset::SplatCloud& cloud = *model->meshes[size_t(inst->draws[0].mesh)].primitives[0].splats;
    const uint32_t n = cloud.count;
    const eng::scene::Vec3 eyes[] = {{0, 0, 5}, {3.3f, -2.1f, 0.7f}, {0.013f, 0.021f, -0.017f}, {-120.5f, 45.25f, 300.125f}, {0, 0, 5}};
    for (int i = 0; i < 5; ++i) {
        CAPTURE(i);
        eng::renderer::SplatCamera camera;
        camera.position = eyes[i];
        camera.view = eng::scene::lookAt(eyes[i], {0.1f, 0.2f, 0.3f}, {0, 1, 0});
        camera.znear = 0.1f;
        camera.proj = eng::scene::perspectiveRhZo(0.8f, 1.0f, 0.1f, 1000.0f);
        camera.orthographic = i == 4;
        if (camera.orthographic) {
            camera.proj = eng::scene::orthoRhZo(-3, 3, -3, 3, 0.1f, 100.0f);
        }
        camera.width = camera.height = 64;
        ICommandList& cmd = b.dev->beginFrame();
        must(splats->prepare(camera, {}));
        REQUIRE(splats->runs().size() == 1);
        REQUIRE(splats->gpuSort());
        must(splats->recordSort(cmd));
        const auto gpu = splats->gpuOrder();
        REQUIRE(gpu.keys);
        const TextureHandle tk = b.show(cmd, gpu.keys, n), to = b.show(cmd, gpu.order, n);
        must(b.dev->submitAndWait());
        const eng::renderer::SplatKeyFrame f = eng::renderer::splatKeyFrame(world, camera);
        std::vector<uint32_t> keys(n), order(n);
        for (uint32_t s = 0; s < n; ++s) {
            keys[s] = eng::renderer::splatKey(f.world, cloud.position[s], f.camera);
            order[s] = s;
        }
        sortRange(keys, order, 0, n);
        CHECK(mismatches(b.read(tk, n), keys) == 0);
        CHECK(mismatches(b.read(to, n), order) == 0);
    }
    CHECK(b.dev->validationErrorCount() == 0);
}

TEST_CASE("the compiled prepare keeps `precise`: SPIR-V NoContraction, dxbc without mad in the key computation") {
    const ShaderBlob blob = must(ShaderLibrary::load(shaderDir(), "prepare", "CSPrepare", Bench().dev->caps(), "default"));
    // The key: 9 + 3 multiplications, 6 + 3 + 3 + 2 additions (the camera subtractions included).
    constexpr size_t kMul = 12, kAdd = 14;
    if (g_backend == Backend::Vulkan) {
        REQUIRE(blob.code.size() % 4 == 0);
        std::vector<uint32_t> w(blob.code.size() / 4);
        std::memcpy(w.data(), blob.code.data(), blob.code.size());
        std::set<uint32_t> exact;
        std::map<uint32_t, size_t> ops;
        for (int pass = 0; pass < 2; ++pass) {
            for (size_t i = 5; i < w.size(); i += std::max(1u, w[i] >> 16)) {
                const uint32_t op = w[i] & 0xFFFFu;
                if (pass == 0 && op == 71 && w[i + 2] == 42) { // OpDecorate NoContraction
                    exact.insert(w[i + 1]);
                } else if (pass == 1 && op >= 129 && op <= 133 && exact.count(w[i + 2])) { // OpFAdd, OpFSub, OpFMul
                    ++ops[op];
                }
            }
        }
        CHECK(ops[133] >= kMul);
        CHECK(ops[129] + ops[131] >= kAdd);
        return;
    }
    if (g_backend == Backend::D3D12) {
        // d3dcompiler_47 cannot disassemble DXIL. The case before this one proves the same at run time: every key is equal
        // to the CPU's, bit for bit.
        MESSAGE("DXIL is not disassembled");
        return;
    }
    if (g_backend == Backend::WebGPU) {
        // WGSL has no `precise`: shaders/common/exact.hlsli hides each result behind an XOR with a zero that the compiler of
        // the browser cannot know. Every operation of the key but the last addition, which nothing can be fused with.
        const std::string s(blob.code.begin(), blob.code.end());
        size_t hidden = 0;
        for (size_t at = s.find(") ^ "); at != std::string::npos; at = s.find(") ^ ", at + 1)) {
            ++hidden;
        }
        CHECK(hidden >= kMul + kAdd - 1);
        return;
    }
    if (g_backend == Backend::GLES) { // each operation of the key has a `precise` variable of its own
        const std::string s(blob.code.begin(), blob.code.end());
        size_t mul = 0, add = 0;
        for (size_t at = s.find("precise float "); at != std::string::npos; at = s.find("precise float ", at + 1)) {
            const std::string line = s.substr(at, s.find('\n', at) - at);
            mul += line.find(" * ") != std::string::npos;
            add += line.find(" + ") != std::string::npos || line.find(" - ") != std::string::npos;
        }
        CHECK(mul >= kMul);
        CHECK(add >= kAdd);
        return;
    }
#ifdef _WIN32
    HMODULE compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    REQUIRE(compiler != nullptr);
    const auto disassemble = reinterpret_cast<pD3DDisassemble>(GetProcAddress(compiler, "D3DDisassemble"));
    REQUIRE(disassemble != nullptr);
    ID3DBlob* text = nullptr;
    REQUIRE(SUCCEEDED(disassemble(blob.code.data(), blob.code.size(), 0, nullptr, &text)));
    const std::string s(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize());
    text->Release();
    // One "[precise(xyz)]" component per scalar operation: FXC packs scalars into vectors.
    size_t mul = 0, add = 0, mad = 0;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find('\n', at), s.size());
        const std::string line = s.substr(at, end - at);
        at = end + 1;
        const size_t p = line.find("[precise");
        if (p == std::string::npos) {
            continue;
        }
        const size_t open = line.find('(', p), close = line.find(')', p), bracket = line.find(']', p);
        const size_t components = open < bracket ? close - open - 1 : 4;
        const size_t name = line.find_first_not_of(' ');
        const std::string op = line.substr(name, line.find(' ', name) - name); // imul, iadd, imad are integer operations
        mul += op == "mul" ? components : 0;
        add += op == "add" ? components : 0;
        mad += op == "mad" ? 1 : 0;
    }
    CHECK(mad == 0);
    CHECK(mul >= kMul);
    CHECK(add >= kAdd);
#endif
}

} // TEST_SUITE
