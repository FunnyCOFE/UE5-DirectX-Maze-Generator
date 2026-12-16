#pragma once

#include "Async/Future.h"
#include "GameFramework/HUD.h"
#include <vector>
#include "MazeMapHUD.generated.h"

USTRUCT(BlueprintType)
struct FMazeMapSettings
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    bool bShowOnStart = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0.05", ClampMax="1"))
    float ScreenFraction = 0.36f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float RightMargin = 20.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float TopMargin = 42.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float Border = 4.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float MinHintSize = 160.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float ArrowLength = 6.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float ArrowRearOffset = 4.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float ArrowHalfWidth = 5.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float ArrowOutlineWidth = 5.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0"))
    float ArrowWidth = 2.5f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin="0", ClampMax="0.5"))
    float DiamondRadius = 0.46f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FLinearColor FrameColor = FLinearColor(0.003f, 0.007f, 0.014f);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FLinearColor TextColor = FLinearColor(0.25f, 0.94f, 0.85f);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FLinearColor ArrowColor = FLinearColor::White;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FColor BackgroundColor = FColor(9, 19, 31);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FColor PassageColor = FColor(89, 184, 194);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FColor StartColor = FColor(255, 166, 41);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FColor ExitColor = FColor(10, 94, 255);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
    FColor DiamondColor = FColor(230, 255, 255);

    static constexpr float HeaderHeight = 26.f;
    static constexpr float TextInset = 6.f;
    float FitToCanvas(FIntPoint CanvasSize, float& Left, float& Top) const;
    bool CanShowHint(float Size, float TitleWidth, float HintWidth) const;
};

UCLASS()
class AMazeMapHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void BeginPlay() override;
    virtual void DrawHUD() override;
    const UTexture2D* GetVisibleMap() const { return IsMapVisible() ? MapTexture.Get() : nullptr; }

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze")
    FMazeMapSettings MapSettings;

    UFUNCTION(BlueprintCallable, Category = "Maze")
    void ToggleMap();

    // Reports the last completed draw, including during ReceiveDrawHUD. Hiding clears it immediately.
    UFUNCTION(BlueprintPure, Category = "Maze")
    bool IsMapVisible() const { return bMapDrawn && bShowHUD && !bShowDebugInfo; }

private:
    void UpdateMapTexture();
    void DrawMapFrame(const APawn& Pawn, float Left, float Top, float Size);
    void DrawMapArrow(const APawn& Pawn, const class AMazeActor& Maze, float Left, float Top, float Size);
    void DrawMapHint(const APawn& Pawn, float RightEdge, float Top, float Size, float TitleWidth);

    TWeakObjectPtr<const APawn> HintPawn;
    FString MapHint;
    FString MapTitle;
    bool bMapRequested = false;
    bool bMapDrawn = false;
#if PLATFORM_WINDOWS
    void PollDeferredCopies();
    TFuture<bool> Cleanup;
    double NextCleanupTime = 0.0;
    double CleanupDelay = 0.0;
#endif
    int32 Side = 0;
    TFuture<std::vector<uint8>> Pending;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> MapTexture;
};
