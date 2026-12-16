#include "Rendering/MazeMapD3D12.h"

#ifdef _WIN32
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>

namespace MazeMapD3D12
{
using Microsoft::WRL::ComPtr;

// Embedded so the same renderer works in a cooked game and an ordinary Windows SDK build.
static constexpr char Shader[] = R"(
cbuffer Grid : register(b0)
{
    float4 Passage, Start, Exit, Diamond;
    float DiamondRadius, Side;
}
struct Vertex
{
    float4 Position : SV_Position;
    float2 UV : TEXCOORD;
    nointerpolation uint Kind : KIND;
};
Vertex VS(float2 cell : CELL, uint kind : KIND, uint id : SV_VertexID)
{
    Vertex v;
    v.UV = float2(id & 1, id >> 1);
    float2 p = (cell + v.UV) / Side;
    v.Position = float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
    v.Kind = kind;
    return v;
}
float4 PS(Vertex v) : SV_Target
{
    float4 path = Passage;
    float2 d = abs(v.UV - 0.5);
    if (v.Kind == 1) path = Start;
    if (v.Kind == 2) path = d.x + d.y < DiamondRadius ? Diamond : Exit;
    return path;
}
)";

// Return the first failed call. All objects stay alive until the fence completes.
#define MAP_DX_CHECK(Call) do { const HRESULT Result = (Call); if (FAILED(Result)) return Result; } while (false)

