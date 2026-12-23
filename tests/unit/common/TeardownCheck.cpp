#include "TeardownCheck.h"

#if defined(ENG_RHI_HAS_D3D12)
#include "rhi/d3d12/D3D12Teardown.h"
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

} // namespace eng::test
