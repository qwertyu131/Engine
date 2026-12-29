// A minimal D3D12 program without the engine (plan F12 Task 11a-2): GPU-based validation (GBV) reports a correct program. Not
// part of the build. In a Visual Studio x64 prompt:
//
//   cl /std:c++20 /EHsc /O2 gbv_initial_state.cpp d3d12.lib dxgi.lib d3dcompiler.lib
//   gbv_initial_state [common] [nobarrier] [warp]
//
// Each round makes 50 textures that nothing uses, then one texture in COPY_DEST. One ExecuteCommandLists fills it and moves it to
// the shader-read state; the next one, on the same queue, draws with it. The program waits for the GPU after each of the two, so
// nothing is in flight, no resource is destroyed and no descriptor is written twice.
//
//   (no argument)     some rounds give error 1358, "Incompatible texture barrier layout: ... LEGACY_COPY_DEST", although the
//                     debug layer itself knows the right state (ID3D12DebugCommandQueue::AssertResourceState)
//   common            the texture is made in COMMON and the upload begins with COMMON -> COPY_DEST: no message
//   common nobarrier  the upload leaves out COPY_DEST -> shader read, a real fault: still reported in most rounds (286 of 300).
//                     In the others the texture is taken for COMMON, so what GBV keeps there is the initial state
//   warp              the software adapter: the same, so it is not the driver
#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <vector>

using Microsoft::WRL::ComPtr;

static void check(HRESULT hr, int line) {
    if (FAILED(hr)) {
        std::printf("line %d failed: 0x%08lx\n", line, static_cast<unsigned long>(hr));
        std::exit(2);
    }
}
#define HR(x) check((x), __LINE__)

