#include "Game/MazeGameMode.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Player/MazeCharacter.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Rendering/MazeActor.h"
#include "Rendering/MazeMapHUD.h"
#include "Tests/AutomationCommon.h"
#include "Tests/MazeTestHelpers.h"
#include "Tests/MazeWorldChecks.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeLaunchOptionsTest, "MazeExplorer.Boot.Options",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

static void CheckMapBounds(FAutomationTestBase& Test)
{
    FMazeMapSettings Style;
    Style.ScreenFraction = 1.f;
    float Left, Top;
    const float Size = Style.FitToCanvas({960, 600}, Left, Top);
    Test.TestTrue(TEXT("Full-size map fits below the header"), Size > 0.f && Top + Size + Style.Border <= 600.f);
    Style.TopMargin = 0.f;
    const float Portrait = Style.FitToCanvas({320, 640}, Left, Top);
    Test.TestTrue(TEXT("Portrait frame fits"), Left >= Style.Border && Top >= Style.HeaderHeight &&
        Left + Portrait + Style.Border <= 320.f);
    Test.TestEqual(TEXT("No room for a map"), Style.FitToCanvas({1, 1}, Left, Top), 0.f);
    Test.TestTrue(TEXT("Short shortcut fits beside title"), Style.CanShowHint(180.f, 95.f, 24.f));
    Test.TestFalse(TEXT("Long shortcut would overlap title"), Style.CanShowHint(180.f, 95.f, 90.f));
    Test.TestFalse(TEXT("Small maps omit the shortcut"), Style.CanShowHint(150.f, 60.f, 24.f));
}

static void CheckSeedSelection(FAutomationTestBase& Test)
{
    int32 Calls = 0;
    const TFunction<int32()> NextSeed = [&Calls] { return ++Calls; };
    FMazeGenerationSettings Settings;
    FMazeLaunchOptions Options;
    const FMazeResolvedLaunch Random = Settings.Resolve(Options);
    Test.TestEqual(TEXT("First random world"), Random.SelectSeed(NextSeed), 1);
    Test.TestEqual(TEXT("Next world requests a fresh seed"), Random.SelectSeed(NextSeed), 2);
    Settings.bRandomSeed = false;
    Settings.Seed = -7;
    Test.TestEqual(TEXT("Fixed class seed"), Settings.Resolve(Options).SelectSeed(NextSeed), -7);
    Options.SetSeed(0);
    Test.TestEqual(TEXT("Explicit zero seed"), Settings.Resolve(Options).SelectSeed(NextSeed), 0);
    Test.TestEqual(TEXT("Fixed seeds bypass the random provider"), Calls, 2);
    Options.SetSeed({});
    Test.TestEqual(TEXT("Clearing the override requests random"), Settings.Resolve(Options).SelectSeed(NextSeed), 3);
}

