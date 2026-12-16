#include "Rendering/MazeActor.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Generation/MazeGenerator.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogMazeActor, Log, All);

AMazeActor::AMazeActor()
{
    PrimaryActorTick.bCanEverTick = false;
    Walls = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Walls"));
    SetRootComponent(Walls);
    Walls->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
    Walls->CanCharacterStepUpOn = ECB_No;
    Walls->SetCanEverAffectNavigation(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
        TEXT("/Game/Materials/M_Maze.M_Maze"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Solid(
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    Walls->SetStaticMesh(Cube.Object);
    SurfaceMaterial = Material.Object;
    MarkerMaterial = Solid.Object;

    Floor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Floor"));
    Floor->SetupAttachment(Walls);
    Floor->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
    Floor->SetCanEverAffectNavigation(false);

    Ceiling = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ceiling"));
    Ceiling->SetupAttachment(Walls);
    Fixtures = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Fixtures"));
    Fixtures->SetupAttachment(Walls);
    Ceiling->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Ceiling->SetCanEverAffectNavigation(false);
    Fixtures->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Fixtures->SetCanEverAffectNavigation(false);
}

FVector AMazeActor::CellCenterLocal(FIntPoint Cell) const
{
    return FVector((Cell.X + 0.5) * Geometry.CellSizeCm, (Cell.Y + 0.5) * Geometry.CellSizeCm, 0.0);
}

FVector AMazeActor::CellToWorld(FIntPoint Cell) const
{
    return GetActorTransform().TransformPosition(CellCenterLocal(Cell));
}

bool AMazeActor::BuildMaze(const FMazeLayout& Layout)
{
    const FIntPoint Behind = Layout.Start - Layout.FirstDirection;
    if (Layout.Grid.GetCell(Behind.X, Behind.Y) != EMazeCell::Wall || !BuildMaze(Layout.Grid, Layout.Exit))
    {
        return false;
    }

    // Face the approaching player without obscuring the initial view down the passage.
    PlaceMarker(EMarker::Start, Layout.Start, Behind - Layout.Start);
    return true;
}

bool AMazeActor::BuildMaze(const FMazeGrid& Grid, TOptional<FIntPoint> Exit)
{
    if (bMazeBuilt || Grid.GetWidth() == 0 || !Walls->GetStaticMesh() || !SurfaceMaterial)
    {
        return false;
    }

    // Mount the marker on the solid face opposite the only way into this dead end.
    FIntPoint ExitDirection = FIntPoint::ZeroValue;
    if (Exit)
    {
        if (!MarkerMaterial || Grid.GetCell(Exit->X, Exit->Y) != EMazeCell::Open)
        {
            return false;
        }
        const FIntPoint Directions[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const FIntPoint Direction : Directions)
        {
            const FIntPoint From = *Exit - Direction;
            if (Grid.GetCell(From.X, From.Y) != EMazeCell::Open)
            {
                continue;
            }
            if (ExitDirection != FIntPoint::ZeroValue)
            {
                return false;
            }
            ExitDirection = Direction;
        }
        if (ExitDirection == FIntPoint::ZeroValue)
        {
            return false;
        }
    }

    // The Walls component supplies a centred box mesh shared by all batches.
    const FVector MeshSize = Walls->GetStaticMesh()->GetBoundingBox().GetSize();
    if (MeshSize.GetMin() <= 0.0 || Geometry.CellSizeCm <= 0.0 || Geometry.WallHeightCm <= 0.0 ||
        Geometry.SlabThicknessCm <= 0.0 || Lighting.FixtureWidthCm <= 0.f || Lighting.FixtureDepthCm <= 0.f)
    {
        return false;
    }
    const FVector Scale = FVector(Geometry.CellSizeCm, Geometry.CellSizeCm, Geometry.WallHeightCm) / MeshSize;
    const FVector HalfHeight(0.0, 0.0, Geometry.WallHeightCm * 0.5);
    TArray<FTransform> Instances;
    Instances.Reserve(Grid.GetWidth() * Grid.GetHeight());
    for (int32 Y = 0; Y < Grid.GetHeight(); ++Y)
    {
        for (int32 X = 0; X < Grid.GetWidth(); ++X)
        {
            if (Grid.GetCell(X, Y) != EMazeCell::Wall)
            {
                continue;
            }
            Instances.Emplace(FQuat::Identity, CellCenterLocal({X, Y}) + HalfHeight, Scale);
        }
    }

    UMaterialInstanceDynamic* Surface = Walls->CreateDynamicMaterialInstance(0, SurfaceMaterial);
    if (!Surface)
    {
        return false;
    }
    const FVector Origin = GetActorLocation();
    Surface->SetVectorParameterValue(TEXT("MazeOrigin"), FLinearColor(Origin.X, Origin.Y, Origin.Z));
    Surface->SetVectorParameterValue(TEXT("MazeDimensions"),
        FLinearColor(Geometry.CellSizeCm, Geometry.WallHeightCm, Lighting.FixtureWidthCm));
    Surface->SetVectorParameterValue(TEXT("MazeFixture"), FLinearColor(Lighting.FixtureDepthCm, 0.f, 0.f));
    Surface->SetVectorParameterValue(TEXT("MazeLampColor"), Lighting.Color);
    // Populate the empty batch before creating its bodies. Otherwise the registered
    // component inserts one body at a time inside AddInstances.
    if (Walls->IsPhysicsStateCreated())
    {
        Walls->DestroyPhysicsState();
    }
    const double InstancesStart = FPlatformTime::Seconds();
    Walls->AddInstances(Instances, /*bShouldReturnIndices=*/false);
    const double CollisionStart = FPlatformTime::Seconds();
    Walls->CreatePhysicsState(/*bAllowDeferral=*/false);
    const double CollisionEnd = FPlatformTime::Seconds();

    // Both slabs span the perimeter. Their inner faces meet the wall bases and tops.
    const double ThicknessCm = Geometry.SlabThicknessCm;
    const FVector Size(Grid.GetWidth() * Geometry.CellSizeCm, Grid.GetHeight() * Geometry.CellSizeCm, ThicknessCm);
    for (UStaticMeshComponent* Slab : {Floor.Get(), Ceiling.Get()})
    {
        const double Z = Slab == Floor ? -ThicknessCm * 0.5 : Geometry.WallHeightCm + ThicknessCm * 0.5;
        Slab->SetRelativeTransform(FTransform(FQuat::Identity,
            FVector(Size.X * 0.5, Size.Y * 0.5, Z), Size / MeshSize));
        Slab->SetStaticMesh(Walls->GetStaticMesh());
        Slab->SetMaterial(0, Surface);
    }
    Fixtures->SetStaticMesh(Walls->GetStaticMesh());
    Fixtures->SetMaterial(0, Surface);
    const double LightsStart = FPlatformTime::Seconds();
    PlaceLights(Grid);
    const double LightsEnd = FPlatformTime::Seconds();
    UE_LOG(LogMazeActor, Display,
        TEXT("Maze construction CPU: walls=%d lamps=%d wallInstances=%.4f ms wallCollision=%.4f ms ceilingLighting=%.4f ms"),
        Instances.Num(), Fixtures->GetInstanceCount(), (CollisionStart - InstancesStart) * 1000.0,
        (CollisionEnd - CollisionStart) * 1000.0, (LightsEnd - LightsStart) * 1000.0);
    if (Exit)
    {
        PlaceExit(*Exit, ExitDirection);
    }
    bMazeBuilt = true;
    return true;
}

static void AddMarkerBeam(UInstancedStaticMeshComponent& Marker, const FVector& MeshSize,
    const FVector& Position, const FVector& Size, double Roll = 0.0)
{
    Marker.AddInstance(FTransform(FRotator(0.0, 0.0, Roll), Position, Size / MeshSize));
}

UPointLightComponent* AMazeActor::PlaceMarker(EMarker Kind, FIntPoint Cell, FIntPoint Direction)
{
    const FVector Center = CellCenterLocal(Cell) + FVector(0.0, 0.0, Geometry.WallHeightCm * 0.5);
    const FVector Forward(Direction.X, Direction.Y, 0.0);
    const bool bStart = Kind == EMarker::Start;

    UInstancedStaticMeshComponent* Marker = NewObject<UInstancedStaticMeshComponent>(this, bStart ? TEXT("StartMarker") : TEXT("ExitMarker"));
    Marker->SetupAttachment(Walls);
    Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Marker->SetCanEverAffectNavigation(false);
    Marker->SetCastShadow(false);
    Marker->SetStaticMesh(Walls->GetStaticMesh());
    Marker->SetMaterial(0, MarkerMaterial);
    Marker->SetVectorParameterValueOnMaterials(TEXT("Color"), FVector(Markers.Brightness));
    constexpr double DiamondAngle = 45.0;
    Marker->SetRelativeLocationAndRotation(Center + Forward * (Geometry.CellSizeCm * 0.5 - Markers.WallOffsetCm),
        FRotator(0.0, Forward.Rotation().Yaw, bStart ? 0.0 : DiamondAngle));
    // Model both icons in centimetres so replacing the box mesh preserves their size.
    const FVector MeshSize = Walls->GetStaticMesh()->GetBoundingBox().GetSize();
    constexpr double Stroke = 8.0;
    if (bStart)
    {
        constexpr double RoofAngle = 40.0;
        constexpr double RoofOffset = 22.0;
        constexpr double RoofHeight = 21.0;
        constexpr double PostOffset = 33.0;
        constexpr double PostHeight = -13.0;
        const FVector PostSize(6.0, Stroke, 49.0);
        const FVector BaseSize(7.0, 74.0, Stroke);
        const FVector DoorSize(6.0, 18.0, 26.0);
        const FVector BasePosition(0.0, 0.0, -37.0);
        const FVector DoorPosition(0.0, 0.0, -20.0);
        const double Pitch = FMath::DegreesToRadians(RoofAngle);
        const double Length = (2.0 * RoofOffset + Stroke * FMath::Sin(Pitch)) / FMath::Cos(Pitch);
        const FVector RoofSize(7.0, Length, Stroke);
        for (double Side : {-1.0, 1.0})
        {
            AddMarkerBeam(*Marker, MeshSize, {0.0, Side * RoofOffset, RoofHeight}, RoofSize, Side * RoofAngle);
            AddMarkerBeam(*Marker, MeshSize, {0.0, Side * PostOffset, PostHeight}, PostSize);
        }
        AddMarkerBeam(*Marker, MeshSize, BasePosition, BaseSize);
        AddMarkerBeam(*Marker, MeshSize, DoorPosition, DoorSize);
    }
    else
    {
        constexpr double FrameOffset = 36.0;
        const FVector CoreSize(7.0, 27.0, 27.0);
        const FVector UprightSize(6.0, Stroke, 2.0 * FrameOffset + Stroke);
        const FVector CrossSize(6.0, 2.0 * FrameOffset - Stroke, Stroke);
        AddMarkerBeam(*Marker, MeshSize, FVector::ZeroVector, CoreSize);
        for (double Side : {-FrameOffset, FrameOffset})
        {
            AddMarkerBeam(*Marker, MeshSize, {0.0, Side, 0.0}, UprightSize);
            AddMarkerBeam(*Marker, MeshSize, {0.0, 0.0, Side}, CrossSize);
        }
    }
    Marker->RegisterComponent();

    UPointLightComponent* Light = NewObject<UPointLightComponent>(this, bStart ? TEXT("StartLight") : TEXT("ExitLight"));
    Light->SetupAttachment(Walls);
    Light->SetMobility(EComponentMobility::Movable);
    Light->SetRelativeLocation(Center);
    Light->SetCastShadows(false);
    Light->SetIntensityUnits(ELightUnits::Candelas);
    Light->SetIntensity(Markers.IntensityCd);
    Light->SetLightColor(bStart ? Markers.StartColor : Markers.ExitColor);
    Light->SetAttenuationRadius(Geometry.CellSizeCm);
    Light->RegisterComponent();
    return Light;
}

void AMazeActor::PlaceExit(FIntPoint Cell, FIntPoint Direction)
{
    ExitLight = PlaceMarker(EMarker::Exit, Cell, Direction);
    UBoxComponent* Trigger = NewObject<UBoxComponent>(this, TEXT("ExitTrigger"));
    Trigger->SetupAttachment(Walls);
    // Keep the trigger within reach of a grounded player even under a high ceiling.
    const double HalfWidth = FMath::Max(1.0, Geometry.CellSizeCm * 0.5 - Markers.TriggerInsetCm);
    constexpr double MaxTriggerClearanceCm = 50.0;
    const double CenterHeight = FMath::Min(Geometry.WallHeightCm * 0.5,
        Markers.TriggerHalfHeightCm + MaxTriggerClearanceCm);
    Trigger->SetRelativeLocation(CellCenterLocal(Cell) + FVector(0.0, 0.0, CenterHeight));
    Trigger->InitBoxExtent(FVector(HalfWidth, HalfWidth, Markers.TriggerHalfHeightCm));
    Trigger->SetCanEverAffectNavigation(false);
    Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
    Trigger->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    Trigger->OnComponentBeginOverlap.AddDynamic(this, &AMazeActor::OnExitOverlap);
    Trigger->RegisterComponent();
}

void AMazeActor::OnExitOverlap(UPrimitiveComponent* Trigger, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
    int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
    const APawn* Pawn = Cast<APawn>(OtherActor);
    if (!Pawn || !Pawn->IsPlayerControlled() || !Trigger->IsCollisionEnabled())
    {
        return;
    }

    Trigger->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    bCompleted = true;
    ExitLight->SetLightColor(Markers.CompletedColor);
    UE_LOG(LogMazeActor, Display, TEXT("Maze exit reached"));
}

void AMazeActor::PlaceLights(const FMazeGrid& Grid)
{
    constexpr int32 JunctionDegree = 3;
    const int32 Radius = Lighting.SpacingRadiusCells;
    // Visit junctions first. Mark nearby cells on both axes
    // around each lamp so placement stays linear in the grid area.
    TArray<FIntPoint> Candidates;
    TArray<FIntPoint> Passages;
    for (int32 Y = 0; Y < Grid.GetHeight(); ++Y)
    {
        for (int32 X = 0; X < Grid.GetWidth(); ++X)
        {
            if (Grid.GetCell(X, Y) != EMazeCell::Open)
            {
                continue;
            }
            const int32 Degree = (Grid.GetCell(X - 1, Y) == EMazeCell::Open)
                + (Grid.GetCell(X + 1, Y) == EMazeCell::Open)
                + (Grid.GetCell(X, Y - 1) == EMazeCell::Open)
                + (Grid.GetCell(X, Y + 1) == EMazeCell::Open);
            (Degree >= JunctionDegree ? Candidates : Passages).Emplace(X, Y);
        }
    }

    Candidates.Append(Passages);
    TBitArray<> Covered(false, Grid.GetWidth() * Grid.GetHeight());
    TArray<FTransform> Lamps;
    const FVector FixtureSize(Lighting.FixtureWidthCm, Lighting.FixtureWidthCm, Lighting.FixtureDepthCm);
    const FVector FixtureScale = FixtureSize / Walls->GetStaticMesh()->GetBoundingBox().GetSize();
    const FRotator Down = FVector::DownVector.Rotation();
    for (FIntPoint Cell : Candidates)
    {
        if (Covered[Grid.GetIndex(Cell.X, Cell.Y)])
        {
            continue;
        }
        for (int32 Y = Cell.Y - Radius; Y <= Cell.Y + Radius; ++Y)
        {
            for (int32 X = Cell.X - Radius; X <= Cell.X + Radius; ++X)
            {
                const int32 Index = Grid.GetIndex(X, Y);
                if (Index == INDEX_NONE)
                {
                    continue;
                }
                Covered[Index] = true;
            }
        }

        const FVector Top = CellCenterLocal(Cell) + FVector(0.0, 0.0, Geometry.WallHeightCm);
        Lamps.Emplace(FQuat::Identity, Top - FVector(0.0, 0.0, FixtureSize.Z * 0.5), FixtureScale);
        USpotLightComponent* Light = NewObject<USpotLightComponent>(this);
        Light->SetupAttachment(Walls);
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetRelativeLocationAndRotation(Top - FVector(0.0, 0.0, Lighting.LightOffsetCm), Down);
        Light->SetCastShadows(false);
        Light->SetIntensityUnits(ELightUnits::Candelas);
        Light->SetIntensity(Lighting.IntensityCd);
        Light->SetLightColor(Lighting.Color);
        Light->SetInnerConeAngle(FMath::Min(Lighting.InnerConeDegrees, Lighting.OuterConeDegrees));
        Light->SetOuterConeAngle(Lighting.OuterConeDegrees);
        Light->SetAttenuationRadius(Lighting.RadiusCm);
        Light->SetMaxDrawDistance(Lighting.DrawDistanceCm);
        Light->SetMaxDistanceFadeRange(Lighting.FadeRangeCm);
        Light->RegisterComponent();
    }
    Fixtures->AddInstances(Lamps, /*bShouldReturnIndices=*/false);
}
