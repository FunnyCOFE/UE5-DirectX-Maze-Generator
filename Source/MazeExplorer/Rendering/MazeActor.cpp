#include "Rendering/MazeActor.h"

#include "Algo/Find.h"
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

FVector FMazeGeometrySettings::CellCenterLocal(FIntPoint Cell) const
{
    return FVector((Cell.X + 0.5) * CellSizeCm, (Cell.Y + 0.5) * CellSizeCm, 0.0);
}

FVector AMazeActor::CellToWorld(FIntPoint Cell) const
{
    return GetActorTransform().TransformPosition(Geometry.CellCenterLocal(Cell));
}

static TArray<FTransform> MakeWallTransforms(const FMazeGrid& Grid, const FMazeGeometrySettings& Geometry,
    const FVector& MeshSize)
{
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
            Instances.Emplace(FQuat::Identity, Geometry.CellCenterLocal({X, Y}) + HalfHeight, Scale);
        }
    }

    return Instances;
}

// The exit marker faces the only passage into the dead end.
static TOptional<FIntPoint> FindExitDirection(const FMazeGrid& Grid, FIntPoint Exit)
{
    if (Grid.GetCell(Exit.X, Exit.Y) != EMazeCell::Open)
    {
        return {};
    }

    TOptional<FIntPoint> Result;
    for (const FIntPoint Direction : FMazeGrid::Directions)
    {
        const FIntPoint From = Exit - Direction;
        if (Grid.GetCell(From.X, From.Y) != EMazeCell::Open)
        {
            continue;
        }
        if (Result)
        {
            return {};
        }
        Result = Direction;
    }
    return Result;
}

bool AMazeActor::BuildMaze(const FMazeLayout& Layout)
{
    const FMazeGrid& Grid = Layout.Grid;
    const FIntPoint Start = Layout.Start;
    const FIntPoint Step = Layout.FirstDirection;
    if (Grid.GetCell(Start.X, Start.Y) != EMazeCell::Open || Start == Layout.Exit ||
        !Algo::Find(FMazeGrid::Directions, Step))
    {
        return false;
    }

    const FIntPoint Forward = Start + Step;
    const FIntPoint BackDirection(-Step.X, -Step.Y);
    const FIntPoint Behind = Start + BackDirection;
    if (Grid.GetCell(Forward.X, Forward.Y) != EMazeCell::Open || Grid.GetIndex(Behind.X, Behind.Y) == INDEX_NONE ||
        Grid.GetCell(Behind.X, Behind.Y) != EMazeCell::Wall)
    {
        return false;
    }
    return BuildMazeInternal(Grid, Layout.Exit, FMarkerPlacement{Start, BackDirection});
}

bool AMazeActor::BuildMaze(const FMazeGrid& Grid, TOptional<FIntPoint> Exit)
{
    return BuildMazeInternal(Grid, Exit, {});
}

UMaterialInterface* AMazeActor::CreateSurfaceMaterial()
{
    UMaterialInstanceDynamic* Surface = Walls->CreateDynamicMaterialInstance(0, SurfaceMaterial);
    if (!Surface)
    {
        return nullptr;
    }
    const FVector Origin = GetActorLocation();
    Surface->SetVectorParameterValue(TEXT("MazeOrigin"), FLinearColor(Origin.X, Origin.Y, Origin.Z));
    Surface->SetVectorParameterValue(TEXT("MazeDimensions"),
        FLinearColor(Geometry.CellSizeCm, Geometry.WallHeightCm, Lighting.FixtureWidthCm));
    Surface->SetVectorParameterValue(TEXT("MazeFixture"), FLinearColor(Lighting.FixtureDepthCm, 0.f, 0.f));
    Surface->SetVectorParameterValue(TEXT("MazeLampColor"), Lighting.Color);
    return Surface;
}

struct FWallBuildTimes
{
    double InstancesMs;
    double CollisionMs;
};

static FWallBuildTimes BuildWalls(UInstancedStaticMeshComponent& Walls, const TArray<FTransform>& Instances)
{
    // Populate the empty batch before creating its bodies. Otherwise the registered
    // component inserts one body at a time inside AddInstances.
    if (Walls.IsPhysicsStateCreated())
    {
        Walls.DestroyPhysicsState();
    }
    const double InstancesStart = FPlatformTime::Seconds();
    Walls.AddInstances(Instances, /*bShouldReturnIndices=*/false);
    const double CollisionStart = FPlatformTime::Seconds();
    Walls.CreatePhysicsState(/*bAllowDeferral=*/false);
    const double CollisionEnd = FPlatformTime::Seconds();
    return {(CollisionStart - InstancesStart) * 1000.0, (CollisionEnd - CollisionStart) * 1000.0};
}

