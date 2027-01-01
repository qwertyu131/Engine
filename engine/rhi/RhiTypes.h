#pragma once
// RHI types of the engine only (plan F2 Task 2; spec §5.3; plan F7 D8): handles, resource, shader, pipeline and bind-group
// descriptions, commands, swapchain. Backend-independent: no Vulkan / D3D type appears here. The value types a host sees are
// in the public header <engine/rhi/Types.h>; no public header includes this one.
//
// Conventions fixed by the RHI (every backend implements them, apps never correct for a backend):
//   - clip space Z in [0, 1];
//   - framebuffer origin top-left, +Y of NDC points up (Vulkan: negative-height viewport,
//     VK_KHR_maintenance1 / core 1.1);
//   - texture UV (0, 0) = first row in memory;
//   - readback images are RGBA8, rows top-down.
#include <engine/rhi/Types.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace eng::rhi {

// --- handles --------------------------------------------------------------------------------------
// 32-bit generational indices: low 20 bits = slot + 1 (0 = null handle), high 12 bits = generation.
// A stale handle (slot reused or destroyed) asserts in the backend.

enum class HandleType : uint8_t { None, Buffer, Texture, Sampler, Shader, Pipeline, BindGroup, Swapchain };

#define ENG_RHI_HANDLE(Name)                                                                                      \
    struct Name {                                                                                                 \
        uint32_t id = 0;                                                                                          \
        explicit operator bool() const { return id != 0; }                                                       \
        friend bool operator==(Name, Name) = default;                                                             \
    }
ENG_RHI_HANDLE(BufferHandle);
ENG_RHI_HANDLE(TextureHandle);
ENG_RHI_HANDLE(SamplerHandle);
ENG_RHI_HANDLE(ShaderHandle);
ENG_RHI_HANDLE(PipelineHandle);
ENG_RHI_HANDLE(BindGroupHandle);
ENG_RHI_HANDLE(SwapchainHandle);
#undef ENG_RHI_HANDLE

// Any handle, for IDevice::destroy.
struct Handle {
    HandleType type = HandleType::None;
    uint32_t id = 0;
    Handle() = default;
    Handle(BufferHandle h) : type(HandleType::Buffer), id(h.id) {}
    Handle(TextureHandle h) : type(HandleType::Texture), id(h.id) {}
    Handle(SamplerHandle h) : type(HandleType::Sampler), id(h.id) {}
    Handle(ShaderHandle h) : type(HandleType::Shader), id(h.id) {}
    Handle(PipelineHandle h) : type(HandleType::Pipeline), id(h.id) {}
    Handle(BindGroupHandle h) : type(HandleType::BindGroup), id(h.id) {}
    Handle(SwapchainHandle h) : type(HandleType::Swapchain), id(h.id) {}
};

// --- resources ------------------------------------------------------------------------------------

enum class BufferUsage : uint32_t {
    None = 0,
    Vertex = 1u << 0,
    Index = 1u << 1,
    Uniform = 1u << 2,
    Storage = 1u << 3,
    CopySrc = 1u << 4,
    CopyDst = 1u << 5,
};
constexpr BufferUsage operator|(BufferUsage a, BufferUsage b) {
    return static_cast<BufferUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}
constexpr bool any(BufferUsage a, BufferUsage b) {
    return (static_cast<uint32_t>(a) & static_cast<uint32_t>(b)) != 0;
}

struct BufferDesc {
    uint64_t size = 0;
    BufferUsage usage = BufferUsage::None;
    bool hostVisible = false; // CPU-writable (mapped); otherwise device-local, initial data via staging
    // Plan F4 Task 3: rewritten per frame with IDevice::updateBuffer (Uniform | Storage | Vertex only; read-only in
    // shaders). Vulkan: one host-visible mapped copy per frame in flight; D3D11: USAGE_DYNAMIC + Map WRITE_DISCARD;
    // D3D12: one mapped upload-heap copy per frame in flight.
    bool dynamic = false;
    std::string debugName;
};

enum class TextureUsage : uint32_t {
    None = 0,
    Sampled = 1u << 0,
    RenderTarget = 1u << 1,
    DepthStencil = 1u << 2,
    Storage = 1u << 3,
    CopySrc = 1u << 4, // readback()
    CopyDst = 1u << 5, // initial data upload
    // Plan F6 Task 7: ICommandList::generateMips fills mips 1..n-1 from mip 0 (needs RenderTarget | Sampled and a
    // format with DeviceCaps FormatCaps::mipGen; createTexture refuses it otherwise).
    GenerateMips = 1u << 6,
};
constexpr TextureUsage operator|(TextureUsage a, TextureUsage b) {
    return static_cast<TextureUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}
