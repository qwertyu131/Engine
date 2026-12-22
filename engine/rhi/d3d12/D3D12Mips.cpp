// ICommandList::generateMips on D3D12 (plan F7 Task 3): a full-screen triangle per mip and layer with a linear clamp
// sampler (mip_downsample.hlsl), in the texture's own format, so sRGB texels are averaged in linear light.
#include "D3D12Common.h"
#include "MipDownsampleDxil.h"

#include <algorithm>

namespace eng::rhi::d3d12 {

Result<ID3D12PipelineState*> D3D12Device::mipPipeline(DXGI_FORMAT format) {
    if (!mipRoot_) {
        D3D12_DESCRIPTOR_RANGE1 range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_VOLATILE, 0};
        D3D12_ROOT_PARAMETER1 table{};
        table.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        table.DescriptorTable = {1, &range};
        table.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderRegister = 1;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
        desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        desc.Desc_1_1 = {1, &table, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> blob, text;
        HRESULT hr = D3D12SerializeVersionedRootSignature(&desc, &blob, &text);
        if (SUCCEEDED(hr)) {
            hr = device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&mipRoot_));
        }
        if (FAILED(hr)) {
            return std::unexpected(hrError("CreateRootSignature (generateMips)", hr));
        }
    }
    ComPtr<ID3D12PipelineState>& pso = mipPipelines_[format];
    if (!pso) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
        d.pRootSignature = mipRoot_.Get();
        d.VS = {kMipDownsampleVSMain, sizeof(kMipDownsampleVSMain)};
        d.PS = {kMipDownsamplePSMain, sizeof(kMipDownsamplePSMain)};
        d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        d.SampleMask = UINT_MAX;
        d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        d.RasterizerState.DepthClipEnable = TRUE;
        d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        d.NumRenderTargets = 1;
        d.RTVFormats[0] = format;
        d.SampleDesc.Count = 1;
        if (const HRESULT hr = device_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)); FAILED(hr)) {
            return std::unexpected(hrError("CreateGraphicsPipelineState (generateMips)", hr));
        }
    }
    return pso.Get();
}

// The view of (mip, layer) as a source is descriptor layer * (mipLevels - 1) + mip of a range the texture keeps.
Result<void> D3D12Device::createMipViews(Texture& t) {
    const uint32_t sources = t.desc.mipLevels - 1;
    auto first = viewHeap_.allocate(sources * t.desc.arrayLayers);
    if (!first) {
        return std::unexpected(first.error());
    }
    t.mipViews = *first;
    t.mipViewCount = sources * t.desc.arrayLayers;
    for (uint32_t layer = 0; layer < t.desc.arrayLayers; ++layer) {
        for (uint32_t mip = 0; mip < sources; ++mip) {
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format = t.format;
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY; // also valid for a single 2D texture and a cube face
            v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Texture2DArray.MostDetailedMip = mip;
            v.Texture2DArray.MipLevels = 1;
            v.Texture2DArray.FirstArraySlice = layer;
            v.Texture2DArray.ArraySize = 1;
            device_->CreateShaderResourceView(t.resource, &v, viewHeap_.cpu(t.mipViews + layer * sources + mip));
        }
    }
    return {};
}

void D3D12CommandList::generateMips(TextureHandle texture) {
    ENG_ASSERT_MSG(!inRenderPass_, "generateMips inside a render pass");
    Texture* t = dev_.textures().get(texture.id);
    if (!cmd_ || !t) {
        return;
    }
    ENG_ASSERT_MSG(any(t->desc.usage, TextureUsage::GenerateMips), "generateMips needs TextureUsage::GenerateMips");
    const TextureDesc& d = t->desc;
    const D3D12_RESOURCE_STATES read = toD3D12State(ResourceState::ShaderRead, false);
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    const auto flush = [&] {
        if (!barriers.empty()) {
            cmd_->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
            barriers.clear();
        }
    };
    if (d.mipLevels > 1) {
        auto pso = dev_.mipPipeline(t->format);
        auto views = pso && t->mipViewCount == 0 ? dev_.createMipViews(*t) : Result<void>{};
        if (!pso || !views) {
            dev_.reportValidation("generateMips: " + (pso ? views.error() : pso.error()).message);
            return;
        }
        cmd_->SetPipelineState(*pso);
        cmd_->SetGraphicsRootSignature(dev_.mipRoot());
        cmd_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        for (uint32_t mip = 1; mip < d.mipLevels; ++mip) {
            for (uint32_t layer = 0; layer < d.arrayLayers; ++layer) {
                D3D12Device::transitionSubresource(*t, mip - 1, layer, read, barriers);
                D3D12Device::transitionSubresource(*t, mip, layer, D3D12_RESOURCE_STATE_RENDER_TARGET, barriers);
            }
            flush();
            const uint32_t w = std::max(1u, d.width >> mip), h = std::max(1u, d.height >> mip);
            const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), 0.0f, 1.0f};
            const D3D12_RECT scissor{0, 0, static_cast<LONG>(w), static_cast<LONG>(h)};
            cmd_->RSSetViewports(1, &viewport);
            cmd_->RSSetScissorRects(1, &scissor);
            for (uint32_t layer = 0; layer < d.arrayLayers; ++layer) {
                cmd_->OMSetRenderTargets(1, &t->rtvs[layer * d.mipLevels + mip], FALSE, nullptr);
                cmd_->SetGraphicsRootDescriptorTable(0, dev_.viewHeap().gpu(t->mipViews + layer * (d.mipLevels - 1) + mip - 1));
                cmd_->DrawInstanced(3, 1, 0, 0);
            }
        }
        // The caller's state again: pipeline and root arguments at the next draw, viewport and scissor now.
        pipelineStale_ = true;
        root_.reset();
        cmd_->RSSetViewports(1, &viewport_);
        cmd_->RSSetScissorRects(1, &scissor_);
    }
    D3D12Device::transition(*t, read, barriers);
    flush();
    dev_.drainMessages();
}

} // namespace eng::rhi::d3d12
