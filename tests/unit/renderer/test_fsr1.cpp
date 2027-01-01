// FSR1 (plan F9 Task 4; engine/renderer/Fsr1.h).
//
//   renderer_fsr1_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12|metal|webgpu|gles-es300|gles-es320 [doctest options]
//                                                                (ctest unit.renderer.fsr1.<backend>)
//
// The pass is run directly: nothing in the renderer uses it before Task 8. The pattern with its truth and rms() come from the
// harness of the upscalers.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "../upscale/UpscaleHarness.h"
#include "RendererTestMain.h"
#include "renderer/Fsr1.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <random>

using namespace facade_test;
using namespace eng::renderer;
namespace rhi = eng::rhi;
namespace up = eng::upscale;
using up::test::ImageF;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_fsr1_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal", "webgpu", "gles-es300", "gles-es320"}, g_desc);
}

namespace {

using Rgba = std::array<float, 4>;

float fromHalf(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(float(1024 + m), e - 25);
    return h & 0x8000 ? -v : v;
}

// Rounded to the precision of RGBA16_FLOAT, the format of the renderer. EASU divides a difference of neighbours by the largest
// one: where both should be 0, the noise in the last bits of a 32-bit float would choose the shape of the filter.
std::vector<Rgba> halfPrecision(std::vector<Rgba> texels) {
    for (Rgba& t : texels) {
        for (float& v : t) {
            v = std::isfinite(v) ? std::bit_cast<float>((std::bit_cast<uint32_t>(v) + 0x1000u) & 0xffffe000u) : v;
        }
    }
    return texels;
}

ImageF image(FgSize size, const std::function<Rgba(uint32_t, uint32_t)>& at) {
    ImageF i{size.width, size.height, {}};
    i.pixels.reserve(size_t(size.width) * size.height);
    for (uint32_t y = 0; y < size.height; ++y) {
        for (uint32_t x = 0; x < size.width; ++x) {
            i.pixels.push_back(at(x, y));
        }
    }
    return i;
}
ImageF constant(FgSize size, const Rgba& c) {
    return image(size, [&](uint32_t, uint32_t) { return c; });
}

struct Bench {
    std::unique_ptr<rhi::IDevice> d;
    std::unique_ptr<TransientPool> pool;
    std::unique_ptr<Fsr1Pass> fsr1;
    std::unique_ptr<PostPass> scaler; // upscale.hlsl
    uint32_t passes = 0; // of the last run, without the copy at its end

    Bench() {
        rhi::DeviceDesc dd;
        dd.backend = g_desc.backend;
        dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
        dd.glesVersionCap = g_desc.glesVersionCap;
        auto dev = rhi::createDevice(dd);
        REQUIRE(dev.has_value());
        d = std::move(*dev);
        pool = std::make_unique<TransientPool>(*d);
        auto p = Fsr1Pass::create(*d, u8(ENG_TEST_SHADER_LIB_DIR));
        REQUIRE_MESSAGE(p.has_value(), (p ? std::string() : p.error().message));
        fsr1 = std::move(*p);
        scaler = std::make_unique<PostPass>(*d);
        REQUIRE(scaler->load(u8(ENG_TEST_SHADER_LIB_DIR), "upscale").has_value());
    }
    ~Bench() {
        fsr1.reset();
        scaler.reset();
        pool.reset();
        REQUIRE(d->submitAndWait().has_value());
        CHECK(d->validationErrorCount() == 0);
    }