constexpr bool any(TextureUsage a, TextureUsage b) {
    return (static_cast<uint32_t>(a) & static_cast<uint32_t>(b)) != 0;
}

struct TextureDesc {
    uint32_t width = 1;
    uint32_t height = 1;
    uint32_t mipLevels = 1;
    uint32_t arrayLayers = 1; // 6 + cube = cubemap
    bool cube = false;
    Format format = Format::RGBA8_UNORM;
    TextureUsage usage = TextureUsage::Sampled;
    std::string debugName;
    // Samples per texel (plan F11 Task 11). More than 1: a render target or depth texture only, with one mip, one layer and no
    // initial data, which a render pass writes and resolves (ColorAttachment::resolve); nothing else can read it. A count that is
    // not in DeviceCaps::msaaSampleCounts, or that the format has not got, is Error{2} and names the possible ones.
    uint32_t sampleCount = 1;
};

// Initial data of one subresource. createTexture takes them in D3D order: index = layer * mipLevels + mip
// (all mips of layer 0, then layer 1, ...); every subresource must be given.
struct SubresourceData {
    std::span<const std::byte> data;
    uint32_t rowPitch = 0; // bytes per row; 0 = tightly packed
};

enum class Filter : uint8_t { Nearest, Linear };
enum class AddressMode : uint8_t { Repeat, ClampToEdge, MirroredRepeat };

inline constexpr float kNoLodClamp = 1000.0f; // SamplerDesc::maxLod: every mip level (= VK_LOD_CLAMP_NONE)

struct SamplerDesc {
    Filter minFilter = Filter::Linear;
    Filter magFilter = Filter::Linear;
    Filter mipFilter = Filter::Linear;
    AddressMode addressU = AddressMode::Repeat;
    AddressMode addressV = AddressMode::Repeat;
    AddressMode addressW = AddressMode::Repeat;
    // Plan F6 Task 2: 1..16; > 1 = anisotropic filtering (D3D11 D3D11_FILTER_ANISOTROPIC, Vulkan anisotropyEnable),
    // clamped to DeviceCaps::maxSamplerAnisotropy (1 there = plain filtering). An anisotropic sampler is linear in
    // min, mag and mip on every backend, whatever the three filters above say: D3D11_FILTER_ANISOTROPIC has no
    // nearest variant, so Vulkan forces LINEAR / LINEAR / LINEAR too (as ANGLE does on D3D11). E.g. glTF LINEAR mag +
    // NEAREST_MIPMAP_LINEAR min, which the Sample-Viewer rule gives anisotropy, samples with a linear min filter.
    uint32_t maxAnisotropy = 1;
    // The largest level of detail sampled. For a sampler without mipmapping (GL_NEAREST / GL_LINEAR minification) use
    // mipFilter Nearest with maxLod 0.25: level 0 only, and minFilter still applies (at 0 every sample would be a
    // magnification; the Vulkan specification gives the same recipe).
    float maxLod = kNoLodClamp;
    // Plan F9 Task 2: added to the level of detail before the clamp, for upscalers (render size below output size: a
    // negative bias keeps the detail). Clamped to the limit of the device. No effect on GLES and WebGPU, whose samplers
    // have none, and on Metal before macOS 26 and iOS 26.
    float mipLodBias = 0.0f;
};

// --- shaders --------------------------------------------------------------------------------------

enum class ShaderStage : uint8_t { Vertex, Fragment, Compute };

// How a texture or a sampler is bound (plan F10). shaderc fills these for the wgsl and GLSL ES targets; the other targets
// keep the defaults. In the reflection JSON they are optional members of a resource with the names of the fields below:
//   "dim": "2d" | "cube", "sample": "float" | "unfilterable-float" | "uint", "nonFiltering": bool,
//   "glslUnits": [{"uniform", "sampler", "unit"}], "glslBlock": int
enum class TextureDim : uint8_t { Unknown, Tex2D, Cube };
enum class TextureSample : uint8_t { Unknown, Float, UnfilterableFloat, Uint };

struct GlslUnit {
    std::string uniform; // name of the combined sampler uniform in the GLSL text
    std::string sampler; // HLSL name of the sampler; empty for a texture that is only read without one (Load)
    uint32_t unit = 0;   // 0..15, dense per stage in (space, index) order
};

