#include "Game/MazeGameMode.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/MazeWorldChecks.h"
#include "ToolMenus.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SSlider.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMazeToolbarTest, "MazeExplorer.Editor.PlayToolbar",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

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

    SeedField->OnTextCommitted(FText::GetEmpty(), ETextCommit::OnUserMovedFocus);
    TestFalse(TEXT("Leaving Default untouched preserves the Blueprint seed"), Options.HasSeedOverride());
    SeedField->OnTextCommitted(FText::FromString(TEXT("-42")), ETextCommit::OnUserMovedFocus);
    TestTrue(TEXT("Editing on focus loss selects a fixed seed"), Options.HasSeedOverride() && Options.GetSeed() == -42);
    SeedField->OnTextCommitted(FText::GetEmpty(), ETextCommit::OnUserMovedFocus);
    TestTrue(TEXT("Clearing a fixed seed selects random"), Options.HasSeedOverride() && !Options.GetSeed());
    Options.Reset();
    SeedField->OnTextCommitted(FText::GetEmpty(), ETextCommit::OnEnter);
    TestTrue(TEXT("Enter on an empty field explicitly selects random"), Options.HasSeedOverride() && !Options.GetSeed());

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
    for (int32 Session = 0; Session < 2; ++Session)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] {
            return GEditor->PlayWorld && GEditor->PlayWorld->GetTimeSeconds() > 0.5;
        }, [this] { AddError(TEXT("PIE did not start")); return true; }, 30.f));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this] {
            MazeTests::CheckMazeWorld(*this, GEditor->PlayWorld, /*bCompleteMaze=*/true);
            return true;
        }));
        ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([] { return !GEditor->PlayWorld; },
            [this] { AddError(TEXT("PIE did not end")); return true; }, 30.f));
    }
    return true;
}

#endif
