#pragma once

#include "GameFramework/GameModeBase.h"
#include "MazeGameMode.generated.h"

class APlayerStart;

UCLASS()
class MAZEEXPLORER_API AMazeGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AMazeGameMode();

    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual AActor* FindPlayerStart_Implementation(AController* Player, const FString& IncomingName) override;

private:
    UPROPERTY(Transient)
    TObjectPtr<APlayerStart> MazeStart;
};