void AMazeActor::BuildSlabs(const FMazeGrid& Grid, UStaticMesh* Mesh, const FVector& MeshSize, UMaterialInterface* Surface)
{
    // Both slabs span the perimeter. Their inner faces meet the wall bases and tops.
    const double ThicknessCm = Geometry.SlabThicknessCm;
    const FVector Size(Grid.GetWidth() * Geometry.CellSizeCm, Grid.GetHeight() * Geometry.CellSizeCm, ThicknessCm);
    for (UStaticMeshComponent* Slab : {Floor.Get(), Ceiling.Get()})
    {
        const double Z = Slab == Floor ? -ThicknessCm * 0.5 : Geometry.WallHeightCm + ThicknessCm * 0.5;
        Slab->SetRelativeTransform(FTransform(FQuat::Identity,
            FVector(Size.X * 0.5, Size.Y * 0.5, Z), Size / MeshSize));
        Slab->SetStaticMesh(Mesh);
        Slab->SetMaterial(0, Surface);
    }
}

bool AMazeActor::BuildMazeInternal(const FMazeGrid& Grid, TOptional<FIntPoint> Exit, TOptional<FMarkerPlacement> Start)
{
    UStaticMesh* Mesh = Walls->GetStaticMesh();
    if (bMazeBuilt || Grid.GetWidth() == 0 || !Mesh || !SurfaceMaterial)
    {
        return false;
    }

    const TOptional<FIntPoint> ExitDirection = Exit ? FindExitDirection(Grid, *Exit) : TOptional<FIntPoint>();
    if (Exit && (!MarkerMaterial || !ExitDirection))
    {
        return false;
    }

    // All batches share the Walls component's centred box.
    const FVector MeshSize = Mesh->GetBoundingBox().GetSize();
    if (MeshSize.GetMin() <= 0.0 || Geometry.CellSizeCm <= 0.0 || Geometry.WallHeightCm <= 0.0 ||
        Geometry.SlabThicknessCm <= 0.0 || Lighting.FixtureWidthCm <= 0.f || Lighting.FixtureDepthCm <= 0.f)
    {
        return false;
    }
    const TArray<FTransform> Instances = MakeWallTransforms(Grid, Geometry, MeshSize);
    UMaterialInterface* Surface = CreateSurfaceMaterial();
    if (!Surface)
    {
        return false;
    }
    const FWallBuildTimes Times = BuildWalls(*Walls, Instances);
    BuildSlabs(Grid, Mesh, MeshSize, Surface);
    Fixtures->SetStaticMesh(Mesh);
    Fixtures->SetMaterial(0, Surface);
    const double LightsStart = FPlatformTime::Seconds();
    PlaceLights(Grid, MeshSize);
    const double LightsEnd = FPlatformTime::Seconds();
    UE_LOG(LogMazeActor, Display,
        TEXT("Maze construction CPU: walls=%d lamps=%d wallInstances=%.4f ms wallCollision=%.4f ms ceilingLighting=%.4f ms"),
        Instances.Num(), Fixtures->GetInstanceCount(), Times.InstancesMs, Times.CollisionMs, (LightsEnd - LightsStart) * 1000.0);
    if (Exit)
    {
        ExitLight = PlaceMarker(EMarker::Exit, {*Exit, *ExitDirection}, MeshSize);
        PlaceExitTrigger(*Exit);
    }
    if (Start)
    {
        PlaceMarker(EMarker::Start, *Start, MeshSize);
    }
    bMazeBuilt = true;
    return true;
}

static void AddMarkerBeam(TArray<FTransform>& Beams, const FVector& MeshSize,
    const FVector& Position, const FVector& Size, double Roll = 0.0)
{
    Beams.Emplace(FRotator(0.0, 0.0, Roll), Position, Size / MeshSize);
}

// Model both icons in centimetres so replacing the box mesh preserves their size.
static TArray<FTransform> MakeMarkerBeams(bool bStart, const FVector& MeshSize)
{
    TArray<FTransform> Beams;
    Beams.Reserve(bStart ? 6 : 5);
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
            AddMarkerBeam(Beams, MeshSize, {0.0, Side * RoofOffset, RoofHeight}, RoofSize, Side * RoofAngle);
            AddMarkerBeam(Beams, MeshSize, {0.0, Side * PostOffset, PostHeight}, PostSize);
        }
        AddMarkerBeam(Beams, MeshSize, BasePosition, BaseSize);
        AddMarkerBeam(Beams, MeshSize, DoorPosition, DoorSize);
    }
    else
    {
        constexpr double FrameOffset = 36.0;
        const FVector CoreSize(7.0, 27.0, 27.0);
        const FVector UprightSize(6.0, Stroke, 2.0 * FrameOffset + Stroke);
        const FVector CrossSize(6.0, 2.0 * FrameOffset - Stroke, Stroke);
        AddMarkerBeam(Beams, MeshSize, FVector::ZeroVector, CoreSize);
        for (double Side : {-FrameOffset, FrameOffset})
        {
            AddMarkerBeam(Beams, MeshSize, {0.0, Side, 0.0}, UprightSize);
            AddMarkerBeam(Beams, MeshSize, {0.0, 0.0, Side}, CrossSize);
        }
    }
    return Beams;
}

