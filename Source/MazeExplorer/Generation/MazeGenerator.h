#pragma once

#include "Generation/MazeGrid.h"
#include "Math/IntPoint.h"

struct FMazeLayout
{
    FMazeGrid Grid;
    FIntPoint Start = FIntPoint::ZeroValue;
    FIntPoint FirstDirection = FIntPoint::ZeroValue; // One cell from Start into the first corridor.
    FIntPoint Exit = FIntPoint::ZeroValue; // Farthest open cell by cardinal path distance from Start.
};

namespace MazeGenerator
{
    // Choose once at startup and keep the seed for replay. Every int32 is a valid explicit seed.
    int32 MakeRandomSeed();

    // Requires a valid grid with at least two odd-coordinate interior rooms (5x3 or 3x5 minimum).
    // Even dimensions leave an extra wall strip at the right or bottom. Failure preserves OutLayout.
    [[nodiscard]] bool TryGenerate(int32 Width, int32 Height, int32 Seed, FMazeLayout& OutLayout);
}
