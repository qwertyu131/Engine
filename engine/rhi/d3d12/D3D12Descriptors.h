#pragma once
// D3D12 descriptors, root signatures and bind groups (plan F7 Task 3, internal).
//   - One shader-visible CBV_SRV_UAV heap and one shader-visible sampler heap per device, bound for the whole frame. A
//     bind group writes its descriptors once, when it is created; the ranges are freed when the GPU is done with them.
//   - Root signature (plan F7 D4): per space of the pipeline's bind group layouts one root CBV per cbuffer, one root SRV
//     per storage buffer (root UAV when read-write), one texture table and one sampler table per stage visibility.
//     Registers are (index, space) of the binding convention.
#include "rhi/Rhi.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace eng::rhi::d3d12 {

inline constexpr uint64_t kOpenSerial = UINT64_MAX; // the serial of the next submission, not known yet

inline constexpr uint32_t kViewHeapDescriptors = 65536;
inline constexpr uint32_t kSamplerHeapDescriptors = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE; // 2048
inline constexpr uint32_t kRtvHeapDescriptors = 4096; // per page of the CPU heaps (CpuDescriptors)
inline constexpr uint32_t kDsvHeapDescriptors = 512;

// One shader-visible heap: contiguous ranges, first fit, deferred free by submission serial.
class DescriptorHeap {
public:
    HRESULT init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, const char* name, uint32_t capacity);
    void shutdown();
    Result<uint32_t> allocate(uint32_t count); // Error{2, "d3d12: <heap> descriptor heap full (<n> of <cap>)"}
    // Reusable once the submission `serial` has finished (kOpenSerial: the one resolveOpen names later).
    void free(uint32_t first, uint32_t count, uint64_t serial);
    void resolveOpen(uint64_t serial);
    void retire(uint64_t completedSerial);

    ID3D12DescriptorHeap* heap() const { return heap_.Get(); }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(uint32_t i) const { return {cpuStart_.ptr + SIZE_T(i) * step_}; }
    D3D12_GPU_DESCRIPTOR_HANDLE gpu(uint32_t i) const { return {gpuStart_.ptr + UINT64(i) * step_}; }

private:
    void release(uint32_t first, uint32_t count);

    struct Pending {
        uint32_t first, count;
        uint64_t serial;
    };
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    D3D12_CPU_DESCRIPTOR_HANDLE cpuStart_{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpuStart_{};
    UINT step_ = 0;
    std::string name_;
    uint32_t capacity_ = 0;
    uint32_t used_ = 0; // allocated or pending
    uint64_t completed_ = 0;
    std::map<uint32_t, uint32_t> free_; // first -> count, never adjacent
    std::vector<Pending> pending_;
};

// Sampler tables in the sampler heap; identical sampler lists share one table (a heap holds 2048 samplers, a pbr
// material uses up to 12).
class SamplerTableCache {
public:
    void init(ID3D12Device* device, DescriptorHeap* heap);
    void shutdown();
    Result<uint32_t> acquire(std::span<const D3D12_SAMPLER_DESC> samplers); // first descriptor of the table
    void release(uint32_t table, uint64_t serial);
    size_t uniqueTables() const { return tables_.size(); }

private:
    struct Table {
        uint32_t first = 0, count = 0, references = 0;
    };
    using Tables = std::map<std::string, Table>; // key: the bytes of the sampler descs
    ID3D12Device* device_ = nullptr;
    DescriptorHeap* heap_ = nullptr;
    Tables tables_;
    std::unordered_map<uint32_t, Tables::iterator> byFirst_;
};

// Stage visibility of a layout entry, the index of the per-visibility tables.
enum Visibility : uint32_t { kVisibleVertex, kVisiblePixel, kVisibleAll, kVisibilities };
Visibility visibilityOf(const BindGroupLayoutEntry& e);

inline constexpr uint32_t kNoParameter = UINT32_MAX;
inline constexpr uint32_t kMaxSpaces = 8; // the convention uses 0..3

struct RootLayout {
    Microsoft::WRL::ComPtr<ID3D12RootSignature> signature;
    struct Space {
        uint32_t space = 0;
        std::vector<uint32_t> buffers; // root parameter per layout entry, kNoParameter for textures and samplers
        std::array<uint32_t, kVisibilities> textures{kNoParameter, kNoParameter, kNoParameter};
        std::array<uint32_t, kVisibilities> samplers{kNoParameter, kNoParameter, kNoParameter};
    };
    std::vector<Space> spaces; // as the layouts it was made from
};

struct Pipeline {
    Microsoft::WRL::ComPtr<ID3D12PipelineState> state;
    std::shared_ptr<const RootLayout> root;
    std::vector<std::shared_ptr<const BindGroupLayout>> layouts; // same order as root->spaces
    D3D12_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    std::vector<uint32_t> strides; // per vertex buffer slot
    bool vsHasMorphStorage = false;
    bool compute = false; // createComputePipeline: every graphics member is then unused
    uint32_t samples = 1; // GraphicsPipelineDesc::sampleCount
    std::string name;
};

struct BindGroup {
    std::shared_ptr<const BindGroupLayout> layout; // interned: equal layouts of one device share the object
    std::vector<BufferBinding> buffers;            // per layout entry (null for the others)
    std::vector<TextureHandle> textures;           // the descriptors' textures, to detect a destroyed one
    uint32_t firstView = 0, viewCount = 0;         // range in the CBV_SRV_UAV heap
    std::array<uint32_t, kVisibilities> samplerTables{kNoParameter, kNoParameter, kNoParameter};
    std::array<D3D12_GPU_DESCRIPTOR_HANDLE, kVisibilities> textureTable{};
    std::array<D3D12_GPU_DESCRIPTOR_HANDLE, kVisibilities> samplerTable{};
};

} // namespace eng::rhi::d3d12
