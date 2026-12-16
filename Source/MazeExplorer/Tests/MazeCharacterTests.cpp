#include "Player/MazeCharacter.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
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
#include "Tests/MazeTestHelpers.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeMouseLookTest, "MazeExplorer.Player.MouseLook",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMazeMouseLookTest::RunTest(const FString& Parameters)
{
    const MazeTests::FPlayerContext Context;
    if (!Context.Validate(*this))
    {
        return false;
    }

    UCameraComponent* Camera = Context.Character->FindComponentByClass<UCameraComponent>();
    UCapsuleComponent* Capsule = Context.Character->GetCapsuleComponent();
    if (!TestNotNull(TEXT("First-person camera"), Camera))
    {
        return false;
    }
    TestTrue(TEXT("Active camera attached to capsule"), Camera->IsActive() && Camera->GetAttachParent() == Capsule);
    TestTrue(TEXT("Game captures mouse"), Context.Client->IsInPermanentCapture() && !Context.Player->ShouldShowMouseCursor());

    const FRotator Start = Context.Player->GetControlRotation();
    const TFunction<void(const TCHAR*, double, double)> CheckView =
        [this, Context, Camera, Capsule, Start](const TCHAR* Step, double Yaw, double Pitch)
    {
        FVector Eye;
        FRotator View;
        Context.Player->GetPlayerViewPoint(Eye, View);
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
        [Context, CheckView](const TCHAR* Step, float X, float Y, double Yaw, double Pitch)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Context, X, Y] {
            const FInputDeviceId Device = UInputDeviceLibrary::GetDefaultInputDevice();
            const float Seconds = Context.Client->GetWorld()->GetDeltaSeconds();
            const uint64 Timestamp = FPlatformTime::Cycles64();
            Context.Client->InputAxis(FInputKeyEventArgs(Context.Client->Viewport, Device, EKeys::MouseX, X, Seconds, 1, Timestamp));
            Context.Client->InputAxis(FInputKeyEventArgs(Context.Client->Viewport, Device, EKeys::MouseY, Y, Seconds, 1, Timestamp));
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
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Context] {
            TestTrue(TEXT("Captured on launch"), Context.Client->Viewport->HasFocus() && Context.Client->Viewport->HasMouseCapture());
            AddInfo(TEXT("Waiting for window deactivation"));
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this, Context] {
            if (Context.Client->Viewport->HasMouseCapture()) { return false; }
            AddInfo(TEXT("Viewport released mouse capture"));
            return true;
        }, [this] { AddError(TEXT("Capture not released")); return true; }, 20.f));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this, Context] {
            if (!Context.Client->Viewport->HasFocus() || !Context.Client->Viewport->HasMouseCapture()) { return false; }
            AddInfo(TEXT("Viewport regained focus and mouse capture"));
            return true;
        }, [this] { AddError(TEXT("Capture not restored")); return true; }, 20.f));
    }
    else
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Context] {
            Context.Client->LostFocus(Context.Client->Viewport);
            Context.Client->ReceivedFocus(Context.Client->Viewport);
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
    const MazeTests::FPlayerContext Context;
    if (!Context.Validate(*this))
    {
        return false;
    }

    UEnhancedPlayerInput* Input = CastChecked<UEnhancedPlayerInput>(Context.Player->PlayerInput);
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
    const FRotator Start = Context.Player->GetControlRotation();
    const FVector Origin = Context.Character->GetActorLocation();
    CheckMappings(1);
    {
        TGuardValue<TObjectPtr<UInputAction>> RestoreMapAction(Context.Character->ToggleMapAction, nullptr);
        UEnhancedInputComponent* CoreInput = NewObject<UEnhancedInputComponent>(Context.Character);
        Context.Character->SetupPlayerInputComponent(CoreInput);
        bool bMove = false;
        bool bLook = false;
        for (const auto& Binding : CoreInput->GetActionEventBindings())
        {
            bMove |= Binding->GetAction() == Context.Character->MoveAction;
            bLook |= Binding->GetAction() == Context.Character->LookAction;
        }
        TestTrue(TEXT("Movement and look bind without a map action"), bMove && bLook);
        TestEqual(TEXT("Only core actions are bound"), CoreInput->GetActionEventBindings().Num(), 2);
        // The controller also polls additional input components owned by its pawn.
        CoreInput->DestroyComponent();
    }
    Context.Player->UnPossess();
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckMappings, Context] {
        CheckMappings(0);
        Context.Player->Possess(Context.Character);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckMappings] {
        CheckMappings(1);
        return true;
    }));

    UCharacterMovementComponent* Movement = Context.Character->GetCharacterMovement();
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
            Context.Character->SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
            Context.Player->SetControlRotation(View);
            SendMazeKeys(Context.Client, Keys, IE_Pressed);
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
            const FVector Delta = Context.Character->GetActorLocation() - Origin;
            const FVector Velocity = Movement->Velocity;
            const FVector Applied = Context.Character->GetLastMovementInputVector();
            AddInfo(FString::Printf(TEXT("%s input=%s delta=%s speed=%.2f acceleration=%.2f"), *Label,
                *Applied.ToString(), *Delta.ToString(), Velocity.Size(), Movement->GetCurrentAcceleration().Size()));
            TestTrue(Label + TEXT(" camera"), Context.Player->PlayerCameraManager->GetCameraRotation().Equals(View, 0.01));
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
            SendMazeKeys(Context.Client, Keys, IE_Released);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([=, this] {
            if (!Movement->Velocity.IsNearlyZero() || !Context.Character->GetLastMovementInputVector().IsNearlyZero())
            {
                return false;
            }
            if (bFullSpeed)
            {
                AddInfo(Label + TEXT(" stopped after release at delta=") + (Context.Character->GetActorLocation() - Origin).ToString());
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
        Context.Character->SetActorLocation(Origin, false, nullptr, ETeleportType::TeleportPhysics);
        Context.Player->SetControlRotation(Start);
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
    const MazeTests::FPlayerContext Context;
    if (!Context.Validate(*this))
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
    AMazeActor* Maze = Context.World->SpawnActor<AMazeActor>(Origin, FRotator::ZeroRotator);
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

    const FVector Start = Context.Character->GetActorLocation();
    const FRotator View = Context.Player->GetControlRotation();
    const double Radius = Context.Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
    const double HalfHeight = Context.Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    UCharacterMovementComponent* Movement = Context.Character->GetCharacterMovement();
    TestFalse(TEXT("Grounded character cannot jump"), Context.Character->CanJump());

    const TFunction<void(FIntPoint, double, FVector)> Place = [=](FIntPoint Cell, double Yaw, FVector RunUp)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
            Movement->StopMovementImmediately();
            Context.Character->SetActorLocation(Maze->CellToWorld(Cell) + RunUp + FVector(0.0, 0.0, Start.Z),
                false, nullptr, ETeleportType::TeleportPhysics);
            Context.Player->SetControlRotation(FRotator(0.0, Yaw, 0.0));
            Context.Character->Jump();
            return true;
        }));
    };
    const TFunction<void(FString, TArray<FKey>, FVector2D)> Hold =
        [=, this](FString Label, TArray<FKey> Keys, FVector2D Expected)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
            SendMazeKeys(Context.Client, Keys, IE_Pressed);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
            [=, this, Elapsed = 0.0, Samples = 0, Peak = 0.0]() mutable {
                Elapsed += Context.World->GetDeltaSeconds();
                ++Samples;
                Peak = FMath::Max(Peak, Movement->Velocity.Size2D());
                const FVector Local = Context.Character->GetActorLocation() - Origin;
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
                TestTrue(Label + TEXT(" held input"), !Context.Character->GetLastMovementInputVector().IsNearlyZero());
                TestTrue(Label + TEXT(" reached walk speed"), Peak >= Movement->MaxWalkSpeed - 0.1);
                TestTrue(Label + TEXT(" stopped at wall"), FVector2D(Local).Equals(Expected, 1.0));
                SendMazeKeys(Context.Client, Keys, IE_Released);
                Context.Character->StopJumping();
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
        if (!FParse::Param(FCommandLine::Get(), TEXT("MazeExitCapture")))
        {
            return;
        }
        ADD_LATENT_AUTOMATION_COMMAND(FWaitForShadersToFinishCompilingInGame());
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Context] {
            Context.Player->SetControlRotation(FRotator(0.0, 100.0, 0.0));
            return true;
        }));
        MazeTests::QueueScreenshot(*this, Name, 0.6f);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Context] {
            Context.Player->SetControlRotation(FRotator::ZeroRotator);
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
        Context.Character->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
        Context.Player->SetControlRotation(View);
        Maze->Destroy();
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
    return true;
}

#endif
