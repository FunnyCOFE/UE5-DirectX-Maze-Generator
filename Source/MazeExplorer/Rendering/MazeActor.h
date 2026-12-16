#pragma once

#include "GameFramework/Actor.h"
#include "MazeActor.generated.h"

class FMazeGrid;
class UInstancedStaticMeshComponent;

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

    // One layout per actor. Reject an uninitialized grid or a second build.
    [[nodiscard]] bool BuildWalls(const FMazeGrid& Grid);

private:
    static FVector CellCenterLocal(FIntPoint Cell);

    UPROPERTY(VisibleAnywhere, Category = "Maze")
    TObjectPtr<UInstancedStaticMeshComponent> Walls;

    bool bWallsBuilt = false;
};
