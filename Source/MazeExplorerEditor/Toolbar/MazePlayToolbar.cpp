#include "Toolbar/MazePlayToolbar.h"

#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "Game/MazeGameMode.h"
#include "ToolMenus.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MazePlayToolbar"

// Keep the project class loaded for the widget's lifetime. Read the current
// level override and class defaults directly so edits show up without a reload.
struct FMazeSizeSource
{
    TStrongObjectPtr<UClass> ProjectMode;

    void Refresh()
    {
        const FSoftClassPath Path(UGameMapsSettings::GetGlobalDefaultGameMode());
        ProjectMode.Reset(Path.IsValid() ? Path.TryLoadClass<AGameModeBase>() : nullptr);
    }

    void OnSettingsChanged(UObject* Object, FPropertyChangedEvent&)
    {
        if (Object == GetDefault<UGameMapsSettings>())
        {
            Refresh();
        }
    }

    void OnReplaced(const FCoreUObjectDelegates::FReplacementObjectMap& Replacements)
    {
        if (UObject* const* Replacement = Replacements.Find(ProjectMode.Get()))
        {
            ProjectMode.Reset(Cast<UClass>(*Replacement));
        }
    }

    int32 GetSize(const FMazeLaunchOptions& Options) const
    {
        if (const TOptional<int32> Override = Options.GetSizeOverride())
        {
            return *Override;
        }
        const UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
        const AWorldSettings* Settings = World ? World->GetWorldSettings() : nullptr;
        UClass* Mode = Settings ? Settings->DefaultGameMode.Get() : nullptr;
        if (!Mode)
        {
            Mode = ProjectMode.Get();
        }
        const AMazeGameMode* Defaults = Mode ? Cast<AMazeGameMode>(Mode->GetDefaultObject(false)) : nullptr;
        return Defaults ? Defaults->Generation.Resolve(Options).Size : FMazeLaunchOptions::DefaultSize;
    }
};

static TSharedRef<SWidget> CreateSizeControls(FMazeLaunchOptions& Options)
{
    const TSharedRef<FMazeSizeSource> Source = MakeShared<FMazeSizeSource>();
    Source->Refresh();
    FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(Source, &FMazeSizeSource::OnSettingsChanged);
    FCoreUObjectDelegates::OnObjectsReplaced.AddSP(Source, &FMazeSizeSource::OnReplaced);
    return SNew(SHorizontalBox)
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
                .Value_Lambda([&Options, Source] { return static_cast<float>(Source->GetSize(Options)); })
                .OnMouseCaptureBegin_Lambda([&Options, Source] { Options.SetSize(Source->GetSize(Options)); })
                .OnValueChanged_Lambda([&Options](float Value) { Options.SetSize(FMath::RoundToInt(Value)); })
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
                return Options.GetSizeOverride();
            })
            .OnValueCommitted_Lambda([&Options](int32 Size, ETextCommit::Type) { Options.SetSize(Size); })
        ];
}

static TSharedRef<SWidget> CreateSeedSlider(FMazeLaunchOptions& Options)
{
    return SNew(SBox).WidthOverride(100.f)
    [
        SNew(SSlider)
        .ToolTipText(LOCTEXT("SeedSliderTip", "Drag to pick a seed or type an exact value."))
        .MinValue(static_cast<float>(FMazeLaunchOptions::MinSeed))
        .MaxValue(static_cast<float>(FMazeLaunchOptions::MaxSeed))
        .StepSize((static_cast<float>(FMazeLaunchOptions::MaxSeed) - FMazeLaunchOptions::MinSeed) / 100.f)
        .Value_Lambda([&Options] { return static_cast<float>(Options.GetSeed().Get(0)); })
        .OnMouseCaptureBegin_Lambda([&Options]
        {
            // A click on the resting thumb selects zero even if the thumb doesn't move.
            if (!Options.GetSeed())
            {
                Options.SetSeed(0);
            }
        })
        .OnValueChanged_Lambda([&Options](float Value)
        {
            // The upper endpoint rounds up to 2^31 in Slate's float slider.
            Options.SetSeed(static_cast<int32>(FMath::Clamp<int64>(FMath::RoundToInt64(Value),
                FMazeLaunchOptions::MinSeed, FMazeLaunchOptions::MaxSeed)));
        })
    ];
}

static TSharedRef<SWidget> CreateSeedField(FMazeLaunchOptions& Options)
{
    return SNew(SBox).WidthOverride(106.f)
    [
        SNew(SEditableTextBox)
        .ToolTipText(LOCTEXT("SeedTip", "Replay a layout with the same size and seed. Clear for a new seed on each Play In Editor session."))
        .HintText_Lambda([&Options] {
            return Options.HasSeedOverride() ? LOCTEXT("Random", "Random") : LOCTEXT("ClassSeed", "Default");
        })
        .SelectAllTextWhenFocused(true)
        .RevertTextOnEscape(true)
        .Text_Lambda([&Options]
        {
            const TOptional<int32> Seed = Options.GetSeed();
            return Seed ? FText::FromString(FString::FromInt(*Seed)) : FText::GetEmpty();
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
        .OnTextCommitted_Lambda([&Options](const FText& Text, ETextCommit::Type Commit)
        {
            // Slate commits on focus loss even when the empty Default field was untouched.
            if (Text.IsEmpty() && !Options.GetSeed() && Commit != ETextCommit::OnEnter)
            {
                return;
            }
            Options.SetSeed(FMazeLaunchOptions::ParseInteger(Text.ToString()));
        })
    ];
}

static void AddMazeControls(FToolMenuSection& Section)
{
    FMazeLaunchOptions& Options = FMazeLaunchOptions::EditorOptions();
    const TSharedRef<SWidget> Controls =
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth()
        [
            CreateSizeControls(Options)
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.f, 0.f, 5.f, 0.f)
        [
            SNew(STextBlock).Text(LOCTEXT("Seed", "Seed"))
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [
            CreateSeedSlider(Options)
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f)
        [
            CreateSeedField(Options)
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f)
        [
            SNew(SButton)
            .Text(LOCTEXT("ResetMaze", "Use class defaults"))
            .OnClicked_Lambda([&Options]
            {
                Options.Reset();
                return FReply::Handled();
            })
        ];
    Section.AddEntry(FToolMenuEntry::InitWidget("MazeParameters", Controls, LOCTEXT("Parameters", "Maze Parameters")));
}

#undef LOCTEXT_NAMESPACE

void MazePlayToolbar::Register()
{
    UToolMenu* Toolbar = UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar.PlayToolBar");
    Toolbar->FindOrAddSection("Play").AddDynamicEntry("MazeControls",
        FNewToolMenuSectionDelegate::CreateStatic(&AddMazeControls));
}