bool FMazeLaunchOptionsTest::RunTest(const FString& Parameters)
{
    CheckMapBounds(*this);
    CheckSeedSelection(*this);
    const FMazeLaunchOptions Defaults = FMazeLaunchOptions::Parse(
        TEXT("-OtherMazeSize=9 -MazePreview=false -ExecCmds=\"echo -MazeSeed=42\""));
    TestFalse(TEXT("No default size override"), Defaults.GetSizeOverride().IsSet());
    TestTrue(TEXT("Random, quiet defaults"), !Defaults.GetSeed() && !Defaults.WantsPreview() &&
        !Defaults.HasInvalidSeed() && !Defaults.HasInvalidSize());

    FMazeGenerationSettings Settings;
    TestFalse(TEXT("Random class defaults leave seed selection to the world"), Settings.Resolve(Defaults).Seed.IsSet());
    Settings.Size = 27;
    Settings.bRandomSeed = false;
    Settings.Seed = 42;
    const FMazeResolvedLaunch Configured = Settings.Resolve(Defaults);
    TestTrue(TEXT("Class defaults apply without overrides"), Configured.Size == 27 && Configured.Seed == 42);
    const FMazeResolvedLaunch Replay = Settings.Resolve(FMazeLaunchOptions::Parse(TEXT("-MazeSize=5 -MazeSeed=0")));
    TestTrue(TEXT("Explicit size and zero seed win"), Replay.Size == 5 && Replay.Seed == 0);
    FMazeLaunchOptions Cleared;
    Cleared.SetSeed({});
    TestTrue(TEXT("Clearing the PIE seed forces random"), !Settings.Resolve(Cleared).Seed);

    FMazeLaunchOptions Edited = FMazeLaunchOptions::Parse(TEXT("-MazeSize=5 -MazeSize=bad -MazeSeed=0 -MazeSeed=bad"));
    TestTrue(TEXT("Invalid size inherits, invalid seed forces random"), Edited.HasInvalidSize() &&
        Edited.HasInvalidSeed() && Settings.Resolve(Edited).Size == 27 && !Settings.Resolve(Edited).Seed);
    Edited.SetSize(999);
    Edited.SetSeed(0);
    TestTrue(TEXT("Toolbar edits clear errors and clamp size"), !Edited.HasInvalidSize() && !Edited.HasInvalidSeed()
        && Settings.Resolve(Edited).Size == 101 && Settings.Resolve(Edited).Seed == 0);
    Edited.Reset();
    TestTrue(TEXT("Reset restores class defaults"), Settings.Resolve(Edited).Size == 27 && Settings.Resolve(Edited).Seed == 42);

    const FMazeLaunchOptions Small = FMazeLaunchOptions::Parse(TEXT("-MazeSize=5 -MazeSeed=-2147483648 -MazePreview"));
    TestTrue(TEXT("Minimums with preview"), Small.GetSizeOverride() == 5 && Small.GetSeed() == MIN_int32 && Small.WantsPreview());
    const FMazeLaunchOptions Large = FMazeLaunchOptions::Parse(TEXT("-mazesize=101 -mazeseed=2147483647"));
    TestTrue(TEXT("Maximums"), Large.GetSizeOverride() == 101 && Large.GetSeed() == MAX_int32);
    const FMazeLaunchOptions Even = FMazeLaunchOptions::Parse(TEXT("-MazeSize=9 -MazeSize=6 -MazeSeed=0"));
    TestTrue(TEXT("Last size and explicit zero"), Even.GetSizeOverride() == 6 && Even.GetSeed() == 0);

    for (const TCHAR* Arg : {TEXT("-MazeSize"), TEXT("-MazeSize="), TEXT("-MazeSize=-5"), TEXT("-MazeSize=4"),
        TEXT("-MazeSize=102"), TEXT("-MazeSize=4294967301"), TEXT("-MazeSize=9x9"), TEXT("-MazeSize=7.5")})
    {
        const FMazeLaunchOptions Options = FMazeLaunchOptions::Parse(*(FString(Arg) + TEXT(" -MazeSeed=-7")));
        TestTrue(Arg, Options.HasInvalidSize() && !Options.GetSizeOverride() && Options.GetSeed() == -7);
    }
    for (const TCHAR* Arg : {TEXT("-MazeSeed"), TEXT("-MazeSeed="), TEXT("-MazeSeed=+"), TEXT("-MazeSeed=0x1"),
        TEXT("-MazeSeed=-2147483649"), TEXT("-MazeSeed=2147483648"), TEXT("-MazeSeed=9999999999999999999999")})
    {
        const FMazeLaunchOptions Options = FMazeLaunchOptions::Parse(*(FString(Arg) + TEXT(" -MazeSize=9")));
        TestTrue(Arg, Options.HasInvalidSeed() && !Options.GetSeed() && Options.GetSizeOverride() == 9);
    }
    return true;
}

