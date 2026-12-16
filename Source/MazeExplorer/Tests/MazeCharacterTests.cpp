#include "Player/MazeCharacter.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerController.h"
#include "Generation/MazeGrid.h"
#include "InputAction.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/MazeActor.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeMouseLookTest, "MazeExplorer.Player.MouseLook",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeMouseLookTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
    AMazeCharacter* Character = Player ? Cast<AMazeCharacter>(Player->GetPawn()) : nullptr;
    UGameViewportClient* Client = World ? World->GetGameViewport() : nullptr;
    if (!TestNotNull(TEXT("Possessed maze character"), Character) ||
        !TestNotNull(TEXT("Game viewport"), Client ? Client->Viewport : nullptr))
    {
        return false;
    }

    UCameraComponent* Camera = Character->FindComponentByClass<UCameraComponent>();
    UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    if (!TestNotNull(TEXT("First-person camera"), Camera))
    {
        return false;
    }
    TestTrue(TEXT("Active camera attached to capsule"), Camera->IsActive() && Camera->GetAttachParent() == Capsule);
    TestTrue(TEXT("Game captures mouse"), Client->IsInPermanentCapture() && !Player->ShouldShowMouseCursor());

    const FRotator Start = Player->GetControlRotation();
    const TFunction<void(const TCHAR*, double, double)> CheckView =
        [this, Player, Camera, Capsule, Start](const TCHAR* Step, double Yaw, double Pitch)
    {
        FVector Eye;
        FRotator View;
        Player->GetPlayerViewPoint(Eye, View);
        const FVector Offset = Eye - Capsule->GetComponentLocation();
        AddInfo(FString::Printf(TEXT("%s: yaw delta=%.2f pitch=%.2f roll=%.2f eye offset=%s"), Step,
            FRotator::NormalizeAxis(View.Yaw - Start.Yaw), FRotator::NormalizeAxis(View.Pitch),
            FRotator::NormalizeAxis(View.Roll), *Offset.ToString()));
        TestTrue(Step, View.Equals(FRotator(Pitch, Start.Yaw + Yaw, 0.0), 0.01));
        TestTrue(TEXT("Capsule upright"), Capsule->GetUpVector().Equals(FVector::UpVector));
        TestTrue(TEXT("View stays on camera inside capsule"), Eye.Equals(Camera->GetComponentLocation(), 0.01)
            && Offset.Equals(FVector(0.0, 0.0, 64.0), 0.01) && Offset.Z < Capsule->GetScaledCapsuleHalfHeight());
    };
    CheckView(TEXT("Spawn"), 0.0, 0.0);

    // Send raw viewport samples through the mouse pairing, mapping and normal controller tick.
    const TFunction<void(const TCHAR*, float, float, double, double)> MoveMouse =
        [Client, CheckView](const TCHAR* Step, float X, float Y, double Yaw, double Pitch)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Client, X, Y] {
            const FInputDeviceId Device = UInputDeviceLibrary::GetDefaultInputDevice();
            const float Seconds = Client->GetWorld()->GetDeltaSeconds();
            const uint64 Timestamp = FPlatformTime::Cycles64();
            Client->InputAxis(FInputKeyEventArgs(Client->Viewport, Device, EKeys::MouseX, X, Seconds, 1, Timestamp));
            Client->InputAxis(FInputKeyEventArgs(Client->Viewport, Device, EKeys::MouseY, Y, Seconds, 1, Timestamp));
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckView, Step, Yaw, Pitch] {
            CheckView(Step, Yaw, Pitch);
            return true;
        }));
    };
    // UE 5.9 BaseInput.ini scales Mouse2D by 0.07 degrees per count.
    MoveMouse(TEXT("Right"), 1000.f, 0.f, 70.0, 0.0);
    MoveMouse(TEXT("Left and up"), -1500.f, 500.f, -35.0, 35.0);
    MoveMouse(TEXT("Upper limit"), 0.f, 4000.f, -35.0, 85.0);
    MoveMouse(TEXT("Lower limit"), 0.f, -4000.f, -35.0, -85.0);

    if (FParse::Param(FCommandLine::Get(), TEXT("MazeWindowFocus")))
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Client] {
            TestTrue(TEXT("Captured on launch"), Client->Viewport->HasFocus() && Client->Viewport->HasMouseCapture());
            AddInfo(TEXT("Waiting for window deactivation"));
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this, Client] {
            if (Client->Viewport->HasMouseCapture()) { return false; }
            AddInfo(TEXT("Viewport released mouse capture"));
            return true;
        }, [this] { AddError(TEXT("Capture not released")); return true; }, 20.f));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this, Client] {
            if (!Client->Viewport->HasFocus() || !Client->Viewport->HasMouseCapture()) { return false; }
            AddInfo(TEXT("Viewport regained focus and mouse capture"));
            return true;
        }, [this] { AddError(TEXT("Capture not restored")); return true; }, 20.f));
    }
    else
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Client] {
            Client->LostFocus(Client->Viewport);
            Client->ReceivedFocus(Client->Viewport);
            return true;
        }));
    }
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckView] {
        CheckView(TEXT("Refocus without drift"), -35.0, -85.0);
        return true;
    }));
    MoveMouse(TEXT("After refocus"), 500.f, 1000.f, 0.0, -15.0);
    MoveMouse(TEXT("Return to level"), 0.f, 15.f / 0.07f, 0.0, 0.0);
    return true;
}

