#pragma once

#include "GameFramework/GameModeBase.h"
#include "Generation/MazeGenerator.h"
#include "Templates/Function.h"
#include "MazeGameMode.generated.h"

class APlayerStart;
class AMazeActor;

struct MAZEEXPLORER_API FMazeLaunchOptions
{
    static constexpr int32 DefaultSize = 31;
    static constexpr int32 MinSize = 5;
    static constexpr int32 MaxSize = 101;
    static constexpr int32 MinSeed = MIN_int32;
    static constexpr int32 MaxSeed = MAX_int32;

    void SetSize(int32 Value);
    void SetSeed(TOptional<int32> Value);
    void Reset() { *this = FMazeLaunchOptions{}; }

    TOptional<int32> GetSizeOverride() const { return SizeOverride; }
    TOptional<int32> GetSeed() const
    {
        return SeedMode == ESeedMode::Fixed ? TOptional<int32>(FixedSeed) : TOptional<int32>();
    }
    bool HasSeedOverride() const { return SeedMode != ESeedMode::Default; }
    bool HasInvalidSize() const { return bInvalidSize; }
    bool HasInvalidSeed() const { return SeedMode == ESeedMode::Invalid; }
    bool WantsPreview() const { return bPreview; }

    static TOptional<int32> ParseInteger(const FString& Value);
    static FMazeLaunchOptions Parse(const TCHAR* CommandLine);
    static FMazeLaunchOptions ForWorld(const UWorld& World);
#if WITH_EDITOR
    // Shared by the Play toolbar and successive PIE worlds in this editor session.
    static FMazeLaunchOptions& EditorOptions();
#endif

private:
    enum class ESeedMode { Default, Random, Fixed, Invalid };
    ESeedMode SeedMode = ESeedMode::Default;
    int32 FixedSeed = 0;
    TOptional<int32> SizeOverride;
    bool bInvalidSize = false;
    bool bPreview = false;
};

struct FMazeResolvedLaunch
{
    int32 Size;
    TOptional<int32> Seed;
    bool bPreview;

    int32 SelectSeed(TFunctionRef<int32()> RandomSeed) const
    {
        return Seed ? *Seed : RandomSeed();
    }
};

USTRUCT(BlueprintType)
struct MAZEEXPLORER_API FMazeGenerationSettings
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Generation", meta = (ClampMin="5", ClampMax="101"))
    int32 Size = FMazeLaunchOptions::DefaultSize;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Generation")
    bool bRandomSeed = true;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Generation", meta = (EditCondition="!bRandomSeed"))
    int32 Seed = 0;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Generation")
    bool bPreview = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Generation", meta = (ClampMin="1"))
    double SpawnHeightCm = 100.0;

    FMazeResolvedLaunch Resolve(const FMazeLaunchOptions& Options) const;
};

UCLASS()
class MAZEEXPLORER_API AMazeGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AMazeGameMode();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze")
    FMazeGenerationSettings Generation;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze", meta = (NoClear))
    TSubclassOf<AMazeActor> MazeActorClass;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Maze")
    TObjectPtr<AMazeActor> Maze;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Maze")
    int32 ActiveSeed = 0;

    UFUNCTION(BlueprintPure, Category = "Maze")
    int32 GetMazeSize() const { return Layout.Grid.GetWidth(); }

    UFUNCTION(BlueprintPure, Category = "Maze")
    FIntPoint GetStartCell() const { return Layout.Start; }

    UFUNCTION(BlueprintPure, Category = "Maze")
    FIntPoint GetExitCell() const { return Layout.Exit; }

    UFUNCTION(BlueprintPure, Category = "Maze")
    FIntPoint GetFirstDirection() const { return Layout.FirstDirection; }

    UFUNCTION(BlueprintPure, Category = "Maze")
    bool IsOpenCell(FIntPoint Cell) const { return Layout.Grid.GetCell(Cell.X, Cell.Y) == EMazeCell::Open; }

    const FMazeLayout& GetLayout() const { return Layout; }

    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual AActor* FindPlayerStart_Implementation(AController* Player, const FString& IncomingName) override;

private:
    const TCHAR* CreateMaze(int32 Size);
    const TCHAR* CreatePlayerStart();
    FMazeLayout Layout;

    UPROPERTY(Transient)
    TObjectPtr<APlayerStart> MazeStart;
};
