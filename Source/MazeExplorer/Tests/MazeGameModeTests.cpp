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
#include "Misc/Parse.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Rendering/MazeActor.h"
#include "Rendering/MazeMapHUD.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

#if WITH_EDITOR
#include "Tests/AutomationEditorCommon.h"
#include "ToolMenus.h"
#include "Widgets/Input/SSlider.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeLaunchOptionsTest, "MazeExplorer.Boot.Options",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeLaunchOptionsTest::RunTest(const FString& Parameters)
{
    const FMazeLaunchOptions Defaults = FMazeLaunchOptions::Parse(
        TEXT("-OtherMazeSize=9 -MazePreview=false -ExecCmds=\"echo -MazeSeed=42\""));
    TestEqual(TEXT("Default size"), Defaults.Size, 31);
    TestTrue(TEXT("Random, quiet defaults"), !Defaults.Seed && !Defaults.bPreview &&
        !Defaults.bInvalidSeed && !Defaults.bInvalidSize);

    FMazeGenerationSettings Settings;
    Settings.Size = 27;
    Settings.bRandomSeed = false;
    Settings.Seed = 42;
    const FMazeLaunchOptions Configured = Settings.Resolve(Defaults);
    TestTrue(TEXT("Class defaults apply without overrides"), Configured.Size == 27 && Configured.Seed == 42);
    const FMazeLaunchOptions Replay = Settings.Resolve(FMazeLaunchOptions::Parse(TEXT("-MazeSize=5 -MazeSeed=0")));
    TestTrue(TEXT("Explicit size and zero seed win"), Replay.Size == 5 && Replay.Seed == 0);
    FMazeLaunchOptions Cleared;
    Cleared.bOverrideSeed = true;
    TestTrue(TEXT("Clearing the PIE seed forces random"), !Settings.Resolve(Cleared).Seed);

    const FMazeLaunchOptions Small = FMazeLaunchOptions::Parse(TEXT("-MazeSize=5 -MazeSeed=-2147483648 -MazePreview"));
    TestTrue(TEXT("Minimums with preview"), Small.Size == 5 && Small.Seed && *Small.Seed == MIN_int32 && Small.bPreview);
    const FMazeLaunchOptions Large = FMazeLaunchOptions::Parse(TEXT("-mazesize=101 -mazeseed=2147483647"));
    TestTrue(TEXT("Maximums"), Large.Size == 101 && Large.Seed && *Large.Seed == MAX_int32);
    const FMazeLaunchOptions Even = FMazeLaunchOptions::Parse(TEXT("-MazeSize=9 -MazeSize=6 -MazeSeed=0"));
    TestTrue(TEXT("Last size and explicit zero"), Even.Size == 6 && Even.Seed && *Even.Seed == 0);

    for (const TCHAR* Arg : {TEXT("-MazeSize"), TEXT("-MazeSize="), TEXT("-MazeSize=-5"), TEXT("-MazeSize=4"),
        TEXT("-MazeSize=102"), TEXT("-MazeSize=4294967301"), TEXT("-MazeSize=9x9"), TEXT("-MazeSize=7.5")})
    {
        const FMazeLaunchOptions Options = FMazeLaunchOptions::Parse(*(FString(Arg) + TEXT(" -MazeSeed=-7")));
        TestTrue(Arg, Options.bInvalidSize && Options.Size == 31 && Options.Seed && *Options.Seed == -7);
    }
    for (const TCHAR* Arg : {TEXT("-MazeSeed"), TEXT("-MazeSeed="), TEXT("-MazeSeed=+"), TEXT("-MazeSeed=0x1"),
        TEXT("-MazeSeed=-2147483649"), TEXT("-MazeSeed=2147483648"), TEXT("-MazeSeed=9999999999999999999999")})
    {
        const FMazeLaunchOptions Options = FMazeLaunchOptions::Parse(*(FString(Arg) + TEXT(" -MazeSize=9")));
        TestTrue(Arg, Options.bInvalidSeed && !Options.Seed && Options.Size == 9);
    }
    return true;
}

