#include "Generation/MazeGenerator.h"

#include "Math/RandomStream.h"
#include "Misc/Guid.h"

int32 MazeGenerator::MakeRandomSeed()
{
    return static_cast<int32>(FGuid::NewGuid().A);
}

bool MazeGenerator::TryGenerate(int32 Width, int32 Height, int32 Seed, FMazeLayout& OutLayout)
{
    if (Width < 3 || Height < 3 || (Width < 5 && Height < 5))
    {
        return false;
    }

    FMazeLayout Layout;
    Layout.Start = FIntPoint(1, 1);
    FMazeGrid& Grid = Layout.Grid;
    if (!Grid.TryInitialize(Width, Height) || !Grid.TrySetCell(Layout.Start.X, Layout.Start.Y, EMazeCell::Open))
    {
        return false;
    }

    const FIntPoint Directions[] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    FRandomStream Random(Seed);
    TArray<FIntPoint> Stack;
    Stack.Push(Layout.Start);
    int32 DeepestRoom = 0;

    while (!Stack.IsEmpty())
    {
        const FIntPoint Room = Stack.Last();
        FIntPoint Choices[UE_ARRAY_COUNT(Directions)];
        int32 Count = 0;
        for (const FIntPoint Direction : Directions)
        {
            // Only rooms are two steps away. A solid room has never been visited.
            const FIntPoint Next = Room + Direction * 2;
            if (Next.X > 0 && Next.X < Width - 1 && Next.Y > 0 && Next.Y < Height - 1
                && Grid.GetCell(Next.X, Next.Y) == EMazeCell::Wall)
            {
                Choices[Count++] = Direction;
            }
        }

        if (Count == 0)
        {
            Stack.Pop(EAllowShrinking::No);
            continue;
        }

        const FIntPoint Step = Choices[Random.RandRange(0, Count - 1)];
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

    OutLayout = MoveTemp(Layout);
    return true;
}
