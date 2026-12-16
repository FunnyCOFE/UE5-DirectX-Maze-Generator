#pragma once

#include <cstdint>
#include <vector>

struct ID3D12Device;
struct ID3D12Fence;

// Windows SDK and standard C++ only. Coordinates are in cells, with Y pointing down.
namespace MazeMapD3D12
{
    constexpr unsigned Resolution = 512;
    enum class Tile : uint32_t { Passage, Start, Exit };
    struct Instance
    {
        float X, Y;
        Tile Kind;
    };

    // Display-space RGBA values. Only plain data crosses to the render worker.
    struct Color { float R, G, B, A; };
    struct Palette
    {
        Color Background, Passage, Start, Exit, Diamond;
        float DiamondRadius;
    };

    // A copy fence starts at zero and the queue signals one after readback.
    long WaitForCopy(ID3D12Fence& Fence, unsigned TimeoutMs);
    // The game thread only reads the flag. All D3D operations run on workers.
    bool HasDeferredCopies();
    // Worker only. Retries failed queue signals up to three times. Back off while false.
    bool CollectFinishedCopies();

    // Returns a failing HRESULT on timeout or device loss. Only success replaces RGBA.
    long Render(ID3D12Device* Device, unsigned Side, const std::vector<Instance>& Cells,
        const Palette& Colors, std::vector<uint8_t>& RGBA);
}
