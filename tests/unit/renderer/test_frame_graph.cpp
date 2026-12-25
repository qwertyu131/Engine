// Frame graph (plan F8 Task 2, engine/renderer/FrameGraph.h) on a device that records its calls: derived barriers, culling,
// store ops, imported states, the transient pool, the errors. No GPU: ctest unit.renderer.frame_graph, also in the ASan
// build.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "renderer/FrameGraph.h"

#include <doctest/doctest.h>

#include "FakeDevice.h"

#include <memory>
#include <string>
#include <vector>

using namespace eng::renderer;
using eng::Error;
using eng::Result;
using eng::rhi::Format;
using eng::rhi::ResourceState;
using eng::rhi::TextureDesc;
using eng::rhi::TextureHandle;
using eng::rhi::TextureUsage;
using Log = std::vector<std::string>;

namespace {

TextureDesc desc(Format format = Format::RGBA16_FLOAT, uint32_t width = 64) {
    TextureDesc d;
    d.width = width;
    d.height = 32;
    d.format = format;
    d.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
    return d;
}
FgExecute draws(uint32_t n) {
    return [n](FgContext& c) -> Result<void> {
        c.cmd().draw(n, 1, 0, 0);
        return {};
    };
}

struct Frame {
    eng::test::FakeDevice device;
    TransientPool pool{device};
    FrameGraph graph{device, pool};
    TextureHandle target = device.texture("target");
    ResourceState state = ResourceState::Undefined; // of `target`

    Log run() {
        device.log.clear();
        const Result<void> r = graph.execute(device);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        pool.endFrame();
        return device.log;
    }
    Error fail() {
        device.log.clear();
        const Result<void> r = graph.execute(device);
        REQUIRE_FALSE(r.has_value());
        pool.endFrame();
        return r.error();
    }
};

} // namespace

