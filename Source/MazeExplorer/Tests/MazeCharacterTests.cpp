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
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/MazeActor.h"
#include "Tests/AutomationCommon.h"
#include "Tests/MazeTestHelpers.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeMouseLookTest, "MazeExplorer.Player.MouseLook",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

static void QueueFocusCheck(FAutomationTestBase& Test, MazeTests::FPlayerContext Context)
{
    if (FParse::Param(FCommandLine::Get(), TEXT("MazeWindowFocus")))
    {
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, Context] {
            Test.TestTrue(TEXT("Captured on launch"), Context.Client->Viewport->HasFocus() && Context.Client->Viewport->HasMouseCapture());
            Test.AddInfo(TEXT("Waiting for window deactivation"));
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([&Test, Context] {
            if (Context.Client->Viewport->HasMouseCapture()) { return false; }
            Test.AddInfo(TEXT("Viewport released mouse capture"));
            return true;
        }, [&Test] { Test.AddError(TEXT("Capture not released")); return true; }, 20.f));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([&Test, Context] {
            if (!Context.Client->Viewport->HasFocus() || !Context.Client->Viewport->HasMouseCapture()) { return false; }
            Test.AddInfo(TEXT("Viewport regained focus and mouse capture"));
            return true;
        }, [&Test] { Test.AddError(TEXT("Capture not restored")); return true; }, 20.f));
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
}

static void QueueMouseSample(MazeTests::FPlayerContext Context, float X, float Y)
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
}

static void CheckCameraView(FAutomationTestBase& Test, const MazeTests::FPlayerContext& Context,
    const UCameraComponent* Camera, const TCHAR* Step, FRotator Expected)
{
    UCapsuleComponent* Capsule = Context.Character->GetCapsuleComponent();
    FVector Eye;
    FRotator View;
    Context.Player->GetPlayerViewPoint(Eye, View);
    const FVector Offset = Eye - Capsule->GetComponentLocation();
    Test.AddInfo(FString::Printf(TEXT("%s view=%s eye offset=%s"), Step, *View.ToString(), *Offset.ToString()));
    Test.TestTrue(Step, View.Equals(Expected, 0.01));
    Test.TestTrue(TEXT("Capsule upright"), Capsule->GetUpVector().Equals(FVector::UpVector));
    Test.TestTrue(TEXT("View stays on camera inside capsule"), Eye.Equals(Camera->GetComponentLocation(), 0.01)
        && Offset.Equals(Capsule->GetComponentTransform().TransformVector(Camera->GetRelativeLocation()), 0.01) && Offset.Z < Capsule->GetScaledCapsuleHalfHeight());
}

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
        [this, Context, Camera, Start](const TCHAR* Step, double Yaw, double Pitch)
    {
        CheckCameraView(*this, Context, Camera, Step, FRotator(Pitch, Start.Yaw + Yaw, 0.0));
    };
    CheckView(TEXT("Spawn"), 0.0, 0.0);

    // Send raw viewport samples through the mouse pairing, mapping and normal controller tick.
    const TFunction<void(const TCHAR*, float, float, double, double)> MoveMouse =
        [Context, CheckView](const TCHAR* Step, float X, float Y, double Yaw, double Pitch)
    {
        QueueMouseSample(Context, X, Y);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckView, Step, Yaw, Pitch] {
            CheckView(Step, Yaw, Pitch);
            return true;
        }));
    };
    // UE scales Mouse2D by 0.07 degrees per count before character sensitivity.
    const double Degrees = 0.07 * Context.Character->MouseSensitivity;
    const double Yaw = -500.0 * Degrees;
    const double Up = FMath::Min(500.0 * Degrees, Context.Character->MaxLookPitch);
    const double High = FMath::Min(Up + 4000.0 * Degrees, Context.Character->MaxLookPitch);
    const double Low = FMath::Max(High - 4000.0 * Degrees, Context.Character->MinLookPitch);
    MoveMouse(TEXT("Right"), 1000.f, 0.f, 1000.0 * Degrees, 0.0);
    MoveMouse(TEXT("Left and up"), -1500.f, 500.f, Yaw, Up);
    MoveMouse(TEXT("Upper limit"), 0.f, 4000.f, Yaw, High);
    MoveMouse(TEXT("Lower limit"), 0.f, -4000.f, Yaw, Low);
    QueueFocusCheck(*this, Context);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([CheckView, Yaw, Low] {
        CheckView(TEXT("Refocus without drift"), Yaw, Low);
        return true;
    }));
    const double After = FMath::Min(Low + 1000.0 * Degrees, Context.Character->MaxLookPitch);
    MoveMouse(TEXT("After refocus"), 500.f, 1000.f, 0.0, After);
    MoveMouse(TEXT("Return to level"), 0.f, Degrees > 0.0 ? static_cast<float>(-After / Degrees) : 0.f, 0.0, 0.0);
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

