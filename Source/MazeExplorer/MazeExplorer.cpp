#include "Modules/ModuleManager.h"

#if WITH_EDITOR
#include "Game/MazeGameMode.h"
#include "ToolMenus.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MazePlayToolbar"

static void AddMazeControls(FToolMenuSection& Section)
{
    FMazeLaunchOptions& Options = FMazeLaunchOptions::EditorOptions();
    const TFunction<void(int32)> SetSize = [&Options](int32 Size)
    {
        Options.Size = FMath::Clamp(Size, FMazeLaunchOptions::MinSize, FMazeLaunchOptions::MaxSize);
        Options.bOverrideSize = true;
        Options.bInvalidSize = false;
    };
    const TSharedRef<SWidget> Controls =
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 5.f, 0.f)
        [
            SNew(STextBlock).Text(LOCTEXT("Size", "Maze Size"))
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(120.f)
            [
                SNew(SSlider)
                .ToolTipText(LOCTEXT("SizeTip", "Side length in cells for the next Play In Editor session."))
                .MinValue(FMazeLaunchOptions::MinSize)
                .MaxValue(FMazeLaunchOptions::MaxSize)
                .StepSize(1.f)
                .Value_Lambda([&Options] { return static_cast<float>(Options.Size); })
                .OnValueChanged_Lambda([SetSize](float Value) { SetSize(FMath::RoundToInt(Value)); })
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f)
        [
            SNew(SNumericEntryBox<int32>)
            .MinDesiredValueWidth(54.f)
            .UndeterminedString(LOCTEXT("ClassSize", "Default"))
            .MinValue(FMazeLaunchOptions::MinSize)
            .MaxValue(FMazeLaunchOptions::MaxSize)
            .Value_Lambda([&Options] {
                return Options.bOverrideSize ? TOptional<int32>(Options.Size) : TOptional<int32>();
            })
            .OnValueCommitted_Lambda([SetSize](int32 Size, ETextCommit::Type) { SetSize(Size); })
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.f, 0.f, 5.f, 0.f)
        [
            SNew(STextBlock).Text(LOCTEXT("Seed", "Seed"))
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(100.f)
            [
                SNew(SSlider)
                .ToolTipText(LOCTEXT("SeedSliderTip", "Drag to pick a seed or type an exact value."))
                .MinValue(static_cast<float>(FMazeLaunchOptions::MinSeed))
                .MaxValue(static_cast<float>(FMazeLaunchOptions::MaxSeed))
                .StepSize((static_cast<float>(FMazeLaunchOptions::MaxSeed) - FMazeLaunchOptions::MinSeed) / 100.f)
                .Value_Lambda([&Options] { return static_cast<float>(Options.Seed.Get(0)); })
                .OnMouseCaptureBegin_Lambda([&Options]
                {
                    // A click on the resting thumb selects zero even if the thumb doesn't move.
                    if (!Options.Seed)
                    {
                        Options.Seed = 0;
                        Options.bOverrideSeed = true;
                        Options.bInvalidSeed = false;
                    }
                })
                .OnValueChanged_Lambda([&Options](float Value)
                {
                    // The upper endpoint rounds up to 2^31 in Slate's float slider.
                    Options.Seed = static_cast<int32>(FMath::Clamp<int64>(FMath::RoundToInt64(Value),
                        FMazeLaunchOptions::MinSeed, FMazeLaunchOptions::MaxSeed));
                    Options.bOverrideSeed = true;
                    Options.bInvalidSeed = false;
                })
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f)
        [
            SNew(SBox).WidthOverride(106.f)
            [
                SNew(SEditableTextBox)
                .ToolTipText(LOCTEXT("SeedTip", "Replay a layout with the same size and seed. Clear for a new seed on each Play In Editor session."))
                .HintText_Lambda([&Options] {
                    return Options.bOverrideSeed ? LOCTEXT("Random", "Random") : LOCTEXT("ClassSeed", "Default");
                })
                .SelectAllTextWhenFocused(true)
                .RevertTextOnEscape(true)
                .Text_Lambda([&Options]
                {
                    return Options.Seed ? FText::FromString(FString::FromInt(*Options.Seed)) : FText::GetEmpty();
                })
                .OnVerifyTextChanged_Lambda([](const FText& Text, FText& Error)
                {
                    if (!Text.IsEmpty() && !FMazeLaunchOptions::ParseInteger(Text.ToString()))
                    {
                        Error = LOCTEXT("BadSeed", "Enter an integer from -2147483648 to 2147483647 or leave blank.");
                        return false;
                    }
                    return true;
                })
                .OnTextCommitted_Lambda([&Options](const FText& Text, ETextCommit::Type)
                {
                    Options.Seed = FMazeLaunchOptions::ParseInteger(Text.ToString());
                    Options.bOverrideSeed = true;
                    Options.bInvalidSeed = false;
                })
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f)
        [
            SNew(SButton)
            .Text(LOCTEXT("ResetMaze", "Use class defaults"))
            .OnClicked_Lambda([&Options]
            {
                Options = FMazeLaunchOptions{};
                return FReply::Handled();
            })
        ];
    Section.AddEntry(FToolMenuEntry::InitWidget("MazeParameters", Controls, LOCTEXT("Parameters", "Maze Parameters")));
}

#undef LOCTEXT_NAMESPACE
#endif

class FMazeExplorerModule : public FDefaultGameModuleImpl
{
#if WITH_EDITOR
    virtual void StartupModule() override
    {
        UToolMenus::RegisterStartupCallback(FSimpleDelegate::CreateRaw(this, &FMazeExplorerModule::RegisterToolbar));
    }

    void RegisterToolbar()
    {
        FToolMenuOwnerScoped Owner(this);
        UToolMenu* Toolbar = UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar.PlayToolBar");
        Toolbar->FindOrAddSection("Play").AddDynamicEntry("MazeControls",
            FNewToolMenuSectionDelegate::CreateStatic(&AddMazeControls));
    }

    virtual void ShutdownModule() override
    {
        UToolMenus::UnRegisterStartupCallback(this);
        UToolMenus::UnregisterOwner(this);
    }
#endif
};

IMPLEMENT_PRIMARY_GAME_MODULE(FMazeExplorerModule, MazeExplorer, "MazeExplorer");
