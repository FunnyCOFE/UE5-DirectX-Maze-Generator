#pragma once

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Math/IntPoint.h"

class AMazeActor;
class FAutomationTestBase;
struct FMazeLaunchOptions;
class UBoxComponent;
class UCapsuleComponent;
class UPointLightComponent;
class UWorld;

namespace MazeTests
{
    void CheckExitPlacement(FAutomationTestBase& Test, AMazeActor& Maze, FIntPoint ExitCell,
        const UBoxComponent& Trigger, const UPointLightComponent& Light, const UCapsuleComponent& Capsule);
    MAZEEXPLORER_API void CheckMazeWorld(FAutomationTestBase& Test, UWorld* World, bool bCompleteMaze,
        const FMazeLaunchOptions& Overrides);
}
#endif