struct FMazeMovementKeys
{
    FKey Forward, Back, Left, Right;

    bool Resolve(FAutomationTestBase& Test, const AMazeCharacter& Character, const UEnhancedPlayerInput* Input)
    {
        for (const auto& Mapping : Character.InputContext->GetMappings())
        {
            if (Mapping.Action != Character.MoveAction || Mapping.Key.IsAnalog())
            {
                continue;
            }

            // Evaluate the keyboard mapping's swizzle and sign on a unit press.
            FInputActionValue Value(FVector2D(1.0, 0.0));
            for (const UInputModifier* Modifier : Mapping.Modifiers)
            {
                if (Modifier)
                {
                    Value = Modifier->ModifyRaw(Input, Value, 0.f);
                }
            }
            const FVector2D Axis = Value.Get<FVector2D>().GetSafeNormal();
            if (Axis.Equals({1.0, 0.0})) { Forward = Mapping.Key; }
            if (Axis.Equals({-1.0, 0.0})) { Back = Mapping.Key; }
            if (Axis.Equals({0.0, -1.0})) { Left = Mapping.Key; }
            if (Axis.Equals({0.0, 1.0})) { Right = Mapping.Key; }
        }
        return Test.TestTrue(TEXT("Four digital movement directions configured"),
            Forward.IsValid() && Back.IsValid() && Left.IsValid() && Right.IsValid());
    }
};

struct FMazeMovementContext : MazeTests::FPlayerContext
{
    FMazeMovementKeys Move;
    UEnhancedPlayerInput* Input = nullptr;

    bool Initialize(FAutomationTestBase& Test)
    {
        if (!Validate(Test))
        {
            return false;
        }
        Input = Cast<UEnhancedPlayerInput>(Player->PlayerInput);
        if (!Test.TestNotNull(TEXT("Enhanced player input"), Input) ||
            !Test.TestNotNull(TEXT("Maze input mapping context"), Character->InputContext.Get()) ||
            !Test.TestNotNull(TEXT("Movement action"), Character->MoveAction.Get()) ||
            !Test.TestNotNull(TEXT("Look action"), Character->LookAction.Get()))
        {
            return false;
        }
        return Move.Resolve(Test, *Character, Input);
    }
};

static void CheckMissingInput(FAutomationTestBase& Test, const MazeTests::FPlayerContext& Context)
{
    // Both guards restore the live player before the next engine tick.
    FMazeMovementContext Probe;
    {
        TGuardValue<TObjectPtr<UPlayerInput>> Restore(Context.Player->PlayerInput, nullptr);
        Test.AddExpectedErrorPlain(TEXT("Enhanced player input"));
        Test.TestFalse(TEXT("Reject a missing input system"), Probe.Initialize(Test));
    }
    {
        TGuardValue<TObjectPtr<UInputMappingContext>> Restore(Context.Character->InputContext, nullptr);
        Test.AddExpectedErrorPlain(TEXT("Maze input mapping context"));
        Test.TestFalse(TEXT("Reject missing mappings"), Probe.Initialize(Test));
    }
}

static void CheckCoreBindings(FAutomationTestBase& Test, const MazeTests::FPlayerContext& Context)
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
    Test.TestTrue(TEXT("Movement and look bind without a map action"), bMove && bLook);
    Test.TestEqual(TEXT("Only core actions are bound"), CoreInput->GetActionEventBindings().Num(), 2);
    // The controller also polls additional input components owned by its pawn.
    CoreInput->DestroyComponent();
    Test.TestFalse(TEXT("No shortcut without a toggle action"), Context.Character->GetMapKey().IsValid());
}

