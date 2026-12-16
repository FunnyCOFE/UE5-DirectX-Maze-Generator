#include "Rendering/MazeActor.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CollisionShape.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Generation/MazeGenerator.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

// Frame the maze with a one-cell margin, +X right and +Y down. On success the
// latent command owns cleanup so the actor survives until the screenshot is saved.
static bool QueueOverhead(FAutomationTestBase& Test, AMazeActor* Maze, UInstancedStaticMeshComponent* Walls,
    const FMazeGrid& Grid, const FString& Name)
{
    UWorld* World = Maze->GetWorld();
    const int32 WallCount = Walls->GetInstanceCount();
    const float Width = (Grid.GetWidth() + 2) * AMazeActor::CellSizeCm;
    const float Aspect = float(Grid.GetWidth() + 2) / (Grid.GetHeight() + 2);
    const FVector Center = Maze->GetActorLocation() +
        FVector(Grid.GetWidth(), Grid.GetHeight(), 0) * (AMazeActor::CellSizeCm * 0.5);
    APlayerController* Player = World->GetFirstPlayerController();
    if (!Test.TestNotNull(TEXT("Local player"), Player))
    {
        return false;
    }
    auto* Camera = World->SpawnActor<ACameraActor>(Center + FVector(0, 0, 2500), FRotator(-90, -90, 0));
    if (!Test.TestNotNull(TEXT("Inspection camera"), Camera))
    {
        return false;
    }
    Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
    Camera->GetCameraComponent()->SetOrthoWidth(Width);
    Camera->GetCameraComponent()->SetAspectRatio(Aspect);
    FString Directory;
    if (!FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
    {
        Directory = FPaths::AutomationDir();
    }
    const FString Filename = Directory / Name;
    const TWeakObjectPtr<AActor> Previous = Player->GetViewTarget();
    const TWeakObjectPtr<APlayerController> Viewer = Player;
    const TWeakObjectPtr<ACameraActor> View = Camera;
    const TWeakObjectPtr<AMazeActor> Subject = Maze;
    const TWeakObjectPtr<UInstancedStaticMeshComponent> Component = Walls;
    // Keep the startup maze out of the isolated wall and floor reference images.
    TArray<TWeakObjectPtr<AMazeActor>> HiddenMazes;
    for (TActorIterator<AMazeActor> It(World); It; ++It)
    {
        if (*It != Maze && !It->IsHidden())
        {
            HiddenMazes.Add(*It);
            It->SetActorHiddenInGame(true);
        }
    }
    Player->SetViewTarget(Camera);
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
    ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([Filename] {
        FScreenshotRequest::RequestScreenshot(Filename, false, false);
    }, 1.0f));
    ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !FScreenshotRequest::IsScreenshotRequested(); },
        [&Test] {
            FScreenshotRequest::Reset();
            Test.AddError(TEXT("Timed out waiting for the overhead screenshot"));
            return true;
        }));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, &Test] {
        Test.TestTrue(TEXT("Saved overhead view"), IFileManager::Get().FileSize(*Filename) > 0);
        Test.TestTrue(TEXT("Wall count unchanged after capture"),
            Component.IsValid() && Component->GetInstanceCount() == WallCount);
        if (Viewer.IsValid()) { Viewer->SetViewTarget(Previous.Get()); }
        for (const auto& Hidden : HiddenMazes)
        {
            if (Hidden.IsValid()) { Hidden->SetActorHiddenInGame(false); }
        }
        if (View.IsValid()) { View->Destroy(); }
        if (Subject.IsValid()) { Subject->Destroy(); }
        return true;
    }));
    return true;
}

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
    TestFalse(TEXT("Reject empty grid"), Maze->BuildMaze(Grid));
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
    if (!TestNotNull(TEXT("Wall component"), Walls) || !TestTrue(TEXT("Build walls"), Maze->BuildMaze(Grid)))
    {
        return false;
    }
    TestFalse(TEXT("No per-frame construction"), Maze->PrimaryActorTick.bCanEverTick);
    TestTrue(TEXT("Change source after build"), Grid.TrySetCell(0, 0, EMazeCell::Open));
    TestFalse(TEXT("Reject second build"), Maze->BuildMaze(Grid));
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
        // Preserve the original wall-only silhouette for RENDER-001 comparisons.
        for (USceneComponent* Child : Walls->GetAttachChildren())
        {
            Child->SetVisibility(false);
        }
        bCleanupAfterCapture = QueueOverhead(*this, Maze, Walls, Grid, TEXT("Overhead.png"));
    }
    return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FMazeFloorTest, "MazeExplorer.Rendering.Floor",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

void FMazeFloorTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
    Names.Add(TEXT("9x7"));
    Names.Add(TEXT("31x31"));
    Commands = Names;
}

