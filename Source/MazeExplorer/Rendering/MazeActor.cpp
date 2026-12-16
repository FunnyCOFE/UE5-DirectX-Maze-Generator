#include "Rendering/MazeActor.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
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
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    Walls->SetStaticMesh(Cube.Object);
    Walls->SetMaterial(0, Material.Object);

    Floor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Floor"));
    Floor->SetupAttachment(Walls);
    Floor->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
    Floor->SetCanEverAffectNavigation(false);

    Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
    Sun->SetupAttachment(Walls);
    Sun->SetMobility(EComponentMobility::Movable);
    Sun->SetRelativeRotation(FRotator(-60, -35, 0));
    Sun->SetIntensity(10.0f);
    Sun->SetCastShadows(false);
    Sun->SetVisibility(false);

    // At eye level the two wall faces opposite the sun otherwise disappear into black.
    WallFill = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("WallFill"));
    WallFill->SetupAttachment(Walls);
    WallFill->SetMobility(EComponentMobility::Movable);
    WallFill->SetRelativeRotation(FRotator(0, 145, 0));
    WallFill->SetIntensity(1.6f);
    WallFill->SetCastShadows(false);
    WallFill->SetVisibility(false);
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
    if (bMazeBuilt || Grid.GetWidth() == 0 || !Walls->GetStaticMesh() || !Walls->GetMaterial(0))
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

    Walls->AddInstances(Instances, /*bShouldReturnIndices=*/false);

    // A single slab spans even the perimeter cells. Its top is the local Z=0 plane.
    constexpr double FloorThicknessCm = 20.0;
    const FVector Size(Grid.GetWidth() * CellSizeCm, Grid.GetHeight() * CellSizeCm, FloorThicknessCm);
    Floor->SetRelativeTransform(FTransform(FQuat::Identity,
        FVector(Size.X, Size.Y, -Size.Z) * 0.5, Size / CubeSizeCm));
    Floor->SetStaticMesh(Walls->GetStaticMesh());
    UMaterialInstanceDynamic* Surface = Floor->CreateDynamicMaterialInstance(0, Walls->GetMaterial(0));
    Surface->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.12f, 0.22f, 0.32f));
    Sun->SetVisibility(true);
    WallFill->SetVisibility(true);
    bMazeBuilt = true;
    return true;
}
