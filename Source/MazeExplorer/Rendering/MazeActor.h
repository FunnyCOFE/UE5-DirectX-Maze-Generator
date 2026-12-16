#pragma once

#include "GameFramework/Actor.h"
#include "MazeActor.generated.h"

class FMazeGrid;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMeshComponent;

UCLASS()
class MAZEEXPLORER_API AMazeActor : public AActor
{
    GENERATED_BODY()

public:
    AMazeActor();

    static constexpr double CellSizeCm = 200.0;
    static constexpr double WallHeightCm = 300.0;

    // The actor origin is the outer corner of (0, 0). Return the cell centre at floor level.
    FVector CellToWorld(FIntPoint Cell) const;

    // Build the enclosure and lights together, once per actor.
    [[nodiscard]] bool BuildMaze(const FMazeGrid& Grid);

private:
    static FVector CellCenterLocal(FIntPoint Cell);
    void PlaceLights(const FMazeGrid& Grid);

    UPROPERTY()
    TObjectPtr<UMaterialInterface> SurfaceMaterial;

    UPROPERTY(VisibleAnywhere, Category = "Maze")
    TObjectPtr<UInstancedStaticMeshComponent> Walls;

    UPROPERTY(VisibleAnywhere, Category = "Maze")
    TObjectPtr<UStaticMeshComponent> Floor;

    UPROPERTY(VisibleAnywhere, Category = "Maze")
    TObjectPtr<UStaticMeshComponent> Ceiling;

    UPROPERTY(VisibleAnywhere, Category = "Maze")
    TObjectPtr<UInstancedStaticMeshComponent> Fixtures;

    bool bMazeBuilt = false;
};
