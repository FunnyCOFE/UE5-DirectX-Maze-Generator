#include "Rendering/MazeActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Generation/MazeGrid.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

AMazeActor::AMazeActor()
{
    PrimaryActorTick.bCanEverTick = false;
    Walls = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Walls"));
    SetRootComponent(Walls);
    Walls->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Walls->SetCanEverAffectNavigation(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    Walls->SetStaticMesh(Cube.Object);
    Walls->SetMaterial(0, Material.Object);
}

FVector AMazeActor::CellCenterLocal(FIntPoint Cell)
{
    return FVector((Cell.X + 0.5) * CellSizeCm, (Cell.Y + 0.5) * CellSizeCm, 0.0);
}

FVector AMazeActor::CellToWorld(FIntPoint Cell) const
{
    return GetActorTransform().TransformPosition(CellCenterLocal(Cell));
}

bool AMazeActor::BuildWalls(const FMazeGrid& Grid)
{
    if (bWallsBuilt || Grid.GetWidth() == 0 || !Walls->GetStaticMesh() || !Walls->GetMaterial(0))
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
    bWallsBuilt = true;
    return true;
}
