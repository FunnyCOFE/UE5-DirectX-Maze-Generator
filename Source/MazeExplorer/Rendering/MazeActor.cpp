#include "Rendering/MazeActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Generation/MazeGrid.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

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
    Walls->SetStaticMesh(Cube.Object);
    SurfaceMaterial = Material.Object;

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

bool AMazeActor::BuildMaze(const FMazeGrid& Grid)
{
    if (bMazeBuilt || Grid.GetWidth() == 0 || !Walls->GetStaticMesh() || !SurfaceMaterial)
    {
        return false;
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
    bMazeBuilt = true;
    return true;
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