TEST_SUITE("renderer.frame_graph") {

TEST_CASE("write then sample: one barrier before the reader; the next reader needs none") {
    Frame f;
    const FgTexture out = f.graph.import("out", f.target, &f.state);
    const FgTexture scene = f.graph.create("scene", desc());
    f.graph.raster("draw", draws(1)).color(scene, FgLoad::Clear, {0.5f, 0, 0, 1});
    f.graph.raster("first", draws(2)).color(out, FgLoad::DontCare).read(scene);
    f.graph.raster("second", draws(3)).color(out, FgLoad::Load).read(scene).read(scene); // twice: once
    CHECK(f.run() == Log{"barrier scene: Undefined -> RenderTarget", "begin color scene Clear Store (0.5,0,0,1)", "draw 1", "end",
                         "barrier target: Undefined -> RenderTarget, scene: RenderTarget -> ShaderRead",
                         "begin color target DontCare Store", "draw 2", "end", "begin color target Load Store", "draw 3",
                         "end"});
    CHECK(f.graph.stats().passes == 3);
    CHECK(f.graph.stats().culled == 0);
    CHECK(f.graph.stats().barriers == 3);
    CHECK(f.graph.stats().transients == 1);
    CHECK(f.state == ResourceState::RenderTarget);
}

TEST_CASE("a transient that nothing reads takes its pass with it, and the pass that only fed that one") {
    Frame f;
    const FgTexture out = f.graph.import("out", f.target, &f.state);
    const FgTexture a = f.graph.create("a", desc()), b = f.graph.create("b", desc()), c = f.graph.create("c", desc());
    f.graph.raster("feeds b", draws(1)).color(a, FgLoad::Clear);
    f.graph.raster("unread", draws(2)).color(b, FgLoad::Clear).read(a);
    f.graph.raster("kept: import", draws(3)).color(out, FgLoad::Clear);
    f.graph.raw("kept: side effect", draws(4)).sideEffect();
    f.graph.raster("side effect feeds nothing", draws(5)).color(c, FgLoad::Clear).sideEffect();
    CHECK(f.run() == Log{"barrier target: Undefined -> RenderTarget", "begin color target Clear Store (0,0,0,0)", "draw 3", "end",
                         "draw 4", "barrier c: Undefined -> RenderTarget", "begin color c Clear DontCare (0,0,0,0)", "draw 5",
                         "end"});
    CHECK(f.graph.stats().passes == 3);
    CHECK(f.graph.stats().culled == 2);
    CHECK(f.graph.stats().transients == 1); // a and b were never created
    CHECK(f.device.created == 2);
}

TEST_CASE("a pass whose output is cleared before it is read is culled; one whose output is loaded is not") {
    for (const FgLoad load : {FgLoad::Clear, FgLoad::Load}) {
        Frame f;
        const FgTexture out = f.graph.import("out", f.target, &f.state);
        const FgTexture a = f.graph.create("a", desc());
        f.graph.raster("first", draws(1)).color(a, FgLoad::Clear);
        f.graph.raster("second", draws(2)).color(a, load);
        f.graph.raster("reader", draws(3)).color(out, FgLoad::Clear).read(a);
        const Log log = f.run();
        CHECK(f.graph.stats().culled == (load == FgLoad::Clear ? 1 : 0));
        // Color then Color: no barrier between them.
        CHECK(std::count(log.begin(), log.end(), "barrier a: Undefined -> RenderTarget") == 1);
        CHECK(f.graph.stats().barriers == 3);
    }
}

TEST_CASE("depth is stored only for a later pass") {
    for (const bool reader : {false, true}) {
        Frame f;
        const FgTexture out = f.graph.import("out", f.target, &f.state);
        const FgTexture depth = f.graph.create("depth", desc(Format::D32_FLOAT));
        f.graph.raster("main", draws(1)).color(out, FgLoad::Clear).depth(depth, FgLoad::Clear, 0.25f);
        if (reader) {
            f.graph.raster("rest", draws(2)).color(out, FgLoad::Load).depth(depth, FgLoad::Load);
        }
        const Log log = f.run();
        REQUIRE(log.size() >= 2);
        CHECK(log[0] == "barrier target: Undefined -> RenderTarget, depth: Undefined -> DepthWrite");
        CHECK(log[1] == std::string("begin color target Clear Store (0,0,0,0) depth depth Clear ") +
                            (reader ? "Store (0.25)" : "DontCare (0.25)"));
        if (reader) {
            CHECK(log[4] == "begin color target Load Store depth depth Load DontCare");
            CHECK(log.size() == 7); // no barrier between the two
        }
    }
}

TEST_CASE("an imported texture: its state is read and written back; finalState is the last barrier") {
    Frame f;
    f.state = ResourceState::CopySrc;
    const FgTexture out = f.graph.import("out", f.target, &f.state, ResourceState::Present, {640, 480});
    FgSize size;
    f.graph.raster("draw", [&](FgContext& c) -> Result<void> {
                size = c.size(out);
                CHECK(c.texture(out) == f.target);
                CHECK(f.state == ResourceState::RenderTarget); // what the pass finds
                return {};
            })
        .color(out, FgLoad::Clear);
    CHECK(f.run() == Log{"barrier target: CopySrc -> RenderTarget", "begin color target Clear Store (0,0,0,0)", "end",
                         "barrier target: RenderTarget -> Present"});
    CHECK(size.width == 640);
    CHECK(size.height == 480);
    CHECK(f.state == ResourceState::Present);
    CHECK(f.graph.stats().barriers == 2);
    // The graph is empty after execute(): nothing runs again. An import that no pass uses still ends in finalState.
    CHECK(f.run().empty());
    (void)f.graph.import("out", f.target, &f.state, ResourceState::CopySrc);
    CHECK(f.run() == Log{"barrier target: Present -> CopySrc"});
    (void)f.graph.import("out", f.target, &f.state, ResourceState::CopySrc);
    CHECK(f.run().empty());
}

TEST_CASE("raw passes: use() sets the state the pass finds, leaves() the one the next pass sees") {
    Frame f;
    const FgTexture out = f.graph.import("out", f.target, &f.state);
    const FgTexture chain = f.graph.create("chain", desc());
    f.graph.raster("level 0", draws(1)).color(chain, FgLoad::Clear);
    f.graph.raw("mips", [&](FgContext& c) -> Result<void> {
                c.cmd().generateMips(c.texture(chain));
                CHECK(c.size(chain).width == 64);
                CHECK(c.size(chain).height == 32);
                return {};
            })
        .use(chain, FgAccess::Color)
        .leaves(chain, ResourceState::ShaderRead);
    f.graph.raster("reader", draws(2)).color(out, FgLoad::Clear).read(chain);
    f.graph.raw("copy", draws(3)).use(out, FgAccess::CopySrc).use(chain, FgAccess::CopyDst).sideEffect();
    CHECK(f.run() ==
          Log{"barrier chain: Undefined -> RenderTarget", "begin color chain Clear Store (0,0,0,0)", "draw 1", "end", "mips chain",
              "barrier target: Undefined -> RenderTarget", "begin color target Clear Store (0,0,0,0)", "draw 2", "end",
              "barrier target: RenderTarget -> CopySrc, chain: ShaderRead -> CopyDst", "draw 3"});
}

TEST_CASE("leaves() of a pass that failed: the texture is still in the state the pass found") {
    Frame f;
    const FgTexture out = f.graph.import("out", f.target, &f.state);
    f.graph.raw("mips", [](FgContext&) -> Result<void> { return std::unexpected(Error{5, "lost"}); })
        .use(out, FgAccess::Color)
        .leaves(out, ResourceState::ShaderRead);
    CHECK(f.fail().exitCode == 5);
    CHECK(f.device.log == Log{"barrier target: Undefined -> RenderTarget"});
    CHECK(f.state == ResourceState::RenderTarget);
}

TEST_CASE("the first use of a frame waits for the last frame's writes, also without a state change") {
    Frame f;
    for (int i = 0; i < 2; ++i) {
        CAPTURE(i);
        const FgTexture out = f.graph.import("out", f.target, &f.state, ResourceState::CopySrc);
        const FgTexture depth = f.graph.create("depth", desc(Format::D32_FLOAT));
        f.graph.raster("main", draws(1)).color(out, FgLoad::Clear).depth(depth, FgLoad::Clear);
        CHECK(f.run().front() ==
              (i == 0 ? "barrier target: Undefined -> RenderTarget, depth: Undefined -> DepthWrite"
                      : "barrier target: CopySrc -> RenderTarget, depth: DepthWrite -> DepthWrite"));
    }
}

TEST_CASE("the pool: reuse by description, 8 idle frames, clear") {
    eng::test::FakeDevice device;
    {
        TransientPool pool(device);
        TextureDesc d = desc();
        d.debugName = "one";
        const TextureHandle a = *pool.acquire(d);
        d.debugName = "two"; // the name is no part of the description
        const TextureHandle b = *pool.acquire(d);
        CHECK(a != b); // both are live
        const TextureHandle wide = *pool.acquire(desc(Format::RGBA16_FLOAT, 128));
        const TextureHandle other = *pool.acquire(desc(Format::RGBA8_UNORM));
        CHECK(wide != a);
        CHECK(other != a);
        CHECK(pool.textureCount() == 4);
        pool.endFrame();
        CHECK(*pool.acquire(d) == a);
        pool.endFrame();
        for (int i = 0; i < 6; ++i) { // b, wide, other: idle for frames 2..8
            CHECK(*pool.acquire(d) == a);
            pool.endFrame();
            CHECK(pool.textureCount() == 4);
        }
        CHECK(*pool.acquire(d) == a);
        pool.endFrame();
        CHECK(pool.textureCount() == 1);
        CHECK(device.textures.size() == 1);
        pool.clear();
        CHECK(pool.textureCount() == 0);
        CHECK(device.textures.empty());
        (void)*pool.acquire(d);
        CHECK(device.textures.size() == 1);
        device.failTextures = true;
        CHECK(pool.acquire(desc(Format::RGBA8_UNORM)).error().exitCode == 5);
    }
    CHECK(device.textures.empty()); // the destructor
}

TEST_CASE("declaration errors: nothing is recorded, the states stay") {
    Frame f;
    const auto expect = [&](std::initializer_list<const char*> words) {
        const Error e = f.fail();
        CHECK(e.exitCode == 4);
        for (const char* w : words) {
            CHECK_MESSAGE(e.message.find(w) != std::string::npos, e.message);
        }
        CHECK(f.device.log.empty());
        CHECK(f.state == ResourceState::Undefined);
        CHECK(f.run().empty()); // the graph is empty and usable again
    };
    FgTexture out = f.graph.import("out", f.target, &f.state);
    FgTexture t = f.graph.create("layer", desc());
    f.graph.raster("reader", draws(1)).color(out, FgLoad::Clear).read(t);
    expect({"'reader'", "'layer'", "no pass wrote"});

    out = f.graph.import("out", f.target, &f.state);
    t = f.graph.create("layer", desc());
    f.graph.raster("loader", draws(1)).color(t, FgLoad::Load).sideEffect();
    expect({"'loader'", "'layer'", "no pass wrote"});

    out = f.graph.import("out", f.target, &f.state);
    f.graph.raster("feedback", draws(1)).color(out, FgLoad::Clear).read(out);
    expect({"'feedback'", "'out'", "attachment and input"});

    f.graph.raster("nothing", draws(1)).color(FgTexture{}, FgLoad::Clear);
    expect({"'nothing'", "null texture"});

    f.graph.raster("empty", draws(1)).sideEffect();
    expect({"'empty'", "no attachment"});

    out = f.graph.import("out", f.target, &f.state);
    f.graph.raw("leaver", draws(1)).leaves(out, ResourceState::ShaderRead);
    expect({"'leaver'", "'out'", "use()"});
}

TEST_CASE("an error of a pass ends its render pass, stops the graph and is returned; the states are what was recorded") {
    Frame f;
    auto owned = std::make_shared<int>(0);
    const std::weak_ptr<int> alive = owned;
    const FgTexture out = f.graph.import("out", f.target, &f.state, ResourceState::Present);
    f.graph.raster("ok", draws(1)).color(out, FgLoad::Clear);
    f.graph.raster("bad", [owned](FgContext&) -> Result<void> { return std::unexpected(Error{5, "lost"}); })
        .color(out, FgLoad::Load);
    f.graph.raster("never", draws(3)).color(out, FgLoad::Load);
    owned.reset();
    const Error e = f.fail();
    CHECK(e.exitCode == 5);
    CHECK(e.message == "lost");
    CHECK(f.device.log == Log{"barrier target: Undefined -> RenderTarget", "begin color target Clear Store (0,0,0,0)", "draw 1",
                              "end", "begin color target Load Store", "end"});
    CHECK(f.state == ResourceState::RenderTarget); // no final barrier: the owner decides
    CHECK(alive.expired());                        // the callbacks are gone when execute() returns

    // A texture that cannot be created: before the first command.
    f.device.failTextures = true;
    const FgTexture t = f.graph.create("t", desc());
    f.graph.raster("draw", draws(1)).color(t, FgLoad::Clear).sideEffect();
    CHECK(f.fail().exitCode == 5);
    CHECK(f.device.log.empty());
}

} // TEST_SUITE
