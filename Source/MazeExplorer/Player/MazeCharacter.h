#pragma once

#include "GameFramework/Character.h"
#include "MazeCharacter.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;
struct FKey;

UCLASS()
class MAZEEXPLORER_API AMazeCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AMazeCharacter();

    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void UnPossessed() override;
    FKey GetMapKey() const;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Input")
    TObjectPtr<UInputMappingContext> InputContext;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Input")
    TObjectPtr<UInputAction> MoveAction;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Input")
    TObjectPtr<UInputAction> LookAction;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Input")
    TObjectPtr<UInputAction> ToggleMapAction;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Input")
    int32 MappingPriority = 0;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Input", meta = (ClampMin="0"))
    double MouseSensitivity = 1.0;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Camera", meta = (ClampMin="-89", ClampMax="0"))
    double MinLookPitch = -85.0;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Maze|Camera", meta = (ClampMin="0", ClampMax="89"))
    double MaxLookPitch = 85.0;

private:
    void ToggleMap();
    void Look(const FInputActionValue& Value);
    void Move(const FInputActionValue& Value);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera", meta = (AllowPrivateAccess="true"))
    TObjectPtr<UCameraComponent> Camera;
};