static void QueuePossessionCheck(FAutomationTestBase& Test, FMazeMovementContext Context)
{
    const TFunction<void(int32)> CheckMappings = [&Test, Context](int32 Expected)
    {
        if (!Test.TestNotNull(TEXT("Mapping context during possession change"), Context.Character->InputContext.Get()) ||
            !Test.TestTrue(TEXT("Enhanced input remains active"), IsValid(Context.Input) && Context.Player->PlayerInput == Context.Input))
        {
            return;
        }
        for (const auto& Configured : Context.Character->InputContext->GetMappings())
        {
            int32 Count = 0;
            for (const auto& Mapping : Context.Input->GetEnhancedActionMappingsView())
            {
                Count += Mapping.Key == Configured.Key && Mapping.Action == Configured.Action;
            }
            Test.TestEqual(Configured.Key.ToString() + TEXT(" mapping count"), Count, Expected);
        }
    };
    CheckMappings(1);
    CheckMissingInput(Test, Context);
    CheckCoreBindings(Test, Context);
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
}

static void QueueMove(FAutomationTestBase& Test, MazeTests::FPlayerContext Context, FVector Origin,
    TArray<FKey> Keys, FRotator View, FVector Expected, bool bFullSpeed)
{
    UCharacterMovementComponent* Movement = Context.Character->GetCharacterMovement();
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
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, &Test] {
        const FVector Delta = Context.Character->GetActorLocation() - Origin;
        const FVector Velocity = Movement->Velocity;
        const FVector Applied = Context.Character->GetLastMovementInputVector();
        Test.AddInfo(FString::Printf(TEXT("%s input=%s delta=%s speed=%.2f acceleration=%.2f"), *Label,
            *Applied.ToString(), *Delta.ToString(), Velocity.Size(), Movement->GetCurrentAcceleration().Size()));
        Test.TestTrue(Label + TEXT(" camera"), Context.Player->PlayerCameraManager->GetCameraRotation().Equals(View, 0.01));
        Test.TestTrue(Label + TEXT(" input"), Applied.Equals(Expected, 0.001));
        Test.TestTrue(Label + TEXT(" travel"), Delta.GetSafeNormal2D().Equals(Expected, 0.001));
        Test.TestTrue(Label + TEXT(" velocity"), Velocity.GetSafeNormal().Equals(Expected, 0.001));
        Test.TestTrue(Label + TEXT(" level"), Movement->IsMovingOnGround() && FMath::Abs(Delta.Z) < 0.01);
        Test.TestTrue(Label + TEXT(" acceleration"), Movement->GetCurrentAcceleration().Equals(
            Expected * Movement->GetMaxAcceleration(), 0.1));
        if (bFullSpeed)
        {
            Test.TestTrue(Label + TEXT(" walk speed"), FMath::Abs(Velocity.Size() - Movement->MaxWalkSpeed) < 0.1);
        }
        SendMazeKeys(Context.Client, Keys, IE_Released);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([=, &Test] {
        if (!Movement->Velocity.IsNearlyZero() || !Context.Character->GetLastMovementInputVector().IsNearlyZero())
        {
            return false;
        }
        if (bFullSpeed)
        {
            Test.AddInfo(Label + TEXT(" stopped after release at delta=") + (Context.Character->GetActorLocation() - Origin).ToString());
        }
        return true;
    }, [&Test, Label] { Test.AddError(Label + TEXT(" did not stop after release")); return true; }, 1.f));
}

