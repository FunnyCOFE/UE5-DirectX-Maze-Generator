#include "Game/MazeGameMode.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/MazeWorldChecks.h"
#include "ToolMenus.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SSlider.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeToolbarTest, "MazeExplorer.Editor.PlayToolbar",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

static void CheckSeedCommits(FAutomationTestBase& Test, ISlateEditableTextWidget& Field, FMazeLaunchOptions& Options)
{
    Field.OnTextCommitted(FText::GetEmpty(), ETextCommit::OnUserMovedFocus);
    Test.TestFalse(TEXT("Leaving Default untouched preserves the Blueprint seed"), Options.HasSeedOverride());
    Field.OnTextCommitted(FText::FromString(TEXT("-42")), ETextCommit::OnUserMovedFocus);
    Test.TestTrue(TEXT("Editing on focus loss selects a fixed seed"), Options.HasSeedOverride() && Options.GetSeed() == -42);
    Field.OnTextCommitted(FText::GetEmpty(), ETextCommit::OnUserMovedFocus);
    Test.TestTrue(TEXT("Clearing a fixed seed selects random"), Options.HasSeedOverride() && !Options.GetSeed());
    Options.Reset();
    Field.OnTextCommitted(FText::GetEmpty(), ETextCommit::OnEnter);
    Test.TestTrue(TEXT("Enter on an empty field explicitly selects random"), Options.HasSeedOverride() && !Options.GetSeed());
}

static void CheckProjectMode(FAutomationTestBase& Test, SSlider& Slider, SWidget& Controls)
{
    AWorldSettings* Settings = GEditor->GetEditorWorldContext().World()->GetWorldSettings();
    TGuardValue<TSubclassOf<AGameModeBase>> RestoreMode(Settings->DefaultGameMode, nullptr);
    TGuardValue<int32> RestoreSize(GetMutableDefault<AMazeGameMode>()->Generation.Size, 47);
    const FString Original = UGameMapsSettings::GetGlobalDefaultGameMode();
    UGameMapsSettings::SetGlobalDefaultGameMode(AGameModeBase::StaticClass()->GetPathName());
    Controls.SlatePrepass(1.f);
    Test.TestEqual(TEXT("Non-maze project mode uses fallback"), Slider.GetValue(), float(FMazeLaunchOptions::DefaultSize));
    UGameMapsSettings::SetGlobalDefaultGameMode(AMazeGameMode::StaticClass()->GetPathName());
    Controls.SlatePrepass(1.f);
    Test.TestEqual(TEXT("Existing slider follows a direct project mode change"), Slider.GetValue(), 47.f);
    UGameMapsSettings::SetGlobalDefaultGameMode(Original);
}

static void CheckSizeSlider(FAutomationTestBase& Test, SSlider& Slider, SWidget& Controls, FMazeLaunchOptions& Options)
{
    AWorldSettings* Settings = GEditor->GetEditorWorldContext().World()->GetWorldSettings();
    TGuardValue<TSubclassOf<AGameModeBase>> RestoreMode(Settings->DefaultGameMode, AMazeGameMode::StaticClass());
    TGuardValue<int32> RestoreSize(GetMutableDefault<AMazeGameMode>()->Generation.Size, 53);
    Controls.SlatePrepass(1.f);
    GetMutableDefault<AMazeGameMode>()->Generation.Size = 41;
    Controls.SlatePrepass(1.f);
    Test.TestEqual(TEXT("Size thumb follows edits without recreating the widget"), Slider.GetValue(), 41.f);
    GetMutableDefault<AMazeGameMode>()->Generation.Size = 53;
    Controls.SlatePrepass(1.f);
    Test.TestEqual(TEXT("Size thumb follows the class default"), Slider.GetValue(), 53.f);
    Test.TestFalse(TEXT("Reading size preserves inheritance"), Options.GetSizeOverride().IsSet());
    const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(120.f, 20.f), FSlateLayoutTransform());
    const FVector2f Point(60.f, 10.f);
    Slider.OnMouseButtonDown(Geometry, FPointerEvent(0, Point, Point, {}, EKeys::LeftMouseButton, 0, {}));
    Test.TestTrue(TEXT("Click on resting thumb selects an explicit size"), Options.GetSizeOverride() == 53);
    Options.Reset();
}