void MazeTests::CheckExitPlacement(FAutomationTestBase& Test, AMazeActor& Maze, FIntPoint ExitCell,
    const UBoxComponent& Trigger, const UPointLightComponent& Light, const UCapsuleComponent& Capsule)
{
    const FVector ExitFloor = Maze.CellToWorld(ExitCell);
    const FVector Center = ExitFloor + FVector(0.0, 0.0, Maze.Geometry.WallHeightCm * 0.5);
    Test.TestTrue(TEXT("Exit light at wall midpoint"), Light.GetComponentLocation().Equals(Center, 0.1));
    const FVector TriggerCenter = Trigger.GetComponentLocation();
    const double ExtentZ = Trigger.GetScaledBoxExtent().Z;
    Test.TestTrue(TEXT("Trigger centered in exit cell"), FVector::Dist2D(TriggerCenter, ExitFloor) < 0.1);
    Test.TestTrue(TEXT("Trigger overlaps a grounded capsule vertically"),
        TriggerCenter.Z - ExtentZ < ExitFloor.Z + 2.0 * Capsule.GetScaledCapsuleHalfHeight() &&
        TriggerCenter.Z + ExtentZ > ExitFloor.Z);

    UInstancedStaticMeshComponent* Diamond = FindObjectFast<UInstancedStaticMeshComponent>(&Maze, TEXT("ExitMarker"));
    if (!Test.TestNotNull(TEXT("Exit marker"), Diamond))
    {
        return;
    }
    Test.TestTrue(TEXT("Visible nonblocking marker"), Diamond->IsVisible() && Diamond->GetInstanceCount() > 0
        && !Diamond->IsCollisionEnabled() && Diamond->GetMaterial(0) != nullptr);
    Test.TestTrue(TEXT("Marker in exit cell at light height"),
        FVector::Dist2D(Diamond->GetComponentLocation(), Center) <= Maze.Geometry.CellSizeCm * 0.5 &&
        FMath::IsNearlyEqual(Diamond->GetComponentLocation().Z, Center.Z, 0.1));
}

static bool ReadWallGrid(FAutomationTestBase& Test, AMazeActor* Maze, int32 Size, TArray<uint8>& Occupied)
{
    UInstancedStaticMeshComponent* Walls = Cast<UInstancedStaticMeshComponent>(Maze->GetRootComponent());
    if (!Test.TestNotNull(TEXT("Wall batch"), Walls))
    {
        return false;
    }
    const int32 Rooms = FMath::Square((Size - 1) / 2);
    Test.TestEqual(TEXT("Grid minus rooms and connecting passages"), Walls->GetInstanceCount(),
        Size * Size - (2 * Rooms - 1));
    Occupied.Init(0, Size * Size);
    for (int32 Index = 0; Index < Walls->GetInstanceCount(); ++Index)
    {
        FTransform Transform;
        if (!Test.TestTrue(TEXT("Read wall"), Walls->GetInstanceTransform(Index, Transform)))
        {
            return false;
        }
        const FVector Cell = Transform.GetLocation() / Maze->Geometry.CellSizeCm;
        const int32 X = FMath::FloorToInt(Cell.X);
        const int32 Y = FMath::FloorToInt(Cell.Y);
        if (!Test.TestTrue(TEXT("Wall inside grid"), X >= 0 && X < Size && Y >= 0 && Y < Size))
        {
            return false;
        }
        Test.TestEqual(TEXT("No duplicate wall cell"), Occupied[Y * Size + X], uint8(0));
        Occupied[Y * Size + X] = 1;
    }
    return true;
}