int main(int argc, char** argv) {
    bool common = false, noBarrier = false, warp = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        common = common || a == "common";
        noBarrier = noBarrier || a == "nobarrier";
        warp = warp || a == "warp";
    }
    constexpr UINT kRounds = 300, kOthers = 50, kSize = 256;
    constexpr D3D12_RESOURCE_STATES kRead =
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

    ComPtr<ID3D12Debug1> debug;
    HR(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));
    debug->EnableDebugLayer();
    debug->SetEnableGPUBasedValidation(TRUE);
    ComPtr<IDXGIFactory6> factory;
    HR(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter1> adapter;
    HR(warp ? factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))
            : factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
    ComPtr<ID3D12Device> device;
    HR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)));
    ComPtr<ID3D12InfoQueue> messages;
    HR(device.As(&messages));
    messages->SetMessageCountLimit(UINT64_MAX);
    const D3D12_COMMAND_QUEUE_DESC queueDesc{};
    ComPtr<ID3D12CommandQueue> queue;
    HR(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12DebugCommandQueue> debugQueue;
    HR(queue.As(&debugQueue));
    ComPtr<ID3D12Fence> fence;
    HR(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));

    // A full-screen triangle that samples one texture.
    const char* source = "Texture2D<float4> t : register(t0); SamplerState s : register(s0);"
                         "float4 VS(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3 : -1, i == 2 ? 3 : -1, 0, 1); }"
                         "float4 PS(float4 p : SV_Position) : SV_Target { return t.Sample(s, p.xy / 256); }";
    ComPtr<ID3DBlob> vs, ps, rootBlob;
    HR(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "VS", "vs_5_0", 0, 0, &vs, nullptr));
    HR(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0, &ps, nullptr));
    const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER param{};
    param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    param.DescriptorTable = {1, &range};
    param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_ROOT_SIGNATURE_DESC rootDesc{1, &param, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    HR(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, nullptr));
    ComPtr<ID3D12RootSignature> root;
    HR(device->CreateRootSignature(0, rootBlob->GetBufferPointer(), rootBlob->GetBufferSize(), IID_PPV_ARGS(&root)));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc{};
    pipelineDesc.pRootSignature = root.Get();
    pipelineDesc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pipelineDesc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pipelineDesc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipelineDesc.SampleMask = UINT_MAX;
    pipelineDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipelineDesc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipelineDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipelineDesc.NumRenderTargets = 1;
    pipelineDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pipelineDesc.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> pipeline;
    HR(device->CreateGraphicsPipelineState(&pipelineDesc, IID_PPV_ARGS(&pipeline)));

    const auto resource = [&](D3D12_HEAP_TYPE heap, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state) {
        const D3D12_HEAP_PROPERTIES props{heap};
        ComPtr<ID3D12Resource> r;
        HR(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&r)));
        return r;
    };
    const auto texture = [&](UINT size, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
        return resource(D3D12_HEAP_TYPE_DEFAULT,
                        {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, size, size, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
                         D3D12_TEXTURE_LAYOUT_UNKNOWN, flags},
                        state);
    };
    const auto staging = resource(D3D12_HEAP_TYPE_UPLOAD,
                                  {D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64(kSize) * kSize * 4, 1, 1, 1, DXGI_FORMAT_UNKNOWN,
                                   {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE},
                                  D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto target = texture(kSize, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    ComPtr<ID3D12DescriptorHeap> rtvs, srvs;
    HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtvs)));
    heapDesc = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kRounds, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    HR(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&srvs)));
    const SIZE_T step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvs->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(target.Get(), nullptr, rtv);

    ComPtr<ID3D12CommandAllocator> allocator;
    HR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
    ComPtr<ID3D12GraphicsCommandList> list;
    HR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
    UINT64 serial = 0;
    const auto submitAndWait = [&] {
        HR(list->Close());
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        HR(queue->Signal(fence.Get(), ++serial));
        HR(fence->SetEventOnCompletion(serial, nullptr)); // returns when the GPU is done
        HR(allocator->Reset());
        HR(list->Reset(allocator.Get(), nullptr));
    };

    std::vector<ComPtr<ID3D12Resource>> kept; // until the end: no address, no memory is used again
    UINT reported = 0, wrongState = 0;
    for (UINT round = 0; round < kRounds; ++round) {
        for (UINT i = 0; i < kOthers; ++i) {
            kept.push_back(texture(64, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON));
        }
        const auto tex = texture(kSize, D3D12_RESOURCE_FLAG_NONE, common ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_COPY_DEST);
        kept.push_back(tex);
        device->CreateShaderResourceView(tex.Get(), nullptr, {srvs->GetCPUDescriptorHandleForHeapStart().ptr + round * step});

        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition = {tex.Get(), 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST};
        if (common) {
            list->ResourceBarrier(1, &barrier);
        }
        D3D12_TEXTURE_COPY_LOCATION to{tex.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
        D3D12_TEXTURE_COPY_LOCATION from{staging.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        from.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, kSize, kSize, 1, kSize * 4};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = kRead;
        if (!noBarrier) {
            list->ResourceBarrier(1, &barrier);
        }
        submitAndWait();
        if (!noBarrier) {
            wrongState += debugQueue->AssertResourceState(tex.Get(), 0, kRead) ? 0 : 1;
        }

        const D3D12_VIEWPORT viewport{0, 0, float(kSize), float(kSize), 0, 1};
        const D3D12_RECT scissor{0, 0, kSize, kSize};
        ID3D12DescriptorHeap* heaps[] = {srvs.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->SetGraphicsRootSignature(root.Get());
        list->SetGraphicsRootDescriptorTable(0, {srvs->GetGPUDescriptorHandleForHeapStart().ptr + round * step});
        list->SetPipelineState(pipeline.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(3, 1, 0, 0);
        submitAndWait();

        bool bad = false;
        for (UINT64 i = 0, n = messages->GetNumStoredMessages(); i < n; ++i) {
            SIZE_T length = 0;
            HR(messages->GetMessage(i, nullptr, &length));
            std::vector<char> bytes(length);
            auto* m = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
            HR(messages->GetMessage(i, m, &length));
            if (m->Severity > D3D12_MESSAGE_SEVERITY_WARNING) {
                continue;
            }
            if (reported == 0 && !bad) {
                std::printf("round %u: id %d: %s\n", round, static_cast<int>(m->ID), m->pDescription);
            }
            bad = true;
        }
        messages->ClearStoredMessages();
        reported += bad ? 1 : 0;
    }
    std::printf("%u of %u rounds reported; %u times the debug layer's own state was wrong\n", reported, kRounds, wrongState);
    return reported ? 1 : 0;
}
