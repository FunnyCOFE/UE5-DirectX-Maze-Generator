#pragma once

#include "Async/Future.h"
#include "GameFramework/HUD.h"
#include <vector>
#include "MazeMapHUD.generated.h"

UCLASS()
class AMazeMapHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void DrawHUD() override;
    const UTexture2D* GetVisibleMap() const { return bVisible ? MapTexture.Get() : nullptr; }

private:
    void ToggleMap();
    bool bVisible = false;
    int32 Side = 0;
    TFuture<std::vector<uint8>> Pending;

    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> MapTexture;
};
