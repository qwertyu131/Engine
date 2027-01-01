#pragma once
// The rules for sample counts that every backend shares (plan F11 Task 11): the checks of createTexture and
// createGraphicsPipeline, and what a command list may draw.
#include "Rhi.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace eng::rhi {

// Formats that every API can draw into with several samples and resolve: no integer, 32-bit float or compressed colour.
bool multisampleFormat(Format f);

// The sample counts of `f` on a device with these DeviceCaps::msaaSampleCounts, in the same form: bit n = 2^n samples. The
// value of that bit is 2^n as well, so the mask is the sum of the counts. One sample is always there.
inline uint32_t formatSampleCounts(uint32_t deviceCounts, Format f) {
    return 1u | (multisampleFormat(f) ? deviceCounts : 0u);
}

// Error{2} "<what>: <count> samples, possible are 1, 4".
Result<void> checkSampleCount(uint32_t count, uint32_t possible, std::string_view what);

// desc.sampleCount, and with several samples the rest of the description. `possible` = the counts of desc.format.
Result<void> checkTextureSamples(const TextureDesc& desc, bool initialData, uint32_t possible, std::string_view backend);

// desc.sampleCount against the counts of every attachment format.
Result<void> checkPipelineSamples(const GraphicsPipelineDesc& desc, const std::function<uint32_t(Format)>& possible,
                                  std::string_view backend);

// readback() of a texture with several samples.
Error multisampleReadback(std::string_view backend);

// What PassSamples needs to know of an attachment.
struct AttachmentSamples {
    const TextureDesc* desc = nullptr; // null: unknown handle, which the backend reports itself
    bool swapchain = false;
};

// One per command list: whether the attachments of a render pass, and the pipelines that draw into them, fit together. A wrong
// sample count is undefined behaviour in Vulkan and a dropped draw in D3D, so the backend skips what these functions refuse
// and returns take() at the end of the frame.
class PassSamples {
public:
    using Lookup = std::function<AttachmentSamples(TextureHandle)>;

    // False: do not open the native render pass.
    bool begin(const RenderPassDesc& desc, const Lookup& lookup, std::string_view backend);
    // False: do not draw. Outside a render pass it is true, because that is an error the backend reports.
    bool draw(uint32_t pipelineSamples, std::string_view pipelineName, std::string_view backend);
    void end() { state_ = State::Closed; }
    // True between begin() and end() of a pass that begin() refused.
    bool refused() const { return state_ == State::Refused; }
    // The first error since the last call.
    std::optional<Error> take();

private:
    enum class State : uint8_t { Closed, Open, Refused };

    bool refuse(std::string message);

    State state_ = State::Closed;
    uint32_t samples_ = 1;
    std::optional<Error> error_;
};

} // namespace eng::rhi
