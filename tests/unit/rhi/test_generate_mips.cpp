// ICommandList::generateMips (plan F6 Task 7: the transmission target's mip chain, Sample-Viewer generateMipmap).
//
// Suite rhi.device (vulkan, d3d11, d3d11-warp, d3d11-fl10_0, d3d11-warp-fl10_0):
//   - a 256 x 256 RGBA8_UNORM checker (8 x 8 cells of varying colour, plus a gradient so the small mips are not flat)
//     uploaded as mip 0 is box-filtered by generateMips: every mip k = the CPU 2 x box chain of mip k - 1 (each level
//     from the previous one, rounded to 8 bits as the GPU stores it), within 8-bit rounding +-1, validation 0;
//   - mip 0 is unchanged;
//   - createTexture refuses GenerateMips without RenderTarget | Sampled, and on a format without DeviceCaps
//     FormatCaps::mipGen (D32_FLOAT).
// Suite rhi.cross (plan F10 Task 10): the chain of an sRGB texture and of an sRGB cube on WebGPU = the one of D3D12, +-1.
#include "RhiTestEnv.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

using namespace eng;
using namespace eng::rhi;
using namespace eng::rhi::test;

namespace {

constexpr uint32_t kSize = 256;

std::vector<uint8_t> checker() {
    std::vector<uint8_t> px(size_t(kSize) * kSize * 4);
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) {
            const bool odd = ((x / 8) + (y / 8)) % 2 != 0;
            uint8_t* p = &px[(size_t(y) * kSize + x) * 4];
            p[0] = static_cast<uint8_t>(odd ? 230 : 20 + (x * 3) % 50);
            p[1] = static_cast<uint8_t>(odd ? (y * 255) / (kSize - 1) : 40);
            p[2] = static_cast<uint8_t>(odd ? 10 : (x * 255) / (kSize - 1));
            p[3] = static_cast<uint8_t>(odd ? 255 : 127 + (y % 64));
        }
    }
    return px;
}

// One 2 x box step with 8-bit rounding (the GPU's linear blit / GenerateMips of a level from the previous one).
std::vector<uint8_t> boxDown(const std::vector<uint8_t>& src, uint32_t s) {
    const uint32_t d = s / 2;
    std::vector<uint8_t> out(size_t(d) * d * 4);
    for (uint32_t y = 0; y < d; ++y) {
        for (uint32_t x = 0; x < d; ++x) {
            for (int c = 0; c < 4; ++c) {
                const auto at = [&](uint32_t xx, uint32_t yy) { return float(src[(size_t(yy) * s + xx) * 4 + c]); };
                const float avg = (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) +
                                   at(2 * x + 1, 2 * y + 1)) * 0.25f;
                out[(size_t(y) * d + x) * 4 + c] = static_cast<uint8_t>(std::lround(avg));
            }
        }
    }
    return out;
}

} // namespace

