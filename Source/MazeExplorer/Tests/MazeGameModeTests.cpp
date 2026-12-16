#include "Game/MazeGameMode.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Parse.h"
#include "Rendering/MazeActor.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

#if WITH_EDITOR
#include "Tests/AutomationEditorCommon.h"
#endif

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
    TInlineComponentArray<UInstancedStaticMeshComponent*> Batches(Maze);
    TInlineComponentArray<UStaticMeshComponent*> Meshes(Maze);
    if (!Test.TestEqual(TEXT("One wall batch"), Batches.Num(), 1) ||
        !Test.TestEqual(TEXT("One floor beside the walls"), Meshes.Num(), 2))
    {
        return;
    }
    Meshes.Remove(Batches[0]);
    UInstancedStaticMeshComponent* Walls = Batches[0];
    Test.TestEqual(TEXT("31x31 minus 225 rooms and 224 passages"), Walls->GetInstanceCount(), 512);
    constexpr int32 Size = 31;
    TArray<uint8> Occupied;
    Occupied.Init(0, Size * Size);
    for (int32 Index = 0; Index < Walls->GetInstanceCount(); ++Index)
    {
        FTransform Transform;
        if (!Test.TestTrue(TEXT("Read wall"), Walls->GetInstanceTransform(Index, Transform)))
        {
            return;
        }
        const FVector Cell = Transform.GetLocation() / AMazeActor::CellSizeCm;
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
    const bool bAlongX = Forward.Equals(FVector::ForwardVector);
    Test.TestTrue(TEXT("Faces +X or +Y"), bAlongX || Forward.Equals(FVector::RightVector));
    constexpr int32 StartIndex = Size + 1; // (1,1)
    Test.TestTrue(TEXT("Start and next cell clear"),
        !Occupied[StartIndex] && !Occupied[StartIndex + (bAlongX ? 1 : Size)]);
    const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Marker = Start->GetActorLocation();
    Test.TestTrue(TEXT("Start clears the floor"), FVector::Dist2D(Marker, Floor) < 0.1
        && Marker.Z - Floor.Z > HalfHeight);
    const FVector Pawn = Character->GetActorLocation();
    FHitResult Ground;
    Test.TestTrue(TEXT("Pawn supported at start"), World->LineTraceSingleByChannel(Ground, Pawn,
        Pawn - FVector(0, 0, HalfHeight + 20), ECC_Pawn, FCollisionQueryParams(NAME_None, false, Character))
        && Ground.GetComponent() == Meshes[0] && Ground.ImpactPoint.Equals(Floor, 0.1)
        && Pawn.Z - Floor.Z >= HalfHeight);
    FVector Eye;
    FRotator View;
    Player->GetPlayerViewPoint(Eye, View);
    Test.TestTrue(TEXT("Player looks along passage from inside the cell"),
        View.Vector().Equals(Forward, 0.001) && FVector::Dist2D(Eye, Floor) < 1 &&
        Eye.Z > Floor.Z && Eye.Z < Floor.Z + AMazeActor::WallHeightCm);
    Test.AddInfo(FString::Printf(TEXT("%s mazes=%d starts=%d walls=%d layoutCRC=%08X start=%s pawn=%s eye=%s yaw=%.1f"),
        *World->GetName(), Mazes.Num(), Starts.Num(), Walls->GetInstanceCount(),
        FCrc::MemCrc32(Occupied.GetData(), Occupied.Num()), *Marker.ToString(), *Pawn.ToString(),
        *Eye.ToString(), View.Yaw));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeLaunchTest, "MazeExplorer.Boot.Launch",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeLaunchTest::RunTest(const FString& Parameters)
{
    CheckMazeWorld(*this, GEngine->GetCurrentPlayWorld());
    FString Directory;
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeStartCapture")) &&
        FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
    {
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
        const FString Filename = Directory / TEXT("Start.png");
        ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([Filename] {
            FScreenshotRequest::RequestScreenshot(Filename, false, false);
        }, 1.0f));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !FScreenshotRequest::IsScreenshotRequested(); },
            [this] { FScreenshotRequest::Reset(); AddError(TEXT("Start capture timed out")); return true; }));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Filename] {
            TestTrue(TEXT("Saved start view"), IFileManager::Get().FileSize(*Filename) > 0);
            return true;
        }));
    }
    return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazePIETest, "MazeExplorer.Boot.PIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazePIETest::RunTest(const FString& Parameters)
{
    for (int32 Session = 0; Session < 2; ++Session)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] {
            return GEditor->PlayWorld && GEditor->PlayWorld->GetTimeSeconds() > 0.5;
        }, [this] { AddError(TEXT("PIE did not start")); return true; }, 30.0f));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this] {
            CheckMazeWorld(*this, GEditor->PlayWorld);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !GEditor->PlayWorld; },
            [this] { AddError(TEXT("PIE did not end")); return true; }, 30.0f));
    }
    return true;
}
#endif

#endif
