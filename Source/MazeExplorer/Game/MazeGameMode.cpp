#include "Game/MazeGameMode.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Generation/MazeGenerator.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Player/MazeCharacter.h"
#include "Rendering/MazeActor.h"
#include "Rendering/MazeMapHUD.h"

DEFINE_LOG_CATEGORY_STATIC(LogMazeGame, Log, All);

// Check the entire decimal token before narrowing. Zero is a valid replay seed.
TOptional<int32> FMazeLaunchOptions::ParseInteger(const FString& Value)
{
    TCHAR* End = nullptr;
    const int64 Number = FCString::Strtoi64(*Value, &End, 10);
    if (End == *Value || *End || FChar::IsWhitespace(Value[0]) || Number < MIN_int32 || Number > MAX_int32)
    {
        return {};
    }
    return static_cast<int32>(Number);
}

void FMazeLaunchOptions::SetSize(int32 Value)
{
    SizeOverride = FMath::Clamp(Value, MinSize, MaxSize);
    bInvalidSize = false;
}

void FMazeLaunchOptions::SetSeed(TOptional<int32> Value)
{
    Seed = Value;
    SeedMode = Value ? ESeedMode::Fixed : ESeedMode::Random;
}

FMazeLaunchOptions FMazeLaunchOptions::Parse(const TCHAR* CommandLine)
{
    FMazeLaunchOptions Result;
    FString Token;
    while (FParse::Token(CommandLine, Token, false))
    {
        FString Key, Value;
        if (!Token.Split(TEXT("="), &Key, &Value))
        {
            if (Token.Equals(TEXT("-MazePreview"), ESearchCase::IgnoreCase))
            {
                Result.bPreview = true;
            }
            Key = Token; // A bare size or seed is missing its value.
        }
        if (Key.Equals(TEXT("-MazeSize"), ESearchCase::IgnoreCase))
        {
            const TOptional<int32> Size = ParseInteger(Value);
            if (!Size || *Size < MinSize || *Size > MaxSize)
            {
                Result.SizeOverride.Reset();
                Result.bInvalidSize = true;
                continue;
            }
            Result.SetSize(*Size);
        }
        else if (Key.Equals(TEXT("-MazeSeed"), ESearchCase::IgnoreCase))
        {
            Result.SetSeed(ParseInteger(Value));
            if (!Result.Seed)
            {
                Result.SeedMode = ESeedMode::Invalid;
            }
        }
    }
    return Result;
}

FMazeResolvedLaunch FMazeGenerationSettings::Resolve(const FMazeLaunchOptions& Options) const
{
    const int32 ClassSize = FMath::Clamp(Size, FMazeLaunchOptions::MinSize, FMazeLaunchOptions::MaxSize);
    const TOptional<int32> ClassSeed = bRandomSeed ? TOptional<int32>() : TOptional<int32>(Seed);
    return {Options.GetSizeOverride().Get(ClassSize),
        Options.HasSeedOverride() ? Options.GetSeed() : ClassSeed, bPreview || Options.WantsPreview()};
}

#if WITH_EDITOR
FMazeLaunchOptions& FMazeLaunchOptions::EditorOptions()
{
    static FMazeLaunchOptions Options = Parse(FCommandLine::Get());
    return Options;
}
#endif

FMazeLaunchOptions FMazeLaunchOptions::ForWorld(const UWorld& World)
{
#if WITH_EDITOR
    if (World.WorldType == EWorldType::PIE)
    {
        return EditorOptions();
    }
#endif
    return Parse(FCommandLine::Get());
}

static void LogMazePreview(const FMazeLayout& Layout)
{
    const FMazeGrid& Grid = Layout.Grid;
    FString Row;
    Row.Reserve(Grid.GetWidth());
    for (int32 Y = 0; Y < Grid.GetHeight(); ++Y)
    {
        Row.Reset();
        for (int32 X = 0; X < Grid.GetWidth(); ++X)
        {
            const TCHAR Cell = Grid.GetCell(X, Y) == EMazeCell::Wall ? '#' : '.';
            Row.AppendChar(Layout.Start == FIntPoint(X, Y) ? 'S' : Cell);
        }
        UE_LOG(LogMazeGame, Display, TEXT("MazePreview %s"), *Row);
    }
}

AMazeGameMode::AMazeGameMode()
{
    DefaultPawnClass = AMazeCharacter::StaticClass();
    MazeActorClass = AMazeActor::StaticClass();
    HUDClass = AMazeMapHUD::StaticClass();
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
    const FMazeLaunchOptions Overrides = FMazeLaunchOptions::ForWorld(*World);
    const FMazeResolvedLaunch Launch = Generation.Resolve(Overrides);
    if (Overrides.HasInvalidSize())
    {
        UE_LOG(LogMazeGame, Warning, TEXT("Invalid -MazeSize (expected %d..%d), using %d"),
            FMazeLaunchOptions::MinSize, FMazeLaunchOptions::MaxSize, Launch.Size);
    }
    if (Overrides.HasInvalidSeed())
    {
        UE_LOG(LogMazeGame, Warning, TEXT("Invalid -MazeSeed (expected signed int32), using a random seed"));
    }
    ActiveSeed = Launch.Seed ? *Launch.Seed : MazeGenerator::MakeRandomSeed();
    UE_LOG(LogMazeGame, Display, TEXT("Generating maze in %s, seed=%d size=%d"), *MapName, ActiveSeed, Launch.Size);
    const TFunction<void(const TCHAR*)> Fail = [&](const TCHAR* Reason)
    {
        if (Maze)
        {
            Maze->Destroy();
            Maze = nullptr;
        }
        ErrorMessage = FString::Printf(TEXT("Maze initialization failed (seed=%d): %s"), ActiveSeed, Reason);
        UE_LOG(LogMazeGame, Error, TEXT("%s"), *ErrorMessage);
    };

    const double GenerationStart = FPlatformTime::Seconds();
    if (!MazeGenerator::TryGenerate(Launch.Size, Launch.Size, ActiveSeed, Layout))
    {
        Fail(TEXT("Could not generate the grid"));
        return;
    }

    const double BuildStart = FPlatformTime::Seconds();
    Maze = World->SpawnActor<AMazeActor>(MazeActorClass);
    if (!Maze || !Maze->BuildMaze(Layout))
    {
        Fail(TEXT("Could not spawn or build the maze"));
        return;
    }

    const double BuildEnd = FPlatformTime::Seconds();
    UE_LOG(LogMazeGame, Display, TEXT("Maze CPU time: generation=%.4f ms spawnAndBuild=%.4f ms"),
        (BuildStart - GenerationStart) * 1000.0, (BuildEnd - BuildStart) * 1000.0);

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
    MazeStart = World->SpawnActor<APlayerStart>(Floor + FVector(0.0, 0.0, Generation.SpawnHeightCm), Facing);
    if (!MazeStart)
    {
        Fail(TEXT("Could not spawn the player start"));
        return;
    }
    UE_LOG(LogMazeGame, Display, TEXT("Maze ready: start=(%d,%d) facing=(%d,%d) exit=(%d,%d)"),
        Layout.Start.X, Layout.Start.Y, Next.X, Next.Y, Layout.Exit.X, Layout.Exit.Y);
    if (Launch.bPreview)
    {
        LogMazePreview(Layout);
    }
}

AActor* AMazeGameMode::FindPlayerStart_Implementation(AController* Player, const FString& IncomingName)
{
    // Login and restarts must reuse the same start. Never fall back to the world origin on failure.
    return IsValid(MazeStart) ? MazeStart.Get() : nullptr;
}
