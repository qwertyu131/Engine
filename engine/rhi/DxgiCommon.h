#pragma once
// Shared by the D3D11 and D3D12 backends (plan F7 Task 2): DXGI format mapping and HRESULT / string helpers.
#include "Types.h"

#include <dxgiformat.h>

#include <string>

namespace eng::rhi::dxgi {

DXGI_FORMAT toDxgiFormat(Format f); // DXGI_FORMAT_UNKNOWN for formats without one (ETC2 / ASTC)
std::string hrString(long hr);      // "HRESULT 0x887A0005"
std::string narrow(const wchar_t* w); // UTF-8

} // namespace eng::rhi::dxgi
