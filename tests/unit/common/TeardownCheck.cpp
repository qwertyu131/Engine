#include "TeardownCheck.h"

#if defined(ENG_RHI_HAS_D3D12)
#include "rhi/d3d12/D3D12Teardown.h"
#endif
#if defined(ENG_RHI_HAS_METAL)
#include "MetalValidation.h"
#endif

namespace eng::test {

LiveObjects liveObjects() {
#if defined(ENG_RHI_HAS_D3D12)
    const rhi::d3d12::TeardownReport r = rhi::d3d12::lastTeardown();
    return {r.totalLiveObjects, r.firstOfAll};
#else
    return {};
#endif
}

void prepareDevice() {
#if defined(ENG_RHI_HAS_METAL)
    app::prepareMetalValidation(true);
#endif
}

} // namespace eng::test
