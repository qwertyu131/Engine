// Plan F7 Task 5: an object that outlives the D3D12 device is a validation message. D3D12 devices are singletons per adapter,
// so a fence created here on the renderer's adapter is a child of the renderer's device.
//
// doctest::skip: ctest unit.renderer.live_object.d3d12 runs the case alone (--no-skip) and expects the process to exit 4
// although the case passes (RendererTestMain.h, teardownExit).
#include "FacadeTestUtil.h"

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

namespace {

using Microsoft::WRL::ComPtr;

std::string narrow(const wchar_t* w) {
    const std::u8string s = std::filesystem::path(w).u8string();
    return std::string(s.begin(), s.end());
}

ComPtr<ID3D12Device> deviceOf(const std::string& adapterName) {
    ComPtr<IDXGIFactory4> factory;
    REQUIRE(SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))));
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 d{};
        REQUIRE(SUCCEEDED(adapter->GetDesc1(&d)));
        if (narrow(d.Description) == adapterName) {
            ComPtr<ID3D12Device> device;
            REQUIRE(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))));
            return device;
        }
    }
    return nullptr;
}

} // namespace

TEST_SUITE("renderer.teardown") {

TEST_CASE("an object that outlives the D3D12 device is exit 4 of finish() and names the object" * doctest::skip()) {
    REQUIRE((facade_test::g_desc.backend == eng::rhi::Backend::D3D12));
    eng::RendererDesc d = facade_test::g_desc;
    auto r = eng::Renderer::create(d);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    ComPtr<ID3D12Fence> leaked;
    {
        const ComPtr<ID3D12Device> device = deviceOf((*r)->caps().adapterName);
        REQUIRE(device);
        REQUIRE(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&leaked))));
    }
    CHECK((*r)->validationErrorCount() == 0);
    const auto f = (*r)->finish();
    REQUIRE_FALSE(f.has_value());
    CHECK(f.error().exitCode == eng::rhi::kExitValidation);
    CHECK_MESSAGE(f.error().message.find("1 live object(s) at device teardown; first: Live ID3D12Fence") != std::string::npos,
                  f.error().message);
    CHECK((*r)->validationErrorCount() == 1);
    // The renderer stays usable for the calls finish() allows, and a second finish() repeats the result.
    CHECK(((*r)->caps().backend == eng::rhi::Backend::D3D12));
    CHECK_FALSE((*r)->finish().has_value());
    CHECK_FALSE((*r)->renderFrame().has_value());
}

} // TEST_SUITE
#endif