// Inspect the live world without generating a second layout or relying on wall collision.
static void CheckMazeWorld(FAutomationTestBase& Test, UWorld* World)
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
    UBoxComponent* Trigger = Maze->FindComponentByClass<UBoxComponent>();
    UPointLightComponent* Light = FindObjectFast<UPointLightComponent>(Maze, TEXT("ExitLight"));
    UInstancedStaticMeshComponent* Diamond = FindObjectFast<UInstancedStaticMeshComponent>(Maze, TEXT("ExitMarker"));
    if (!Test.TestNotNull(TEXT("Exit trigger"), Trigger) || !Test.TestNotNull(TEXT("Exit light"), Light)
        || !Test.TestNotNull(TEXT("Exit marker"), Diamond))
    {
        return;
    }
    Test.TestTrue(TEXT("Fresh maze starts with armed blue exit"), Trigger->IsCollisionEnabled()
        && Light->GetLightColor().B > Light->GetLightColor().G);
    Test.TestTrue(TEXT("Visible nonblocking marker"), Diamond->IsVisible() && Diamond->GetInstanceCount() > 0
        && !Diamond->IsCollisionEnabled() && Diamond->GetMaterial(0) != nullptr);
    Test.TestTrue(TEXT("Light and marker in trigger cell"), Light->GetComponentLocation().Equals(Trigger->GetComponentLocation())
        && FVector::Dist(Diamond->GetComponentLocation(), Trigger->GetComponentLocation()) < Maze->Geometry.CellSizeCm * 0.5);
    UInstancedStaticMeshComponent* Walls = Cast<UInstancedStaticMeshComponent>(Maze->GetRootComponent());
    UStaticMeshComponent* FloorMesh = Cast<UStaticMeshComponent>(Maze->GetDefaultSubobjectByName(TEXT("Floor")));
    if (!Test.TestNotNull(TEXT("Wall batch"), Walls) || !Test.TestNotNull(TEXT("Floor"), FloorMesh))
    {
        return;
    }
    const int32 Size = Mode->Generation.Resolve(FMazeLaunchOptions::ForWorld(*World)).Size;
    Test.TestEqual(TEXT("Active grid size"), Mode->GetMazeSize(), Size);
    const int32 Rooms = FMath::Square((Size - 1) / 2);
    Test.TestEqual(TEXT("Grid minus rooms and connecting passages"), Walls->GetInstanceCount(),
        Size * Size - (2 * Rooms - 1));
    TArray<uint8> Occupied;
    Occupied.Init(0, Size * Size);
    for (int32 Index = 0; Index < Walls->GetInstanceCount(); ++Index)
    {
        FTransform Transform;
        if (!Test.TestTrue(TEXT("Read wall"), Walls->GetInstanceTransform(Index, Transform)))
        {
            return;
        }
        const FVector Cell = Transform.GetLocation() / Maze->Geometry.CellSizeCm;
        const int32 X = FMath::FloorToInt(Cell.X);
        const int32 Y = FMath::FloorToInt(Cell.Y);
        if (!Test.TestTrue(TEXT("Wall inside grid"), X >= 0 && X < Size && Y >= 0 && Y < Size))
        {
            return;
        }
        Test.TestEqual(TEXT("No duplicate wall cell"), Occupied[Y * Size + X], uint8(0));
        Occupied[Y * Size + X] = 1;
    }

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
    Test.AddInfo(FString::Printf(TEXT("%s mazes=%d starts=%d walls=%d layoutCRC=%08X start=%s pawn=%s eye=%s yaw=%.1f"),
        *World->GetName(), Mazes.Num(), Starts.Num(), Walls->GetInstanceCount(),
        FCrc::MemCrc32(Occupied.GetData(), Occupied.Num()), *Marker.ToString(), *Pawn.ToString(),
        *Eye.ToString(), View.Yaw));
    TInlineComponentArray<UInstancedStaticMeshComponent*> Batches(Maze);
    for (const auto* Batch : Batches)
    {
        Test.AddInfo(FString::Printf(TEXT("ISM %s instances=%d"), *Batch->GetName(), Batch->GetInstanceCount()));
    }

    // Finish each PIE session before starting the next one in the same editor process.
    if (World->WorldType == EWorldType::PIE)
    {
        const FVector Exit = Trigger->GetComponentLocation();
        Character->SetActorLocation(FVector(Exit.X, Exit.Y, Pawn.Z), false, nullptr, ETeleportType::TeleportPhysics);
        Test.TestTrue(TEXT("PIE exit turns green and disarms"), !Trigger->IsCollisionEnabled()
            && Light->GetLightColor().G > Light->GetLightColor().B);
        Test.TestTrue(TEXT("Start stays amber"), StartLight->GetLightColor().Equals(Amber));
        Test.AddInfo(TEXT("PIE blue to green at ") + Exit.ToString());
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeLaunchTest, "MazeExplorer.Boot.Launch",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeLaunchTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    CheckMazeWorld(*this, World);
    if (!HasAnyErrors() && FParse::Param(FCommandLine::Get(), TEXT("MazeMapTest")))
    {
        AMazeMapHUD* HUD = Cast<AMazeMapHUD>(World->GetFirstPlayerController()->GetHUD());
        UGameViewportClient* Client = World->GetGameViewport();
        if (!TestNotNull(TEXT("Map HUD"), HUD) || !TestNotNull(TEXT("Game viewport"), Client))
        {
            return false;
        }
        const TFunction<void()> PressM = [Client] {
            for (const EInputEvent Event : {IE_Pressed, IE_Released})
            {
                ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Client, Event] {
                    Client->InputKey(FInputKeyEventArgs(Client->Viewport, UInputDeviceLibrary::GetDefaultInputDevice(),
                        EKeys::M, Event, FPlatformTime::Cycles64()));
                    return true;
                }));
                ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
            }
        };
        if (!FParse::Param(FCommandLine::Get(), TEXT("MazeDX12Map")))
        {
            TestNull(TEXT("Default map hidden"), HUD->GetVisibleMap());
            PressM();
        }
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([HUD] { return HUD->GetVisibleMap() != nullptr; },
            [this] { AddError(TEXT("D3D12 map did not appear")); return true; }, 10.f));
        const TSharedRef<TWeakObjectPtr<const UTexture2D>> Original = MakeShared<TWeakObjectPtr<const UTexture2D>>();
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([HUD, Original] {
            *Original = HUD->GetVisibleMap();
            return true;
        }));
        PressM();
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, HUD] {
            TestNull(TEXT("M hides the map"), HUD->GetVisibleMap());
            return true;
        }));
        PressM();
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, HUD, Original] {
            TestTrue(TEXT("M restores the cached map"), Original->IsValid() && HUD->GetVisibleMap() == Original->Get());
            return true;
        }));
    }
    FString Directory;