long Render(ID3D12Device* Device, unsigned Side, const std::vector<Instance>& Cells,
    const Palette& Colors, std::vector<uint8_t>& RGBA)
{
    if (!Device || !Side || Cells.empty() || Cells.size() > UINT_MAX / sizeof(Instance))
        return E_INVALIDARG;

    ComPtr<ID3DBlob> VS, PS, Signature;
    MAP_DX_CHECK(D3DCompile(Shader, sizeof(Shader) - 1, nullptr, nullptr, nullptr, "VS", "vs_5_0", 0, 0, &VS, nullptr));
    MAP_DX_CHECK(D3DCompile(Shader, sizeof(Shader) - 1, nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0, &PS, nullptr));
    D3D12_ROOT_PARAMETER Scale{};
    Scale.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    struct GridConstants
    {
        Color Passage, Start, Exit, Diamond;
        float DiamondRadius, Side;
    };
    const GridConstants Grid{Colors.Passage, Colors.Start, Colors.Exit, Colors.Diamond,
        Colors.DiamondRadius, static_cast<float>(Side)};
    Scale.Constants.Num32BitValues = sizeof(Grid) / sizeof(float);
    Scale.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    const D3D12_ROOT_SIGNATURE_DESC RootDesc = {1, &Scale, 0, nullptr,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    MAP_DX_CHECK(D3D12SerializeRootSignature(&RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Signature, nullptr));
    ComPtr<ID3D12RootSignature> Root;
    MAP_DX_CHECK(Device->CreateRootSignature(0, Signature->GetBufferPointer(), Signature->GetBufferSize(),
        IID_PPV_ARGS(&Root)));

    const D3D12_INPUT_ELEMENT_DESC Input[] = {
        {"CELL", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"KIND", 0, DXGI_FORMAT_R32_UINT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1}
    };
    constexpr DXGI_FORMAT Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Pipeline{};
    Pipeline.pRootSignature = Root.Get();
    Pipeline.InputLayout = {Input, 2};
    Pipeline.VS = {VS->GetBufferPointer(), VS->GetBufferSize()};
    Pipeline.PS = {PS->GetBufferPointer(), PS->GetBufferSize()};
    Pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    Pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    Pipeline.RasterizerState.DepthClipEnable = TRUE;
    Pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    Pipeline.SampleMask = UINT_MAX;
    Pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    Pipeline.NumRenderTargets = 1;
    Pipeline.RTVFormats[0] = Format;
    Pipeline.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> PSO;
    MAP_DX_CHECK(Device->CreateGraphicsPipelineState(&Pipeline, IID_PPV_ARGS(&PSO)));

    D3D12_RESOURCE_DESC Desc{};
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = Desc.Height = Resolution;
    Desc.DepthOrArraySize = Desc.MipLevels = 1;
    Desc.SampleDesc.Count = 1;
    Desc.Format = Format;
    Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES Heap{};
    Heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    Heap.CreationNodeMask = Heap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> Target, Upload, Readback;
    MAP_DX_CHECK(Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
        D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&Target)));
    const D3D12_DESCRIPTOR_HEAP_DESC RTVDesc = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    ComPtr<ID3D12DescriptorHeap> RTVHeap;
    MAP_DX_CHECK(Device->CreateDescriptorHeap(&RTVDesc, IID_PPV_ARGS(&RTVHeap)));
    const D3D12_CPU_DESCRIPTOR_HANDLE RTV = RTVHeap->GetCPUDescriptorHandleForHeapStart();
    Device->CreateRenderTargetView(Target.Get(), nullptr, RTV);

    const UINT Bytes = static_cast<UINT>(Cells.size() * sizeof(Instance));
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = Bytes;
    Desc.Height = 1;
    Desc.Format = DXGI_FORMAT_UNKNOWN;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Desc.Flags = D3D12_RESOURCE_FLAG_NONE;
    Heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    MAP_DX_CHECK(Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&Upload)));
    void* Data = nullptr;
    const D3D12_RANGE Empty{0, 0};
    MAP_DX_CHECK(Upload->Map(0, &Empty, &Data));
    std::memcpy(Data, Cells.data(), Bytes);
    Upload->Unmap(0, nullptr);
    constexpr UINT Pitch = Resolution * 4;
    static_assert(Pitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0);
    Desc.Width = Pitch * Resolution;
    Heap.Type = D3D12_HEAP_TYPE_READBACK;
    MAP_DX_CHECK(Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&Readback)));

    // Own the queue, list and resources. No engine state or frame buffers are modified.
    ComPtr<ID3D12CommandQueue> Queue;
    ComPtr<ID3D12CommandAllocator> Allocator;
    ComPtr<ID3D12GraphicsCommandList> List;
    ComPtr<ID3D12Fence> Fence;
    const D3D12_COMMAND_QUEUE_DESC QueueDesc{};
    MAP_DX_CHECK(Device->CreateCommandQueue(&QueueDesc, IID_PPV_ARGS(&Queue)));
    MAP_DX_CHECK(Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&Fence)));
    MAP_DX_CHECK(Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&Allocator)));
    MAP_DX_CHECK(Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Allocator.Get(),
        PSO.Get(), IID_PPV_ARGS(&List)));
    const D3D12_VIEWPORT Viewport{0.f, 0.f, Resolution, Resolution, 0.f, 1.f};
    const D3D12_RECT Scissor{0, 0, Resolution, Resolution};
    const float Background[] = {Colors.Background.R, Colors.Background.G, Colors.Background.B, Colors.Background.A};
    const D3D12_VERTEX_BUFFER_VIEW Instances{Upload->GetGPUVirtualAddress(), Bytes, sizeof(Instance)};
    List->SetGraphicsRootSignature(Root.Get());
    List->SetGraphicsRoot32BitConstants(0, Scale.Constants.Num32BitValues, &Grid, 0);
    List->RSSetViewports(1, &Viewport);
    List->RSSetScissorRects(1, &Scissor);
    List->OMSetRenderTargets(1, &RTV, FALSE, nullptr);
    List->ClearRenderTargetView(RTV, Background, 0, nullptr);
    List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    List->IASetVertexBuffers(0, 1, &Instances);
    List->DrawInstanced(4, static_cast<UINT>(Cells.size()), 0, 0);

    D3D12_RESOURCE_BARRIER Barrier{};
    Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    Barrier.Transition = {Target.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    List->ResourceBarrier(1, &Barrier);
    D3D12_TEXTURE_COPY_LOCATION Src{}, Dst{};
    Src.pResource = Target.Get();
    Src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    Dst.pResource = Readback.Get();
    Dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    Dst.PlacedFootprint.Footprint = {Format, Resolution, Resolution, 1, Pitch};
    List->CopyTextureRegion(&Dst, 0, 0, 0, &Src, nullptr);
    MAP_DX_CHECK(List->Close());
    ID3D12CommandList* Commands[] = {List.Get()};
    Queue->ExecuteCommandLists(1, Commands);
    MAP_DX_CHECK(Queue->Signal(Fence.Get(), 1));
    MAP_DX_CHECK(Fence->SetEventOnCompletion(1, nullptr));
    MAP_DX_CHECK(Device->GetDeviceRemovedReason());
    MAP_DX_CHECK(Readback->Map(0, nullptr, &Data));
    uint8_t* Pixels = static_cast<uint8_t*>(Data);
    RGBA.assign(Pixels, Pixels + Pitch * Resolution);
    Readback->Unmap(0, &Empty);
    return S_OK;
}
#undef MAP_DX_CHECK
}
#endif
