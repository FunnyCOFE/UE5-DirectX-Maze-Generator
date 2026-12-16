#pragma once

#include <cstdint>
#include <vector>

struct ID3D12Device;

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

    // Blocks the calling worker until the GPU copy completes. Returns an HRESULT.
    long Render(ID3D12Device* Device, unsigned Side, const std::vector<Instance>& Cells,
        const Palette& Colors, std::vector<uint8_t>& RGBA);
}