bool FMazeToolbarTest::RunTest(const FString& Parameters)
{
    FMazeLaunchOptions& Options = FMazeLaunchOptions::EditorOptions();
    TGuardValue<FMazeLaunchOptions> RestoreOptions(Options, FMazeLaunchOptions{});
    UToolMenu* Toolbar = UToolMenus::Get()->GenerateMenu("LevelEditor.LevelEditorToolBar.PlayToolBar", {});
    const FToolMenuSection* Play = Toolbar->FindSection("Play");
    const FToolMenuEntry* Entry = Play ? Play->FindEntry("MazeParameters") : nullptr;
    if (!TestNotNull(TEXT("Maze controls on the Play toolbar"), Entry))
    {
        return false;
    }

    const TSharedRef<SWidget> Controls = Entry->MakeCustomWidget.Execute({}, {});
    TArray<SWidget*> Sliders;
    ISlateEditableTextWidget* SeedField = nullptr;
    TFunction<void(SWidget&)> FindControls = [&](SWidget& Widget)
    {
        if (Widget.GetType() == "SSlider")
        {
            Sliders.Add(&Widget);
        }
        else if (Widget.GetType() == "SEditableText" && Sliders.Num() == 2)
        {
            SeedField = static_cast<SEditableText*>(&Widget);
        }
        Widget.GetChildren()->ForEachWidget(FindControls);
    };
    FindControls(Controls.Get());
    if (!TestEqual(TEXT("Size and seed sliders"), Sliders.Num(), 2) ||
        !TestNotNull(TEXT("Seed field"), SeedField))
    {
        return false;
    }

    CheckProjectMode(*this, *static_cast<SSlider*>(Sliders[0]), Controls.Get());
    CheckSizeSlider(*this, *static_cast<SSlider*>(Sliders[0]), Controls.Get(), Options);
    CheckSeedCommits(*this, *SeedField, Options);

    const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(120.f, 20.f), FSlateLayoutTransform());
    const TFunction<void(float)> ClickBoth = [&](float X)
    {
        Controls->SlatePrepass(1.f);
        const FVector2f Point(X, 10.f);
        for (SWidget* Slider : Sliders)
        {
            Slider->OnMouseButtonDown(Geometry, FPointerEvent(0, Point, Point, {}, EKeys::LeftMouseButton, 0, {}));
        }
    };
    ClickBoth(60.f);
    TestTrue(TEXT("Center selects explicit zero from random"), Options.GetSeed() == 0);
    ClickBoth(0.f);
    TestTrue(TEXT("Minimum values"), Options.GetSizeOverride() == 5 && Options.GetSeed() == MIN_int32);
    ClickBoth(120.f);
    TestTrue(TEXT("Maximum values"), Options.GetSizeOverride() == 101 && Options.GetSeed() == MAX_int32);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazePIETest, "MazeExplorer.Boot.PIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMazePIETest::RunTest(const FString& Parameters)
{
    const FMazeLaunchOptions Overrides = FMazeLaunchOptions::EditorOptions();
    for (int32 Session = 0; Session < 2; ++Session)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] {
            return GEditor->PlayWorld && GEditor->PlayWorld->GetTimeSeconds() > 0.5;
        }, [this] { AddError(TEXT("PIE did not start")); return true; }, 30.f));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Overrides] {
            MazeTests::CheckMazeWorld(*this, GEditor->PlayWorld, /*bCompleteMaze=*/true, Overrides);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !GEditor->PlayWorld; },
            [this] { AddError(TEXT("PIE did not end")); return true; }, 30.f));
    }
    return true;
}

#endif
