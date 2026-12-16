#include "Player/MazeCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"

AMazeCharacter::AMazeCharacter()
{
    GetCapsuleComponent()->InitCapsuleSize(34.f, 88.f);
    GetCapsuleComponent()->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);
    JumpMaxCount = 0;
    BaseEyeHeight = 64.f;
    bUseControllerRotationYaw = true;
    bUseControllerRotationPitch = false;
    bUseControllerRotationRoll = false;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
    Camera->SetupAttachment(GetCapsuleComponent());
    Camera->SetRelativeLocation(FVector(0, 0, BaseEyeHeight));
    Camera->bUsePawnControlRotation = true;

    // Keep exposure stable when turning from a lit intersection into a dim passage.
    FPostProcessSettings& Settings = Camera->PostProcessSettings;
    Settings.bOverride_AutoExposureMethod = true;
    Settings.AutoExposureMethod = AEM_Manual;
    Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Settings.AutoExposureApplyPhysicalCameraExposure = false;
    Settings.bOverride_AutoExposureBias = true;
    Settings.AutoExposureBias = 0.f;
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

    // A restart can rebuild the input component while the local player survives.
    if (InputContext)
    {
        Subsystem->RemoveMappingContext(InputContext);
    }
    InputContext = NewObject<UInputMappingContext>(this);
    UInputAction* LookAction = NewObject<UInputAction>(InputContext);
    LookAction->ValueType = EInputActionValueType::Axis2D;
    InputContext->MapKey(LookAction, EKeys::Mouse2D);
    Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AMazeCharacter::Look);

    // Keys start on X (forward). Sum signed contributions so opposite keys cancel per axis.
    UInputAction* MoveAction = NewObject<UInputAction>(InputContext);
    MoveAction->ValueType = EInputActionValueType::Axis2D;
    MoveAction->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
    InputContext->MapKey(MoveAction, EKeys::W);
    InputContext->MapKey(MoveAction, EKeys::S).Modifiers.Add(NewObject<UInputModifierNegate>(InputContext));
    InputContext->MapKey(MoveAction, EKeys::D).Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(InputContext));
    auto& Left = InputContext->MapKey(MoveAction, EKeys::A);
    Left.Modifiers.Add(NewObject<UInputModifierNegate>(InputContext));
    Left.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(InputContext));
    Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AMazeCharacter::Move);
    Subsystem->AddMappingContext(InputContext, 0);

    Player->SetShowMouseCursor(false);
    Player->SetInputMode(FInputModeGameOnly());
}

void AMazeCharacter::UnPossessed()
{
    if (APlayerController* Player = Cast<APlayerController>(GetController()))
    {
        auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer());
        if (Subsystem && InputContext)
        {
            Subsystem->RemoveMappingContext(InputContext);
        }
    }
    InputContext = nullptr;
    Super::UnPossessed();
}

void AMazeCharacter::Move(const FInputActionValue& Value)
{
    const FVector2D Axes = Value.Get<FVector2D>().GetClampedToMaxSize(1.0);
    const FRotator Heading(0, GetControlRotation().Yaw, 0);
    AddMovementInput(Heading.RotateVector(FVector(Axes.X, Axes.Y, 0)));
}

void AMazeCharacter::Look(const FInputActionValue& Value)
{
    // Mouse deltas already cover this frame. Clamp before the controller wraps large rotations.
    const FVector2D Delta = Value.Get<FVector2D>();
    const double Pitch = FRotator::NormalizeAxis(GetControlRotation().Pitch);
    AddControllerYawInput(Delta.X);
    AddControllerPitchInput(FMath::Clamp(Pitch + Delta.Y, -85.0, 85.0) - Pitch);
}