bool FMazeMovementTest::RunTest(const FString& Parameters)
{
    FMazeMovementContext Context;
    if (!Context.Initialize(*this))
    {
        return false;
    }
    const FRotator Start = Context.Player->GetControlRotation();
    const FVector Origin = Context.Character->GetActorLocation();
    QueuePossessionCheck(*this, Context);
    const TFunction<void(TArray<FKey>, FRotator, FVector, bool)> CheckMove =
        [this, Context, Origin](TArray<FKey> Keys, FRotator View, FVector Expected, bool bFullSpeed)
    {
        QueueMove(*this, Context, Origin, MoveTemp(Keys), View, Expected, bFullSpeed);
    };

    const FMazeMovementKeys& Move = Context.Move;
    const FVector X = FVector::ForwardVector;
    const FVector Y = FVector::RightVector;
    const FRotator Ahead = FRotator::ZeroRotator;
    const FRotator Turned(0.0, 90.0, 0.0);
    CheckMove({Move.Forward}, Ahead, X, false);
    CheckMove({Move.Back}, Ahead, -X, false);
    CheckMove({Move.Left}, Ahead, -Y, false);
    CheckMove({Move.Right}, Ahead, Y, false);
    CheckMove({Move.Forward}, Turned, Y, false);
    CheckMove({Move.Back}, Turned, -Y, false);
    CheckMove({Move.Left}, Turned, X, false);
    CheckMove({Move.Right}, Turned, -X, false);
    CheckMove({Move.Forward, Move.Back}, Ahead, FVector::ZeroVector, false);
    CheckMove({Move.Left, Move.Right}, Ahead, FVector::ZeroVector, false);
    CheckMove({Move.Forward, Move.Back, Move.Right}, Ahead, Y, false);
    // Keep the longer runs in the open starting passage, even once walls block movement.
    CheckMove({Move.Forward}, Start, Start.Vector(), true);
    CheckMove({Move.Forward}, FRotator(85.0, Start.Yaw, 0.0), Start.Vector(), true);
    CheckMove({Move.Forward, Move.Right}, FRotator(0.0, Start.Yaw - 45.0, 0.0), Start.Vector(), true);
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

static AMazeActor* BuildCollisionFixture(FAutomationTestBase& Test, UWorld* World, FMazeGrid& Grid)
{
    if (!Test.TestTrue(TEXT("Initialize collision fixture"), Grid.TryInitialize(7, 7)))
    {
        return nullptr;
    }
    const FIntPoint Route[] = {{1,1}, {2,1}, {3,1}, {3,2}, {3,3}, {4,3}, {5,3}, {5,4}, {5,5}};
    for (FIntPoint Cell : Route)
    {
        if (!Test.TestTrue(TEXT("Open passage"), Grid.TrySetCell(Cell.X, Cell.Y, EMazeCell::Open)))
        {
            return nullptr;
        }
    }
    const FVector Origin(-3000.0, -3000.0, 0.0);
    AMazeActor* Maze = World->SpawnActor<AMazeActor>(Origin, FRotator::ZeroRotator);
    if (!Test.TestNotNull(TEXT("Fixture maze"), Maze))
    {
        return nullptr;
    }
    if (!Test.TestTrue(TEXT("Build collision fixture"), Maze->BuildMaze(Grid, Route[UE_ARRAY_COUNT(Route) - 1])))
    {
        Maze->Destroy();
        return nullptr;
    }
    return Maze;
}

static void QueueWallContact(FAutomationTestBase& Test, MazeTests::FPlayerContext Context,
    const FMazeGrid& Grid, FVector Origin, FString Label, TArray<FKey> Keys, FVector2D Expected)
{
    const double Radius = Context.Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
    const double HalfHeight = Context.Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    UCharacterMovementComponent* Movement = Context.Character->GetCharacterMovement();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=] {
        SendMazeKeys(Context.Client, Keys, IE_Pressed);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [=, &Test, Elapsed = 0.0, Samples = 0, Peak = 0.0]() mutable {
            Elapsed += Context.World->GetDeltaSeconds();
            ++Samples;
            Peak = FMath::Max(Peak, Movement->Velocity.Size2D());
            const FVector Local = Context.Character->GetActorLocation() - Origin;
            if (!Movement->IsMovingOnGround() || Local.Z < HalfHeight || Local.Z > HalfHeight + 3.0 ||
                !IsClearOfMazeWalls(Grid, Local, Radius))
            {
                Test.AddError(Label + TEXT(" capsule outside passage or off floor at ") + Local.ToString());
            }
            else if (Elapsed < 1.25)
            {
                return false;
            }
            Test.AddInfo(FString::Printf(TEXT("%s: %d samples in %.3f s, peak %.1f cm/s, local %s"),
                *Label, Samples, Elapsed, Peak, *Local.ToString()));
            Test.TestTrue(Label + TEXT(" held input"), !Context.Character->GetLastMovementInputVector().IsNearlyZero());
            Test.TestTrue(Label + TEXT(" reached walk speed"), Peak >= Movement->MaxWalkSpeed - 0.1);
            Test.TestTrue(Label + TEXT(" stopped at wall"), FVector2D(Local).Equals(Expected, 1.0));
            SendMazeKeys(Context.Client, Keys, IE_Released);
            Context.Character->StopJumping();
            return true;
        }));
}

static void QueueExitCheck(FAutomationTestBase& Test, AMazeActor* Maze, UBoxComponent* Trigger,
    UPointLightComponent* Light, FString Label, bool bReached)
{
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=, &Test] {
        const FLinearColor Color = Light->GetLightColor();
        Test.TestTrue(Label + TEXT(" visible"), Light->IsVisible() && Light->Intensity > 0.f);
        Test.TestTrue(Label + TEXT(" light"), bReached ? Color.G > Color.B : Color.B > Color.G);
        Test.TestEqual(Label + TEXT(" completion flag"), Maze->bCompleted, bReached);
        Test.TestEqual(Label + TEXT(" trigger armed"), Trigger->IsCollisionEnabled(), !bReached);
        Test.AddInfo(Label + TEXT(" ") + Color.ToString());
        return true;
    }));
}