static void SendMazeKeys(UGameViewportClient* Client, const TArray<FKey>& Keys, EInputEvent Event)
{
    for (const FKey& Key : Keys)
    {
        Client->InputKey(FInputKeyEventArgs(Client->Viewport, UInputDeviceLibrary::GetDefaultInputDevice(),
            Key, Event, FPlatformTime::Cycles64()));
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeMovementTest, "MazeExplorer.Player.Movement",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeMovementTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
    AMazeCharacter* Character = Player ? Cast<AMazeCharacter>(Player->GetPawn()) : nullptr;
    UGameViewportClient* Client = World ? World->GetGameViewport() : nullptr;
    if (!TestNotNull(TEXT("Possessed maze character"), Character) ||
        !TestNotNull(TEXT("Game viewport"), Client ? Client->Viewport : nullptr))
    {
        return false;
    }

    UEnhancedPlayerInput* Input = CastChecked<UEnhancedPlayerInput>(Player->PlayerInput);
    const TFunction<void(int32)> CheckMappings = [this, Input](int32 Expected)
    {
        for (const FKey& Key : {EKeys::W, EKeys::S, EKeys::A, EKeys::D, EKeys::M, EKeys::Mouse2D})
        {
            int32 Count = 0;
            for (const auto& Mapping : Input->GetEnhancedActionMappingsView())
            {
                Count += Mapping.Key == Key;
            }
            TestEqual(Key.ToString() + TEXT(" mapping count"), Count, Expected);
        }
        AddInfo(FString::Printf(TEXT("Checked W, S, A, D, M and Mouse2D for %d mapping(s) each"), Expected));
    };
    const FRotator Start = Player->GetControlRotation();
    const FVector Origin = Character->GetActorLocation();
    CheckMappings(1);
    {
        TGuardValue<TObjectPtr<UInputAction>> RestoreMapAction(Character->ToggleMapAction, nullptr);
        UEnhancedInputComponent* CoreInput = NewObject<UEnhancedInputComponent>(Character);
        Character->SetupPlayerInputComponent(CoreInput);
        bool bMove = false;
        bool bLook = false;
        for (const auto& Binding : CoreInput->GetActionEventBindings())
        {
            bMove |= Binding->GetAction() == Character->MoveAction;
            bLook |= Binding->GetAction() == Character->LookAction;
        }
        TestTrue(TEXT("Movement and look bind without a map action"), bMove && bLook);
        TestEqual(TEXT("Only core actions are bound"), CoreInput->GetActionEventBindings().Num(), 2);
        // The controller also polls additional input components owned by its pawn.
        CoreInput->DestroyComponent();
    }
    Player->UnPossess();
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckMappings, Player, Character] {
        CheckMappings(0);
        Player->Possess(Character);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckMappings] {
        CheckMappings(1);
        return true;
    }));

    UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    const TFunction<void(TArray<FKey>, FRotator, FVector, bool)> CheckMove =
        [=, this](TArray<FKey> Keys, FRotator View, FVector Expected, bool bFullSpeed)
    {
        FString Label;
        for (const FKey& Key : Keys)
        {
            Label += Key.ToString();
        }
        Label += FString::Printf(TEXT(" yaw=%.1f pitch=%.1f"), View.Yaw, View.Pitch);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
            Character->SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
            Player->SetControlRotation(View);
            SendMazeKeys(Client, Keys, IE_Pressed);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
        if (bFullSpeed)
        {
            ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([Movement] {
                return Movement->Velocity.Size2D() >= Movement->MaxWalkSpeed - 0.1;
            }, 1.f));
        }
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, this] {
            const FVector Delta = Character->GetActorLocation() - Origin;
            const FVector Velocity = Movement->Velocity;
            const FVector Applied = Character->GetLastMovementInputVector();
            AddInfo(FString::Printf(TEXT("%s input=%s delta=%s speed=%.2f acceleration=%.2f"), *Label,
                *Applied.ToString(), *Delta.ToString(), Velocity.Size(), Movement->GetCurrentAcceleration().Size()));
            TestTrue(Label + TEXT(" camera"), Player->PlayerCameraManager->GetCameraRotation().Equals(View, 0.01));
            TestTrue(Label + TEXT(" input"), Applied.Equals(Expected, 0.001));
            TestTrue(Label + TEXT(" travel"), Delta.GetSafeNormal2D().Equals(Expected, 0.001));
            TestTrue(Label + TEXT(" velocity"), Velocity.GetSafeNormal().Equals(Expected, 0.001));
            TestTrue(Label + TEXT(" level"), Movement->IsMovingOnGround() && FMath::Abs(Delta.Z) < 0.01);
            TestTrue(Label + TEXT(" acceleration"), Movement->GetCurrentAcceleration().Equals(
                Expected * Movement->GetMaxAcceleration(), 0.1));
            if (bFullSpeed)
            {
                TestTrue(Label + TEXT(" walk speed"), FMath::Abs(Velocity.Size() - Movement->MaxWalkSpeed) < 0.1);
            }
            SendMazeKeys(Client, Keys, IE_Released);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([=, this] {
            if (!Movement->Velocity.IsNearlyZero() || !Character->GetLastMovementInputVector().IsNearlyZero())
            {
                return false;
            }
            if (bFullSpeed)
            {
                AddInfo(Label + TEXT(" stopped after release at delta=") + (Character->GetActorLocation() - Origin).ToString());
            }
            return true;
        }, [this, Label] { AddError(Label + TEXT(" did not stop after release")); return true; }, 1.f));
    };

    const FVector X = FVector::ForwardVector;
    const FVector Y = FVector::RightVector;
    const FRotator Ahead = FRotator::ZeroRotator;
    const FRotator Turned(0.0, 90.0, 0.0);
    CheckMove({EKeys::W}, Ahead, X, false);
    CheckMove({EKeys::S}, Ahead, -X, false);
    CheckMove({EKeys::A}, Ahead, -Y, false);
    CheckMove({EKeys::D}, Ahead, Y, false);
    CheckMove({EKeys::W}, Turned, Y, false);
    CheckMove({EKeys::S}, Turned, -Y, false);
    CheckMove({EKeys::A}, Turned, X, false);
    CheckMove({EKeys::D}, Turned, -X, false);
    CheckMove({EKeys::W, EKeys::S}, Ahead, FVector::ZeroVector, false);
    CheckMove({EKeys::A, EKeys::D}, Ahead, FVector::ZeroVector, false);
    CheckMove({EKeys::W, EKeys::S, EKeys::D}, Ahead, Y, false);
    // Keep the longer runs in the open starting passage, even once walls block movement.
    CheckMove({EKeys::W}, Start, Start.Vector(), true);
    CheckMove({EKeys::W}, FRotator(85.0, Start.Yaw, 0.0), Start.Vector(), true);
    CheckMove({EKeys::W, EKeys::D}, FRotator(0.0, Start.Yaw - 45.0, 0.0), Start.Vector(), true);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
        Character->SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
        Player->SetControlRotation(Start);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    return true;
}

