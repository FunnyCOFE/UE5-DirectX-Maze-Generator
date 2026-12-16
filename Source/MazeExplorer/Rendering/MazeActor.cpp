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

FVector AMazeActor::CellCenterLocal(FIntPoint Cell)
{
    return FVector((Cell.X + 0.5) * CellSizeCm, (Cell.Y + 0.5) * CellSizeCm, 0.0);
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
            if (Grid.GetCell(From.X, From.Y) == EMazeCell::Open)
            {
                if (ExitDirection != FIntPoint::ZeroValue)
                {
                    return false;
                }
                ExitDirection = Direction;
            }
        }
        if (ExitDirection == FIntPoint::ZeroValue)
        {
            return false;
        }
    }

    constexpr double CubeSizeCm = 100.0;
    const FVector Scale = FVector(CellSizeCm, CellSizeCm, WallHeightCm) / CubeSizeCm;
    const FVector HalfHeight(0.0, 0.0, WallHeightCm * 0.5);
    TArray<FTransform> Instances;
    Instances.Reserve(Grid.GetWidth() * Grid.GetHeight());
    for (int32 Y = 0; Y < Grid.GetHeight(); ++Y)
    {
        for (int32 X = 0; X < Grid.GetWidth(); ++X)
        {
            if (Grid.GetCell(X, Y) == EMazeCell::Wall)
            {
                Instances.Emplace(FQuat::Identity, CellCenterLocal({X, Y}) + HalfHeight, Scale);
            }
        }
    }

    UMaterialInstanceDynamic* Surface = Walls->CreateDynamicMaterialInstance(0, SurfaceMaterial);
    if (!Surface)
    {
        return false;
    }
    const FVector Origin = GetActorLocation();
    Surface->SetVectorParameterValue(TEXT("MazeOrigin"), FLinearColor(Origin.X, Origin.Y, Origin.Z));
    Walls->AddInstances(Instances, /*bShouldReturnIndices=*/false);

    // Both slabs span the perimeter. Their inner faces meet the wall bases and tops.
    constexpr double ThicknessCm = 20.0;
    const FVector Size(Grid.GetWidth() * CellSizeCm, Grid.GetHeight() * CellSizeCm, ThicknessCm);
    for (UStaticMeshComponent* Slab : {Floor.Get(), Ceiling.Get()})
    {
        const double Z = Slab == Floor ? -ThicknessCm * 0.5 : WallHeightCm + ThicknessCm * 0.5;
        Slab->SetRelativeTransform(FTransform(FQuat::Identity,
            FVector(Size.X * 0.5, Size.Y * 0.5, Z), Size / CubeSizeCm));
        Slab->SetStaticMesh(Walls->GetStaticMesh());
        Slab->SetMaterial(0, Surface);
    }
    Fixtures->SetStaticMesh(Walls->GetStaticMesh());
    Fixtures->SetMaterial(0, Surface);
    PlaceLights(Grid);
    if (Exit)
    {
        PlaceExit(*Exit, ExitDirection);
    }
    bMazeBuilt = true;
    return true;
}

