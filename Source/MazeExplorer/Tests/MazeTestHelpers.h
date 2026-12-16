#pragma once

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Containers/UnrealString.h"

class AMazeCharacter;
class APlayerController;
class FAutomationTestBase;
class UGameViewportClient;
class UWorld;

namespace MazeTests
{
    struct FPlayerContext
    {
        FPlayerContext();
        bool Validate(FAutomationTestBase& Test) const;

        UWorld* World;
        APlayerController* Player;
        AMazeCharacter* Character;
        UGameViewportClient* Client;
    };

    void QueueScreenshot(FAutomationTestBase& Test, const FString& Name, float DelaySeconds);
}
#endif
