#include "Rendering/MazeActor.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/BoxComponent.h"
#include "GameFramework/PlayerController.h"
#include "Generation/MazeGenerator.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Tests/AutomationCommon.h"
#include "Tests/MazeTestHelpers.h"
#include "Tests/MazeWorldChecks.h"

struct FScopedMazeFixture
{
    explicit FScopedMazeFixture(UWorld& World, FVector Origin)
        : Maze(World.SpawnActor<AMazeActor>(Origin, FRotator::ZeroRotator))
    {
    }

    ~FScopedMazeFixture()
    {
        if (Maze && !bCleanupAfterCapture)
        {
            Maze->Destroy();
        }
    }

    AMazeActor* Maze;
    bool bCleanupAfterCapture = false;
};

static TArray<TWeakObjectPtr<AMazeActor>> HideOtherMazes(AMazeActor* Maze)
{
    // Keep the startup maze out of the isolated wall and floor reference images.
    TArray<TWeakObjectPtr<AMazeActor>> HiddenMazes;
    for (TActorIterator<AMazeActor> It(Maze->GetWorld()); It; ++It)
    {
        if (*It == Maze || It->IsHidden())
        {
            continue;
        }
        HiddenMazes.Add(*It);
        It->SetActorHiddenInGame(true);
    }
    return HiddenMazes;
}