static void CheckSpawn(FAutomationTestBase& Test, AMazeActor* Maze, AActor* Start,
    APlayerController* Player, ACharacter* Character, int32 Size, const TArray<uint8>& Occupied)
{
    UWorld* World = Maze->GetWorld();
    UStaticMeshComponent* FloorMesh = Cast<UStaticMeshComponent>(Maze->GetDefaultSubobjectByName(TEXT("Floor")));
    if (!Test.TestNotNull(TEXT("Floor"), FloorMesh))
    {
        return;
    }
    const FVector Floor = Maze->CellToWorld({1, 1});
    const FVector Forward = Start->GetActorForwardVector();
    const bool bAlongX = Forward.Equals(FVector::ForwardVector);
    Test.TestTrue(TEXT("Faces +X or +Y"), bAlongX || Forward.Equals(FVector::RightVector));
    const int32 StartIndex = Size + 1; // (1,1)
    Test.TestTrue(TEXT("Start and next cell clear"),
        !Occupied[StartIndex] && !Occupied[StartIndex + (bAlongX ? 1 : Size)]);
    const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Marker = Start->GetActorLocation();
    Test.TestTrue(TEXT("Start clears the floor"), FVector::Dist2D(Marker, Floor) < 0.1
        && Marker.Z - Floor.Z > HalfHeight);
    const FVector Pawn = Character->GetActorLocation();
    FHitResult Ground;
    Test.TestTrue(TEXT("Pawn supported at start"), World->LineTraceSingleByChannel(Ground, Pawn,
        Pawn - FVector(0.0, 0.0, HalfHeight + 20.0), ECC_Pawn, FCollisionQueryParams(NAME_None, false, Character))
        && Ground.GetComponent() == FloorMesh && Ground.ImpactPoint.Equals(Floor, 0.1)
        && Pawn.Z - Floor.Z >= HalfHeight);
    FVector Eye;
    FRotator View;
    Player->GetPlayerViewPoint(Eye, View);
    Test.TestTrue(TEXT("Player looks along passage from inside the cell"),
        View.Vector().Equals(Forward, 0.001) && FVector::Dist2D(Eye, Floor) < 1.0 &&
        Eye.Z > Floor.Z && Eye.Z < Floor.Z + Maze->Geometry.WallHeightCm);
    Test.AddInfo(FString::Printf(TEXT("start=%s pawn=%s eye=%s yaw=%.1f"),
        *Marker.ToString(), *Pawn.ToString(), *Eye.ToString(), View.Yaw));
}

