#include "Generation/MazeGrid.h"

#if WITH_DEV_AUTOMATION_TESTS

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
    auto CheckOutside = [this, &Grid](int32 X, int32 Y)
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

#endif