static void QueueExitCapture(FAutomationTestBase& Test, MazeTests::FPlayerContext Context, const TCHAR* Name)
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
    MazeTests::QueueScreenshot(Test, Name, 0.6f);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Context] {
        Context.Player->SetControlRotation(FRotator::ZeroRotator);
        return true;
    }));
}

static void QueueCollisionRoute(FAutomationTestBase& Test, const FMazeMovementKeys& Move,
    MazeTests::FPlayerContext Context, const FMazeGrid& Grid, AMazeActor* Maze,
    UBoxComponent* Trigger, UPointLightComponent* Light)
{
    const FVector Start = Context.Character->GetActorLocation();
    const double Radius = Context.Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
    UCharacterMovementComponent* Movement = Context.Character->GetCharacterMovement();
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
    const TFunction<void(FString, TArray<FKey>, FVector2D)> Hold = [&](FString Label, TArray<FKey> Keys, FVector2D Expected)
    {
        QueueWallContact(Test, Context, Grid, Maze->GetActorLocation(), Label, MoveTemp(Keys), Expected);
    };
    const TFunction<void(FString, bool)> CheckExit = [&](FString Label, bool bReached)
    {
        QueueExitCheck(Test, Maze, Trigger, Light, Label, bReached);
    };

    // Expected contact points are in cm on the 200 cm grid.
    // Start diagonals 50 cm off center to reach full speed before contact even at 15 FPS.
    Place({1,1}, 180.0, {50.0, 50.0, 0.0});
    Hold(TEXT("Northwest perimeter"), {Move.Forward, Move.Right}, {200.0 + Radius, 200.0 + Radius});
    Place({3,3}, 90.0, {50.0, -50.0, 0.0});
    Hold(TEXT("Interior corner"), {Move.Forward, Move.Right}, {600.0 + Radius, 800.0 - Radius});
    Place({3,1}, 90.0, {50.0, -50.0, 0.0});
    const double Offset = Radius / FMath::Sqrt(2.0);
    Hold(TEXT("Exposed corner SW"), {Move.Forward, Move.Right}, {600.0 + Offset, 400.0 - Offset});
    Place({3,3}, -90.0, {-50.0, 50.0, 0.0});
    Hold(TEXT("Exposed corner NE"), {Move.Forward, Move.Right}, {800.0 - Offset, 600.0 + Offset});

    // Walk continuously from one dead end to the other, turning against each blocking face.
    Place({1,1}, 0.0, FVector::ZeroVector);
    Hold(TEXT("Forward to first bend"), {Move.Forward}, {800.0 - Radius, 300.0});
    Hold(TEXT("Right to interior face"), {Move.Right}, {800.0 - Radius, 800.0 - Radius});
    Hold(TEXT("Forward to east perimeter"), {Move.Forward}, {1200.0 - Radius, 800.0 - Radius});
    CheckExit(TEXT("Approach"), false);
    QueueExitCapture(Test, Context, TEXT("Approach.png"));
    Hold(TEXT("Right to south dead end"), {Move.Right}, {1200.0 - Radius, 1200.0 - Radius});
    CheckExit(TEXT("First arrival"), true);
    Hold(TEXT("Left back to bend"), {Move.Left}, {1200.0 - Radius, 600.0 + Radius});
    CheckExit(TEXT("After leaving"), true);
    QueueExitCapture(Test, Context, TEXT("Completed.png"));
    Hold(TEXT("Right to closed exit again"), {Move.Right}, {1200.0 - Radius, 1200.0 - Radius});
    CheckExit(TEXT("Second arrival"), true);
}

bool FMazeCollisionTest::RunTest(const FString& Parameters)
{
    FMazeMovementContext Context;
    if (!Context.Initialize(*this))
    {
        return false;
    }

    FMazeGrid Grid;
    AMazeActor* Maze = BuildCollisionFixture(*this, Context.World, Grid);
    if (!Maze)
    {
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
    UCharacterMovementComponent* Movement = Context.Character->GetCharacterMovement();
    TestFalse(TEXT("Grounded character cannot jump"), Context.Character->CanJump());
    QueueCollisionRoute(*this, Context.Move, Context, Grid, Maze, Trigger, Light);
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
