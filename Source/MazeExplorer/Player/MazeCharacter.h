#pragma once

#include "GameFramework/Character.h"
#include "MazeCharacter.generated.h"

class UCameraComponent;
class UInputMappingContext;
struct FInputActionValue;

UCLASS()
class MAZEEXPLORER_API AMazeCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AMazeCharacter();

    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
    virtual void UnPossessed() override;

private:
    void Look(const FInputActionValue& Value);
    void Move(const FInputActionValue& Value);

    UPROPERTY(VisibleAnywhere, Category = "Camera")
    TObjectPtr<UCameraComponent> Camera;

    UPROPERTY(Transient)
    TObjectPtr<UInputMappingContext> InputContext;
};
