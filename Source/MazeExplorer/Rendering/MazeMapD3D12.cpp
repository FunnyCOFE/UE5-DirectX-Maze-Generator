#include "Rendering/MazeMapD3D12.h"

#ifdef _WIN32
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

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

long WaitForCopy(ID3D12Fence& Fence, unsigned TimeoutMs)
{
    using Clock = std::chrono::steady_clock;
    const Clock::time_point Deadline = Clock::now() + std::chrono::milliseconds(TimeoutMs);
    while (Fence.GetCompletedValue() == 0)
    {
        if (Clock::now() >= Deadline)
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // A removed device advances outstanding fences to UINT64_MAX.
    return Fence.GetCompletedValue() == UINT64_MAX ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
}

// The GPU does not retain references to objects used by ExecuteCommandLists.
// On timeout keep the entire submission alive, including the queue and allocator.
struct Submission
{
    ComPtr<ID3D12RootSignature> Root;
    ComPtr<ID3D12PipelineState> PSO;
    ComPtr<ID3D12Resource> Target, Upload, Readback;
    ComPtr<ID3D12DescriptorHeap> RTVHeap;
    ComPtr<ID3D12CommandQueue> Queue;
    ComPtr<ID3D12CommandAllocator> Allocator;
    ComPtr<ID3D12GraphicsCommandList> List;
    ComPtr<ID3D12Fence> Fence;
    ComPtr<ID3D12Device> Device;
    unsigned SignalFailures = 0;
};

constexpr unsigned CopyTimeoutMs = 2000;
#ifdef MAZE_MAP_TEST
unsigned FailSignals = 0;
#endif

static HRESULT SignalCopy(Submission& Copy)
{
#ifdef MAZE_MAP_TEST
    if (FailSignals)
    {
        --FailSignals;
        return E_FAIL;
    }
#endif
    // Only the original queue can fence the submitted GPU work.
    return Copy.Queue->Signal(Copy.Fence.Get(), 1);
}

static HRESULT CheckDeferredCopy(Submission& Copy, bool ExplicitRetry)
{
    // Device removal also completes the fence (UINT64_MAX).
    if (Copy.Fence->GetCompletedValue() != 0)
        return S_OK;

    constexpr unsigned MaxBackgroundRetries = 3;
    if (!Copy.SignalFailures || (!ExplicitRetry && Copy.SignalFailures > MaxBackgroundRetries))
        return DXGI_ERROR_WAS_STILL_DRAWING;

    const HRESULT Result = SignalCopy(Copy);
    if (FAILED(Result))
    {
        ++Copy.SignalFailures;
        return Result;
    }
    Copy.SignalFailures = 0;
    // A user retry can finish recovery and render in one request. Cleanup only polls.
    return ExplicitRetry ? WaitForCopy(*Copy.Fence.Get(), CopyTimeoutMs) : DXGI_ERROR_WAS_STILL_DRAWING;
}

// No detached callbacks into an unloaded game module. A permanently stalled
// submission must survive module teardown until the OS reclaims the device.
static std::atomic<bool> HasDeferred = false;
static std::mutex DeferredMutex;
static std::vector<Submission*> Deferred;

bool HasDeferredCopies()
{
    return HasDeferred.load();
}

// One worker owns a batch while it checks fences, retries signals and releases
// resources. Other workers can still defer new submissions without waiting on D3D.
static HRESULT CollectCopies(ID3D12Device* RetryDevice)
{
    if (!HasDeferredCopies())
        return S_OK;

    static bool Collecting = false;
    std::vector<Submission*> Batch;
    std::unique_lock<std::mutex> Guard(DeferredMutex);
    if (Collecting)
        return DXGI_ERROR_WAS_STILL_DRAWING;
    Collecting = true;
    Batch.swap(Deferred);
    Guard.unlock();

    HRESULT Status = S_OK;
    std::erase_if(Batch, [&](Submission* Copy)
    {
        const bool ExplicitRetry = RetryDevice && Copy->Device.Get() == RetryDevice;
        const HRESULT Result = CheckDeferredCopy(*Copy, ExplicitRetry);
        if (SUCCEEDED(Result))
        {
            delete Copy;
            return true;
        }
        if (ExplicitRetry)
            Status = Result;
        return false;
    });

    Guard.lock();
    Deferred.insert(Deferred.end(), Batch.begin(), Batch.end());
    Collecting = false;
    HasDeferred.store(!Deferred.empty());
    return Status;
}

bool CollectFinishedCopies()
{
    return SUCCEEDED(CollectCopies(nullptr)) && !HasDeferredCopies();
}

#define MAP_DX_CHECK(Call) do { const HRESULT Result = (Call); if (FAILED(Result)) return Result; } while (false)

struct GridConstants
{
    Color Passage, Start, Exit, Diamond;
    float DiamondRadius, Side;
};
constexpr DXGI_FORMAT Format = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr UINT Pitch = Resolution * 4;
static_assert(Pitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT == 0);
constexpr UINT ConstantCount = sizeof(GridConstants) / sizeof(float);

static HRESULT CreatePipeline(ID3D12Device* Device, Submission& Copy)
{
    ComPtr<ID3DBlob> VS, PS, Signature;
    MAP_DX_CHECK(D3DCompile(Shader, sizeof(Shader) - 1, nullptr, nullptr, nullptr, "VS", "vs_5_0", 0, 0, &VS, nullptr));
    MAP_DX_CHECK(D3DCompile(Shader, sizeof(Shader) - 1, nullptr, nullptr, nullptr, "PS", "ps_5_0", 0, 0, &PS, nullptr));
    D3D12_ROOT_PARAMETER Scale{};
    Scale.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    Scale.Constants.Num32BitValues = ConstantCount;
    Scale.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    const D3D12_ROOT_SIGNATURE_DESC RootDesc = {1, &Scale, 0, nullptr,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    MAP_DX_CHECK(D3D12SerializeRootSignature(&RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Signature, nullptr));
    MAP_DX_CHECK(Device->CreateRootSignature(0, Signature->GetBufferPointer(), Signature->GetBufferSize(),
        IID_PPV_ARGS(&Copy.Root)));

    const D3D12_INPUT_ELEMENT_DESC Input[] = {
        {"CELL", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1},
        {"KIND", 0, DXGI_FORMAT_R32_UINT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1}
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Pipeline{};
    Pipeline.pRootSignature = Copy.Root.Get();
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
    MAP_DX_CHECK(Device->CreateGraphicsPipelineState(&Pipeline, IID_PPV_ARGS(&Copy.PSO)));
    return S_OK;
}

static HRESULT CreateResources(ID3D12Device* Device, Submission& Copy, const std::vector<Instance>& Cells)
{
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
    MAP_DX_CHECK(Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
        D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&Copy.Target)));
    const D3D12_DESCRIPTOR_HEAP_DESC RTVDesc = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    MAP_DX_CHECK(Device->CreateDescriptorHeap(&RTVDesc, IID_PPV_ARGS(&Copy.RTVHeap)));
    const D3D12_CPU_DESCRIPTOR_HANDLE RTV = Copy.RTVHeap->GetCPUDescriptorHandleForHeapStart();
    Device->CreateRenderTargetView(Copy.Target.Get(), nullptr, RTV);

    const UINT Bytes = static_cast<UINT>(Cells.size() * sizeof(Instance));
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = Bytes;
    Desc.Height = 1;
    Desc.Format = DXGI_FORMAT_UNKNOWN;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Desc.Flags = D3D12_RESOURCE_FLAG_NONE;
    Heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    MAP_DX_CHECK(Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
        D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&Copy.Upload)));
    void* Data = nullptr;
    const D3D12_RANGE Empty{0, 0};
    MAP_DX_CHECK(Copy.Upload->Map(0, &Empty, &Data));
    std::memcpy(Data, Cells.data(), Bytes);
    Copy.Upload->Unmap(0, nullptr);
    Desc.Width = Pitch * Resolution;
    Heap.Type = D3D12_HEAP_TYPE_READBACK;
    MAP_DX_CHECK(Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&Copy.Readback)));
    return S_OK;
}