UPointLightComponent* AMazeActor::PlaceMarker(EMarker Kind, const FMarkerPlacement& Placement, const FVector& MeshSize)
{
    const FVector Center = Geometry.CellCenterLocal(Placement.Cell) + FVector(0.0, 0.0, Geometry.WallHeightCm * 0.5);
    const FVector Forward(Placement.Direction.X, Placement.Direction.Y, 0.0);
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
    Marker->AddInstances(MakeMarkerBeams(bStart, MeshSize), /*bShouldReturnIndices=*/false);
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

void AMazeActor::PlaceExitTrigger(FIntPoint Cell)
{
    UBoxComponent* Trigger = NewObject<UBoxComponent>(this, TEXT("ExitTrigger"));
    Trigger->SetupAttachment(Walls);
    // Keep the trigger within reach of a grounded player even under a high ceiling.
    const double HalfWidth = FMath::Max(1.0, Geometry.CellSizeCm * 0.5 - Markers.TriggerInsetCm);
    constexpr double MaxTriggerClearanceCm = 50.0;
    const double CenterHeight = FMath::Min(Geometry.WallHeightCm * 0.5,
        Markers.TriggerHalfHeightCm + MaxTriggerClearanceCm);
    Trigger->SetRelativeLocation(Geometry.CellCenterLocal(Cell) + FVector(0.0, 0.0, CenterHeight));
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

static bool IsJunction(const FMazeGrid& Grid, FIntPoint Cell)
{
    int32 Degree = 0;
    for (const FIntPoint Direction : FMazeGrid::Directions)
    {
        const FIntPoint Neighbor = Cell + Direction;
        Degree += Grid.GetCell(Neighbor.X, Neighbor.Y) == EMazeCell::Open;
    }
    return Degree >= 3;
}

static TArray<FIntPoint> SelectLampCells(const FMazeGrid& Grid, int32 Radius)
{
    TArray<FIntPoint> Cells;
    TBitArray<> Covered(false, Grid.GetWidth() * Grid.GetHeight());
    // Keep row-major order within each pass. The second pass skips all junctions
    // because each one was either selected or already covered in the first.
    for (bool bJunctionsOnly : {true, false})
    {
        for (int32 Y = 0; Y < Grid.GetHeight(); ++Y)
        {
            for (int32 X = 0; X < Grid.GetWidth(); ++X)
            {
                if (Grid.GetCell(X, Y) != EMazeCell::Open || Covered[Grid.GetIndex(X, Y)] ||
                    (bJunctionsOnly && !IsJunction(Grid, {X, Y})))
                {
                    continue;
                }

                Cells.Emplace(X, Y);
                const int32 Left = FMath::Max(0, X - Radius);
                const int32 Right = FMath::Min(Grid.GetWidth() - 1, X + Radius);
                const int32 Bottom = FMath::Min(Grid.GetHeight() - 1, Y + Radius);
                for (int32 Row = FMath::Max(0, Y - Radius); Row <= Bottom; ++Row)
                {
                    Covered.SetRange(Grid.GetIndex(Left, Row), Right - Left + 1, true);
                }
            }
        }
    }
    return Cells;
}

void AMazeActor::PlaceLights(const FMazeGrid& Grid, const FVector& MeshSize)
{
    const int32 Radius = FMath::Clamp(Lighting.SpacingRadiusCells, 0, FMath::Max(Grid.GetWidth(), Grid.GetHeight()));
    const TArray<FIntPoint> Cells = SelectLampCells(Grid, Radius);
    TArray<FTransform> Lamps;
    Lamps.Reserve(Cells.Num());
    const FVector FixtureSize(Lighting.FixtureWidthCm, Lighting.FixtureWidthCm, Lighting.FixtureDepthCm);
    const FVector FixtureScale = FixtureSize / MeshSize;
    const FRotator Down = FVector::DownVector.Rotation();
    for (const FIntPoint Cell : Cells)
    {
        const FVector Top = Geometry.CellCenterLocal(Cell) + FVector(0.0, 0.0, Geometry.WallHeightCm);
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
