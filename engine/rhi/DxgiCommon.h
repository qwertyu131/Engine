#pragma once
// Shared by the D3D11 and D3D12 backends (plan F7 Task 2): DXGI format mapping and HRESULT / string helpers.
#include "RhiTypes.h"

#include <dxgiformat.h>

#include <string>

namespace eng::rhi::dxgi {

DXGI_FORMAT toDxgiFormat(Format f); // DXGI_FORMAT_UNKNOWN for formats without one (ETC2 / ASTC)
std::string hrString(long hr);      // "HRESULT 0x887A0005"
std::string narrow(const wchar_t* w); // UTF-8
// Error{2, "<backend>: createSwapchain needs a Win32 window, got <system>"} for another window system than Default / Win32.
Result<void> requireWin32Window(const SwapchainDesc& desc, const char* backend);

} // namespace eng::rhi::dxgi