#if CSV_PROFILER
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeProfile")))
    {
        // Seed zero has east-facing corridors at (1,1) and (13,15) on both grids.
        const FMazeLaunchOptions Options = FMazeLaunchOptions::Parse(FCommandLine::Get());
        if (HasAnyErrors() || !FApp::CanEverRender() || !Options.Seed || *Options.Seed != 0 ||
            (Options.Size != Options.DefaultSize && Options.Size != Options.MaxSize) ||
            !FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
        {
            AddError(TEXT("MazeProfile requires a rendered launch, MazeSeed=0, size 31 or 101 and ReportExportPath"));
            return false;
        }
        APlayerController* Player = World->GetFirstPlayerController();
        ACharacter* Character = Player->GetCharacter();
        const FVector Start = Character->GetActorLocation();
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
        const TFunction<void(FString, FVector)> Profile = [this, Player, Directory](FString Name, FVector Position) {
            ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player, Position] {
                Player->GetCharacter()->SetActorLocation(Position, false, nullptr, ETeleportType::TeleportPhysics);
                return true;
            }));
            ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(120));
            ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Player, Directory, Name, Position] {
                FVector Eye;
                FRotator View;
                Player->GetPlayerViewPoint(Eye, View);
                AddInfo(FString::Printf(TEXT("%s eye=%s view=%s"), *Name, *Eye.ToString(), *View.ToString()));
                TestTrue(Name + TEXT(" camera on target"), FVector::Dist2D(Eye, Position) < 0.1 && View.IsNearlyZero());
                FCsvProfiler::Get()->BeginCapture(360, Directory, Name);
                return true;
            }));
            ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([Directory, Name] {
                return !FCsvProfiler::IsCapturing() && !FCsvProfiler::Get()->IsWritingFile()
                    && IFileManager::Get().FileSize(*(Directory / (Name + TEXT(".csv")))) > 0;
            }, [this] { AddError(TEXT("CSV capture timed out")); return true; }, 60.f));
        };
        Profile(TEXT("Spawn"), Start);
        const AMazeActor* Maze = World->GetAuthGameMode<AMazeGameMode>()->Maze.Get();
        Profile(TEXT("Interior"), Start + FVector(12.0, 14.0, 0.0) * Maze->Geometry.CellSizeCm);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Character, Start] {
            Character->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
            return true;
        }));
    }
