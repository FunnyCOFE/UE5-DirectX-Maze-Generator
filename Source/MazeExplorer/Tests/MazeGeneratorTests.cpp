#include "Generation/MazeGrid.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "Generation/MazeGenerator.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeGridDimensionsTest, "MazeExplorer.Grid.Dimensions",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeGridDimensionsTest::RunTest(const FString& Parameters)
{
    FMazeGrid Grid;
    TestTrue(TEXT("Empty grid blocks reads"), Grid.GetCell(0, 0) == EMazeCell::Wall);
    TestFalse(TEXT("Empty grid rejects writes"), Grid.TrySetCell(0, 0, EMazeCell::Open));
    TestTrue(TEXT("Single cell is valid"), Grid.TryInitialize(1, 1));
    TestTrue(TEXT("Single cell is writable"), Grid.TrySetCell(0, 0, EMazeCell::Open));

    TestFalse(TEXT("Zero width"), Grid.TryInitialize(0, 3));
    TestFalse(TEXT("Zero height"), Grid.TryInitialize(3, 0));
    TestFalse(TEXT("Negative width"), Grid.TryInitialize(-1, 3));
    TestFalse(TEXT("Negative height"), Grid.TryInitialize(3, -1));
    TestFalse(TEXT("Two negatives"), Grid.TryInitialize(-2, -2));
    TestFalse(TEXT("Cell count exceeds int32"), Grid.TryInitialize(65536, 65536));
    TestEqual(TEXT("Width preserved"), Grid.GetWidth(), 1);
    TestEqual(TEXT("Height preserved"), Grid.GetHeight(), 1);
    TestTrue(TEXT("Cell preserved"), Grid.GetCell(0, 0) == EMazeCell::Open);

    TestTrue(TEXT("Reinitialize"), Grid.TryInitialize(1, 1));
    TestTrue(TEXT("Reset to wall"), Grid.GetCell(0, 0) == EMazeCell::Wall);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeGridIndexTest, "MazeExplorer.Grid.Indexing",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeGridIndexTest::RunTest(const FString& Parameters)
{
    FMazeGrid Grid;
    TestTrue(TEXT("Rectangular grid"), Grid.TryInitialize(5, 3));
    TestEqual(TEXT("Top left"), Grid.GetIndex(0, 0), 0);
    TestEqual(TEXT("Top right"), Grid.GetIndex(4, 0), 4);
    TestEqual(TEXT("Bottom left"), Grid.GetIndex(0, 2), 10);
    TestEqual(TEXT("Bottom right"), Grid.GetIndex(4, 2), 14);
    TestEqual(TEXT("Next row"), Grid.GetIndex(0, 1), 5);

    // These corners would alias (-1, 1) and (5, 1) if only the flat index were checked.
    TestTrue(TEXT("Open top right"), Grid.TrySetCell(4, 0, EMazeCell::Open));
    TestTrue(TEXT("Open bottom left"), Grid.TrySetCell(0, 2, EMazeCell::Open));
    const TFunction<void(int32, int32)> CheckOutside = [this, &Grid](int32 X, int32 Y)
    {
        const FString Point = FString::Printf(TEXT("(%d, %d)"), X, Y);
        TestEqual(Point + TEXT(" has no index"), Grid.GetIndex(X, Y), INDEX_NONE);
        TestTrue(Point + TEXT(" blocked"), Grid.GetCell(X, Y) == EMazeCell::Wall);
        TestFalse(Point + TEXT(" rejects write"), Grid.TrySetCell(X, Y, EMazeCell::Wall));
    };
    CheckOutside(-1, 1);
    CheckOutside(5, 1);
    CheckOutside(2, -1);
    CheckOutside(2, 3);
    CheckOutside(MIN_int32, MAX_int32);
    TestTrue(TEXT("Top right preserved"), Grid.GetCell(4, 0) == EMazeCell::Open);
    TestTrue(TEXT("Bottom left preserved"), Grid.GetCell(0, 2) == EMazeCell::Open);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeGridNeighboursTest, "MazeExplorer.Grid.Neighbours",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeGridNeighboursTest::RunTest(const FString& Parameters)
{
    FMazeGrid Grid;
    TestTrue(TEXT("Create 7 by 5 grid"), Grid.TryInitialize(7, 5));
    TestTrue(TEXT("Interior starts solid"), Grid.GetCell(3, 2) == EMazeCell::Wall);
    TestTrue(TEXT("Open interior"), Grid.TrySetCell(3, 2, EMazeCell::Open));

    // Check all four neighbours, the entire perimeter and every other interior cell.
    for (int32 Y = 0; Y < 5; ++Y)
    {
        for (int32 X = 0; X < 7; ++X)
        {
            const EMazeCell Expected = X == 3 && Y == 2 ? EMazeCell::Open : EMazeCell::Wall;
            TestTrue(FString::Printf(TEXT("Expected state at (%d, %d)"), X, Y), Grid.GetCell(X, Y) == Expected);
        }
    }
    return true;
}

static FString DescribeGrid(const FMazeGrid& Grid)
{
    FString Rows;
    for (int32 Y = 0; Y < Grid.GetHeight(); ++Y)
    {
        if (Y > 0)
        {
            Rows.AppendChar(TEXT('/'));
        }
        for (int32 X = 0; X < Grid.GetWidth(); ++X)
        {
            Rows.AppendChar(Grid.GetCell(X, Y) == EMazeCell::Open ? TEXT('.') : TEXT('#'));
        }
    }
    return Rows;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeGeneratorSeedsTest, "MazeExplorer.Generation.Seeds",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeGeneratorSeedsTest::RunTest(const FString& Parameters)
{
    TSet<FString> Layouts;
    const int32 FreshSeed = MazeGenerator::MakeRandomSeed();
    for (int32 Index = 0; Index <= 32; ++Index)
    {
        const int32 Seed = Index == 32 ? FreshSeed : Index - 16;
        const FString Label = FString::Printf(TEXT("9x7 seed %d"), Seed);
        FMazeLayout Original;
        FMazeLayout Replay;
        if (!TestTrue(Label + TEXT(" generated"), MazeGenerator::TryGenerate(9, 7, Seed, Original))
            || !TestTrue(Label + TEXT(" replayed"), MazeGenerator::TryGenerate(9, 7, Seed, Replay)))
        {
            return false;
        }
        const FString Rows = DescribeGrid(Original.Grid);
        TestEqual(Label + TEXT(" cells"), DescribeGrid(Replay.Grid), Rows);
        TestEqual(Label + TEXT(" start"), Replay.Start, Original.Start);
        TestEqual(Label + TEXT(" direction"), Replay.FirstDirection, Original.FirstDirection);
        TestEqual(Label + TEXT(" exit"), Replay.Exit, Original.Exit);
        AddInfo(FString::Printf(TEXT("%s step (%d,%d) %s"), *Label,
            Original.FirstDirection.X, Original.FirstDirection.Y, *Rows));
        if (Index < 32)
        {
            Layouts.Add(Rows);
        }
    }
    AddInfo(FString::Printf(TEXT("%d distinct layouts for seeds -16 through 15"), Layouts.Num()));
    TestTrue(TEXT("Different fixed seeds vary the cells"), Layouts.Num() > 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeGeneratorSmallTest, "MazeExplorer.Generation.Small",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeGeneratorSmallTest::RunTest(const FString& Parameters)
{
    FMazeLayout Layout;
    TestFalse(TEXT("One room has no first step"), MazeGenerator::TryGenerate(3, 3, 42, Layout));
    TestFalse(TEXT("No interior column"), MazeGenerator::TryGenerate(2, 7, 42, Layout));
    TestFalse(TEXT("Grid overflow"), MazeGenerator::TryGenerate(65536, 65536, 42, Layout));

    const FIntPoint Sizes[] = {{5, 3}, {3, 5}, {6, 6}, {7, 5}};
    for (const FIntPoint Size : Sizes)
    {
        const FString Label = FString::Printf(TEXT("%dx%d seed 42"), Size.X, Size.Y);
        if (!TestTrue(Label + TEXT(" generated"), MazeGenerator::TryGenerate(Size.X, Size.Y, 42, Layout)))
        {
            return false;
        }
        const FMazeGrid& Grid = Layout.Grid;
        TestEqual(Label + TEXT(" width"), Grid.GetWidth(), Size.X);
        TestEqual(Label + TEXT(" height"), Grid.GetHeight(), Size.Y);
        const FIntPoint Step = Layout.FirstDirection;
        TestEqual(Label + TEXT(" cardinal step"), FMath::Abs(Step.X) + FMath::Abs(Step.Y), 1);
        const FIntPoint First = Layout.Start + Step;
        TestTrue(Label + TEXT(" open start"), Grid.GetCell(Layout.Start.X, Layout.Start.Y) == EMazeCell::Open);
        TestTrue(Label + TEXT(" open neighbour"), Grid.GetCell(First.X, First.Y) == EMazeCell::Open);

        int32 OpenCount = 0;
        for (int32 Y = 0; Y < Size.Y; ++Y)
        {
            for (int32 X = 0; X < Size.X; ++X)
            {
                const bool bOpen = Grid.GetCell(X, Y) == EMazeCell::Open;
                OpenCount += bOpen;
                if (X == 0 || Y == 0 || X == Size.X - 1 || Y == Size.Y - 1)
                {
                    TestFalse(Label + FString::Printf(TEXT(" border (%d,%d)"), X, Y), bOpen);
                }
                else if (X % 2 == 1 && Y % 2 == 1)
                {
                    TestTrue(Label + FString::Printf(TEXT(" room (%d,%d)"), X, Y), bOpen);
                }
            }
        }
        const int32 RoomCount = ((Size.X - 1) / 2) * ((Size.Y - 1) / 2);
        TestEqual(Label + TEXT(" rooms and one passage per new room"), OpenCount, 2 * RoomCount - 1);
        AddInfo(Label + TEXT(" ") + DescribeGrid(Grid));
    }
    return true;
}

// Walk one cell at a time from the reported start, without assuming any room or passage pattern.
static int32 MeasurePaths(const FMazeGrid& Grid, FIntPoint Start, TArray<int32>& Distances)
{
    Distances.Init(INDEX_NONE, Grid.GetWidth() * Grid.GetHeight());
    TArray<FIntPoint> Queue;
    Queue.Add(Start);
    Distances[Grid.GetIndex(Start.X, Start.Y)] = 0;

    const FIntPoint Neighbours[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (int32 Head = 0; Head < Queue.Num(); ++Head)
    {
        const FIntPoint Current = Queue[Head];
        for (const FIntPoint Offset : Neighbours)
        {
            const FIntPoint Next = Current + Offset;
            const int32 Index = Grid.GetIndex(Next.X, Next.Y);
            if (Index == INDEX_NONE || Distances[Index] != INDEX_NONE || Grid.GetCell(Next.X, Next.Y) != EMazeCell::Open)
            {
                continue;
            }
            Distances[Index] = Distances[Grid.GetIndex(Current.X, Current.Y)] + 1;
            Queue.Add(Next);
        }
    }
    return Queue.Num();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeReachabilityTest, "MazeExplorer.Generation.Reachability",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

static int32 CheckPerimeter(FAutomationTestBase& Test, const FMazeGrid& Grid, const FString& Label)
{
    const FIntPoint Size(Grid.GetWidth(), Grid.GetHeight());
    int32 OpenCount = 0;
    for (int32 Y = 0; Y < Size.Y; ++Y)
    {
        for (int32 X = 0; X < Size.X; ++X)
        {
            const EMazeCell Cell = Grid.GetCell(X, Y);
            OpenCount += Cell == EMazeCell::Open;
            if ((X == 0 || Y == 0 || X == Size.X - 1 || Y == Size.Y - 1) && Cell != EMazeCell::Wall)
            {
                Test.AddError(Label + FString::Printf(TEXT(" unsealed border at (%d,%d)"), X, Y));
            }
        }
    }
    return OpenCount;
}

bool FMazeReachabilityTest::RunTest(const FString& Parameters)
{
    const FIntPoint DefaultSize(31, 31);
    const FIntPoint MaximumSize(101, 101);
    const FIntPoint Sizes[] = {{5, 3}, {3, 5}, {5, 5}, {6, 8}, {17, 10}, DefaultSize, MaximumSize};
    const int32 Seeds[] = {MIN_int32, -1234567, -1, 0, 1, 7, 42, MAX_int32};
    for (const FIntPoint Size : Sizes)
    {
        for (const int32 Seed : Seeds)
        {
            const FString Label = FString::Printf(TEXT("%dx%d seed %d"), Size.X, Size.Y, Seed);
            FMazeLayout Layout;
            const FMazeGrid& Grid = Layout.Grid;
            if (!TestTrue(Label + TEXT(" generated"), MazeGenerator::TryGenerate(Size.X, Size.Y, Seed, Layout))
                || !TestEqual(Label + TEXT(" width"), Grid.GetWidth(), Size.X)
                || !TestEqual(Label + TEXT(" height"), Grid.GetHeight(), Size.Y))
            {
                continue;
            }

            const FIntPoint Start = Layout.Start;
            const FIntPoint Step = Layout.FirstDirection;
            const bool bInterior = Start.X > 0 && Start.X < Size.X - 1 && Start.Y > 0 && Start.Y < Size.Y - 1;
            const bool bCardinal = (Step.X == 0 && (Step.Y == 1 || Step.Y == -1))
                || (Step.Y == 0 && (Step.X == 1 || Step.X == -1));
            if (!TestTrue(Label + TEXT(" open interior start ") + Start.ToString(),
                    bInterior && Grid.GetCell(Start.X, Start.Y) == EMazeCell::Open)
                || !TestTrue(Label + TEXT(" clear first step ") + Step.ToString(),
                    bCardinal && Grid.GetCell(Start.X + Step.X, Start.Y + Step.Y) == EMazeCell::Open))
            {
                continue;
            }

            const int32 OpenCount = CheckPerimeter(*this, Grid, Label);
            TArray<int32> Distances;
            const int32 Reached = MeasurePaths(Grid, Start, Distances);
            TestEqual(Label + TEXT(" reachable open cells"), Reached, OpenCount);
            const FIntPoint Exit = Layout.Exit;
            const int32 Index = Grid.GetIndex(Exit.X, Exit.Y);
            const int32 Distance = Distances.IsValidIndex(Index) ? Distances[Index] : INDEX_NONE;
            TestTrue(Label + TEXT(" reachable exit beyond start"), Distance > 0);
            TestEqual(Label + TEXT(" maximum shortest path"), Distance, FMath::Max(Distances));
            AddInfo(FString::Printf(TEXT("%s start (%d,%d) step (%d,%d) reached %d/%d exit (%d,%d) distance %d"),
                *Label, Start.X, Start.Y, Step.X, Step.Y, Reached, OpenCount, Exit.X, Exit.Y, Distance));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeInvalidSizesTest, "MazeExplorer.Generation.InvalidSizes",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeInvalidSizesTest::RunTest(const FString& Parameters)
{
    const FIntPoint InvalidSizes[] = {
        {-1, 5}, {5, -1}, {0, 5}, {5, 0}, {2, 5}, {5, 2},
        {3, 3}, {4, 3}, {3, 4}, {4, 4}, {65536, 65536}
    };
    const int32 Seed = 42;
    for (const FIntPoint Size : InvalidSizes)
    {
        FMazeLayout Layout;
        const FString Label = FString::Printf(TEXT("%dx%d seed %d"), Size.X, Size.Y, Seed);
        TestFalse(Label + TEXT(" must be rejected"), MazeGenerator::TryGenerate(Size.X, Size.Y, Seed, Layout));
    }
    return true;
}

#endif