// Frame the maze with a one-cell margin, +X right and +Y down. On success the
// latent command owns cleanup so the actor survives until the screenshot is saved.
static bool QueueOverhead(FAutomationTestBase& Test, AMazeActor* Maze, UInstancedStaticMeshComponent* Walls,
    const FMazeGrid& Grid, const FString& Name)
{
    UWorld* World = Maze->GetWorld();
    const int32 WallCount = Walls->GetInstanceCount();
    const float Width = (Grid.GetWidth() + 2) * Maze->Geometry.CellSizeCm;
    const float Aspect = float(Grid.GetWidth() + 2) / (Grid.GetHeight() + 2);
    const FVector Center = Maze->GetActorLocation() +
        FVector(Grid.GetWidth(), Grid.GetHeight(), 0.0) * (Maze->Geometry.CellSizeCm * 0.5);
    APlayerController* Player = World->GetFirstPlayerController();
    if (!Test.TestNotNull(TEXT("Local player"), Player))
    {
        return false;
    }
    ACameraActor* Camera = World->SpawnActor<ACameraActor>(Center + FVector(0.0, 0.0, 2500.0), FRotator(-90.0, -90.0, 0.0));
    if (!Test.TestNotNull(TEXT("Inspection camera"), Camera))
    {
        return false;
    }
    Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
    Camera->GetCameraComponent()->SetOrthoWidth(Width);
    Camera->GetCameraComponent()->SetAspectRatio(Aspect);
    const TWeakObjectPtr<AActor> Previous = Player->GetViewTarget();
    const TWeakObjectPtr<APlayerController> Viewer = Player;
    const TWeakObjectPtr<ACameraActor> View = Camera;
    const TWeakObjectPtr<AMazeActor> Subject = Maze;
    const TWeakObjectPtr<UInstancedStaticMeshComponent> Component = Walls;
    const TArray<TWeakObjectPtr<AMazeActor>> HiddenMazes = HideOtherMazes(Maze);
    Player->SetViewTarget(Camera);
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
    MazeTests::QueueScreenshot(Test, Name, 1.f);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, &Test] {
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

// Fixed copy of the GEN-001 seed 0 sample so this test does not depend on DFS ordering.
constexpr TCHAR WallSample[][10] = {
    TEXT("#########"),
    TEXT("#...#...#"),
    TEXT("###.###.#"),
    TEXT("#...#...#"),
    TEXT("#.###.#.#"),
    TEXT("#.....#.#"),
    TEXT("#########")
};

static bool MakeWallSample(FAutomationTestBase& Test, FMazeGrid& Grid)
{
    if (!Test.TestTrue(TEXT("Initialize grid"), Grid.TryInitialize(9, 7)))
    {
        return false;
    }
    for (int32 Y = 0; Y < 7; ++Y)
    {
        for (int32 X = 0; X < 9; ++X)
        {
            if (WallSample[Y][X] == '.' && !Grid.TrySetCell(X, Y, EMazeCell::Open))
            {
                Test.AddError(TEXT("Could not open fixture cell"));
                return false;
            }
        }
    }
    return true;
}

static void CheckWallTransforms(FAutomationTestBase& Test, UInstancedStaticMeshComponent* Walls, FVector Origin)
{
    int32 Index = 0;
    for (int32 Y = 0; Y < 7; ++Y)
    {
        for (int32 X = 0; X < 9; ++X)
        {
            if (WallSample[Y][X] != '#')
            {
                continue;
            }
            FTransform Actual;
            const FVector Center = Origin + FVector(100.0 + X * 200.0, 100.0 + Y * 200.0, 150.0);
            const FTransform Expected(FQuat::Identity, Center, FVector(2.0, 2.0, 3.0));
            Test.TestTrue(FString::Printf(TEXT("World transform at (%d,%d)"), X, Y),
                Walls->GetInstanceTransform(Index++, Actual, /*bWorldSpace=*/true) && Actual.Equals(Expected));
        }
    }
}

static void CheckInvalidStarts(FAutomationTestBase& Test, AMazeActor* Maze)
{
    FMazeLayout Layout;
    if (!Test.TestTrue(TEXT("Generate start fixture"), MazeGenerator::TryGenerate(9, 7, 0, Layout)))
    {
        return;
    }
    const FIntPoint Step = Layout.FirstDirection;
    Layout.FirstDirection = Step * 2;
    Test.TestFalse(TEXT("Reject a non-adjacent direction"), Maze->BuildMaze(Layout));
    Layout.FirstDirection = {1, 1};
    Test.TestFalse(TEXT("Reject a diagonal direction"), Maze->BuildMaze(Layout));
    Layout.FirstDirection = Step;
    Layout.Start = {-1, -1};
    Test.TestFalse(TEXT("Reject a missing start"), Maze->BuildMaze(Layout));
    Layout.Start = {0, 0};
    Test.TestFalse(TEXT("Reject a start in a wall"), Maze->BuildMaze(Layout));
}

bool FMazeWallsTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    if (!TestNotNull(TEXT("Run in a game world"), World))
    {
        return false;
    }

    const FVector Origin(500.0, -800.0, 50.0);
    FScopedMazeFixture Fixture(*World, Origin);
    AMazeActor* Maze = Fixture.Maze;
    if (!TestNotNull(TEXT("Maze actor"), Maze))
    {
        return false;
    }
    FMazeGrid Grid;
    TestFalse(TEXT("Reject empty grid"), Maze->BuildMaze(Grid));
    CheckInvalidStarts(*this, Maze);
    if (!MakeWallSample(*this, Grid))
    {
        return false;
    }
    TestFalse(TEXT("Reject a wall as the exit"), Maze->BuildMaze(Grid, FIntPoint(0, 0)));
    TestFalse(TEXT("Reject an exit with two open neighbors"), Maze->BuildMaze(Grid, FIntPoint(2, 1)));
    UInstancedStaticMeshComponent* Walls = Cast<UInstancedStaticMeshComponent>(Maze->GetRootComponent());
    if (!TestNotNull(TEXT("Wall component"), Walls) || !TestTrue(TEXT("Build walls"), Maze->BuildMaze(Grid)))
    {
        return false;
    }
    TestFalse(TEXT("No per-frame construction"), Maze->PrimaryActorTick.bCanEverTick);
    TestTrue(TEXT("Change source after build"), Grid.TrySetCell(0, 0, EMazeCell::Open));
    TestFalse(TEXT("Reject second build"), Maze->BuildMaze(Grid));
    TestEqual(TEXT("One batch of 40 walls"), Walls->GetInstanceCount(), 40);
    TestEqual(TEXT("Start at floor level"), Maze->CellToWorld({1, 1}), Origin + FVector(300.0, 300.0, 0.0));
    const FBox Bounds = Walls->CalcBounds(Walls->GetComponentTransform()).GetBox();
    TestEqual(TEXT("Outer corner at base"), Bounds.Min, Origin);
    TestEqual(TEXT("Opposite top corner"), Bounds.Max, Origin + FVector(1800.0, 1400.0, 300.0));

    CheckWallTransforms(*this, Walls, Origin);
    AddInfo(FString::Printf(TEXT("9x7 instances=%d bounds=%s"), Walls->GetInstanceCount(), *Bounds.ToString()));

    // Optional standalone inspection. Frame the whole grid with +X right and +Y down.
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeWallCapture")))
    {
        // Preserve the original wall-only silhouette for RENDER-001 comparisons.
        for (USceneComponent* Child : Walls->GetAttachChildren())
        {
            Child->SetVisibility(false);
        }
        Fixture.bCleanupAfterCapture = QueueOverhead(*this, Maze, Walls, Grid, TEXT("Overhead.png"));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeSettingsTest, "MazeExplorer.Rendering.Settings",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeSettingsTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    FMazeLayout Layout;
    if (!World || !TestTrue(TEXT("Generate small maze"), MazeGenerator::TryGenerate(5, 5, 0, Layout)))
    {
        return false;
    }
    const FVector Origin(-5000.0, -5000.0, 0.0);
    AMazeActor* Maze = World->SpawnActor<AMazeActor>(Origin, FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Settings fixture"), Maze)) { return false; }
    ON_SCOPE_EXIT { Maze->Destroy(); };
    Maze->Geometry.CellSizeCm = 240.0;
    Maze->Geometry.WallHeightCm = 600.0;
    Maze->Geometry.SlabThicknessCm = 30.0;
    Maze->Lighting.IntensityCd = 14.f;
    Maze->Lighting.FixtureWidthCm = 72.f;
    Maze->Lighting.SpacingRadiusCells = 0;
    Maze->Markers.TriggerInsetCm = 40.0;
    if (!TestTrue(TEXT("Build with non-default settings"), Maze->BuildMaze(Layout))) { return false; }

    TestEqual(TEXT("Scaled cell center"), Maze->CellToWorld({1, 1}), Origin + FVector(360.0, 360.0, 0.0));
    UInstancedStaticMeshComponent* Walls = CastChecked<UInstancedStaticMeshComponent>(Maze->GetRootComponent());
    const FBox Bounds = Walls->CalcBounds(Walls->GetComponentTransform()).GetBox();
    TestEqual(TEXT("Scaled wall bounds"), Bounds.Max, Origin + FVector(1200.0, 1200.0, 600.0));
    UStaticMeshComponent* Floor = CastChecked<UStaticMeshComponent>(Maze->GetDefaultSubobjectByName(TEXT("Floor")));
    TestEqual(TEXT("Custom slab depth"), Floor->CalcBounds(Floor->GetComponentTransform()).GetBox().Min.Z, -30.0);
    UMaterialInstanceDynamic* Surface = CastChecked<UMaterialInstanceDynamic>(Walls->GetMaterial(0));
    const FLinearColor Dimensions = Surface->K2_GetVectorParameterValue(TEXT("MazeDimensions"));
    TestTrue(TEXT("Material follows geometry"), Dimensions.Equals(FLinearColor(240.f, 600.f, 72.f)));
    TInlineComponentArray<USpotLightComponent*> Lights(Maze);
    TestEqual(TEXT("Zero spacing lights each open cell"), Lights.Num(), 7);
    for (const auto* Light : Lights)
    {
        TestEqual(TEXT("Custom light intensity"), Light->Intensity, 14.f);
    }
    UBoxComponent* Trigger = Maze->FindComponentByClass<UBoxComponent>();
    UPointLightComponent* ExitLight = FindObjectFast<UPointLightComponent>(Maze, TEXT("ExitLight"));
    APlayerController* Player = World->GetFirstPlayerController();
    ACharacter* Character = Player ? Player->GetCharacter() : nullptr;
    if (!TestNotNull(TEXT("Exit trigger"), Trigger) || !TestNotNull(TEXT("Exit light"), ExitLight) ||
        !TestNotNull(TEXT("Player character"), Character)) { return false; }
    TestEqual(TEXT("Custom trigger inset"), Trigger->GetUnscaledBoxExtent(), FVector(80.0, 80.0, 100.0));
    TestTrue(TEXT("High ceiling keeps trigger below light"), Trigger->GetComponentLocation().Z < ExitLight->GetComponentLocation().Z);
    MazeTests::CheckExitPlacement(*this, *Maze, Layout.Exit, *Trigger, *ExitLight, *Character->GetCapsuleComponent());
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

static void CheckLighting(FAutomationTestBase& Test, AMazeActor* Maze, const FMazeGrid& Grid,
    UInstancedStaticMeshComponent* Fixtures, const FString& Parameters)
{
    const FVector Origin = Maze->GetActorLocation();
    TInlineComponentArray<UStaticMeshComponent*> Meshes(Maze);
    Test.TestEqual(TEXT("Two slabs and two instance batches"), Meshes.Num(), 4);
    for (UStaticMeshComponent* Mesh : Meshes)
    {
        UMaterialInterface* Surface = Mesh->GetMaterial(0);
        Test.TestTrue(Mesh->GetName() + TEXT(" has the maze material"), Surface && Surface->GetMaterial() &&
            Surface->GetMaterial()->GetPathName() == TEXT("/Game/Materials/M_Maze.M_Maze"));
    }
    TInlineComponentArray<USpotLightComponent*> Lights(Maze);
    Test.TestEqual(TEXT("One housing per light"), Fixtures->GetInstanceCount(), Lights.Num());
    Test.TestTrue(TEXT("Lighting present"), Lights.Num() > 0);
    for (int32 I = 0; I < Lights.Num(); ++I)
    {
        const FVector Position = Lights[I]->GetRelativeLocation();
        const int32 X = FMath::FloorToInt(Position.X / Maze->Geometry.CellSizeCm);
        const int32 Y = FMath::FloorToInt(Position.Y / Maze->Geometry.CellSizeCm);
        Test.TestTrue(TEXT("Active lamp over an open cell"), Grid.GetCell(X, Y) == EMazeCell::Open &&
            Lights[I]->IsVisible() && Lights[I]->Intensity > 0.f);
        for (int32 J = 0; J < I; ++J)
        {
            Test.TestTrue(TEXT("Lamps at least four cells apart"),
                FVector::Dist2D(Position, Lights[J]->GetRelativeLocation()) >= 4.0 * Maze->Geometry.CellSizeCm);
        }
    }
    const FBox LampBounds = Fixtures->CalcBounds(Fixtures->GetComponentTransform()).GetBox();
    Test.TestEqual(TEXT("Lamp underside"), LampBounds.Min.Z, Origin.Z + Maze->Geometry.WallHeightCm - 6.0, 0.01);
    Test.AddInfo(FString::Printf(TEXT("%s lamps=%d"), *Parameters, Lights.Num()));
}

static void CheckFloorSurface(FAutomationTestBase& Test, UStaticMeshComponent* Floor, FVector Point, bool bFloorOnly)
{
    const FVector Delta(0.0, 0.0, 50.0);
    FHitResult Hit;
    const bool bHit = bFloorOnly
        ? Floor->LineTraceComponent(Hit, Point + Delta, Point - Delta, FCollisionQueryParams::DefaultQueryParam)
        : Floor->GetWorld()->LineTraceSingleByChannel(Hit, Point + Delta, Point - Delta, ECC_Pawn);
    Test.TestTrue(FString::Printf(TEXT("Level floor at %s"), *Point.ToString()),
        bHit && Hit.GetComponent() == Floor && Hit.ImpactPoint.Equals(Point, 0.1) &&
        Hit.ImpactNormal.Equals(FVector::UpVector, 0.001));
}

static void CheckSlabs(FAutomationTestBase& Test, AMazeActor* Maze, const FMazeLayout& Layout,
    UStaticMeshComponent* Floor, UStaticMeshComponent* Ceiling, UInstancedStaticMeshComponent* Walls)
{
    const FMazeGrid& Grid = Layout.Grid;
    UWorld* World = Maze->GetWorld();
    const FVector Origin = Maze->GetActorLocation();
    const FBox Bounds = Floor->CalcBounds(Floor->GetComponentTransform()).GetBox();
    const FVector Size = FVector(Grid.GetWidth(), Grid.GetHeight(), 0.0) * Maze->Geometry.CellSizeCm;
    Test.TestEqual(TEXT("Floor starts at outer corner"), FVector(Bounds.Min.X, Bounds.Min.Y, Bounds.Max.Z), Origin);
    Test.TestEqual(TEXT("Floor ends at opposite corner"), Bounds.Max, Origin + Size);
    const FBox WallBounds = Walls->CalcBounds(Walls->GetComponentTransform()).GetBox();
    Test.TestEqual(TEXT("Top meets wall bases"), Bounds.Max.Z, WallBounds.Min.Z);

    const FBox Roof = Ceiling->CalcBounds(Ceiling->GetComponentTransform()).GetBox();
    Test.TestEqual(TEXT("Ceiling meets wall tops"), Roof.Min, Origin + FVector(0.0, 0.0, Maze->Geometry.WallHeightCm));
    Test.TestEqual(TEXT("Ceiling spans grid"), Roof.Max, Bounds.Max + FVector(0.0, 0.0, Maze->Geometry.WallHeightCm + 20.0));
    const FVector Start = Maze->CellToWorld(Layout.Start);
    FHitResult Ground;
    Test.TestTrue(TEXT("Character capsule finds walkable ground at start"),
        World->SweepSingleByChannel(Ground, Start + FVector(0.0, 0.0, 120.0), Start + FVector(0.0, 0.0, 80.0),
            FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(42.f, 96.f)) &&
        Ground.GetComponent() == Floor && GetDefault<UCharacterMovementComponent>()->IsWalkable(Ground));

    // Probe the slab directly under walls, and use real pawn-channel world queries in corridors.
    CheckFloorSurface(Test, Floor, Origin + Size * 0.5, true);
    for (double X : {1.0, Size.X - 1.0})
    {
        for (double Y : {1.0, Size.Y - 1.0})
        {
            CheckFloorSurface(Test, Floor, Origin + FVector(X, Y, 0.0), true);
        }
    }
}

static void CheckCellCollision(FAutomationTestBase& Test, AMazeActor* Maze, const FMazeGrid& Grid,
    UStaticMeshComponent* Floor, UInstancedStaticMeshComponent* Walls)
{
    UWorld* World = Maze->GetWorld();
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
                const FVector Top = Center + FVector(0.0, 0.0, Maze->Geometry.WallHeightCm);
                FHitResult Hit;
                if (Test.TestTrue(FString::Printf(TEXT("Wall blocks pawn at (%d,%d)"), X, Y),
                    World->LineTraceSingleByChannel(Hit, Top + FVector(0.0, 0.0, 50.0), Center, ECC_Pawn) &&
                    Hit.GetComponent() == Walls && Hit.ImpactPoint.Equals(Top, 0.1)))
                {
                    ++WallHits;
                }
                continue;
            }
            CheckFloorSurface(Test, Floor, Center, false);
            ++Centers;
            for (FIntPoint Next : {FIntPoint(X + 1, Y), FIntPoint(X, Y + 1)})
            {
                if (Grid.GetCell(Next.X, Next.Y) != EMazeCell::Open)
                {
                    continue;
                }
                CheckFloorSurface(Test, Floor, (Center + Maze->CellToWorld(Next)) * 0.5, false);
                ++Joins;
            }
        }
    }
    Test.TestTrue(TEXT("Multiple connected corridor cells"), Centers > 1 && Joins > 0);
    Test.TestEqual(TEXT("Every wall blocks the pawn channel"), WallHits, Walls->GetInstanceCount());
    Test.AddInfo(FString::Printf(TEXT("Corridor centers=%d joins=%d blocking walls=%d"), Centers, Joins, WallHits));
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
    const FVector Origin(500.0, -800.0 - Dimensions.Y * GetDefault<AMazeActor>()->Geometry.CellSizeCm, 50.0);
    FScopedMazeFixture Fixture(*World, Origin);
    AMazeActor* Maze = Fixture.Maze;
    if (!TestNotNull(TEXT("Maze actor"), Maze))
    {
        return false;
    }
    UInstancedStaticMeshComponent* Walls = Cast<UInstancedStaticMeshComponent>(Maze->GetRootComponent());
    UStaticMeshComponent* Floor = Cast<UStaticMeshComponent>(Maze->GetDefaultSubobjectByName(TEXT("Floor")));
    UStaticMeshComponent* Ceiling = Cast<UStaticMeshComponent>(Maze->GetDefaultSubobjectByName(TEXT("Ceiling")));
    UInstancedStaticMeshComponent* Fixtures = Cast<UInstancedStaticMeshComponent>(Maze->GetDefaultSubobjectByName(TEXT("Fixtures")));
    if (!TestNotNull(TEXT("Wall component"), Walls) || !TestNotNull(TEXT("Floor"), Floor) ||
        !TestNotNull(TEXT("Ceiling"), Ceiling) || !TestNotNull(TEXT("Fixtures"), Fixtures) ||
        !TestTrue(TEXT("Build maze"), Maze->BuildMaze(Grid)))
    {
        return false;
    }
    CheckLighting(*this, Maze, Grid, Fixtures, Parameters);
    CheckSlabs(*this, Maze, Layout, Floor, Ceiling, Walls);
    TestFalse(TEXT("Trim leaves pawn queries clear"), Ceiling->IsCollisionEnabled() || Fixtures->IsCollisionEnabled());
    CheckCellCollision(*this, Maze, Grid, Floor, Walls);

    if (FParse::Param(FCommandLine::Get(), TEXT("MazeFloorCapture")))
    {
        Ceiling->SetVisibility(false);
        Fixtures->SetVisibility(false);
        Fixture.bCleanupAfterCapture = QueueOverhead(*this, Maze, Walls, Grid, TEXT("Floor-") + Parameters + TEXT(".png"));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeInteriorTest, "MazeExplorer.Rendering.Interior",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

static void QueueInteriorViews(FAutomationTestBase& Test, APlayerController* Player, ACharacter* Character, AMazeActor* Maze)
{
    const FVector Start = Character->GetActorLocation();
    const FRotator View = Player->GetControlRotation();
    const bool bCapture = FParse::Param(FCommandLine::Get(), TEXT("MazeArtCapture"));
    if (bCapture)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
    }
    const TFunction<void(const TCHAR*, double, double, double)> Inspect =
        [=, &Test](const TCHAR* Name, double X, double Pitch, double Yaw)
    {
        const FVector Location = Maze->CellToWorld({1, 5}) + FVector(X, 0.0, Start.Z);
        const FRotator Facing(Pitch, Yaw, 0.0);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
            Character->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
            Player->SetControlRotation(Facing);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(3));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, &Test] {
            FVector Eye;
            FRotator Actual;
            Player->GetPlayerViewPoint(Eye, Actual);
            Test.TestTrue(Name, FVector::Dist2D(Eye, Location) < 0.1 && Actual.Equals(Facing, 0.01)
                && Eye.Z > 0.0 && Eye.Z < Maze->Geometry.WallHeightCm - 6.0);
            Test.AddInfo(FString::Printf(TEXT("%s eye=%s view=%s"), Name, *Eye.ToString(), *Actual.ToString()));
            return true;
        }));
        if (bCapture)
        {
            MazeTests::QueueScreenshot(Test, FString(Name) + TEXT(".png"), 0.6f);
        }
    };
    Inspect(TEXT("Straight"), 0.0, 0.0, 0.0);
    Inspect(TEXT("Junction"), 1710.0, 0.0, 0.0);
    Inspect(TEXT("Turn"), 1940.0, -8.0, 63.0);
    Inspect(TEXT("BetweenLamps"), 1220.0, 0.0, 180.0);
    Inspect(TEXT("DeadEnd"), 280.0, 0.0, 180.0);
    Inspect(TEXT("Contact"), -65.9, 0.0, 180.0);
    Inspect(TEXT("Ceiling"), 0.0, 85.0, 0.0);
    Inspect(TEXT("Floor"), 0.0, -85.0, 0.0);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
        Character->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
        Player->SetControlRotation(View);
        Maze->Destroy();
        return true;
    }));
}

