#include "Rendering/MazeActor.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Generation/MazeGrid.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeWallsTest, "MazeExplorer.Rendering.Walls",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeWallsTest::RunTest(const FString& Parameters)
{
    // Fixed copy of the GEN-001 seed 0 sample so this test does not depend on DFS ordering.
    constexpr TCHAR Rows[][10] = {
        TEXT("#########"),
        TEXT("#...#...#"),
        TEXT("###.###.#"),
        TEXT("#...#...#"),
        TEXT("#.###.#.#"),
        TEXT("#.....#.#"),
        TEXT("#########")
    };
    UWorld* World = GEngine->GetCurrentPlayWorld();
    if (!TestNotNull(TEXT("Run in a game world"), World))
    {
        return false;
    }

    const FVector Origin(500.0, -800.0, 50.0);
    AMazeActor* Maze = World->SpawnActor<AMazeActor>(Origin, FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Maze actor"), Maze))
    {
        return false;
    }
    bool bCleanupAfterCapture = false;
    ON_SCOPE_EXIT
    {
        if (!bCleanupAfterCapture)
        {
            Maze->Destroy();
        }
    };

    FMazeGrid Grid;
    TestFalse(TEXT("Reject empty grid"), Maze->BuildWalls(Grid));
    if (!TestTrue(TEXT("Initialize grid"), Grid.TryInitialize(9, 7)))
    {
        return false;
    }
    for (int32 Y = 0; Y < 7; ++Y)
    {
        for (int32 X = 0; X < 9; ++X)
        {
            if (Rows[Y][X] == '.' && !Grid.TrySetCell(X, Y, EMazeCell::Open))
            {
                AddError(TEXT("Could not open fixture cell"));
                return false;
            }
        }
    }

    auto* Walls = Maze->FindComponentByClass<UInstancedStaticMeshComponent>();
    if (!TestNotNull(TEXT("Wall component"), Walls) || !TestTrue(TEXT("Build walls"), Maze->BuildWalls(Grid)))
    {
        return false;
    }
    TestFalse(TEXT("No per-frame construction"), Maze->PrimaryActorTick.bCanEverTick);
    TestTrue(TEXT("Change source after build"), Grid.TrySetCell(0, 0, EMazeCell::Open));
    TestFalse(TEXT("Reject second build"), Maze->BuildWalls(Grid));
    TestEqual(TEXT("One batch of 40 walls"), Walls->GetInstanceCount(), 40);
    TestEqual(TEXT("Start at floor level"), Maze->CellToWorld({1, 1}), Origin + FVector(300, 300, 0));
    const FBox Bounds = Walls->CalcBounds(Walls->GetComponentTransform()).GetBox();
    TestEqual(TEXT("Outer corner at base"), Bounds.Min, Origin);
    TestEqual(TEXT("Opposite top corner"), Bounds.Max, Origin + FVector(1800, 1400, 300));

    int32 Index = 0;
    for (int32 Y = 0; Y < 7; ++Y)
    {
        for (int32 X = 0; X < 9; ++X)
        {
            if (Rows[Y][X] == '#')
            {
                FTransform Actual;
                const FVector Center = Origin + FVector(100 + X * 200, 100 + Y * 200, 150);
                const FTransform Expected(FQuat::Identity, Center, FVector(2, 2, 3));
                TestTrue(FString::Printf(TEXT("World transform at (%d,%d)"), X, Y),
                    Walls->GetInstanceTransform(Index++, Actual, /*bWorldSpace=*/true) && Actual.Equals(Expected));
            }
        }
    }
    AddInfo(FString::Printf(TEXT("9x7 instances=%d bounds=%s"), Walls->GetInstanceCount(), *Bounds.ToString()));

    // Optional standalone inspection. Frame the whole grid with +X right and +Y down.
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeWallCapture")))
    {
        APlayerController* Player = World->GetFirstPlayerController();
        if (!TestNotNull(TEXT("Local player"), Player))
        {
            return false;
        }
        auto* Camera = World->SpawnActor<ACameraActor>(Origin + FVector(900, 700, 2500), FRotator(-90, -90, 0));
        if (!TestNotNull(TEXT("Inspection camera"), Camera))
        {
            return false;
        }
        Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
        Camera->GetCameraComponent()->SetOrthoWidth(2200);
        Camera->GetCameraComponent()->SetAspectRatio(11.0f / 9.0f);
        FString Directory;
        if (!FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
        {
            Directory = FPaths::AutomationDir();
        }
        const FString Filename = Directory / TEXT("Overhead.png");
        const TWeakObjectPtr<AActor> Previous = Player->GetViewTarget();
        const TWeakObjectPtr<APlayerController> Viewer = Player;
        const TWeakObjectPtr<ACameraActor> View = Camera;
        const TWeakObjectPtr<AMazeActor> Subject = Maze;
        const TWeakObjectPtr<UInstancedStaticMeshComponent> Component = Walls;
        Player->SetViewTarget(Camera);
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
        ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([Filename] {
            FScreenshotRequest::RequestScreenshot(Filename, false, false);
        }, 1.0f));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !FScreenshotRequest::IsScreenshotRequested(); },
            [this] {
                FScreenshotRequest::Reset();
                AddError(TEXT("Timed out waiting for the overhead screenshot"));
                return true;
            }));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, this] {
            TestTrue(TEXT("Saved overhead view"), IFileManager::Get().FileSize(*Filename) > 0);
            TestTrue(TEXT("Still 40 walls after capture"), Component.IsValid() && Component->GetInstanceCount() == 40);
            if (Viewer.IsValid()) { Viewer->SetViewTarget(Previous.Get()); }
            if (View.IsValid()) { View->Destroy(); }
            if (Subject.IsValid()) { Subject->Destroy(); }
            return true;
        }));
        bCleanupAfterCapture = true;
    }
    return true;
}

#endif