static void CheckMarkers(FAutomationTestBase& Test, AMazeActor* Maze, AActor* Start,
    ACharacter* Character, FIntPoint ExitCell, bool bCompleteMaze)
{
    UBoxComponent* Trigger = Maze->FindComponentByClass<UBoxComponent>();
    UPointLightComponent* Light = FindObjectFast<UPointLightComponent>(Maze, TEXT("ExitLight"));
    if (!Test.TestNotNull(TEXT("Exit trigger"), Trigger) || !Test.TestNotNull(TEXT("Exit light"), Light))
    {
        return;
    }
    Test.TestTrue(TEXT("Fresh maze starts with armed blue exit"), Trigger->IsCollisionEnabled()
        && Light->GetLightColor().B > Light->GetLightColor().G);
    MazeTests::CheckExitPlacement(Test, *Maze, ExitCell, *Trigger, *Light, *Character->GetCapsuleComponent());
    const FVector Floor = Maze->CellToWorld({1, 1});
    const FVector Forward = Start->GetActorForwardVector();
    UInstancedStaticMeshComponent* House = FindObjectFast<UInstancedStaticMeshComponent>(Maze, TEXT("StartMarker"));
    UPointLightComponent* StartLight = FindObjectFast<UPointLightComponent>(Maze, TEXT("StartLight"));
    if (!Test.TestNotNull(TEXT("Start marker"), House) || !Test.TestNotNull(TEXT("Start light"), StartLight))
    {
        return;
    }
    const FVector Center = Floor + FVector(0.0, 0.0, Maze->Geometry.WallHeightCm * 0.5);
    const FLinearColor Amber = StartLight->GetLightColor();
    Test.TestTrue(TEXT("Nonblocking house behind spawn"), House->IsVisible() && House->GetInstanceCount() > 0
        && !House->IsCollisionEnabled() && House->GetComponentLocation().Equals(Center - Forward * (Maze->Geometry.CellSizeCm * 0.5 - Maze->Markers.WallOffsetCm), 0.1));
    Test.TestTrue(TEXT("Amber light at start"), StartLight->GetComponentLocation().Equals(Center)
        && StartLight->IsVisible() && StartLight->Intensity > 0.f && Amber.R > Amber.G && Amber.G > Amber.B);
    if (bCompleteMaze)
    {
        const FVector Exit = Trigger->GetComponentLocation();
        Character->SetActorLocation(FVector(Exit.X, Exit.Y, Character->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
        Test.TestTrue(TEXT("Exit turns green and disarms"), !Trigger->IsCollisionEnabled()
            && Light->GetLightColor().G > Light->GetLightColor().B);
        Test.TestTrue(TEXT("Start stays amber"), StartLight->GetLightColor().Equals(Amber));
        Test.AddInfo(TEXT("Exit blue to green at ") + Exit.ToString());
    }
}

// Inspect the live world without generating a second layout or relying on wall collision.
void MazeTests::CheckMazeWorld(FAutomationTestBase& Test, UWorld* World, bool bCompleteMaze,
    const FMazeLaunchOptions& Overrides)
{
    if (!Test.TestNotNull(TEXT("Play world"), World))
    {
        return;
    }
    AMazeGameMode* Mode = World->GetAuthGameMode<AMazeGameMode>();
    APlayerController* Player = World->GetFirstPlayerController();
    ACharacter* Character = Player ? Player->GetCharacter() : nullptr;
    TArray<AActor*> Mazes, Starts;
    UGameplayStatics::GetAllActorsOfClass(World, AMazeActor::StaticClass(), Mazes);
    UGameplayStatics::GetAllActorsOfClass(World, APlayerStart::StaticClass(), Starts);
    if (!Test.TestNotNull(TEXT("Maze game mode"), Mode) ||
        !Test.TestNotNull(TEXT("Possessed character"), Character) ||
        !Test.TestEqual(TEXT("One maze"), Mazes.Num(), 1) ||
        !Test.TestEqual(TEXT("One start"), Starts.Num(), 1))
    {
        return;
    }
    AActor* Start = Starts[0];
    Test.TestTrue(TEXT("Repeat lookup reuses the start"), Mode->FindPlayerStart(Player) == Start);
    AMazeActor* Maze = CastChecked<AMazeActor>(Mazes[0]);
    Test.TestTrue(TEXT("Blueprint access to the active maze and layout"), Mode->Maze == Maze &&
        Maze->IsA(Mode->MazeActorClass) && !Maze->bCompleted && Mode->IsOpenCell(Mode->GetStartCell()) &&
        Mode->IsOpenCell(Mode->GetExitCell()) && Mode->IsOpenCell(Mode->GetStartCell() + Mode->GetFirstDirection()) &&
        !Mode->IsOpenCell({-1, 0}));
    const int32 Size = Mode->GetMazeSize();
    const FMazeResolvedLaunch Expected = Mode->Generation.Resolve(Overrides);
    Test.TestEqual(TEXT("Active grid size"), Size, Expected.Size);
    if (Expected.Seed)
    {
        Test.TestEqual(TEXT("Configured seed applied"), Mode->ActiveSeed, *Expected.Seed);
    }
    TArray<uint8> Occupied;
    if (!Test.TestTrue(TEXT("Supported size"), Size >= FMazeLaunchOptions::MinSize && Size <= FMazeLaunchOptions::MaxSize)
        || !ReadWallGrid(Test, Maze, Size, Occupied))
    {
        return;
    }
    CheckSpawn(Test, Maze, Start, Player, Character, Size, Occupied);
    CheckMarkers(Test, Maze, Start, Character, Mode->GetExitCell(), bCompleteMaze);
    Test.AddInfo(FString::Printf(TEXT("%s mazes=%d starts=%d seed=%d layoutCRC=%08X"),
        *World->GetName(), Mazes.Num(), Starts.Num(), Mode->ActiveSeed, FCrc::MemCrc32(Occupied.GetData(), Occupied.Num())));
    TInlineComponentArray<UInstancedStaticMeshComponent*> Batches(Maze);
    for (const auto* Batch : Batches)
    {
        Test.AddInfo(FString::Printf(TEXT("ISM %s instances=%d"), *Batch->GetName(), Batch->GetInstanceCount()));
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeLaunchTest, "MazeExplorer.Boot.Launch",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

static void QueueMapToggle(AMazeMapHUD* HUD, UGameViewportClient* Client, FKey Key)
{
    if (!Key.IsValid())
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([HUD] {
            HUD->ToggleMap();
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
        return;
    }
    for (const EInputEvent Event : {IE_Pressed, IE_Released})
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Client, Event, Key] {
            Client->InputKey(FInputKeyEventArgs(Client->Viewport, UInputDeviceLibrary::GetDefaultInputDevice(),
                Key, Event, FPlatformTime::Cycles64()));
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    }
}

static void CheckMapDrawEvent(FAutomationTestBase& Test, AMazeMapHUD* HUD, FViewport* Viewport)
{
#if !UE_BUILD_SHIPPING
    // Observe the actual Blueprint event dispatch for one draw, even with an empty HUD graph.
    bool bVisibleInEvent = false;
    const FOnProcessEvent Previous = AActor::ProcessEventDelegate;
    const FOnProcessEvent Observer = FOnProcessEvent::CreateLambda(
        [&](AActor* Actor, UFunction* Function, void* Args)
        {
            if (Actor == HUD && Function->GetFName() == TEXT("ReceiveDrawHUD"))
            {
                bVisibleInEvent = HUD->IsMapVisible();
            }
            return Previous.IsBound() && Previous.Execute(Actor, Function, Args);
        });
    TGuardValue<FOnProcessEvent> Restore(AActor::ProcessEventDelegate, Observer);
    Viewport->Draw(false);
    Test.TestTrue(TEXT("ReceiveDrawHUD sees the previous visible frame"), bVisibleInEvent);
#endif
}

static void CheckMapResize(FAutomationTestBase& Test, AMazeMapHUD* HUD)
{
    const float Margin = HUD->MapSettings.RightMargin;
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([HUD] {
        HUD->MapSettings.RightMargin = 100000.f;
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, HUD, Margin] {
        Test.TestFalse(TEXT("Map hidden when the frame cannot fit"), HUD->IsMapVisible());
        HUD->MapSettings.RightMargin = Margin;
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, HUD] {
        Test.TestTrue(TEXT("Map automatically returns when it fits"), HUD->IsMapVisible());
        return true;
    }));
}

static void CheckMapToggle(FAutomationTestBase& Test)
{
    const MazeTests::FPlayerContext Context;
    if (!Context.Validate(Test))
    {
        return;
    }
    AMazeMapHUD* HUD = Cast<AMazeMapHUD>(Context.Player->GetHUD());
    if (!Test.TestNotNull(TEXT("Map HUD"), HUD))
    {
        return;
    }
    const FKey Key = Context.Character->GetMapKey();
    if (!Test.TestTrue(TEXT("Configured map action has a binding"), !Context.Character->ToggleMapAction || Key.IsValid()))
    {
        return;
    }
    const bool bInitiallyOpen = HUD->MapSettings.bShowOnStart || FParse::Param(FCommandLine::Get(), TEXT("MazeDX12Map"));
    if (!bInitiallyOpen)
    {
        Test.TestNull(TEXT("Map starts hidden"), HUD->GetVisibleMap());
        QueueMapToggle(HUD, Context.Client, Key);
    }
    ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([HUD] { return HUD->GetVisibleMap() != nullptr; },
        [&Test] { Test.AddError(TEXT("D3D12 map did not appear")); return true; }, 10.f));
    const TSharedRef<TWeakObjectPtr<const UTexture2D>> Original = MakeShared<TWeakObjectPtr<const UTexture2D>>();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, HUD, Original, Client = Context.Client] {
        *Original = HUD->GetVisibleMap();
        CheckMapDrawEvent(Test, HUD, Client->Viewport);
        return true;
    }));
    CheckMapResize(Test, HUD);
    QueueMapToggle(HUD, Context.Client, Key);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, HUD] {
        Test.TestNull(TEXT("Toggle hides the map"), HUD->GetVisibleMap());
        return true;
    }));
    QueueMapToggle(HUD, Context.Client, Key);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, HUD, Original] {
        Test.TestTrue(TEXT("Toggle restores the cached map"), Original->IsValid() && HUD->GetVisibleMap() == Original->Get());
        return true;
    }));
    if (!bInitiallyOpen)
    {
        QueueMapToggle(HUD, Context.Client, Key);
    }
}

