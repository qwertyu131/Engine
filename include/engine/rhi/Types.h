#pragma once
// The public RHI value types (spec 5.3): backend and format ids, the error codes, the native handles. Backend-independent:
// no Vulkan / D3D type appears here. Hosts never create RHI resources; the types for that are internal
// (engine/rhi/RhiTypes.h).
//
// The functions are pure: any thread, no errors. New backends and formats are appended (engine/Version.h: a host must
// handle unknown enumerators).
#include <engine/Result.h>

#include <cstdint>
#include <span>

namespace eng::rhi {

// The numbers were reserved, so that the phases F10 and F13 can run in any order. Nothing may use a Backend as a dense
// index.
//   Backend: GLES = 3, WebGPU = 4 (plan F10), Metal = 5 (plan F13)
//   shader target id (engine/rhi/ShaderLibrary.h ShaderTarget::packId, scripts/pack_shaders.py TARGETS):
//     wgsl = 3, glsl-es300 = 4, glsl-es320 = 5, msl = 6
enum class Backend : uint8_t { Vulkan, D3D11, D3D12, GLES, WebGPU, Metal };

const char* toString(Backend b); // "vulkan" | "d3d11" | "d3d12" | "gles" | "webgpu" | "metal", else "unknown"

// The API that the handles of a native window (NativeWindow, engine/Renderer.h) belong to. Default = the only one that the
// platform had before 1.4 (Win32 on Windows), and the Android one on Android. Platforms with more than one need the exact value.
enum class WindowSystem : uint8_t {
    Default,    // Windows: Win32; the Metal backend: MetalLayer
    Win32,      // handle = HWND
    Xcb,        // display = xcb_connection_t*, handle = xcb_window_t as uintptr_t
    Wayland,    // display = wl_display*, handle = wl_surface*
    MetalLayer, // handle = CAMetalLayer* (phase F13)
    AndroidNative, // handle = ANativeWindow* (phase F11)
};

const char* toString(WindowSystem s); // "default" | "win32" | ... | "metal-layer" | "android"; "unknown" for any other value

enum class Format : uint16_t {
    Unknown,
    // Texture / render-target formats.
    RGBA8_UNORM,
    RGBA8_SRGB,
    BGRA8_UNORM,
    BGRA8_SRGB,
    RGBA16_FLOAT,
    RGBA32_FLOAT,
    D32_FLOAT,
    D24_UNORM_S8_UINT,
    // Vertex formats.
    R32_FLOAT,
    RG32_FLOAT,
    RGB32_FLOAT,
    R32_UINT,
    RG32_UINT,
    RGB32_UINT,
    RGBA32_UINT,
    R32_SINT,
    RGBA32_SINT,
    RGBA16_UINT,
    RGBA8_UINT,
    // Block-compressed texture formats: 4 x 4 texel blocks, sample-only (no render target, no
    // vertex use). BC1..BC7 = DXGI BC* / VK_FORMAT_BC*; ETC2 / ASTC have no DXGI format (Vulkan / mobile, F11).
    BC1_UNORM,
    BC1_SRGB,
    BC2_UNORM,
    BC2_SRGB,
    BC3_UNORM,
    BC3_SRGB,
    BC4_UNORM,
    BC5_UNORM,
    BC6H_UFLOAT,
    BC7_UNORM,
    BC7_SRGB,
    ETC2_RGBA8_UNORM,
    ETC2_RGBA8_SRGB,
    ASTC_4x4_UNORM,
    ASTC_4x4_SRGB,
    // Uncompressed texture / render-target formats, appended (plan F8 Task 1).
    R8_UNORM,
    RG16_FLOAT,
};

const char* toString(Format f); // the enumerator's name; "Unknown" for any other value
// Bytes per texel / vertex element, or per 4 x 4 block of a block-compressed format; 0 for Unknown.
uint32_t formatBytes(Format f);
std::span<const Format> allFormats(); // every Format except Unknown, in declaration order (DeviceCaps table)

// Block layout of a format: compressed formats 4 x 4 texels per `bytes`-byte block, every other format 1 x 1.
struct FormatBlock {
    uint32_t width = 1;
    uint32_t height = 1;
    uint32_t bytes = 0;
};
FormatBlock formatBlock(Format f);
inline bool isCompressed(Format f) {
    return formatBlock(f).width > 1;
}
bool isSrgbFormat(Format f); // the sRGB-encoded formats (RGBA8 / BGRA8 / BC1 / BC2 / BC3 / BC7 / ETC2 / ASTC _SRGB)
// Bytes of one row of texels / blocks of a w x h subresource, and the number of such rows.
inline uint32_t subresourceRowBytes(Format f, uint32_t w) {
    const FormatBlock b = formatBlock(f);
    return (w + b.width - 1) / b.width * b.bytes;
}
inline uint32_t subresourceRows(Format f, uint32_t h) {
    const FormatBlock b = formatBlock(f);
    return (h + b.height - 1) / b.height;
}

// --- errors ---------------------------------------------------------------------------------------

// Error::exitCode: 2 = usage / IO error, 3 = backend not available, 4 = validation error, 5 = device lost / GPU error.
// 0 = success. The engine-wide type (engine/Result.h).
// Using-declarations (not new aliases): eng::rhi::Result and eng::Result name the same template, so code in a namespace
// that sees both (e.g. `using namespace rhi;` inside namespace eng) is not ambiguous.
using ::eng::Error;
using ::eng::Result;

inline constexpr int kExitUsage = 2;
inline constexpr int kExitNoBackend = 3;
inline constexpr int kExitValidation = 4;
inline constexpr int kExitDeviceLost = 5;

// --- native handles -------------------------------------------------------------------------------

// The device and queue of a renderer, for upscalers and other third-party code (Renderer::nativeHandles: lifetime and
// thread). Only the members of `backend` are set, the others are null. Cast each to the type its comment names.
struct NativeHandles {
    Backend backend = Backend::Vulkan;
    // Vulkan: VkInstance, VkPhysicalDevice, VkDevice, VkQueue, queue family index.
    void* vkInstance = nullptr;
    void* vkPhysicalDevice = nullptr;
    void* vkDevice = nullptr;
    void* vkQueue = nullptr;
    uint32_t vkQueueFamily = 0;
    // D3D11: ID3D11Device*, ID3D11DeviceContext* (immediate).
    void* d3d11Device = nullptr;
    void* d3d11Context = nullptr;
    // D3D12: ID3D12Device*, ID3D12CommandQueue* (the direct queue).
    void* d3d12Device = nullptr;
    void* d3d12Queue = nullptr;
    // Metal: id<MTLDevice>, id<MTLCommandQueue> (a __bridge cast; not retained for the caller).
    void* metalDevice = nullptr;
    void* metalQueue = nullptr;
};

} // namespace eng::rhi
