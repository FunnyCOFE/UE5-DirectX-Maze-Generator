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
    FixedSeed = Value.Get(0);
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
            if (!Result.GetSeed())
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

static FMazeResolvedLaunch ResolveLaunch(const UWorld& World, const FMazeGenerationSettings& Generation)
{
    const FMazeLaunchOptions Overrides = FMazeLaunchOptions::ForWorld(World);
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
    return Launch;
}

const TCHAR* AMazeGameMode::CreateMaze(int32 Size)
{
    const double GenerationStart = FPlatformTime::Seconds();
    if (!MazeGenerator::TryGenerate(Size, Size, ActiveSeed, Layout))
    {
        return TEXT("Could not generate the grid");
    }

    const double BuildStart = FPlatformTime::Seconds();
    Maze = GetWorld()->SpawnActor<AMazeActor>(MazeActorClass);
    if (!Maze || !Maze->BuildMaze(Layout))
    {
        return TEXT("Could not spawn or build the maze");
    }

    const double BuildEnd = FPlatformTime::Seconds();
    UE_LOG(LogMazeGame, Display, TEXT("Maze CPU time: generation=%.4f ms spawnAndBuild=%.4f ms"),
        (BuildStart - GenerationStart) * 1000.0, (BuildEnd - BuildStart) * 1000.0);
    return nullptr;
}

const TCHAR* AMazeGameMode::CreatePlayerStart()
{
    UWorld* World = GetWorld();
    // Replace Entry's static marker and any PIE camera start in the play world only.
    for (TActorIterator<APlayerStart> It(World); It; ++It)
    {
        if (!It->Destroy())
        {
            return TEXT("Could not remove an existing player start");
        }
    }

    const FIntPoint Next = Layout.Start + Layout.FirstDirection;
    const FVector Floor = Maze->CellToWorld(Layout.Start);
    const FRotator Facing = (Maze->CellToWorld(Next) - Floor).Rotation();
    // Clear both the start marker and the character capsule, then settle by gravity.
    MazeStart = World->SpawnActor<APlayerStart>(Floor + FVector(0.0, 0.0, Generation.SpawnHeightCm), Facing);
    if (!MazeStart)
    {
        return TEXT("Could not spawn the player start");
    }
    UE_LOG(LogMazeGame, Display, TEXT("Maze ready: start=(%d,%d) facing=(%d,%d) exit=(%d,%d)"),
        Layout.Start.X, Layout.Start.Y, Next.X, Next.Y, Layout.Exit.X, Layout.Exit.Y);
    return nullptr;
}

void AMazeGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    if (!ErrorMessage.IsEmpty())
    {
        return;
    }

    // InitGame runs once per world, before login and the first start lookup.
    const FMazeResolvedLaunch Launch = ResolveLaunch(*GetWorld(), Generation);
    ActiveSeed = Launch.Seed ? *Launch.Seed : MazeGenerator::MakeRandomSeed();
    UE_LOG(LogMazeGame, Display, TEXT("Generating maze in %s, seed=%d size=%d"), *MapName, ActiveSeed, Launch.Size);
    const TCHAR* Reason = CreateMaze(Launch.Size);
    if (!Reason)
    {
        Reason = CreatePlayerStart();
    }
    if (Reason)
    {
        if (Maze)
        {
            Maze->Destroy();
            Maze = nullptr;
        }
        ErrorMessage = FString::Printf(TEXT("Maze initialization failed (seed=%d): %s"), ActiveSeed, Reason);
        UE_LOG(LogMazeGame, Error, TEXT("%s"), *ErrorMessage);
        return;
    }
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
