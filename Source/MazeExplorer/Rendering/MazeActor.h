#pragma once

#include "GameFramework/Actor.h"
#include "MazeActor.generated.h"

class FMazeGrid;
struct FMazeLayout;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UPointLightComponent;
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

    // Generated layouts mark both endpoints. Grid fixtures can omit the markers.
    [[nodiscard]] bool BuildMaze(const FMazeLayout& Layout);
    [[nodiscard]] bool BuildMaze(const FMazeGrid& Grid, TOptional<FIntPoint> Exit = {});

private:
    static FVector CellCenterLocal(FIntPoint Cell);
    void PlaceLights(const FMazeGrid& Grid);
    enum class EMarker { Start, Exit };
    UPointLightComponent* PlaceMarker(EMarker Kind, FIntPoint Cell, FIntPoint Direction);
    void PlaceExit(FIntPoint Cell, FIntPoint Direction);

    UFUNCTION()
    void OnExitOverlap(UPrimitiveComponent* Trigger, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
        int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

    UPROPERTY()
    TObjectPtr<UPointLightComponent> ExitLight;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> MarkerMaterial;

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
