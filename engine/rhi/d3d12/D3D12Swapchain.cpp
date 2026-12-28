// D3D12 swapchain (plan F7 Task 6): DXGI flip model (DXGI_SWAP_EFFECT_FLIP_DISCARD) on the direct queue.
//   - buffers are UNORM (the flip model rejects sRGB buffer formats); an sRGB format gets an sRGB RTV;
//   - vsync on: Present(1, 0); off: Present(0, DXGI_PRESENT_ALLOW_TEARING) when the factory supports tearing
//     (DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING is then set on create and on every ResizeBuffers);
//   - ResizeBuffers and the release run after the GPU is idle and every reference to a back buffer is gone. A present is
//     queued after the frame's fence signal, so "idle" signals the fence once more (waitIdle).
#include "D3D12Common.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <algorithm>
#include <string>

namespace eng::rhi::d3d12 {

namespace {

DXGI_FORMAT bufferFormat(Format f) {
    switch (f) {
    case Format::BGRA8_SRGB:
    case Format::BGRA8_UNORM: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case Format::RGBA8_SRGB:
    case Format::RGBA8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

} // namespace

Error D3D12Device::presentError(const char* what, HRESULT hr) {
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        drainMessages();
        if (!removed()) { // DXGI knows it first
            deviceLost_ = true;
            removedReason_ = hr;
            ENG_LOG_ERROR("d3d12: {}: device removed ({})", what, hrString(hr));
        }
        return removedError();
    }
    return hrError(what, hr);
}

Result<void> D3D12Device::waitIdle() {
    const uint64_t serial = nextSerial_++;
    if (const HRESULT hr = queue_->Signal(fence_.Get(), serial); FAILED(hr)) {
        return std::unexpected(hrError("ID3D12CommandQueue::Signal", hr));
    }
    if (auto r = waitSerial(serial); !r) {
        return r;
    }
    runDeferred(false);
    return {};
}

Result<void> D3D12Device::wrapBackBuffers(Swapchain& sc) {
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sc.swapchain->GetDesc1(&sd);
    for (UINT i = 0; i < sd.BufferCount; ++i) {
        Texture t;
        if (const HRESULT hr = sc.swapchain->GetBuffer(i, IID_PPV_ARGS(&t.backBuffer)); FAILED(hr)) {
            return std::unexpected(presentError("IDXGISwapChain::GetBuffer", hr));
        }
        t.resource = t.backBuffer.Get();
        t.desc.width = sc.desc.width;
        t.desc.height = sc.desc.height;
        t.desc.format = sc.desc.format;
        t.desc.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        t.desc.debugName = "swapchain back buffer";
        t.format = toDxgiFormat(sc.desc.format); // view format (sRGB for an sRGB swapchain)
        t.states = {D3D12_RESOURCE_STATE_PRESENT};
        if (auto r = createViews(t); !r) {
            destroyViews(t);
            return r;
        }
        sc.images.push_back(TextureHandle{textures_.add(std::move(t))});
    }
    return {};
}

void D3D12Device::releaseBackBuffers(Swapchain& sc) {
    for (const TextureHandle h : sc.images) {
        if (auto t = textures_.remove(h.id)) {
            destroyViews(*t);
        }
    }
    sc.images.clear();
}

Result<SwapchainHandle> D3D12Device::createSwapchain(const SwapchainDesc& desc) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    if (auto win32 = dxgi::requireWin32Window(desc, "d3d12"); !win32) {
        return std::unexpected(win32.error());
    }
    if (!desc.nativeWindow) {
        return std::unexpected(Error{kExitUsage, "d3d12: createSwapchain without a native window"});
    }
    const DXGI_FORMAT fmt = bufferFormat(desc.format);
    if (fmt == DXGI_FORMAT_UNKNOWN) {
        return std::unexpected(Error{kExitUsage, std::string("d3d12: swapchain format ") + toString(desc.format) +
                                                     " not supported (RGBA8 / BGRA8 UNORM or SRGB)"});
    }
    Swapchain sc;
    sc.desc = desc;
    BOOL tearing = FALSE;
    sc.tearing = SUCCEEDED(factory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing))) &&
                 tearing != FALSE;
    sc.flags = sc.tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
    // A zero-size window (minimised) still gets a swapchain: DXGI takes the size from the window. The RHI reports no image
    // until a resize to a non-zero size.
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = desc.width;
    sd.Height = desc.height;
    sd.Format = fmt;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = std::clamp<UINT>(desc.imageCount, 2u, DXGI_MAX_SWAP_CHAIN_BUFFERS);
    sd.Scaling = DXGI_SCALING_STRETCH;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    sd.Flags = sc.flags;
    const HWND hwnd = static_cast<HWND>(desc.nativeWindow);
    ComPtr<IDXGISwapChain1> sc1;
    if (const HRESULT hr = factory_->CreateSwapChainForHwnd(queue_.Get(), hwnd, &sd, nullptr, nullptr, &sc1); FAILED(hr)) {
        return std::unexpected(presentError("CreateSwapChainForHwnd", hr));
    }
    if (const HRESULT hr = sc1.As(&sc.swapchain); FAILED(hr)) {
        return std::unexpected(hrError("QueryInterface(IDXGISwapChain3)", hr));
    }
    factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    if (desc.width > 0 && desc.height > 0) {
        if (auto r = wrapBackBuffers(sc); !r) {
            releaseBackBuffers(sc);
            return std::unexpected(r.error());
        }
    } else {
        sc.desc.width = sc.desc.height = 0;
    }
    ENG_LOG_INFO("d3d12: swapchain {}x{}, {} buffers, {}, FLIP_DISCARD, tearing {}", sc.desc.width, sc.desc.height,
                 sd.BufferCount, toString(desc.format), sc.tearing ? "supported" : "not supported");
    drainMessages();
    if (validationErrors_ > 0) {
        releaseBackBuffers(sc);
        return std::unexpected(validationError());
    }
    return SwapchainHandle{swapchains_.add(std::move(sc))};
}