// One resource of the shaderc reflection JSON (plan F1 Task 3 schema).
struct ReflectedResource {
    std::string name;
    std::string kind; // cbuffer | texture | sampler | storage_ro | storage_rw
    uint32_t space = 0;
    uint32_t index = 0;
    uint32_t arraySize = 1; // 0 = unbounded
    uint32_t sizeBytes = 0; // cbuffer only, else 0
    // Target binding: Vulkan (spirv) set/binding; D3D11 (dxbc) register class + slot, e.g. "b1" -> 'b', 1. D3D12 (dxil)
    // binds by (index, space) of the convention, the register is not used.
    uint32_t set = 0;
    uint32_t binding = 0;
    char registerClass = 0;
    uint32_t registerSlot = 0;
    TextureDim dim = TextureDim::Unknown;
    TextureSample sample = TextureSample::Unknown;
    bool nonFiltering = false; // sampler used only with unfilterable textures
    // GLSL ES: one entry per texture unit that reads this texture (texture, sampler) pair.
    std::vector<GlslUnit> glslUnits;
    uint32_t mslIndex = 0; // msl: buffer, texture or sampler argument index of this stage (an array: its first element)
    int32_t glslBlock = -1; // uniform block: number within its stage; storage block: binding in the text; -1 = none
};

struct ReflectedVertexInput {
    uint32_t location = 0;
    std::string semantic; // HLSL semantic with index, e.g. POSITION, TEXCOORD0
    std::string format;   // float32x3, ...
};

struct ShaderReflection {
    ShaderStage stage = ShaderStage::Vertex;
    std::string entry;
    std::string target; // ShaderTarget::name: spirv | dxbc | dxil | wgsl | glsl-es300 | glsl-es320 | msl
    std::string dxbcPath; // dxbc: "cross" | "direct" (shaderc records it since plan F2 Task 4), else empty
    std::string shaderModel; // dxbc: "4_0" (T0, D3D11 FL10_x) | "5_0" (T1) (plan F2 Task 7), else empty
    uint32_t renderTargets = 0; // pixel shader: highest SV_Target + 1 (D3D11 UAVStartSlot), else 0
    std::vector<ReflectedResource> resources;
    std::vector<ReflectedVertexInput> vertexInputs;
    std::array<uint32_t, 3> numthreads{}; // msl compute: threads per group, which Metal wants at every dispatch; else zeros
};

// A compiled shader as ShaderLibrary loads it: blob + parsed reflection.
struct ShaderBlob {
    Backend backend = Backend::Vulkan;
    ShaderStage stage = ShaderStage::Vertex;
    std::string entry;
    std::vector<uint8_t> code; // SPIR-V words (little endian), a DXBC / DXIL container, or WGSL / GLSL ES text (UTF-8, no terminating zero)
    ShaderReflection reflection;
};

// --- pipelines ------------------------------------------------------------------------------------

enum class PrimitiveTopology : uint8_t { TriangleList, TriangleStrip, LineList, PointList };
enum class CullMode : uint8_t { None, Front, Back };
enum class FrontFace : uint8_t { Clockwise, CounterClockwise }; // in framebuffer space (origin top-left)
enum class CompareOp : uint8_t { Never, Less, LessEqual, Equal, Greater, GreaterEqual, Always };
enum class IndexType : uint8_t { Uint16, Uint32 };

struct VertexAttribute {
    std::string semantic; // matched against the VS reflection's vertexInputs[].semantic (e.g. COLOR0)
    Format format = Format::RGBA32_FLOAT;
    uint32_t buffer = 0; // vertex buffer slot
    uint32_t offset = 0;
};

struct VertexBufferLayout {
    uint32_t stride = 0;
    bool perInstance = false;
};

struct VertexLayout {
    std::vector<VertexBufferLayout> buffers;
    std::vector<VertexAttribute> attributes;
};

struct RasterState {
    CullMode cull = CullMode::None;
    FrontFace frontFace = FrontFace::Clockwise;
};

struct DepthState {
    bool test = false;
    bool write = false;
    CompareOp compare = CompareOp::Less;
};

struct BlendState {
    bool enable = false; // standard alpha blending (src alpha, one minus src alpha) when on
    // Plan F6b Task 2: with enable, the source colour is already multiplied by its alpha (one, one minus src alpha for
    // rgb and alpha).
    bool premultiplied = false;
};

struct GraphicsPipelineDesc {
    ShaderHandle vs;
    ShaderHandle ps;
    VertexLayout vertexLayout;
    PrimitiveTopology topology = PrimitiveTopology::TriangleList;
    RasterState raster;
    DepthState depth;
    std::vector<Format> colorFormats;
    std::vector<BlendState> blend; // per colour target; missing entries = blending off
    Format depthFormat = Format::Unknown;
    std::string debugName;
    uint32_t sampleCount = 1; // = TextureDesc::sampleCount of the attachments it draws into (plan F11 Task 11)
};

// Plan F6b Task 2 (IDevice::createComputePipeline).
struct ComputePipelineDesc {
    ShaderHandle cs;
    std::string debugName;
};

// --- bind groups (plan F2 Task 3) -----------------------------------------------------------------

