#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Math/IntPoint.h"

enum class EMazeCell : uint8
{
    Wall,
    Open
};

// (0, 0) is the top left. X increases right, Y increases down.
// The perimeter is addressable like any other cell. Only the exterior is always blocked.
class FMazeGrid
{
public:
    // Seeded generation depends on this order.
    inline static const FIntPoint Directions[] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

    // Start empty. Positive dimensions must fit the int32 cell count of TArray.
    // Success resets every cell to Wall. Failure leaves the previous grid intact.
    [[nodiscard]] bool TryInitialize(int32 InWidth, int32 InHeight)
    {
        const int64 Count = static_cast<int64>(InWidth) * InHeight;
        if (InWidth <= 0 || InHeight <= 0 || Count > MAX_int32)
        {
            return false;
        }

        Cells.Init(EMazeCell::Wall, static_cast<int32>(Count));
        Width = InWidth;
        Height = InHeight;
        return true;
    }

    int32 GetWidth() const { return Width; }
    int32 GetHeight() const { return Height; }

    // Row-major index, or INDEX_NONE outside the grid.
    int32 GetIndex(int32 X, int32 Y) const
    {
        if (X < 0 || X >= Width || Y < 0 || Y >= Height)
        {
            return INDEX_NONE;
        }
        return Y * Width + X;
    }

    EMazeCell GetCell(int32 X, int32 Y) const
    {
        const int32 Index = GetIndex(X, Y);
        return Index == INDEX_NONE ? EMazeCell::Wall : Cells[Index];
    }

    [[nodiscard]] bool TrySetCell(int32 X, int32 Y, EMazeCell Cell)
    {
        const int32 Index = GetIndex(X, Y);
        if (Index == INDEX_NONE)
        {
            return false;
        }
        Cells[Index] = Cell;
        return true;
    }

private:
    int32 Width = 0;
    int32 Height = 0;
    TArray<EMazeCell> Cells;
};
