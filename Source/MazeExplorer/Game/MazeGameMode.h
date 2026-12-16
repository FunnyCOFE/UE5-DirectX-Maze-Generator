#pragma once

#include "GameFramework/GameModeBase.h"
#include "Generation/MazeGenerator.h"
#include "MazeGameMode.generated.h"

class APlayerStart;

struct FMazeLaunchOptions
{
    static constexpr int32 DefaultSize = 31;
    static constexpr int32 MinSize = 5;
    static constexpr int32 MaxSize = 101;
    static constexpr int32 MinSeed = MIN_int32;
    static constexpr int32 MaxSeed = MAX_int32;

    int32 Size = DefaultSize;
    TOptional<int32> Seed;
    bool bPreview = false;
    bool bInvalidSize = false;
    bool bInvalidSeed = false;

    static TOptional<int32> ParseInteger(const FString& Value);
    static FMazeLaunchOptions Parse(const TCHAR* CommandLine);
    static FMazeLaunchOptions ForWorld(const UWorld& World);
#if WITH_EDITOR
    // Shared by the Play toolbar and successive PIE worlds in this editor session.
    static FMazeLaunchOptions& EditorOptions();
#endif
};

UCLASS()
class MAZEEXPLORER_API AMazeGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AMazeGameMode();
    const FMazeLayout& GetLayout() const { return Layout; }

    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual AActor* FindPlayerStart_Implementation(AController* Player, const FString& IncomingName) override;

private:
    FMazeLayout Layout;

    UPROPERTY(Transient)
    TObjectPtr<APlayerStart> MazeStart;
};