    using Add = std::function<eng::Result<FgTexture>(FrameGraph&, FgTexture)>;
    // The picture through the passes of `add`, whose result has the size `output`.
    ImageF run(const ImageF& in, FgSize output, const Add& add) {
        rhi::TextureDesc td = postTexture({in.width, in.height}, rhi::Format::RGBA32_FLOAT);
        td.usage = rhi::TextureUsage::Sampled;
        const std::vector<Rgba> texels = halfPrecision(in.pixels);
        const rhi::SubresourceData data{std::as_bytes(std::span(texels)), 0};
        auto source = d->createTexture(td, {&data, 1});
        REQUIRE_MESSAGE(source.has_value(), (source ? std::string() : source.error().message));
        td = postTexture(output, rhi::Format::RGBA16_FLOAT);
        td.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc;
        auto target = d->createTexture(td);
        REQUIRE(target.has_value());
        rhi::ResourceState sourceState = rhi::ResourceState::ShaderRead, targetState = rhi::ResourceState::Undefined;

        rhi::ICommandList& cmd = d->beginFrame();
        FrameGraph graph(*d, *pool);
        auto scaled = add(graph, graph.import("picture", *source, &sourceState, std::nullopt, {in.width, in.height}));
        REQUIRE_MESSAGE(scaled.has_value(), (scaled ? std::string() : scaled.error().message));
        const FgTexture out = graph.import("target", *target, &targetState, rhi::ResourceState::CopySrc, output);
        REQUIRE(addScaler(graph, *scaled, output, out, output, 3).has_value()); // a copy
        const eng::Result<void> r = graph.execute(cmd);
        passes = graph.stats().passes - 1;
        pool->endFrame();
        REQUIRE(d->submitAndWait().has_value());
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        auto bytes = d->readbackSubresource(*target, 0, 0);
        REQUIRE(bytes.has_value());
        std::vector<uint16_t> halves(bytes->size() / 2);
        std::memcpy(halves.data(), bytes->data(), bytes->size());
        d->destroy(*source);
        d->destroy(*target);
        return image(output, [&](uint32_t x, uint32_t y) {
            const uint16_t* h = &halves[(size_t(y) * output.width + x) * 4];
            return Rgba{fromHalf(h[0]), fromHalf(h[1]), fromHalf(h[2]), fromHalf(h[3])};
        });
    }
    ImageF upscale(const ImageF& in, FgSize output, float sharpness, float exposure = 1.0f) {
        return run(in, output, [&](FrameGraph& g, FgTexture c) {
            return fsr1->addPasses(g, c, {in.width, in.height}, output, exposure, sharpness);
        });
    }
    ImageF catmullRom(const ImageF& in, FgSize output) {
        return run(in, output, [&](FrameGraph& g, FgTexture c) -> eng::Result<FgTexture> {
            const FgTexture out = g.create("catmull-rom", postTexture(output, rhi::Format::RGBA16_FLOAT));
            auto r = addScaler(g, c, {in.width, in.height}, out, output, 1);
            return r ? eng::Result<FgTexture>(out) : std::unexpected(r.error());
        });
    }
    eng::Result<void> addScaler(FrameGraph& g, FgTexture from, FgSize fromSize, FgTexture to, FgSize toSize, uint32_t mode) {
        const uint32_t cb[8] = {fromSize.width, fromSize.height, toSize.width, toSize.height, mode, 0, 0, 0}; // upscale.hlsl
        return scaler->add(g, "scaler", to, rhi::Format::RGBA16_FLOAT, "Upscale", std::as_bytes(std::span(cb)), {{"sceneColor", from}});
    }
};

double worst(const ImageF& a, const ImageF& b) { // of the colour
    REQUIRE(a.width == b.width);
    REQUIRE(a.height == b.height);
    double w = 0;
    for (size_t i = 0; i < a.pixels.size(); ++i) {
        for (size_t c = 0; c < 3; ++c) {
            const double d = std::abs(double(a.pixels[i][c]) - b.pixels[i][c]);
            w = d <= w ? w : std::isnan(d) ? HUGE_VAL : d;
        }
    }
    return w;
}
bool finite(const ImageF& a) {
    return std::ranges::all_of(a.pixels, [](const Rgba& p) { return std::ranges::all_of(p, [](float v) { return std::isfinite(v); }); });
}

// Colours of 0 .. 1 without order, always the same.
ImageF noise(FgSize size) {
    std::mt19937 g(7);
    return image(size, [&](uint32_t, uint32_t) {
        const auto next = [&] { return float(g() % 1024u) / 1023.0f; };
        const float r = next(), green = next(), b = next();
        return Rgba{r, green, b, 1.0f};
    });
}
ImageF mirrored(const ImageF& a, bool x, bool y) {
    return image({a.width, a.height}, [&](uint32_t i, uint32_t j) { return a.at(x ? a.width - 1 - i : i, y ? a.height - 1 - j : j); });
}

// The pattern of the harness at render size, anti-aliased as TAA leaves it: 8 x 8 samples per render pixel.
ImageF antiAliased(const up::test::Run& r) {
    constexpr uint32_t kGrid = 8;
    const up::Size size = up::renderSize(r.quality, r.output);
    ImageF sum = constant({size.width, size.height}, {});
    for (uint32_t s = 0; s < kGrid * kGrid; ++s) {
        const ImageF one = up::test::sampled(r, 0, size, {(float(s % kGrid) + 0.5f) / kGrid - 0.5f, (float(s / kGrid) + 0.5f) / kGrid - 0.5f});
        for (size_t i = 0; i < sum.pixels.size(); ++i) {
            for (size_t c = 0; c < 4; ++c) {
                sum.pixels[i][c] += one.pixels[i][c] / float(kGrid * kGrid);
            }
        }
    }
    return sum;
}

} // namespace

