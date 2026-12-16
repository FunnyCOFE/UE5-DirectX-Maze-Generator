#include "Game/MazeGameMode.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Generation/MazeGenerator.h"
#include "Player/MazeCharacter.h"
#include "Rendering/MazeActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogMazeGame, Log, All);

AMazeGameMode::AMazeGameMode()
{
    DefaultPawnClass = AMazeCharacter::StaticClass();
}

void AMazeGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    if (!ErrorMessage.IsEmpty())
    {
        return;
    }

    // InitGame runs once per world, before login and the first start lookup.
    UWorld* World = GetWorld();
    const int32 Seed = MazeGenerator::MakeRandomSeed();
    UE_LOG(LogMazeGame, Display, TEXT("Generating maze in %s, seed=%d"), *MapName, Seed);
    AMazeActor* Maze = nullptr;
    auto Fail = [&](const TCHAR* Reason)
    {
        if (Maze)
        {
            Maze->Destroy();
        }
        ErrorMessage = FString::Printf(TEXT("Maze initialization failed (seed=%d): %s"), Seed, Reason);
        UE_LOG(LogMazeGame, Error, TEXT("%s"), *ErrorMessage);
    };

    FMazeLayout Layout;
    if (!MazeGenerator::TryGenerate(31, 31, Seed, Layout))
    {
        Fail(TEXT("Could not generate the grid"));
        return;
    }

    Maze = World->SpawnActor<AMazeActor>();
    if (!Maze || !Maze->BuildMaze(Layout.Grid))
    {
        Fail(TEXT("Could not spawn or build the maze"));
        return;
    }

    const FIntPoint Next = Layout.Start + Layout.FirstDirection;
    if (Layout.Grid.GetCell(Layout.Start.X, Layout.Start.Y) != EMazeCell::Open ||
        Layout.Grid.GetCell(Next.X, Next.Y) != EMazeCell::Open ||
        FMath::Abs(Layout.FirstDirection.X) + FMath::Abs(Layout.FirstDirection.Y) != 1)
    {
        Fail(TEXT("Start must face an adjacent open cell"));
        return;
    }

    // Replace Entry's static marker and any PIE camera start in the play world only.
    for (TActorIterator<APlayerStart> It(World); It; ++It)
    {
        if (!It->Destroy())
        {
            Fail(TEXT("Could not remove an existing player start"));
            return;
        }
    }

    const FVector Floor = Maze->CellToWorld(Layout.Start);
    const FRotator Facing = (Maze->CellToWorld(Next) - Floor).Rotation();
    // Clear both the start marker and the character capsule, then settle by gravity.
    MazeStart = World->SpawnActor<APlayerStart>(Floor + FVector(0, 0, 100), Facing);
    if (!MazeStart)
    {
        Fail(TEXT("Could not spawn the player start"));
        return;
    }
    UE_LOG(LogMazeGame, Display, TEXT("Maze ready: start=(%d,%d) facing=(%d,%d)"),
        Layout.Start.X, Layout.Start.Y, Next.X, Next.Y);
}

AActor* AMazeGameMode::FindPlayerStart_Implementation(AController* Player, const FString& IncomingName)
{
    // Login and restarts must reuse the same start. Never fall back to the world origin on failure.
    return IsValid(MazeStart) ? MazeStart.Get() : nullptr;
}
