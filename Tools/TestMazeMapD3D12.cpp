// Standalone Windows SDK smoke test. No Unreal headers, libraries or game assets.
#include "Rendering/MazeMapD3D12.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>

int main()
{
    using Microsoft::WRL::ComPtr;
    using namespace MazeMapD3D12;
    ComPtr<IDXGIFactory4> Factory;
    ComPtr<IDXGIAdapter> Warp;
    ComPtr<ID3D12Device> Device;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&Factory))) ||
        FAILED(Factory->EnumWarpAdapter(IID_PPV_ARGS(&Warp))) ||
        FAILED(D3D12CreateDevice(Warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&Device))))
    {
        std::puts("Could not initialize the Direct3D 12 WARP device.");
        return 1;
    }

    ComPtr<ID3D12Fence> Fence;
    if (FAILED(Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&Fence))) ||
        WaitForCopy(*Fence.Get(), 5) != HRESULT_FROM_WIN32(ERROR_TIMEOUT) ||
        FAILED(Fence->Signal(1)) || WaitForCopy(*Fence.Get(), 0) != S_OK)
    {
        std::puts("Fence timeout or recovery failed.");
        return 1;
    }
    std::puts("D3D12 WARP fence timeout and recovery passed.");

    const Palette Colors{{0.035f, 0.075f, 0.12f, 1.f}, {0.35f, 0.72f, 0.76f, 1.f},
        {1.f, 0.65f, 0.16f, 1.f}, {0.04f, 0.37f, 1.f, 1.f}, {0.90f, 1.f, 1.f, 1.f}, 0.46f};
    for (unsigned Side : {5u, 31u, 101u})
    {
        const float End = float(Side - 2);
        std::vector<uint8_t> Pixels;
        const HRESULT Result = Render(Device.Get(), Side,
            {{1.f, 1.f, Tile::Start}, {2.f, 1.f, Tile::Passage}, {End, End, Tile::Exit}}, Colors, Pixels);
        if (FAILED(Result) || Pixels.size() != Resolution * Resolution * 4)
        {
            std::printf("Render failed at %u (0x%08lx)\n", Side, Result);
            return 1;
        }

        // Check every cell centre. The asymmetric passage catches transposition and Y flips.
        for (unsigned Y = 0; Y < Side; ++Y)
        {
            for (unsigned X = 0; X < Side; ++X)
            {
                const unsigned U = (2 * X + 1) * Resolution / (2 * Side);
                const unsigned V = (2 * Y + 1) * Resolution / (2 * Side);
                const uint8_t* P = Pixels.data() + 4 * (V * Resolution + U);
                const bool Match = X == 1 && Y == 1 ? P[0] > 240 && P[2] < 60 :
                    X == 2 && Y == 1 ? P[0] < 120 && P[1] > 160 && P[2] > 170 :
                    X == Side - 2 && Y == Side - 2 ? P[0] > 200 && P[2] > 240 :
                    P[0] < 20 && P[1] < 30 && P[2] < 40;
                if (!Match || P[3] != 255)
                {
                    std::printf("Unexpected pixel at cell (%u,%u) of %u\n", X, Y, Side);
                    return 1;
                }
            }
        }
        std::printf("D3D12 WARP passed %u x %u\n", Side, Side);
    }
}
