// The CPU image based lighting does not depend on the number of threads (plan F10 Task 11): the web build has one.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "renderer/Ibl.h"

#include <doctest/doctest.h>

#include <vector>

using namespace eng::renderer;

namespace {

// Everything that the CPU path computes for one environment.
std::vector<std::vector<float>> build(uint32_t threads) {
    ibl::Panorama pano;
    pano.width = 32;
    pano.height = 16;
    for (uint32_t i = 0; i < pano.width * pano.height * 3; ++i) {
        pano.rgb.push_back(static_cast<float>((i * 7919u) % 1000u) / 250.0f);
    }
    ibl::Params p;
    p.textureSize = 32;
    p.ggxSampleCount = 32;
    p.lambertianSampleCount = 64;
    p.lutResolution = 32;
    p.lutSampleCount = 32;
    p.threads = threads;
    const ibl::Cube source = ibl::panoramaToCube(pano, p.textureSize, threads);
    std::vector<std::vector<float>> all = source.levels;
    for (const ibl::Cube& c : {ibl::cubeMapToLambertian(source, p), ibl::cubeMapToGGX(source, p), ibl::cubeMapToSheen(source, p)}) {
        all.insert(all.end(), c.levels.begin(), c.levels.end());
    }
    all.push_back(ibl::sampleGGXLut(p));
    all.push_back(ibl::sampleCharlieLut(p));
    return all;
}

} // namespace

TEST_CASE("CPU IBL gives the same bytes with 1 thread and with n") {
    const auto one = build(1);
    CHECK(one[0].size() == 6u * 32u * 32u * 4u);
    CHECK(one[0] != std::vector<float>(one[0].size(), one[0][0]));
    CHECK(one == build(8));
    CHECK(one == build(0));
}