#endif
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeStartCapture")) &&
        FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
    {
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
        APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
        if (!Player)
        {
            return false;
        }
        const FRotator Facing = Player->GetControlRotation();
        const TFunction<void(FString)> Capture = [this](FString Filename) {
            ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([Filename] {
                FScreenshotRequest::RequestScreenshot(Filename, false, false);
            }, 1.f));
            ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !FScreenshotRequest::IsScreenshotRequested(); },
                [this] { FScreenshotRequest::Reset(); AddError(TEXT("Start capture timed out")); return true; }));
            ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Filename] {
                TestTrue(TEXT("Saved start view"), IFileManager::Get().FileSize(*Filename) > 0);
                return true;
            }));
        };
        Capture(Directory / TEXT("Start.png"));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player, Facing] {
            Player->SetControlRotation(Facing + FRotator(0.0, 180.0, 0.0));
            return true;
        }));
        Capture(Directory / TEXT("StartMarker.png"));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player, Facing] {
            Player->SetControlRotation(Facing);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    }
    return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeToolbarTest, "MazeExplorer.Editor.PlayToolbar",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazeToolbarTest::RunTest(const FString& Parameters)
{
    FMazeLaunchOptions& Options = FMazeLaunchOptions::EditorOptions();
    TGuardValue<FMazeLaunchOptions> RestoreOptions(Options, FMazeLaunchOptions{});
    UToolMenu* Toolbar = UToolMenus::Get()->GenerateMenu("LevelEditor.LevelEditorToolBar.PlayToolBar", {});
    const FToolMenuSection* Play = Toolbar->FindSection("Play");
    const FToolMenuEntry* Entry = Play ? Play->FindEntry("MazeParameters") : nullptr;
    if (!TestNotNull(TEXT("Maze controls on the Play toolbar"), Entry))
    {
        return false;
    }

    const TSharedRef<SWidget> Controls = Entry->MakeCustomWidget.Execute({}, {});
    TArray<SWidget*> Sliders;
    TFunction<void(SWidget&)> FindSliders = [&](SWidget& Widget)
    {
        if (Widget.GetType() == "SSlider")
        {
            Sliders.Add(&Widget);
        }
        Widget.GetChildren()->ForEachWidget(FindSliders);
    };
    FindSliders(Controls.Get());
    if (!TestEqual(TEXT("Size and seed sliders"), Sliders.Num(), 2))
    {
        return false;
    }

    const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(120.f, 20.f), FSlateLayoutTransform());
    const TFunction<void(float)> ClickBoth = [&](float X)
    {
        Controls->SlatePrepass(1.f);
        const FVector2f Point(X, 10.f);
        for (SWidget* Slider : Sliders)
        {
            Slider->OnMouseButtonDown(Geometry, FPointerEvent(0, Point, Point, {}, EKeys::LeftMouseButton, 0, {}));
        }
    };
    ClickBoth(60.f);
    TestTrue(TEXT("Center selects explicit zero from random"), Options.Seed && *Options.Seed == 0);
    ClickBoth(0.f);
    TestTrue(TEXT("Minimum values"), Options.Size == 5 && Options.Seed && *Options.Seed == MIN_int32);
    ClickBoth(120.f);
    TestTrue(TEXT("Maximum values"), Options.Size == 101 && Options.Seed && *Options.Seed == MAX_int32);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazePIETest, "MazeExplorer.Boot.PIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazePIETest::RunTest(const FString& Parameters)
{
    for (int32 Session = 0; Session < 2; ++Session)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] {
            return GEditor->PlayWorld && GEditor->PlayWorld->GetTimeSeconds() > 0.5;
        }, [this] { AddError(TEXT("PIE did not start")); return true; }, 30.f));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this] {
            CheckMazeWorld(*this, GEditor->PlayWorld);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !GEditor->PlayWorld; },
            [this] { AddError(TEXT("PIE did not end")); return true; }, 30.f));
    }
    return true;
}
#endif

#endif
