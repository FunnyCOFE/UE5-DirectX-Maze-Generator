#pragma once

#include "GameFramework/Actor.h"
#include "MazeActor.generated.h"

class FMazeGrid;
struct FMazeLayout;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UPointLightComponent;
class UStaticMesh;
class UStaticMeshComponent;

USTRUCT(BlueprintType)
struct FMazeGeometrySettings
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geometry", meta = (ClampMin="120"))
    double CellSizeCm = 200.0;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geometry", meta = (ClampMin="200"))
    double WallHeightCm = 300.0;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Geometry", meta = (ClampMin="1"))
    double SlabThicknessCm = 20.0;

    FVector CellCenterLocal(FIntPoint Cell) const;
};

USTRUCT(BlueprintType)
struct FMazeLightingSettings
{
    GENERATED_BODY()

    // Exclude other lamps within this many cells on both axes.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="0", ClampMax="100"))
    int32 SpacingRadiusCells = 3;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="1"))
    float FixtureWidthCm = 64.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="1"))
    float FixtureDepthCm = 6.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="0"))
    float LightOffsetCm = 12.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="0"))
    float IntensityCd = 8.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting")
    FLinearColor Color = FLinearColor(1.f, 0.82f, 0.56f);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="0", ClampMax="89"))
    float InnerConeDegrees = 42.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="1", ClampMax="89"))
    float OuterConeDegrees = 72.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="1"))
    float RadiusCm = 420.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="0"))
    float DrawDistanceCm = 3000.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lighting", meta = (ClampMin="0"))
    float FadeRangeCm = 600.f;
};

USTRUCT(BlueprintType)
struct FMazeMarkerSettings
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker", meta = (ClampMin="0"))
    float Brightness = 0.055f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker", meta = (ClampMin="0"))
    double WallOffsetCm = 4.0;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker", meta = (ClampMin="0"))
    float IntensityCd = 12.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker")
    FLinearColor StartColor = FLinearColor(1.f, 0.32f, 0.02f);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker")
    FLinearColor ExitColor = FLinearColor(0.02f, 0.24f, 1.f);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker")
    FLinearColor CompletedColor = FLinearColor(0.03f, 1.f, 0.12f);

    // Use slightly more than the capsule radius to require entry into the cell.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker", meta = (ClampMin="0"))
    double TriggerInsetCm = 35.0;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Marker", meta = (ClampMin="1"))
    double TriggerHalfHeightCm = 100.0;
};

UCLASS()
class MAZEEXPLORER_API AMazeActor : public AActor
{
    GENERATED_BODY()

public:
    AMazeActor();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze")
    FMazeGeometrySettings Geometry;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze")
    FMazeLightingSettings Lighting;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze")
    FMazeMarkerSettings Markers;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze")
    TObjectPtr<UMaterialInterface> MarkerMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze")
    TObjectPtr<UMaterialInterface> SurfaceMaterial;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Maze")
    bool bCompleted = false;

    // The actor origin is the outer corner of (0, 0). Return the cell centre at floor level.
    UFUNCTION(BlueprintPure, Category = "Maze")
    FVector CellToWorld(FIntPoint Cell) const;

    // Generated layouts mark both endpoints. Grid fixtures can omit the markers.
    [[nodiscard]] bool BuildMaze(const FMazeLayout& Layout);
    [[nodiscard]] bool BuildMaze(const FMazeGrid& Grid, TOptional<FIntPoint> Exit = {});

private:
    enum class EMarker { Start, Exit };
    struct FMarkerPlacement
    {
        FIntPoint Cell;
        FIntPoint Direction;
    };

    bool BuildMazeInternal(const FMazeGrid& Grid, TOptional<FIntPoint> Exit, TOptional<FMarkerPlacement> Start);
    UMaterialInterface* CreateSurfaceMaterial();
    void BuildSlabs(const FMazeGrid& Grid, UStaticMesh* Mesh, const FVector& MeshSize, UMaterialInterface* Surface);
    void PlaceLights(const FMazeGrid& Grid, const FVector& MeshSize);
    UPointLightComponent* PlaceMarker(EMarker Kind, const FMarkerPlacement& Placement, const FVector& MeshSize);
    void PlaceExitTrigger(FIntPoint Cell);

    UFUNCTION()
    void OnExitOverlap(UPrimitiveComponent* Trigger, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
        int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

    UPROPERTY()
    TObjectPtr<UPointLightComponent> ExitLight;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Maze", meta = (AllowPrivateAccess="true"))
    TObjectPtr<UInstancedStaticMeshComponent> Walls;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Maze", meta = (AllowPrivateAccess="true"))
    TObjectPtr<UStaticMeshComponent> Floor;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Maze", meta = (AllowPrivateAccess="true"))
    TObjectPtr<UStaticMeshComponent> Ceiling;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Maze", meta = (AllowPrivateAccess="true"))
    TObjectPtr<UInstancedStaticMeshComponent> Fixtures;

    bool bMazeBuilt = false;
};