TEST_SUITE("renderer.fsr1") {

TEST_CASE("fsr1: a constant image stays constant") {
    Bench b;
    for (const auto& [in, out] : {std::pair{FgSize{128, 72}, FgSize{192, 108}}, {FgSize{101, 57}, FgSize{171, 96}}, {FgSize{1, 1}, FgSize{2, 2}}}) {
        for (const float value : {0.18f, 100.0f}) {
            for (const float exposure : {1.0f, 0.25f, 4.0f}) {
                for (const float sharpness : {0.0f, 0.2f, 1.0f}) {
                    CAPTURE(in.width);
                    CAPTURE(value);
                    CAPTURE(exposure);
                    CAPTURE(sharpness);
                    const Rgba c{value, 0.5f * value, 0.0f, 0.5f};
                    const ImageF image = b.upscale(constant(in, c), out, sharpness, exposure);
                    CHECK(worst(image, constant(out, c)) <= 0.01 * 0.5 * value); // relative to the smaller channel
                    CHECK(std::ranges::all_of(image.pixels, [](const Rgba& p) { return std::abs(p[3] - 0.5f) <= 1e-3f; }));
                    CHECK(b.passes == (sharpness > 0.0f ? 2 : 1)); // EASU, RCAS
                }
            }
        }
    }
}

TEST_CASE("fsr1: no ringing") {
    Bench b;
    constexpr FgSize kIn{96, 64}, kOut{144, 96};
    const std::pair<const char*, std::function<bool(uint32_t, uint32_t)>> edges[] = {
        {"vertical", [](uint32_t x, uint32_t) { return x >= 48; }},
        {"horizontal", [](uint32_t, uint32_t y) { return y >= 32; }},
        {"diagonal", [](uint32_t x, uint32_t y) { return x > y; }},
    };
    for (const auto& [name, lit] : edges) {
        CAPTURE(name);
        const ImageF in = image(kIn, [&](uint32_t x, uint32_t y) { const float v = lit(x, y) ? 1.0f : 0.0f; return Rgba{v, v, v, 1}; });
        const ImageF out = b.upscale(in, kOut, 0.0f);
        double most = 0; // outside the range of the four nearest inputs
        for (uint32_t y = 0; y < kOut.height; ++y) {
            for (uint32_t x = 0; x < kOut.width; ++x) {
                const auto first = [](uint32_t i, uint32_t from, uint32_t to) { return int(std::floor((i + 0.5f) * float(from) / float(to) - 0.5f)); };
                const int x0 = first(x, kIn.width, kOut.width), y0 = first(y, kIn.height, kOut.height);
                float lo = 1.0f, hi = 0.0f;
                for (int j = y0; j <= y0 + 1; ++j) {
                    for (int i = x0; i <= x0 + 1; ++i) {
                        const float v = in.at(uint32_t(std::clamp(i, 0, int(kIn.width) - 1)), uint32_t(std::clamp(j, 0, int(kIn.height) - 1)))[0];
                        lo = std::min(lo, v);
                        hi = std::max(hi, v);
                    }
                }
                const float v = out.at(x, y)[0];
                most = std::max({most, double(lo - v), double(v - hi)});
            }
        }
        CHECK(most <= 1.0 / 255.0);
        CHECK(out.at(kOut.width - 2, kOut.height - 2)[0] > 0.99f);
        CHECK(out.at(0, 8)[0] < 0.01f);
    }
}

// The thin lines of the pattern run at 20 degrees to the vertical. The rest of its tiles: horizontal and vertical edges, corners
// of small cells, a gradient, round spots. EASU is farther from the truth than CatmullRom in the small cells, and so on the whole
// pattern: that is reported, not checked.
TEST_CASE("fsr1: a diagonal edge is better than CatmullRom") {
    Bench b;
    for (const up::Quality quality : {up::Quality::Quality, up::Quality::Performance}) { // 1.5x, 2x
        CAPTURE(up::ratio(quality));
        up::test::Run r;
        r.quality = quality;
        r.output = {480, 288};
        const FgSize out{r.output.width, r.output.height};
        const auto compare = [&](const std::string& name, const ImageF& in, const ImageF& truth, const auto& part) {
            const auto error = [&](ImageF scaled) {
                for (uint32_t y = 0; y < out.height; ++y) {
                    for (uint32_t x = 0; x < out.width; ++x) {
                        if (!part(x, y)) {
                            scaled.pixels[size_t(y) * out.width + x] = truth.at(x, y);
                        }
                    }
                }
                return up::test::rms(scaled, truth);
            };
            const double cubic = error(b.catmullRom(in, out));
            const double plain = error(b.upscale(in, out, 0.0f)), sharp = error(b.upscale(in, out, 0.2f));
            MESSAGE(up::ratio(quality) << "x, " << name << ", rms: CatmullRom " << cubic << ", FSR1 " << plain << ", with sharpness 0.2 " << sharp);
            return plain < cubic;
        };
        const auto all = [](uint32_t, uint32_t) { return true; };
        const ImageF truth = up::test::truth(r), in = antiAliased(r);
        CHECK(compare("lines of the pattern", in, truth, [](uint32_t x, uint32_t y) { return x % 96 >= 48 && y % 96 < 48; }));
        (void)compare("whole pattern", in, truth, all);
        for (const double degrees : {10.0, 30.0, 45.0, 60.0}) { // one edge through the centre
            CAPTURE(degrees);
            const double nx = std::sin(degrees * 3.14159265358979 / 180), ny = std::cos(degrees * 3.14159265358979 / 180);
            const auto edge = [&](FgSize size) {
                return image(size, [&](uint32_t x, uint32_t y) {
                    int lit = 0;
                    for (int s = 0; s < 64; ++s) {
                        lit += (((x + (s % 8 + 0.5) / 8) / size.width - 0.5) * out.width * nx +
                                ((y + (s / 8 + 0.5) / 8) / size.height - 0.5) * out.height * ny) > 0;
                    }
                    const float v = 0.1f + 0.8f * float(lit) / 64.0f;
                    return Rgba{v, v, v, 1.0f};
                });
            };
            const up::Size render = up::renderSize(quality, r.output);
            CHECK(compare("one edge", edge({render.width, render.height}), edge(out), all));
        }
    }
}

TEST_CASE("fsr1: sharpness raises the contrast of a line") {
    Bench b;
    const ImageF in = image({96, 64}, [](uint32_t x, uint32_t) { const float v = x == 48 ? 0.6f : 0.2f; return Rgba{v, v, v, 1}; });
    const auto contrast = [&](float sharpness) {
        const ImageF out = b.upscale(in, {144, 96}, sharpness);
        float lo = HUGE_VALF, hi = 0.0f;
        for (uint32_t x = 62; x < 84; ++x) {
            lo = std::min(lo, out.at(x, 48)[0]);
            hi = std::max(hi, out.at(x, 48)[0]);
        }
        return (hi - lo) / (hi + lo);
    };
    const float none = contrast(0.0f), some = contrast(0.2f), full = contrast(1.0f);
    MESSAGE("contrast at sharpness 0: " << none << ", 0.2: " << some << ", 1: " << full);
    CHECK(some > none);
    CHECK(full > some);
}

TEST_CASE("fsr1: mirrored input gives mirrored output") {
    Bench b;
    const ImageF in = noise({96, 64});
    for (const FgSize out : {FgSize{144, 96}, FgSize{192, 128}}) {
        for (const float sharpness : {0.0f, 0.2f}) { // at 1, values up to 14 differ by 2.02/255 of their size
            const ImageF plain = b.upscale(in, out, sharpness);
            for (const auto& [x, y] : {std::pair{true, false}, {false, true}, {true, true}}) {
                CAPTURE(out.width);
                CAPTURE(sharpness);
                CAPTURE(x);
                CAPTURE(y);
                CHECK(worst(mirrored(b.upscale(mirrored(in, x, y), out, sharpness), x, y), plain) <= 2.0 / 255.0);
            }
        }
    }
}

TEST_CASE("fsr1: a very bright pixel does not spread NaN") {
    Bench b;
    const ImageF grey = constant({96, 64}, {0.2f, 0.3f, 0.4f, 1.0f});
    for (const Rgba& bad : {Rgba{65504.0f, 65504.0f, 65504.0f, 1.0f}, Rgba{65504.0f, 0.0f, 0.0f, 1.0f}, Rgba{INFINITY, 1.0f, 1.0f, 1.0f},
                            Rgba{NAN, NAN, NAN, 1.0f}, Rgba{-1.0f, -5.0f, -65504.0f, 1.0f}}) {
        for (const float exposure : {1.0f, 0.0f, 100.0f}) {
            for (const float sharpness : {0.0f, 1.0f}) {
                CAPTURE(bad[0]);
                CAPTURE(exposure);
                CAPTURE(sharpness);
                ImageF in = grey;
                in.pixels[32 * 96 + 48] = bad;
                const ImageF out = b.upscale(in, {192, 128}, sharpness, exposure);
                CHECK(finite(out));
                double away = 0; // the kernel ends two render pixels from the bad one, RCAS adds an output pixel
                for (uint32_t y = 0; y < 128; ++y) {
                    for (uint32_t x = 0; x < 192; ++x) {
                        if (std::abs(int(x) - 96) > 8 || std::abs(int(y) - 64) > 8) {
                            away = std::max(away, std::abs(double(out.at(x, y)[1]) - 0.3));
                        }
                    }
                }
                CHECK(away <= 0.003);
            }
        }
    }
}

// RCAS ends its overshoot at 1, which is infinite here: the limits that it takes from the neighbours have to be enough.
TEST_CASE("fsr1: sharpening does not blow up a bright spot") {
    Bench b;
    for (const float bright : {0.8f, 2.0f, 40.0f, 1000.0f}) {
        for (const uint32_t size : {1u, 2u, 4u}) {
            ImageF in = constant({96, 64}, {0.2f, 0.2f, 0.2f, 1.0f});
            for (uint32_t i = 0; i < size * size; ++i) {
                in.pixels[(32 + i / size) * 96 + 48 + i % size] = {bright, bright, bright, 1.0f};
            }
            const auto peak = [&](float sharpness) {
                const ImageF out = b.upscale(in, {192, 128}, sharpness);
                float most = 0;
                for (const Rgba& p : out.pixels) {
                    most = std::max(most, p[0]);
                }
                return most;
            };
            const float none = peak(0.0f), some = peak(0.2f), full = peak(1.0f);
            MESSAGE("a spot of " << size << " texels with " << bright << ": " << none << " after EASU, " << some
                                 << " at sharpness 0.2, " << full << " at 1");
            CHECK(some <= 1.25f * none);
            CHECK(full <= 4.0f * none);
        }
    }
}

TEST_CASE("fsr1: more than 2x per axis is refused") {
    Bench b;
    FrameGraph graph(*b.d, *b.pool);
    const FgTexture color = graph.create("color", postTexture({100, 50}, rhi::Format::RGBA16_FLOAT));
    CHECK(b.fsr1->addPasses(graph, color, {100, 50}, {200, 100}, 1.0f, 0.2f).has_value());
    CHECK_FALSE(b.fsr1->addPasses(graph, color, {100, 50}, {201, 100}, 1.0f, 0.2f).has_value());
    CHECK_FALSE(b.fsr1->addPasses(graph, color, {100, 50}, {200, 101}, 1.0f, 0.2f).has_value());
    CHECK_FALSE(b.fsr1->addPasses(graph, color, {100, 50}, {99, 50}, 1.0f, 0.2f).has_value());
    CHECK_FALSE(b.fsr1->addPasses(graph, color, {0, 0}, {0, 0}, 1.0f, 0.2f).has_value());
}

} // TEST_SUITE
