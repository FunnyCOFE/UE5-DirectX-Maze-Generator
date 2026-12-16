#pragma once

#include "GameFramework/GameModeBase.h"
#include "MazeGameMode.generated.h"

class APlayerStart;

struct FMazeLaunchOptions
{
    static constexpr int32 DefaultSize = 31;
    static constexpr int32 MinSize = 5;
    static constexpr int32 MaxSize = 101;

    int32 Size = DefaultSize;
    TOptional<int32> Seed;
    bool bPreview = false;
    bool bInvalidSize = false;
    bool bInvalidSeed = false;

    static FMazeLaunchOptions Parse(const TCHAR* CommandLine);
};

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