Result<TextureHandle> D3D12Device::acquireNextImage(SwapchainHandle handle) {
    ENG_ASSERT_MSG(recording_, "acquireNextImage outside beginFrame / present");
    if (removed()) {
        return std::unexpected(removedError());
    }
    Swapchain* sc = swapchains_.get(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "d3d12: acquireNextImage with an invalid swapchain"});
    }
    if (sc->images.empty()) {
        return TextureHandle{}; // size 0
    }
    return sc->images[sc->swapchain->GetCurrentBackBufferIndex()]; // changes with Present only
}

Result<void> D3D12Device::resizeSwapchain(SwapchainHandle handle, uint32_t width, uint32_t height) {
    ENG_ASSERT_MSG(!recording_, "resizeSwapchain inside a frame");
    if (removed()) {
        return std::unexpected(removedError());
    }
    Swapchain* sc = swapchains_.get(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "d3d12: resizeSwapchain with an invalid swapchain"});
    }
    if (width == 0 || height == 0) {
        return {}; // minimised: nothing to do, rendering skips
    }
    if (!sc->images.empty() && sc->desc.width == width && sc->desc.height == height) {
        return {};
    }
    if (auto r = waitIdle(); !r) {
        return r;
    }
    releaseBackBuffers(*sc);
    if (const HRESULT hr = sc->swapchain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, sc->flags); FAILED(hr)) {
        return std::unexpected(presentError("ResizeBuffers", hr));
    }
    sc->desc.width = width;
    sc->desc.height = height;
    if (auto r = wrapBackBuffers(*sc); !r) {
        releaseBackBuffers(*sc);
        return r;
    }
    drainMessages();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    return {};
}

Result<void> D3D12Device::setSwapchainVsync(SwapchainHandle handle, bool vsync) {
    Swapchain* sc = swapchains_.get(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "d3d12: setSwapchainVsync with an invalid swapchain"});
    }
    sc->desc.vsync = vsync; // applied by the next Present
    return {};
}

Result<void> D3D12Device::present(SwapchainHandle handle) {
    if (removed()) {
        recording_ = false;
        drainMessages();
        return std::unexpected(removedError());
    }
    if (!recording_) {
        return std::unexpected(Error{kExitUsage, "d3d12: present without beginFrame"});
    }
    Swapchain* sc = swapchains_.get(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "d3d12: present with an invalid swapchain"});
    }
    if (auto r = submitFrame(); !r) {
        return r;
    }
    if (!sc->images.empty()) {
        Texture* t = textures_.get(sc->images[sc->swapchain->GetCurrentBackBufferIndex()].id);
        const UINT interval = sc->desc.vsync ? 1u : 0u;
        const UINT flags = !sc->desc.vsync && sc->tearing ? DXGI_PRESENT_ALLOW_TEARING : 0u;
        if (const HRESULT hr = sc->swapchain->Present(interval, flags); FAILED(hr)) {
            return std::unexpected(presentError("Present", hr));
        }
        if (t) {
            t->written = false; // FLIP_DISCARD: the contents are gone
        }
    }
    drainMessages();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    return {};
}

void D3D12Device::destroySwapchain(Swapchain& sc) {
    ENG_ASSERT_MSG(!recording_, "destroy of a swapchain inside a frame");
    if (!removed()) {
        (void)waitIdle(); // rare (the window goes away): simplest correct teardown
    }
    releaseBackBuffers(sc);
    sc.swapchain.Reset();
}

} // namespace eng::rhi::d3d12
