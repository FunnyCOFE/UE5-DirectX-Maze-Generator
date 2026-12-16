#pragma once

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
class FAutomationTestBase;
class UWorld;

namespace MazeTests
{
    MAZEEXPLORER_API void CheckMazeWorld(FAutomationTestBase& Test, UWorld* World, bool bCompleteMaze);
}
#endif