static HRESULT RecordCommands(ID3D12Device* Device, Submission& Copy, UINT Count, unsigned Side, const Palette& Colors)
{
    // Own the queue, list and resources. No engine state or frame buffers are modified.
    const D3D12_COMMAND_QUEUE_DESC QueueDesc{};
    MAP_DX_CHECK(Device->CreateCommandQueue(&QueueDesc, IID_PPV_ARGS(&Copy.Queue)));
    MAP_DX_CHECK(Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&Copy.Fence)));
    MAP_DX_CHECK(Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&Copy.Allocator)));
    MAP_DX_CHECK(Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Copy.Allocator.Get(),
        Copy.PSO.Get(), IID_PPV_ARGS(&Copy.List)));
    const GridConstants Grid{Colors.Passage, Colors.Start, Colors.Exit, Colors.Diamond,
        Colors.DiamondRadius, static_cast<float>(Side)};
    const D3D12_CPU_DESCRIPTOR_HANDLE RTV = Copy.RTVHeap->GetCPUDescriptorHandleForHeapStart();
    const UINT Bytes = Count * sizeof(Instance);
    const D3D12_VIEWPORT Viewport{0.f, 0.f, Resolution, Resolution, 0.f, 1.f};
    const D3D12_RECT Scissor{0, 0, Resolution, Resolution};
    const float Background[] = {Colors.Background.R, Colors.Background.G, Colors.Background.B, Colors.Background.A};
    const D3D12_VERTEX_BUFFER_VIEW Instances{Copy.Upload->GetGPUVirtualAddress(), Bytes, sizeof(Instance)};
    Copy.List->SetGraphicsRootSignature(Copy.Root.Get());
    Copy.List->SetGraphicsRoot32BitConstants(0, ConstantCount, &Grid, 0);
    Copy.List->RSSetViewports(1, &Viewport);
    Copy.List->RSSetScissorRects(1, &Scissor);
    Copy.List->OMSetRenderTargets(1, &RTV, FALSE, nullptr);
    Copy.List->ClearRenderTargetView(RTV, Background, 0, nullptr);
    Copy.List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    Copy.List->IASetVertexBuffers(0, 1, &Instances);
    Copy.List->DrawInstanced(4, Count, 0, 0);

    D3D12_RESOURCE_BARRIER Barrier{};
    Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    Barrier.Transition = {Copy.Target.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    Copy.List->ResourceBarrier(1, &Barrier);
    D3D12_TEXTURE_COPY_LOCATION Src{}, Dst{};
    Src.pResource = Copy.Target.Get();
    Src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    Dst.pResource = Copy.Readback.Get();
    Dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    Dst.PlacedFootprint.Footprint = {Format, Resolution, Resolution, 1, Pitch};
    Copy.List->CopyTextureRegion(&Dst, 0, 0, 0, &Src, nullptr);
    return Copy.List->Close();
}

