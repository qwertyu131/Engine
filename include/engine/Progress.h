#pragma once
// How far a long call is (RendererDesc::onProgress).
#include <cstdint>
#include <functional>

namespace eng {

struct LoadProgress {
    enum class Stage : uint8_t { // in the order of a load; a new one may be added
        Images,      // the image files of the asset are read and decoded
        Geometry,    // its primitives are read
        Textures,    // mips and upload of the images
        Environment, // the filtering of the environment; `total` is 100
        Programs,    // the shader programs of a frame are linked, those of draws only
    };
    Stage stage = Stage::Images;
    uint32_t done = 0;  // the first report of a stage has 0, the last one `total`; a stage that fails has no last one
    uint32_t total = 0; // never 0
};

using ProgressCallback = std::function<void(const LoadProgress&)>;

} // namespace eng