bool FMazeInteriorTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
    ACharacter* Character = Player ? Player->GetCharacter() : nullptr;
    FMazeGrid Grid;
    if (!TestNotNull(TEXT("Local character"), Character) || !Grid.TryInitialize(13, 11))
    {
        return false;
    }

    // A twenty-metre approach to a T, isolated from the random startup maze.
    for (int32 X = 1; X <= 11; ++X)
    {
        if (!Grid.TrySetCell(X, 5, EMazeCell::Open)) { return false; }
    }
    for (int32 Y = 1; Y <= 9; ++Y)
    {
        if (!Grid.TrySetCell(11, Y, EMazeCell::Open)) { return false; }
    }
    AMazeActor* Maze = World->SpawnActor<AMazeActor>(FVector(-4000.0, -4000.0, 0.0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Interior fixture"), Maze)) { return false; }
    if (!TestTrue(TEXT("Build interior"), Maze->BuildMaze(Grid)))
    {
        Maze->Destroy();
        return false;
    }

    UInstancedStaticMeshComponent* Fixtures = CastChecked<UInstancedStaticMeshComponent>(
        Maze->GetDefaultSubobjectByName(TEXT("Fixtures")));
    FTransform FirstLamp;
    TestTrue(TEXT("The T-junction gets the first lamp before nearby passages"),
        Fixtures->GetInstanceTransform(0, FirstLamp, /*bWorldSpace=*/true) &&
        FVector::Dist2D(FirstLamp.GetLocation(), Maze->CellToWorld({11, 5})) < 0.1);

    QueueInteriorViews(*this, Player, Character, Maze);
    return true;
}

#endif
