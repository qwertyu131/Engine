// DXGI helpers shared by the D3D11 and D3D12 backends (moved from D3D11Device.cpp, plan F7 Task 2).
#include "DxgiCommon.h"

#include <windows.h>

#include <format>

namespace eng::rhi::dxgi {

std::string hrString(long hr) {
    return std::format("HRESULT 0x{:08X}", static_cast<unsigned long>(hr));
}

Result<void> requireWin32Window(const SwapchainDesc& desc, const char* backend) {
    if (desc.windowSystem == WindowSystem::Default || desc.windowSystem == WindowSystem::Win32) {
        return {};
    }
    return std::unexpected(Error{kExitUsage, std::format("{}: createSwapchain needs a Win32 window, got {}", backend,
                                                         toString(desc.windowSystem))});
}

std::string narrow(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) {
        return {};
    }
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

DXGI_FORMAT toDxgiFormat(Format f) {
    switch (f) {
    case Format::Unknown: return DXGI_FORMAT_UNKNOWN;
    case Format::RGBA8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case Format::RGBA8_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case Format::BGRA8_UNORM: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case Format::BGRA8_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case Format::RGBA16_FLOAT: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case Format::RGBA32_FLOAT: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case Format::D32_FLOAT: return DXGI_FORMAT_D32_FLOAT;
    case Format::D24_UNORM_S8_UINT: return DXGI_FORMAT_D24_UNORM_S8_UINT;
    case Format::R32_FLOAT: return DXGI_FORMAT_R32_FLOAT;
    case Format::RG32_FLOAT: return DXGI_FORMAT_R32G32_FLOAT;
    case Format::RGB32_FLOAT: return DXGI_FORMAT_R32G32B32_FLOAT;
    case Format::R32_UINT: return DXGI_FORMAT_R32_UINT;
    case Format::RG32_UINT: return DXGI_FORMAT_R32G32_UINT;
    case Format::RGB32_UINT: return DXGI_FORMAT_R32G32B32_UINT;
    case Format::RGBA32_UINT: return DXGI_FORMAT_R32G32B32A32_UINT;
    case Format::R32_SINT: return DXGI_FORMAT_R32_SINT;
    case Format::RGBA32_SINT: return DXGI_FORMAT_R32G32B32A32_SINT;
    case Format::RGBA16_UINT: return DXGI_FORMAT_R16G16B16A16_UINT;
    case Format::RGBA8_UINT: return DXGI_FORMAT_R8G8B8A8_UINT;
    case Format::BC1_UNORM: return DXGI_FORMAT_BC1_UNORM;
    case Format::BC1_SRGB: return DXGI_FORMAT_BC1_UNORM_SRGB;
    case Format::BC2_UNORM: return DXGI_FORMAT_BC2_UNORM;
    case Format::BC2_SRGB: return DXGI_FORMAT_BC2_UNORM_SRGB;
    case Format::BC3_UNORM: return DXGI_FORMAT_BC3_UNORM;
    case Format::BC3_SRGB: return DXGI_FORMAT_BC3_UNORM_SRGB;
    case Format::BC4_UNORM: return DXGI_FORMAT_BC4_UNORM;
    case Format::BC5_UNORM: return DXGI_FORMAT_BC5_UNORM;
    case Format::BC6H_UFLOAT: return DXGI_FORMAT_BC6H_UF16;
    case Format::BC7_UNORM: return DXGI_FORMAT_BC7_UNORM;
    case Format::BC7_SRGB: return DXGI_FORMAT_BC7_UNORM_SRGB;
    // ETC2 / ASTC are not DXGI formats: the caps report them unsupported and createTexture refuses them.
    case Format::ETC2_RGBA8_UNORM:
    case Format::ETC2_RGBA8_SRGB:
    case Format::ASTC_4x4_UNORM:
    case Format::ASTC_4x4_SRGB: return DXGI_FORMAT_UNKNOWN;
    case Format::R8_UNORM: return DXGI_FORMAT_R8_UNORM;
    case Format::RG16_FLOAT: return DXGI_FORMAT_R16G16_FLOAT;
    }
    return DXGI_FORMAT_UNKNOWN;
}

} // namespace eng::rhi::dxgi
