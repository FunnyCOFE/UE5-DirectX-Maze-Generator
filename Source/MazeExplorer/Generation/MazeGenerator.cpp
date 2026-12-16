#include "Generation/MazeGenerator.h"

#include "Math/RandomStream.h"
#include "Misc/Guid.h"

int32 MazeGenerator::MakeRandomSeed()
{
    return static_cast<int32>(FGuid::NewGuid().A);
}

namespace
{
constexpr int32 Border = 1;
constexpr int32 RoomStride = 2;

FIntPoint ChooseStep(const FMazeGrid& Grid, FIntPoint Room, FRandomStream& Random)
{
    FIntPoint Choices[UE_ARRAY_COUNT(FMazeGrid::Directions)];
    int32 Count = 0;
    for (const FIntPoint Direction : FMazeGrid::Directions)
    {
        // Only rooms are two steps away. A solid room has never been visited.
        const FIntPoint Next = Room + Direction * RoomStride;
        if (Next.X < Border || Next.X >= Grid.GetWidth() - Border || Next.Y < Border || Next.Y >= Grid.GetHeight() - Border
            || Grid.GetCell(Next.X, Next.Y) != EMazeCell::Wall)
        {
            continue;
        }
        Choices[Count++] = Direction;
    }
    return Count ? Choices[Random.RandRange(0, Count - 1)] : FIntPoint::ZeroValue;
}

bool CarvePassages(FMazeLayout& Layout, int32 Seed)
{
    FMazeGrid& Grid = Layout.Grid;
    FRandomStream Random(Seed);
    TArray<FIntPoint> Stack;
    Stack.Push(Layout.Start);
    int32 DeepestRoom = 0;

    while (!Stack.IsEmpty())
    {
        const FIntPoint Room = Stack.Last();
        const FIntPoint Step = ChooseStep(Grid, Room, Random);
        if (Step == FIntPoint::ZeroValue)
        {
            Stack.Pop(EAllowShrinking::No);
            continue;
        }
        const FIntPoint Passage = Room + Step;
        const FIntPoint Next = Passage + Step;
        if (!Grid.TrySetCell(Passage.X, Passage.Y, EMazeCell::Open)
            || !Grid.TrySetCell(Next.X, Next.Y, EMazeCell::Open))
        {
            return false;
        }
        if (Layout.FirstDirection == FIntPoint::ZeroValue)
        {
            Layout.FirstDirection = Step;
        }
        // Each new room has one parent, so the stack is its unique path from Start.
        // Each edge adds two cells. Keep the first room at the greatest depth.
        if (Stack.Num() > DeepestRoom)
        {
            DeepestRoom = Stack.Num();
            Layout.Exit = Next;
        }
        Stack.Push(Next);
    }
    return true;
}
}

bool MazeGenerator::TryGenerate(int32 Width, int32 Height, int32 Seed, FMazeLayout& OutLayout)
{
    constexpr int32 SingleRoom = 2 * Border + 1;
    constexpr int32 TwoRooms = SingleRoom + RoomStride;
    if (Width < SingleRoom || Height < SingleRoom || (Width < TwoRooms && Height < TwoRooms))
    {
        return false;
    }

    FMazeLayout Layout;
    Layout.Start = FIntPoint(Border, Border);
    FMazeGrid& Grid = Layout.Grid;
    if (!Grid.TryInitialize(Width, Height) || !Grid.TrySetCell(Layout.Start.X, Layout.Start.Y, EMazeCell::Open)
        || !CarvePassages(Layout, Seed))
    {
        return false;
    }

    OutLayout = MoveTemp(Layout);
    return true;
}