TEST_SUITE("rhi.device") {

TEST_CASE("generateMips: a 256 x 256 RGBA8 checker gives the CPU 2 x box chain (8-bit rounding +-1)") {
    auto dev = createDevice(currentBackend().desc);
    REQUIRE(dev.has_value());
    IDevice& d = **dev;
    REQUIRE(d.caps().format(Format::RGBA8_UNORM).mipGen);
    const uint32_t mips = 9; // 256 .. 1
    // Mip 0 is the initial data (every subresource is given; mips 1..8 start as zero, generateMips overwrites them).
    const std::vector<uint8_t> level0 = checker();
    std::vector<std::vector<uint8_t>> zeros;
    std::vector<SubresourceData> init;
    init.push_back({std::as_bytes(std::span(level0)), 0});
    for (uint32_t m = 1; m < mips; ++m) {
        const uint32_t s = kSize >> m;
        zeros.emplace_back(size_t(s) * s * 4, uint8_t(0));
    }
    for (const auto& z : zeros) {
        init.push_back({std::as_bytes(std::span(z)), 0});
    }
    TextureDesc td;
    td.width = td.height = kSize;
    td.mipLevels = mips;
    td.format = Format::RGBA8_UNORM;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::GenerateMips | TextureUsage::CopySrc;
    td.debugName = "generateMips test";
    auto tex = d.createTexture(td, init);
    REQUIRE_MESSAGE(tex.has_value(), (tex ? std::string() : tex.error().message));
    ICommandList& cmd = d.beginFrame();
    cmd.generateMips(*tex);
    REQUIRE(d.submitAndWait().has_value());
    std::vector<uint8_t> expected = level0;
    for (uint32_t m = 1; m < mips; ++m) {
        expected = boxDown(expected, kSize >> (m - 1));
        auto bytes = d.readbackSubresource(*tex, m, 0);
        REQUIRE_MESSAGE(bytes.has_value(), (bytes ? std::string() : bytes.error().message));
        REQUIRE(bytes->size() == expected.size());
        int worst = 0;
        for (size_t i = 0; i < expected.size(); ++i) {
            worst = std::max(worst, std::abs(int(std::to_integer<uint8_t>((*bytes)[i])) - int(expected[i])));
        }
        CAPTURE(m);
        CHECK(worst <= 1);
        // The next level is built from the GPU's own level (what generateMips does), so drift cannot accumulate.
        for (size_t i = 0; i < expected.size(); ++i) {
            expected[i] = std::to_integer<uint8_t>((*bytes)[i]);
        }
    }
    // Mip 0 is untouched.
    auto top = d.readbackSubresource(*tex, 0, 0);
    REQUIRE(top.has_value());
    CHECK(std::memcmp(top->data(), level0.data(), level0.size()) == 0);
    d.destroy(*tex);
    REQUIRE(d.submitAndWait().has_value());
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("generateMips: createTexture refuses GenerateMips without RenderTarget | Sampled or without mipGen") {
    auto dev = createDevice(currentBackend().desc);
    REQUIRE(dev.has_value());
    IDevice& d = **dev;
    TextureDesc td;
    td.width = td.height = 64;
    td.mipLevels = 7;
    td.format = Format::RGBA8_UNORM;
    td.usage = TextureUsage::Sampled | TextureUsage::GenerateMips; // no RenderTarget
    auto noRt = d.createTexture(td);
    REQUIRE_FALSE(noRt.has_value());
    CHECK(noRt.error().exitCode == 2);
    td.usage = TextureUsage::RenderTarget | TextureUsage::GenerateMips; // no Sampled
    auto noSampled = d.createTexture(td);
    REQUIRE_FALSE(noSampled.has_value());
    CHECK(noSampled.error().exitCode == 2);
    CHECK_FALSE(d.caps().format(Format::D32_FLOAT).mipGen);
    td.format = Format::D32_FLOAT;
    td.usage = TextureUsage::DepthStencil | TextureUsage::Sampled | TextureUsage::GenerateMips;
    auto depth = d.createTexture(td);
    REQUIRE_FALSE(depth.has_value());
    CHECK(depth.error().exitCode == 2);
    REQUIRE(d.submitAndWait().has_value());
    CHECK(d.validationErrorCount() == 0);
}

} // TEST_SUITE

#if defined(ENG_RHI_HAS_WEBGPU) && defined(ENG_RHI_HAS_D3D12)
namespace {

// The levels 1.. of every layer that generateMips makes from the checker (each layer with another red channel).
std::vector<std::vector<std::byte>> srgbChain(Backend backend, bool cube) {
    DeviceDesc dd;
    dd.backend = backend;
    auto dev = createDevice(dd);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    IDevice& d = **dev;
    TextureDesc td;
    td.width = td.height = kSize;
    td.mipLevels = 9;
    td.arrayLayers = cube ? 6 : 1;
    td.cube = cube;
    td.format = Format::RGBA8_SRGB;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::GenerateMips | TextureUsage::CopySrc;
    std::vector<std::vector<uint8_t>> data;
    for (uint32_t layer = 0; layer < td.arrayLayers; ++layer) {
        for (uint32_t m = 0; m < td.mipLevels; ++m) {
            const size_t s = kSize >> m;
            data.push_back(m == 0 ? checker() : std::vector<uint8_t>(s * s * 4));
        }
        std::vector<uint8_t>& top = data[size_t(layer) * td.mipLevels];
        for (size_t i = 0; i < top.size(); i += 4) {
            top[i] = static_cast<uint8_t>(top[i] / (layer + 1));
        }
    }
    std::vector<SubresourceData> init;
    for (const auto& level : data) {
        init.push_back({std::as_bytes(std::span(level)), 0});
    }
    auto tex = d.createTexture(td, init);
    REQUIRE_MESSAGE(tex.has_value(), (tex ? std::string() : tex.error().message));
    d.beginFrame().generateMips(*tex);
    auto r = d.submitAndWait();
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    std::vector<std::vector<std::byte>> out;
    for (uint32_t layer = 0; layer < td.arrayLayers; ++layer) {
        for (uint32_t m = 1; m < td.mipLevels; ++m) {
            auto bytes = d.readbackSubresource(*tex, m, layer);
            REQUIRE_MESSAGE(bytes.has_value(), (bytes ? std::string() : bytes.error().message));
            out.push_back(std::move(*bytes));
        }
    }
    CHECK(d.validationErrorCount() == 0);
    return out;
}

} // namespace

TEST_SUITE("rhi.cross") {

TEST_CASE("generateMips of an sRGB texture and of an sRGB cube: WebGPU = D3D12, 8-bit rounding +-1 (plan F10 Task 10)") {
    for (const bool cube : {false, true}) {
        CAPTURE(cube);
        const auto want = srgbChain(Backend::D3D12, cube), got = srgbChain(Backend::WebGPU, cube);
        REQUIRE(got.size() == want.size());
        int worst = 0;
        for (size_t s = 0; s < want.size(); ++s) {
            REQUIRE(got[s].size() == want[s].size());
            for (size_t i = 0; i < want[s].size(); ++i) {
                worst = std::max(worst, std::abs(std::to_integer<int>(got[s][i]) - std::to_integer<int>(want[s][i])));
            }
        }
        MESSAGE("sRGB mips webgpu vs d3d12: largest difference " << worst);
        CHECK(worst <= 1);
        // The level 1 of two layers differs, so a chain made from another layer is found.
        CHECK((!cube || want[0] != want[8]));
    }
}

} // TEST_SUITE
#endif
