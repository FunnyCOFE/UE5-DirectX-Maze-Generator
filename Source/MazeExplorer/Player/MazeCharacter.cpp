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
#include "Rendering/MazeMapHUD.h"
#include "UObject/ConstructorHelpers.h"

AMazeCharacter::AMazeCharacter()
{
    static ConstructorHelpers::FObjectFinder<UInputMappingContext> Context(TEXT("/Game/Input/IMC_Maze.IMC_Maze"));
    static ConstructorHelpers::FObjectFinder<UInputAction> MoveAsset(TEXT("/Game/Input/IA_Move.IA_Move"));
    static ConstructorHelpers::FObjectFinder<UInputAction> LookAsset(TEXT("/Game/Input/IA_Look.IA_Look"));
    static ConstructorHelpers::FObjectFinder<UInputAction> MapAsset(TEXT("/Game/Input/IA_ToggleMap.IA_ToggleMap"));
    InputContext = Context.Object;
    MoveAction = MoveAsset.Object;
    LookAction = LookAsset.Object;
    ToggleMapAction = MapAsset.Object;

    constexpr float CapsuleRadiusCm = 34.f;
    constexpr float CapsuleHalfHeightCm = 88.f;
    GetCapsuleComponent()->InitCapsuleSize(CapsuleRadiusCm, CapsuleHalfHeightCm);
    GetCapsuleComponent()->SetCollisionProfileName(UCollisionProfile::Pawn_ProfileName);
    JumpMaxCount = 0;
    BaseEyeHeight = 64.f;
    bUseControllerRotationYaw = true;
    bUseControllerRotationPitch = false;
    bUseControllerRotationRoll = false;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
    Camera->SetupAttachment(GetCapsuleComponent());
    Camera->SetRelativeLocation(FVector(0.0, 0.0, BaseEyeHeight));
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
    UEnhancedInputComponent* Input = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
    UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer());
    if (!ensure(Subsystem))
    {
        return;
    }

    if (!ensure(InputContext && LookAction && MoveAction))
    {
        return;
    }
    // A restart can rebuild the input component while the local player survives.
    if (Subsystem->HasMappingContext(InputContext))
    {
        Subsystem->RemoveMappingContext(InputContext);
    }
    Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AMazeCharacter::Look);
    Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AMazeCharacter::Move);
    if (ToggleMapAction)
    {
        Input->BindAction(ToggleMapAction, ETriggerEvent::Started, this, &AMazeCharacter::ToggleMap);
    }
    Subsystem->AddMappingContext(InputContext, MappingPriority);

    Player->SetShowMouseCursor(false);
    Player->SetInputMode(FInputModeGameOnly());
}

void AMazeCharacter::UnPossessed()
{
    if (APlayerController* Player = Cast<APlayerController>(GetController()))
    {
        UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer());
        if (Subsystem && InputContext)
        {
            Subsystem->RemoveMappingContext(InputContext);
        }
    }
    Super::UnPossessed();
}

void AMazeCharacter::ToggleMap()
{
    const APlayerController* Player = Cast<APlayerController>(GetController());
    if (!Player)
    {
        return;
    }

    AMazeMapHUD* HUD = Cast<AMazeMapHUD>(Player->GetHUD());
    if (!HUD)
    {
        return;
    }
    HUD->ToggleMap();
}

void AMazeCharacter::Move(const FInputActionValue& Value)
{
    const FVector2D Axes = Value.Get<FVector2D>().GetClampedToMaxSize(1.0);
    const FRotator Heading(0.0, GetControlRotation().Yaw, 0.0);
    AddMovementInput(Heading.RotateVector(FVector(Axes.X, Axes.Y, 0.0)));
}

void AMazeCharacter::Look(const FInputActionValue& Value)
{
    // Mouse deltas already cover this frame. Clamp before the controller wraps large rotations.
    const FVector2D Delta = Value.Get<FVector2D>() * MouseSensitivity;
    const double Pitch = FRotator::NormalizeAxis(GetControlRotation().Pitch);
    AddControllerYawInput(Delta.X);
    AddControllerPitchInput(FMath::Clamp(Pitch + Delta.Y, MinLookPitch, MaxLookPitch) - Pitch);
}
