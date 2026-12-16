#include "Player/MazeCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"

AMazeCharacter::AMazeCharacter()
{
    GetCapsuleComponent()->InitCapsuleSize(34.f, 88.f);
    BaseEyeHeight = 64.f;
    bUseControllerRotationYaw = true;
    bUseControllerRotationPitch = false;
    bUseControllerRotationRoll = false;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
    Camera->SetupAttachment(GetCapsuleComponent());
    Camera->SetRelativeLocation(FVector(0, 0, BaseEyeHeight));
    Camera->bUsePawnControlRotation = true;
}

void AMazeCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);

    APlayerController* Player = CastChecked<APlayerController>(GetController());
    auto* Input = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
    auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer());
    if (!ensure(Subsystem))
    {
        return;
    }

    InputContext = NewObject<UInputMappingContext>(this);
    UInputAction* LookAction = NewObject<UInputAction>(InputContext);
    LookAction->ValueType = EInputActionValueType::Axis2D;
    InputContext->MapKey(LookAction, EKeys::Mouse2D);
    Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AMazeCharacter::Look);
    Subsystem->AddMappingContext(InputContext, 0);

    Player->SetShowMouseCursor(false);
    Player->SetInputMode(FInputModeGameOnly());
}

void AMazeCharacter::UnPossessed()
{
    if (APlayerController* Player = Cast<APlayerController>(GetController()))
    {
        if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer()))
        {
            Subsystem->RemoveMappingContext(InputContext);
        }
    }
    Super::UnPossessed();
}

void AMazeCharacter::Look(const FInputActionValue& Value)
{
    // Mouse deltas already cover this frame. Clamp before the controller wraps large rotations.
    const FVector2D Delta = Value.Get<FVector2D>();
    const double Pitch = FRotator::NormalizeAxis(GetControlRotation().Pitch);
    AddControllerYawInput(Delta.X);
    AddControllerPitchInput(FMath::Clamp(Pitch + Delta.Y, -85.0, 85.0) - Pitch);
}
