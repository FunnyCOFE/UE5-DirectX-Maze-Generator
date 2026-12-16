#include "Tests/MazeTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Player/MazeCharacter.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

MazeTests::FPlayerContext::FPlayerContext()
{
    World = GEngine->GetCurrentPlayWorld();
    Player = World ? World->GetFirstPlayerController() : nullptr;
    Character = Player ? Cast<AMazeCharacter>(Player->GetPawn()) : nullptr;
    Client = World ? World->GetGameViewport() : nullptr;
}

bool MazeTests::FPlayerContext::Validate(FAutomationTestBase& Test) const
{
    return Test.TestNotNull(TEXT("Possessed maze character"), Character)
        && Test.TestNotNull(TEXT("Game viewport"), Client ? Client->Viewport : nullptr);
}

void MazeTests::QueueScreenshot(FAutomationTestBase& Test, const FString& Name, float DelaySeconds)
{
    FString Directory;
    if (!FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), Directory))
    {
        Directory = FPaths::AutomationDir();
    }
    const FString Filename = Directory / Name;
    // Only publish this run's capture. A previous report may already contain Filename.
    const FString Capture = Directory / (FGuid::NewGuid().ToString() + TEXT(".png"));
    ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([Capture] {
        FScreenshotRequest::RequestScreenshot(Capture, false, false);
    }, DelaySeconds));
    ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !FScreenshotRequest::IsScreenshotRequested(); },
        [&Test, Filename] {
            FScreenshotRequest::Reset();
            Test.AddError(TEXT("Screenshot timed out: ") + Filename);
            return true;
        }));
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, Capture, Filename] {
        IFileManager& Files = IFileManager::Get();
        Test.TestTrue(TEXT("Saved screenshot ") + Filename,
            Files.FileSize(*Capture) > 0 && Files.Move(*Filename, *Capture, /*Replace=*/true));
        return true;
    }));
}

#endif
