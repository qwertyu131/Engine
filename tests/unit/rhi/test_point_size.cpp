// Point lists: one pixel per point on every backend, also on Vulkan without VK_KHR_maintenance5 (plan F11 Task 6), where the module
// gets a PointSize write. "vulkan-1.1" of the tests never enables the extension.
#include "RhiTestEnv.h"
#include "renderer/builtin/Scenes.h"
#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"
#if defined(ENG_RHI_HAS_VULKAN)
#include "rhi/vulkan/SpirvPointSize.h"
#endif

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

using namespace eng::rhi;
using eng::rhi::test::currentBackend;
using eng::rhi::test::shaderLibDir;

TEST_SUITE("rhi.device") {

TEST_CASE("point list: each point covers the one pixel that it is in") {
    auto created = createDevice(currentBackend().desc);
    REQUIRE_MESSAGE(created.has_value(), (created ? std::string() : created.error().message));
    IDevice& dev = **created;
    const auto shader = [&](const char* entry) {
        const auto blob = ShaderLibrary::load(shaderLibDir(), "color_triangle", entry, dev.caps(), test::defaultKey(dev.caps()));
        REQUIRE(blob.has_value());
        const auto s = dev.createShader(*blob);
        REQUIRE(s.has_value());
        return *s;
    };
    GraphicsPipelineDesc pd;
    pd.vs = shader("VSMain");
    pd.ps = shader("PSMain");
    pd.topology = PrimitiveTopology::PointList;
    pd.vertexLayout.buffers = {{sizeof(eng::scenes::TriangleVertex), false}};
    pd.vertexLayout.attributes = {{"POSITION", Format::RG32_FLOAT, 0, 0}, {"COLOR0", Format::RGBA32_FLOAT, 0, 8}};
    pd.colorFormats = {Format::RGBA8_UNORM};
    const auto pipeline = dev.createGraphicsPipeline(pd);
    REQUIRE_MESSAGE(pipeline.has_value(), (pipeline ? std::string() : pipeline.error().message));

    // Pixel (x, y) of 8x8 has its centre at NDC ((x + 0.5) / 4 - 1, 1 - (y + 0.5) / 4).
    const std::array<eng::scenes::TriangleVertex, 3> points{{{{-0.625f, 0.875f}, {1, 0, 0, 1}},   // (1, 0)
                                                             {{0.375f, 0.125f}, {0, 1, 0, 1}},    // (5, 3)
                                                             {{0.875f, -0.875f}, {0, 0, 1, 1}}}}; // (7, 7)
    BufferDesc bd;
    bd.size = sizeof(points);
    bd.usage = BufferUsage::Vertex;
    const auto vertices = dev.createBuffer(bd, std::as_bytes(std::span(points)));
    REQUIRE(vertices.has_value());
    TextureDesc td;
    td.width = td.height = 8;
    td.format = Format::RGBA8_UNORM;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    const auto target = dev.createTexture(td);
    REQUIRE(target.has_value());

    ICommandList& cmd = dev.beginFrame();
    const TextureBarrier toRt{*target, ResourceState::Undefined, ResourceState::RenderTarget};
    cmd.barrier({&toRt, 1});
    RenderPassDesc rp;
    rp.colors.push_back({*target, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
    cmd.beginRenderPass(rp);
    cmd.setViewport({0, 0, 8, 8, 0, 1});
    cmd.setScissor({0, 0, 8, 8});
    cmd.setPipeline(*pipeline);
    cmd.setVertexBuffer(0, *vertices, 0);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    const TextureBarrier toCopy{*target, ResourceState::RenderTarget, ResourceState::CopySrc};
    cmd.barrier({&toCopy, 1});
    const auto submitted = dev.submitAndWait();
    REQUIRE_MESSAGE(submitted.has_value(), (submitted ? std::string() : submitted.error().message));
    const auto image = dev.readback(*target);
    REQUIRE(image.has_value());
    for (uint32_t y = 0; y < 8; ++y) {
        for (uint32_t x = 0; x < 8; ++x) {
            CAPTURE(x);
            CAPTURE(y);
            const uint8_t* p = image->rgba8.data() + (size_t{y} * 8 + x) * 4;
            const bool r = x == 1 && y == 0;
            const bool g = x == 5 && y == 3;
            const bool b = x == 7 && y == 7;
            CHECK(p[0] == (r ? 255 : 0));
            CHECK(p[1] == (g ? 255 : 0));
            CHECK(p[2] == (b ? 255 : 0));
        }
    }
    CHECK(dev.validationErrorCount() == 0);
}

} // TEST_SUITE

#if defined(ENG_RHI_HAS_VULKAN)

namespace {

uint32_t op(uint32_t words, uint32_t code) { return words << 16 | code; }

// void main() { a variable, then a return }, with a BuiltIn Position output. Ids: 1 main, 2 position, 3 float, 4 void,
// 5 function type, 6 label, 7 pointer, 8 local variable. "main" is 2 words with its zero.
std::vector<uint32_t> smallModule() {
    return {0x07230203,   0x00010000, 0,          9, 0,
            op(2, 17),    1,                                                   // OpCapability Shader
            op(3, 14),    0,          1,                                       // OpMemoryModel Logical GLSL450
            op(6, 15),    0,          1,          0x6E69616D, 0,          2,   // OpEntryPoint Vertex %1 "main" %2
            op(4, 71),    2,          11,         0,                           // OpDecorate %2 BuiltIn Position
            op(3, 22),    3,          32,                                      // OpTypeFloat 32
            op(2, 19),    4,                                                   // OpTypeVoid
            op(3, 33),    5,          4,                                       // OpTypeFunction
            op(4, 32),    7,          7,          3,                           // OpTypePointer Function
            op(5, 54),    4,          1,          0,          5,               // OpFunction
            op(2, 248),   6,                                                   // OpLabel
            op(4, 59),    7,          8,          7,                           // OpVariable Function
            op(1, 253),                                                        // OpReturn
            op(1, 56)};                                                        // OpFunctionEnd
}

} // namespace

TEST_SUITE("rhi.point_size") {

TEST_CASE("withPointSize adds the output, its value and one store behind the local variables") {
    const std::vector<uint32_t> in = smallModule();
    const std::vector<uint32_t> expected = {
        0x07230203, 0x00010000, 0,  12, 0,
        op(2, 17),  1,
        op(3, 14),  0,          1,
        op(7, 15),  0,          1,  0x6E69616D, 0, 2, 11,
        op(4, 71),  11,         11, 1, // PointSize
        op(4, 71),  2,          11, 0,
        op(3, 22),  3,          32,
        op(2, 19),  4,
        op(3, 33),  5,          4,
        op(4, 32),  7,          7,  3,
        op(4, 32),  9,          3,  3,             // pointer to an output float
        op(4, 43),  3,          10, 0x3F800000,    // 1.0
        op(4, 59),  9,          11, 3,
        op(5, 54),  4,          1,  0, 5,
        op(2, 248), 6,
        op(4, 59),  7,          8,  7,
        op(3, 62),  11,         10,
        op(1, 253),
        op(1, 56)};
    CHECK(vk::withPointSize(in, "main") == expected);
    CHECK(vk::withPointSize(expected, "main") == expected); // has one already
}

TEST_CASE("withPointSize refuses what it cannot read") {
    const std::vector<uint32_t> in = smallModule();
    CHECK(vk::withPointSize({}, "main").empty());
    CHECK(vk::withPointSize(in, "mai").empty());
    CHECK(vk::withPointSize(in, "main2").empty());
    std::vector<uint32_t> bad = in;
    bad[0] = 0;
    CHECK(vk::withPointSize(bad, "main").empty());
    for (size_t n = 0; n < in.size() - 2; ++n) { // cut off in front of the function's end
        CAPTURE(n);
        const bool wholeInstructions = n >= in.size() - 6 && n != in.size() - 5 && n != in.size() - 4 && n != in.size() - 3;
        CHECK(vk::withPointSize(std::span(in).first(n), "main").empty() != wholeInstructions);
    }
    bad = in;
    bad[5] = op(0, 17); // an instruction without words
    CHECK(vk::withPointSize(bad, "main").empty());
}

} // TEST_SUITE

#endif // ENG_RHI_HAS_VULKAN