UPointLightComponent* AMazeActor::PlaceMarker(EMarker Kind, FIntPoint Cell, FIntPoint Direction)
{
    const FVector Center = CellCenterLocal(Cell) + FVector(0, 0, WallHeightCm * 0.5);
    const FVector Forward(Direction.X, Direction.Y, 0);
    const bool bStart = Kind == EMarker::Start;

    auto* Marker = NewObject<UInstancedStaticMeshComponent>(this, bStart ? TEXT("StartMarker") : TEXT("ExitMarker"));
    Marker->SetupAttachment(Walls);
    Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Marker->SetCanEverAffectNavigation(false);
    Marker->SetCastShadow(false);
    Marker->SetStaticMesh(Walls->GetStaticMesh());
    Marker->SetMaterial(0, MarkerMaterial);
    Marker->SetVectorParameterValueOnMaterials(TEXT("Color"), FVector(0.055));
    Marker->SetRelativeLocationAndRotation(Center + Forward * (CellSizeCm * 0.5 - 4),
        FRotator(0, Forward.Rotation().Yaw, bStart ? 0 : 45));
    if (bStart)
    {
        // House outline with a short doorway. Keep the two endpoints distinct even without colour.
        // Extend each 8 cm beam until its upper corner meets the ridge.
        const double Pitch = FMath::DegreesToRadians(40.0);
        const double BeamLength = 2 * (22 + 4 * FMath::Sin(Pitch)) / FMath::Cos(Pitch);
        for (double Side : {-1.0, 1.0})
        {
            Marker->AddInstance(FTransform(FRotator(0, 0, Side * 40), FVector(0, Side * 22, 21),
                FVector(0.07, BeamLength / 100, 0.08)));
            Marker->AddInstance(FTransform(FQuat::Identity, FVector(0, Side * 33, -13), FVector(0.06, 0.08, 0.49)));
        }
        Marker->AddInstance(FTransform(FQuat::Identity, FVector(0, 0, -37), FVector(0.07, 0.74, 0.08)));
        Marker->AddInstance(FTransform(FQuat::Identity, FVector(0, 0, -20), FVector(0.06, 0.18, 0.26)));
    }
    else
    {
        Marker->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.07, 0.27, 0.27)));
        for (double Side : {-36.0, 36.0})
        {
            Marker->AddInstance(FTransform(FQuat::Identity, FVector(0, Side, 0), FVector(0.06, 0.08, 0.8)));
            Marker->AddInstance(FTransform(FQuat::Identity, FVector(0, 0, Side), FVector(0.06, 0.64, 0.08)));
        }
    }
    Marker->RegisterComponent();

    auto* Light = NewObject<UPointLightComponent>(this, bStart ? TEXT("StartLight") : TEXT("ExitLight"));
    Light->SetupAttachment(Walls);
    Light->SetMobility(EComponentMobility::Movable);
    Light->SetRelativeLocation(Center);
    Light->SetCastShadows(false);
    Light->SetIntensityUnits(ELightUnits::Candelas);
    Light->SetIntensity(12.f);
    Light->SetLightColor(bStart ? FLinearColor(1.f, 0.32f, 0.02f) : FLinearColor(0.02f, 0.24f, 1.f));
    Light->SetAttenuationRadius(CellSizeCm);
    Light->RegisterComponent();
    return Light;
}

void AMazeActor::PlaceExit(FIntPoint Cell, FIntPoint Direction)
{
    ExitLight = PlaceMarker(EMarker::Exit, Cell, Direction);
    auto* Trigger = NewObject<UBoxComponent>(this, TEXT("ExitTrigger"));
    Trigger->SetupAttachment(Walls);
    Trigger->SetRelativeLocation(ExitLight->GetRelativeLocation());
    // Inset by slightly more than the capsule radius so the player must enter the cell.
    Trigger->InitBoxExtent(FVector(65, 65, 100));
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
    if (Pawn && Pawn->IsPlayerControlled() && Trigger->IsCollisionEnabled())
    {
        Trigger->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ExitLight->SetLightColor(FLinearColor(0.03f, 1.f, 0.12f));
        UE_LOG(LogMazeActor, Display, TEXT("Maze exit reached"));
    }
}

void AMazeActor::PlaceLights(const FMazeGrid& Grid)
{
    // Visit junctions first. Mark cells within three steps on both axes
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
            (Degree >= 3 ? Candidates : Passages).Emplace(X, Y);
        }
    }

    Candidates.Append(Passages);
    TBitArray<> Covered(false, Grid.GetWidth() * Grid.GetHeight());
    TArray<FTransform> Lamps;
    for (FIntPoint Cell : Candidates)
    {
        if (Covered[Grid.GetIndex(Cell.X, Cell.Y)])
        {
            continue;
        }
        for (int32 Y = Cell.Y - 3; Y <= Cell.Y + 3; ++Y)
        {
            for (int32 X = Cell.X - 3; X <= Cell.X + 3; ++X)
            {
                const int32 Index = Grid.GetIndex(X, Y);
                if (Index != INDEX_NONE)
                {
                    Covered[Index] = true;
                }
            }
        }

        const FVector Top = CellCenterLocal(Cell) + FVector(0, 0, WallHeightCm);
        Lamps.Emplace(FQuat::Identity, Top - FVector(0, 0, 3), FVector(0.64, 0.64, 0.06));
        auto* Light = NewObject<USpotLightComponent>(this);
        Light->SetupAttachment(Walls);
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetRelativeLocationAndRotation(Top - FVector(0, 0, 12), FRotator(-90, 0, 0));
        Light->SetCastShadows(false);
        Light->SetIntensityUnits(ELightUnits::Candelas);
        Light->SetIntensity(8.f);
        Light->SetLightColor(FLinearColor(1.f, 0.82f, 0.56f));
        Light->SetInnerConeAngle(42.f);
        Light->SetOuterConeAngle(72.f);
        Light->SetAttenuationRadius(420.f);
        Light->SetMaxDrawDistance(3000.f);
        Light->SetMaxDistanceFadeRange(600.f);
        Light->RegisterComponent();
    }
    Fixtures->AddInstances(Lamps, /*bShouldReturnIndices=*/false);
}