#if CSV_PROFILER
static void QueueProfileSample(FAutomationTestBase& Test, APlayerController* Player,
    const FString& Directory, const FString& Name, FVector Position)
{
    // BeginCapture enqueues work for a later frame. Never poll a previous run's file.
    const FString CaptureName = Name + TEXT("-") + FGuid::NewGuid().ToString();
    const FString Capture = Directory / (CaptureName + TEXT(".csv"));
    const FString Report = Directory / (Name + TEXT(".csv"));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player, Position] {
        Player->GetCharacter()->SetActorLocation(Position, false, nullptr, ETeleportType::TeleportPhysics);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(120));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, Player, Directory, Name, CaptureName, Position] {
        FVector Eye;
        FRotator View;
        Player->GetPlayerViewPoint(Eye, View);
        Test.AddInfo(FString::Printf(TEXT("%s eye=%s view=%s"), *Name, *Eye.ToString(), *View.ToString()));
        Test.TestTrue(Name + TEXT(" camera on target"), FVector::Dist2D(Eye, Position) < 0.1 && View.IsNearlyZero());
        FCsvProfiler::Get()->BeginCapture(360, Directory, CaptureName);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([&Test, Capture, Report] {
        IFileManager& Files = IFileManager::Get();
        if (FCsvProfiler::IsCapturing() || FCsvProfiler::Get()->IsWritingFile() || Files.FileSize(*Capture) <= 0)
        {
            return false;
        }
        Test.TestTrue(TEXT("Saved profile ") + Report, Files.Move(*Report, *Capture, /*Replace=*/true));
        return true;
    }, [&Test, Name] { Test.AddError(Name + TEXT(" CSV capture timed out")); return true; }, 60.f));
}

