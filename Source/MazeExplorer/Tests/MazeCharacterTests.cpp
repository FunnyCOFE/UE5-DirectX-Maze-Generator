#include "Player/MazeCharacter.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/InputDeviceLibrary.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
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
    auto CheckView = [this, Player, Camera, Capsule, Start](const TCHAR* Step, double Yaw, double Pitch)
    {
        FVector Eye;
        FRotator View;
        Player->GetPlayerViewPoint(Eye, View);
        const FVector Offset = Eye - Capsule->GetComponentLocation();
        AddInfo(FString::Printf(TEXT("%s: yaw delta=%.2f pitch=%.2f roll=%.2f eye offset=%s"), Step,
            FRotator::NormalizeAxis(View.Yaw - Start.Yaw), FRotator::NormalizeAxis(View.Pitch),
            FRotator::NormalizeAxis(View.Roll), *Offset.ToString()));
        TestTrue(Step, View.Equals(FRotator(Pitch, Start.Yaw + Yaw, 0), 0.01));
        TestTrue(TEXT("Capsule upright"), Capsule->GetUpVector().Equals(FVector::UpVector));
        TestTrue(TEXT("View stays on camera inside capsule"), Eye.Equals(Camera->GetComponentLocation(), 0.01)
            && Offset.Equals(FVector(0, 0, 64), 0.01) && Offset.Z < Capsule->GetScaledCapsuleHalfHeight());
    };
    CheckView(TEXT("Spawn"), 0, 0);

    // Send raw viewport samples through the mouse pairing, mapping and normal controller tick.
    auto MoveMouse = [Client, CheckView](const TCHAR* Step, float X, float Y, double Yaw, double Pitch)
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
    MoveMouse(TEXT("Right"), 1000, 0, 70, 0);
    MoveMouse(TEXT("Left and up"), -1500, 500, -35, 35);
    MoveMouse(TEXT("Upper limit"), 0, 4000, -35, 85);
    MoveMouse(TEXT("Lower limit"), 0, -4000, -35, -85);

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
        CheckView(TEXT("Refocus without drift"), -35, -85);
        return true;
    }));
    MoveMouse(TEXT("After refocus"), 500, 1000, 0, -15);
    MoveMouse(TEXT("Return to level"), 0, 15.f / 0.07f, 0, 0);
    return true;
}

#endif