// A buffer range for a bind group entry (cbuffer or storage buffer). size 0 = from offset to the end.
// `cpu` is set only by IDevice::allocTransient: the write pointer of the transient range.
struct BufferBinding {
    BufferHandle buffer;
    uint64_t offset = 0;
    uint64_t size = 0;
    std::byte* cpu = nullptr;
};

// One resource of a bind group, matched by the reflection NAME of the resource (cbuffer block name,
// texture / sampler / storage buffer variable name), never by index or backend slot.
struct BindGroupEntry {
    std::string name;
    std::variant<BufferBinding, TextureHandle, SamplerHandle> resource;
};

// All resources of one binding-convention space (0 frame, 1 view, 2 material, 3 draw) of `pipeline`'s
// shaders. The layout comes from the pipeline (its shaders' reflection); the group can be bound with
// any pipeline whose layout for this space is the same.
struct BindGroupDesc {
    PipelineHandle pipeline;
    uint32_t space = 0;
    std::vector<BindGroupEntry> entries;
};

// Swapchains (plan F2 Task 6).
struct SwapchainDesc {
    void* nativeWindow = nullptr; // in a browser (WebGPU, GLES): const char*, the CSS selector of the canvas ("#canvas")
    uint32_t width = 0;
    uint32_t height = 0;
    Format format = Format::BGRA8_SRGB;
    bool vsync = true;
    uint32_t imageCount = 3;
    void* nativeDisplay = nullptr; // WindowSystem says what the two handles are
    WindowSystem windowSystem = WindowSystem::Default;
};

// --- command recording ----------------------------------------------------------------------------

enum class ResourceState : uint8_t {
    Undefined,
    RenderTarget,
    DepthWrite,
    ShaderRead,
    CopySrc,
    CopyDst,
    Present,
    // Plan F9 Task 2: the states foreign code (Foreign.h) expects of its textures. RHI bind groups need ShaderRead.
    ComputeRead,  // D3D12 NON_PIXEL_SHADER_RESOURCE alone; Vulkan SHADER_READ_ONLY_OPTIMAL (depth too), compute stage,
                  // sampled read
    ComputeWrite, // D3D12 UNORDERED_ACCESS; Vulkan GENERAL, compute stage, storage read and write. The texture needs
                  // TextureUsage::Storage; ComputeWrite -> ComputeWrite orders two writers
};

struct TextureBarrier {
    TextureHandle texture;
    ResourceState before = ResourceState::Undefined;
    ResourceState after = ResourceState::Undefined;
};

// Plan F6b Task 2: the state of a storage buffer that compute shaders write (neither dynamic nor hostVisible). Every
// buffer starts in ShaderRead; the caller tracks the state.
enum class BufferState : uint8_t {
    ShaderRead,  // read by the vertex, fragment or compute stage
    ShaderWrite, // read and written by a compute shader (RWStructuredBuffer)
};

struct BufferBarrier {
    BufferHandle buffer;
    BufferState before = BufferState::ShaderRead;
    BufferState after = BufferState::ShaderRead; // ShaderWrite -> ShaderWrite: orders two dispatches (UAV barrier)
};

enum class LoadOp : uint8_t { Load, Clear, DontCare };
enum class StoreOp : uint8_t { Store, DontCare };

struct ColorAttachment {
    TextureHandle texture;
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::Store;
    float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    // Subresource rendered into (plan F3 Task 5: the IBL prefilter renders each cube face / mip). The render area is
    // that mip's size.
    uint32_t mipLevel = 0;
    uint32_t arrayLayer = 0; // cube face (+X, -X, +Y, -Y, +Z, -Z) or array layer
    // Plan F11 Task 11: the average of the samples of `texture` is written here at the end of the pass, into mip 0 of layer 0.
    // A texture with one sample and usage RenderTarget, of the same format and the same size, in state RenderTarget; not a
    // swapchain image. With StoreOp::DontCare the samples themselves are gone after the pass: cheapest on a tiled GPU.
    TextureHandle resolve = {};
};

struct DepthAttachment {
    TextureHandle texture;
    LoadOp load = LoadOp::Clear;
    StoreOp store = StoreOp::DontCare;
    float clearDepth = 1.0f;
};

struct RenderPassDesc {
    std::vector<ColorAttachment> colors;
    DepthAttachment depth; // texture null = no depth attachment
};

struct Viewport {
    float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f; // framebuffer pixels, origin top-left
    float minDepth = 0.0f, maxDepth = 1.0f;
};

struct Rect {
    int32_t x = 0, y = 0;
    uint32_t width = 0, height = 0;
};

// --- misc -----------------------------------------------------------------------------------------

// RGBA8, rows top-down, tightly packed (width * 4 bytes per row).
struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba8;
};

} // namespace eng::rhi