static void QueueProfile(FAutomationTestBase& Test, UWorld* World)
{
    FString Directory;
    const AMazeGameMode* Mode = World->GetAuthGameMode<AMazeGameMode>();
    const int32 Size = Mode->GetMazeSize();
    if (!FApp::CanEverRender() || Mode->ActiveSeed != 0 ||
        (Size != FMazeLaunchOptions::DefaultSize && Size != FMazeLaunchOptions::MaxSize) ||
        !Mode->IsOpenCell({13, 15}) || !FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
    {
        Test.AddError(TEXT("MazeProfile requires a rendered launch, seed 0, size 31 or 101 and ReportExportPath"));
        return;
    }
    APlayerController* Player = World->GetFirstPlayerController();
    ACharacter* Character = Player->GetCharacter();
    const FVector Start = Character->GetActorLocation();
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
    QueueProfileSample(Test, Player, Directory, TEXT("Spawn"), Start);
    const AMazeActor* Maze = Mode->Maze.Get();
    QueueProfileSample(Test, Player, Directory, TEXT("Interior"), Start + FVector(12.0, 14.0, 0.0) * Maze->Geometry.CellSizeCm);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Character, Start] {
        Character->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
        return true;
    }));
}
#endif

bool FMazeLaunchTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    MazeTests::CheckMazeWorld(*this, World, /*bCompleteMaze=*/false, FMazeLaunchOptions::Parse(FCommandLine::Get()));
    if (HasAnyErrors())
    {
        return false;
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeMapTest")))
    {
        CheckMapToggle(*this);
    }
#if CSV_PROFILER
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeProfile")))
    {
        QueueProfile(*this, World);
    }
#endif
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeStartCapture")))
    {
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
        APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
        if (!Player)
        {
            return false;
        }
        const FRotator Facing = Player->GetControlRotation();
        MazeTests::QueueScreenshot(*this, TEXT("Start.png"), 1.f);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player, Facing] {
            Player->SetControlRotation(Facing + FRotator(0.0, 180.0, 0.0));
            return true;
        }));
        MazeTests::QueueScreenshot(*this, TEXT("StartMarker.png"), 1.f);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player, Facing] {
            Player->SetControlRotation(Facing);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    }
    return true;
}

#endif