// Check the capsule footprint against the grid independently of the physics scene.
static bool IsClearOfMazeWalls(const FMazeGrid& Grid, FVector Position, double Radius)
{
    const double Size = FMazeGeometrySettings{}.CellSizeCm;
    const int32 X = FMath::FloorToInt(Position.X / Size);
    const int32 Y = FMath::FloorToInt(Position.Y / Size);
    for (int32 Row = Y - 1; Row <= Y + 1; ++Row)
    {
        for (int32 Col = X - 1; Col <= X + 1; ++Col)
        {
            if (Grid.GetCell(Col, Row) != EMazeCell::Wall)
            {
                continue;
            }
            const double DX = Position.X - FMath::Clamp(Position.X, Col * Size, (Col + 1) * Size);
            const double DY = Position.Y - FMath::Clamp(Position.Y, Row * Size, (Row + 1) * Size);
            if (DX * DX + DY * DY < FMath::Square(Radius - 0.1))
            {
                return false;
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeCollisionTest, "MazeExplorer.Player.Collision",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeCollisionTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
    AMazeCharacter* Character = Player ? Cast<AMazeCharacter>(Player->GetPawn()) : nullptr;
    UGameViewportClient* Client = World ? World->GetGameViewport() : nullptr;
    if (!TestNotNull(TEXT("Possessed maze character"), Character) ||
        !TestNotNull(TEXT("Game viewport"), Client ? Client->Viewport : nullptr))
    {
        return false;
    }

    FMazeGrid Grid;
    if (!TestTrue(TEXT("Initialize collision fixture"), Grid.TryInitialize(7, 7)))
    {
        return false;
    }
    const FIntPoint Route[] = {{1,1}, {2,1}, {3,1}, {3,2}, {3,3}, {4,3}, {5,3}, {5,4}, {5,5}};
    for (FIntPoint Cell : Route)
    {
        if (!TestTrue(TEXT("Open passage"), Grid.TrySetCell(Cell.X, Cell.Y, EMazeCell::Open)))
        {
            return false;
        }
    }
    const FVector Origin(-3000.0, -3000.0, 0.0);
    AMazeActor* Maze = World->SpawnActor<AMazeActor>(Origin, FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Fixture maze"), Maze))
    {
        return false;
    }
    if (!TestTrue(TEXT("Build collision fixture"), Maze->BuildMaze(Grid, Route[UE_ARRAY_COUNT(Route) - 1])))
    {
        Maze->Destroy();
        return false;
    }
    UBoxComponent* Trigger = Maze->FindComponentByClass<UBoxComponent>();
    UPointLightComponent* Light = FindObjectFast<UPointLightComponent>(Maze, TEXT("ExitLight"));
    if (!TestNotNull(TEXT("Exit trigger"), Trigger) || !TestNotNull(TEXT("Exit light"), Light))
    {
        Maze->Destroy();
        return false;
    }

    const FVector Start = Character->GetActorLocation();
    const FRotator View = Player->GetControlRotation();
    const double Radius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
    const double HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    TestFalse(TEXT("Grounded character cannot jump"), Character->CanJump());

    const TFunction<void(FIntPoint, double, FVector)> Place = [=](FIntPoint Cell, double Yaw, FVector RunUp)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
            Movement->StopMovementImmediately();
            Character->SetActorLocation(Maze->CellToWorld(Cell) + RunUp + FVector(0.0, 0.0, Start.Z),
                false, nullptr, ETeleportType::TeleportPhysics);
            Player->SetControlRotation(FRotator(0.0, Yaw, 0.0));
            Character->Jump();
            return true;
        }));
    };
    const TFunction<void(FString, TArray<FKey>, FVector2D)> Hold =
        [=, this](FString Label, TArray<FKey> Keys, FVector2D Expected)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
            SendMazeKeys(Client, Keys, IE_Pressed);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
            [=, this, Elapsed = 0.0, Samples = 0, Peak = 0.0]() mutable {
                Elapsed += World->GetDeltaSeconds();
                ++Samples;
                Peak = FMath::Max(Peak, Movement->Velocity.Size2D());
                const FVector Local = Character->GetActorLocation() - Origin;
                if (!Movement->IsMovingOnGround() || Local.Z < HalfHeight || Local.Z > HalfHeight + 3.0 ||
                    !IsClearOfMazeWalls(Grid, Local, Radius))
                {
                    AddError(Label + TEXT(" capsule outside passage or off floor at ") + Local.ToString());
                }
                else if (Elapsed < 1.25)
                {
                    return false;
                }
                AddInfo(FString::Printf(TEXT("%s: %d samples in %.3f s, peak %.1f cm/s, local %s"),
                    *Label, Samples, Elapsed, Peak, *Local.ToString()));
                TestTrue(Label + TEXT(" held input"), !Character->GetLastMovementInputVector().IsNearlyZero());
                TestTrue(Label + TEXT(" reached walk speed"), Peak >= Movement->MaxWalkSpeed - 0.1);
                TestTrue(Label + TEXT(" stopped at wall"), FVector2D(Local).Equals(Expected, 1.0));
                SendMazeKeys(Client, Keys, IE_Released);
                Character->StopJumping();
                return true;
            }));
    };

    // Expected contact points are in cm on the 200 cm grid.
    // Start diagonals 50 cm off center to reach full speed before contact even at 15 FPS.
    Place({1,1}, 180.0, {50.0, 50.0, 0.0});
    Hold(TEXT("Northwest perimeter"), {EKeys::W, EKeys::D}, {200.0 + Radius, 200.0 + Radius});
    Place({3,3}, 90.0, {50.0, -50.0, 0.0});
    Hold(TEXT("Interior corner"), {EKeys::W, EKeys::D}, {600.0 + Radius, 800.0 - Radius});
    Place({3,1}, 90.0, {50.0, -50.0, 0.0});
    const double Offset = Radius / FMath::Sqrt(2.0);
    Hold(TEXT("Exposed corner SW"), {EKeys::W, EKeys::D}, {600.0 + Offset, 400.0 - Offset});
    Place({3,3}, -90.0, {-50.0, 50.0, 0.0});
    Hold(TEXT("Exposed corner NE"), {EKeys::W, EKeys::D}, {800.0 - Offset, 600.0 + Offset});

    // Walk continuously from one dead end to the other, turning against each blocking face.
    Place({1,1}, 0.0, FVector::ZeroVector);
    Hold(TEXT("W to first bend"), {EKeys::W}, {800.0 - Radius, 300.0});
    Hold(TEXT("D to interior face"), {EKeys::D}, {800.0 - Radius, 800.0 - Radius});
    Hold(TEXT("W to east perimeter"), {EKeys::W}, {1200.0 - Radius, 800.0 - Radius});

    const TFunction<void(FString, bool)> CheckExit = [=, this](FString Label, bool bReached)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, this] {
            const FLinearColor Color = Light->GetLightColor();
            TestTrue(Label + TEXT(" visible"), Light->IsVisible() && Light->Intensity > 0.f);
            TestTrue(Label + TEXT(" light"), bReached ? Color.G > Color.B : Color.B > Color.G);
            TestEqual(Label + TEXT(" completion flag"), Maze->bCompleted, bReached);
            TestEqual(Label + TEXT(" trigger armed"), Trigger->IsCollisionEnabled(), !bReached);
            AddInfo(Label + TEXT(" ") + Color.ToString());
            return true;
        }));
    };
    const TFunction<void(const TCHAR*)> CaptureExit = [=, this](const TCHAR* Name)
    {
        FString Directory;
        if (!FParse::Param(FCommandLine::Get(), TEXT("MazeExitCapture")) ||
            !FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
        {
            return;
        }
        const FString Filename = Directory / Name;
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player] {
            Player->SetControlRotation(FRotator(0.0, 100.0, 0.0));
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([Filename] {
            FScreenshotRequest::RequestScreenshot(Filename, false, false);
        }, 0.6f));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !FScreenshotRequest::IsScreenshotRequested(); },
            [this] { FScreenshotRequest::Reset(); AddError(TEXT("Exit capture timed out")); return true; }));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Player] {
            Player->SetControlRotation(FRotator::ZeroRotator);
            return true;
        }));
    };
    CheckExit(TEXT("Approach"), false);
    CaptureExit(TEXT("Approach.png"));
    Hold(TEXT("D to south dead end"), {EKeys::D}, {1200.0 - Radius, 1200.0 - Radius});
    CheckExit(TEXT("First arrival"), true);
    Hold(TEXT("A back to bend"), {EKeys::A}, {1200.0 - Radius, 600.0 + Radius});
    CheckExit(TEXT("After leaving"), true);
    CaptureExit(TEXT("Completed.png"));
    Hold(TEXT("D to closed exit again"), {EKeys::D}, {1200.0 - Radius, 1200.0 - Radius});
    CheckExit(TEXT("Second arrival"), true);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
        Movement->StopMovementImmediately();
        Character->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
        Player->SetControlRotation(View);
        Maze->Destroy();
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    return true;
}

#endif