static HRESULT SubmitAndWait(ID3D12Device* Device, std::unique_ptr<Submission>& Copy)
{
    ID3D12CommandList* Commands[] = {Copy->List.Get()};
    Copy->Queue->ExecuteCommandLists(1, Commands);
    HRESULT Status = SignalCopy(*Copy);
    if (FAILED(Status))
        Copy->SignalFailures = 1;
    if (SUCCEEDED(Status))
        Status = WaitForCopy(*Copy->Fence.Get(), CopyTimeoutMs);

    MAP_DX_CHECK(Device->GetDeviceRemovedReason());
    if (FAILED(Status))
    {
        Copy->Device = Device;
        const std::lock_guard<std::mutex> Guard(DeferredMutex);
        Deferred.push_back(Copy.release());
        HasDeferred.store(true);
        return Status;
    }
    return S_OK;
}

long Render(ID3D12Device* Device, unsigned Side, const std::vector<Instance>& Cells,
    const Palette& Colors, std::vector<uint8_t>& RGBA)
{
    if (!Device || !Side || Cells.empty() || Cells.size() > UINT_MAX / sizeof(Instance))
        return E_INVALIDARG;

    MAP_DX_CHECK(CollectCopies(Device));
    std::unique_ptr<Submission> Copy = std::make_unique<Submission>();
    MAP_DX_CHECK(CreatePipeline(Device, *Copy));
    MAP_DX_CHECK(CreateResources(Device, *Copy, Cells));
    MAP_DX_CHECK(RecordCommands(Device, *Copy, static_cast<UINT>(Cells.size()), Side, Colors));
    MAP_DX_CHECK(SubmitAndWait(Device, Copy));

    void* Data = nullptr;
    const D3D12_RANGE Empty{0, 0};
    MAP_DX_CHECK(Copy->Readback->Map(0, nullptr, &Data));
    uint8_t* Pixels = static_cast<uint8_t*>(Data);
    RGBA.assign(Pixels, Pixels + Pitch * Resolution);
    Copy->Readback->Unmap(0, &Empty);
    return S_OK;
}
#undef MAP_DX_CHECK
}
#endif