bool FMazeFloorTest::RunTest(const FString& Parameters)
{
    const FIntPoint Dimensions = Parameters == TEXT("9x7") ? FIntPoint(9, 7) : FIntPoint(31, 31);
    FMazeLayout Layout;
    UWorld* World = GEngine->GetCurrentPlayWorld();
    if (!TestNotNull(TEXT("Run in a game world"), World) ||
        !TestTrue(TEXT("Generate layout"), MazeGenerator::TryGenerate(Dimensions.X, Dimensions.Y, 0, Layout)))
    {
        return false;
    }

    const FMazeGrid& Grid = Layout.Grid;
    // Keep pawn-channel probes clear of the startup maze and its blocking walls.
    const FVector Origin(500, -800 - Dimensions.Y * AMazeActor::CellSizeCm, 50);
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

    auto* Walls = Maze->FindComponentByClass<UInstancedStaticMeshComponent>();
    TInlineComponentArray<UStaticMeshComponent*> Meshes(Maze);
    Meshes.Remove(Walls);
    if (!TestNotNull(TEXT("Wall component"), Walls) || !TestEqual(TEXT("One floor"), Meshes.Num(), 1) ||
        !TestTrue(TEXT("Build maze"), Maze->BuildMaze(Grid)))
    {
        return false;
    }
    UStaticMeshComponent* Floor = Meshes[0];
    auto* Sun = Maze->FindComponentByClass<UDirectionalLightComponent>();
    TestTrue(TEXT("Inspection light enabled"), Sun && Sun->IsVisible() && Sun->Intensity > 0);
    const FBox Bounds = Floor->CalcBounds(Floor->GetComponentTransform()).GetBox();
    const FVector Size = FVector(Grid.GetWidth(), Grid.GetHeight(), 0) * AMazeActor::CellSizeCm;
    TestEqual(TEXT("Floor starts at outer corner"), FVector(Bounds.Min.X, Bounds.Min.Y, Bounds.Max.Z), Origin);
    TestEqual(TEXT("Floor ends at opposite corner"), Bounds.Max, Origin + Size);
    const FBox WallBounds = Walls->CalcBounds(Walls->GetComponentTransform()).GetBox();
    TestEqual(TEXT("Top meets wall bases"), Bounds.Max.Z, WallBounds.Min.Z);

    const FVector Start = Maze->CellToWorld(Layout.Start);
    FHitResult Ground;
    TestTrue(TEXT("Character capsule finds walkable ground at start"),
        World->SweepSingleByChannel(Ground, Start + FVector(0, 0, 120), Start + FVector(0, 0, 80),
            FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(42, 96)) &&
        Ground.GetComponent() == Floor && GetDefault<UCharacterMovementComponent>()->IsWalkable(Ground));

    // Probe the slab directly under walls, and use real pawn-channel world queries in corridors.
    auto CheckFloor = [&](FVector Point, bool bFloorOnly)
    {
        const FVector Delta(0, 0, 50);
        FHitResult Hit;
        const bool bHit = bFloorOnly
            ? Floor->LineTraceComponent(Hit, Point + Delta, Point - Delta, FCollisionQueryParams::DefaultQueryParam)
            : World->LineTraceSingleByChannel(Hit, Point + Delta, Point - Delta, ECC_Pawn);
        TestTrue(FString::Printf(TEXT("Level floor at %s"), *Point.ToString()),
            bHit && Hit.GetComponent() == Floor && Hit.ImpactPoint.Equals(Point, 0.1) &&
            Hit.ImpactNormal.Equals(FVector::UpVector, 0.001));
    };
    CheckFloor(Origin + Size * 0.5, true);
    for (double X : {1.0, Size.X - 1.0})
    {
        for (double Y : {1.0, Size.Y - 1.0})
        {
            CheckFloor(Origin + FVector(X, Y, 0), true);
        }
    }

    int32 WallHits = 0;
    int32 Centers = 0;
    int32 Joins = 0;
    for (int32 Y = 0; Y < Grid.GetHeight(); ++Y)
    {
        for (int32 X = 0; X < Grid.GetWidth(); ++X)
        {
            const FVector Center = Maze->CellToWorld({X, Y});
            if (Grid.GetCell(X, Y) == EMazeCell::Wall)
            {
                const FVector Top = Center + FVector(0, 0, AMazeActor::WallHeightCm);
                FHitResult Hit;
                if (TestTrue(FString::Printf(TEXT("Wall blocks pawn at (%d,%d)"), X, Y),
                    World->LineTraceSingleByChannel(Hit, Top + FVector(0, 0, 50), Center, ECC_Pawn) &&
                    Hit.GetComponent() == Walls && Hit.ImpactPoint.Equals(Top, 0.1)))
                {
                    ++WallHits;
                }
                continue;
            }
            CheckFloor(Center, false);
            ++Centers;
            for (FIntPoint Next : {FIntPoint(X + 1, Y), FIntPoint(X, Y + 1)})
            {
                if (Grid.GetCell(Next.X, Next.Y) == EMazeCell::Open)
                {
                    CheckFloor((Center + Maze->CellToWorld(Next)) * 0.5, false);
                    ++Joins;
                }
            }
        }
    }
    TestTrue(TEXT("Multiple connected corridor cells"), Centers > 1 && Joins > 0);
    TestEqual(TEXT("Every wall blocks the pawn channel"), WallHits, Walls->GetInstanceCount());
    AddInfo(FString::Printf(TEXT("%s floor=%s probes=5 corridor centers=%d joins=%d blocking walls=%d"),
        *Parameters, *Bounds.ToString(), Centers, Joins, WallHits));

    if (FParse::Param(FCommandLine::Get(), TEXT("MazeFloorCapture")))
    {
        bCleanupAfterCapture = QueueOverhead(*this, Maze, Walls, Grid, TEXT("Floor-") + Parameters + TEXT(".png"));
    }
    return true;
}

#endif
