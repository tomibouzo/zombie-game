#include "UI/Pause/SPauseMenu.h"
#include "UI/Pause/SItemSpawner.h"
#include "Core/Characters/prototype3Character.h"
#include "Core/Lighting/NightLightingSettings.h"
#include "Core/Lighting/NightLightingSubsystem.h"
#include "Core/Settings/PrototypeDebugSettings.h"
#include "Core/Settings/PrototypeDisplaySettings.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

namespace
{
const FSlateFontInfo Body = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 16);
const FSlateFontInfo Heading = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 25);
const FSlateFontInfo Subheading = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 18);
const FSlateFontInfo Small = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13);
const FLinearColor Accent(.16f, .32f, .42f);
constexpr double HighlightSeconds = 2.5;
const TCHAR* CategoryNames[] = { TEXT("Controls"), TEXT("Sound"), TEXT("Graphics"), TEXT("Debug") };
const TCHAR* SectionNames[] = { TEXT("Movement"), TEXT("Item actions"), TEXT("Inventory"), TEXT("Gameplay"), TEXT("Building") };
static_assert(UE_ARRAY_COUNT(SectionNames) == static_cast<int32>(EControlSection::Count));
TSharedRef<SWidget> Description(const FString& Text)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(Body).AutoWrapText(true);
}
/** Checkbox for a saved Debug choice that the HUD reads directly. */
TSharedRef<SWidget> DebugDisplayToggle(const FString& Label, bool UPrototypeDebugSettings::* Choice)
{
	return SNew(SCheckBox)
		.IsChecked_Lambda([Choice] { return GetDefault<UPrototypeDebugSettings>()->*Choice ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([Choice](ECheckBoxState State)
		{
			auto* Settings = GetMutableDefault<UPrototypeDebugSettings>();
			Settings->*Choice = State == ECheckBoxState::Checked;
			Settings->SaveConfig();
		})
		[Description(Label)];
}
/** A dark figure against a moonlit wall, dimmed and brightened like the game picture. */
TSharedRef<SWidget> BrightnessSample(float WallLight, const FString& Caption)
{
	auto Lit = [](float Light)
	{
		return TAttribute<FSlateColor>::CreateLambda([Light]
		{
			const float Range = GetDefault<UNightLightingSettings>()->PlayerBrightnessRange;
			const float Shown = Light * FMath::Pow(2.f, GetDefault<UPrototypeDisplaySettings>()->ExposureOffset(Range));
			return FSlateColor(FLinearColor(Shown * .5f, Shown * .66f, Shown));
		});
	};
	static const FSlateRoundedBoxBrush Shape(FLinearColor::White, 16.f);
	const TSharedRef<SOverlay> Picture = SNew(SOverlay)
		+SOverlay::Slot()[SNew(SImage).Image(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).ColorAndOpacity(Lit(WallLight))];
	// Head, body, then one hanging and one raised arm, in a 270 x 200 frame.
	for (const FSlateRect& Part : { FSlateRect(118, 30, 152, 70), FSlateRect(98, 66, 170, 200), FSlateRect(80, 74, 112, 176), FSlateRect(156, 74, 232, 106) })
		Picture->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(Part.Left, Part.Top, 0, 0)
			[SNew(SBox).WidthOverride(Part.Right - Part.Left).HeightOverride(Part.Bottom - Part.Top)
				[SNew(SImage).Image(&Shape).ColorAndOpacity(Lit(.0008f))]];
	return SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight()[SNew(SBox).WidthOverride(270).HeightOverride(200)[Picture]]
		+SVerticalBox::Slot().AutoHeight().Padding(0, 6)[SNew(STextBlock).Text(FText::FromString(Caption)).Font(Small).Justification(ETextJustify::Center)];
}
}

void SPauseMenu::Construct(const FArguments& Args)
{
	AppliedControls = Args._Controls ? Args._Controls : GetMutableDefault<UInventoryInputSettings>();
	Controls.Reset(DuplicateObject<UInventoryInputSettings>(AppliedControls.Get(), GetTransientPackage()));
	ItemUse = Args._ItemUse; bSaveControls = Args._SaveControls;
	DebugPlayer = Args._DebugPlayer;
	OnResume = Args._OnResume; OnExitGame = Args._OnExitGame; OnExitDesktop = Args._OnExitDesktop;
	OnControlsChanged = Args._OnControlsChanged;
	auto Button = [](const FString& Text, FOnClicked Click)
	{
		return SNew(SButton).ContentPadding(FMargin(14, 10)).OnClicked(Click)
			[SNew(STextBlock).Text(FText::FromString(Text)).Font(Body)];
	};
	TSharedRef<SVerticalBox> Pause = SNew(SVerticalBox);
	Pause->AddSlot().AutoHeight().Padding(0, 0, 0, 20)[SNew(STextBlock).Text(FText::FromString(TEXT("PAUSED"))).Font(Heading)];
	Pause->AddSlot().AutoHeight().Padding(0, 5)[Button(TEXT("Resume"), FOnClicked::CreateLambda([this]() { OnResume.ExecuteIfBound(); return FReply::Handled(); }))];
	Pause->AddSlot().AutoHeight().Padding(0, 5)[Button(TEXT("Options"), FOnClicked::CreateLambda([this]() { ShowOptions(); return FReply::Handled(); }))];
	const auto ExitGame = Button(TEXT("Exit Game"), FOnClicked::CreateLambda([this]() { OnExitGame.ExecuteIfBound(); return FReply::Handled(); }));
	ExitGame->SetEnabled(Args._CanExitGame);
	Pause->AddSlot().AutoHeight().Padding(0, 5)[ExitGame];
	const auto ExitDesktop = Button(TEXT("Exit to Desktop"), FOnClicked::CreateLambda([this]() { OnExitDesktop.ExecuteIfBound(); return FReply::Handled(); }));
	ExitDesktop->SetEnabled(Args._CanExitDesktop);
	Pause->AddSlot().AutoHeight().Padding(0, 5)[ExitDesktop];
	TSharedRef<SVerticalBox> Navigation = SNew(SVerticalBox);
	for (int32 I = 0; I < UE_ARRAY_COUNT(CategoryNames); ++I)
		Navigation->AddSlot().AutoHeight().Padding(0, 4)[Button(CategoryNames[I], FOnClicked::CreateLambda([this, I]() { ShowCategory(static_cast<EOptionsCategory>(I)); return FReply::Handled(); }))];
	TSharedRef<SScrollBox> Tabs = SNew(SScrollBox).Orientation(Orient_Horizontal).ScrollBarAlwaysVisible(true);
	for (int32 I : { 0, 1, 3, 2, 4 })
		// Five tabs must fit the 884-unit page without scrolling: 5 x (168 + 6) = 870.
		Tabs->AddSlot().Padding(0, 0, 6, 8)[SNew(SBox).WidthOverride(168)
			[Button(SectionNames[I], FOnClicked::CreateLambda([this, I]() { ShowInventorySection(I); return FReply::Handled(); }))]];
	InventorySections = SNew(SWidgetSwitcher);
	for (int32 I = 0; I < static_cast<int32>(EControlSection::Count); ++I)
	{
		const auto Group = static_cast<EControlSection>(I);
		TSharedRef<SScrollBox> Page = SNew(SScrollBox);
		SectionPages.Add(Page);
		const TCHAR* Help[] = {
			TEXT("During gameplay. Run, sprint and crouch use tap to toggle or hold until release. Space is reserved."),
			TEXT("During gameplay. Item contracts determine primary/secondary actions. Bandage shortcut: tap takes into hands; hold uses; release stops unfinished use. Stow also works in inventory."),
			TEXT("While inventory is open. Double-activate Select / drag / place item to take/stow without closing inventory. Storage placement is manual. Opening keys are in Gameplay. Esc always closes the interface."),
			TEXT("Open pockets or backpack from gameplay. The same key closes its interface. In backpack view, Next pocket is a separate Inventory action. Esc is fixed: close an interface or open Pause."),
			TEXT("Inside a build area. These keys apply only while build mode is open, except Build menu, which opens it.") };
		Page->AddSlot().Padding(0, 12, 0, 16)[Description(Help[I])];
		if (Group == EControlSection::Inventory)
		{
			using A = EInventoryControl;
			auto Rows = [&](const TCHAR* Title, std::initializer_list<A> Actions)
			{
				Page->AddSlot().Padding(0, 18, 0, 8)[SNew(STextBlock).Text(FText::FromString(Title)).Font(Subheading)];
				for (auto Action : Actions) Page->AddSlot().Padding(0,3)[MakeControlRow(Action)];
			};
			Rows(TEXT("Backpack open"), { A::CyclePocket });
			Rows(TEXT("Pockets or backpack open — item handling"), { A::Grab });
			const FString GrabLabel = TEXT("Click to grab / click to place (off: hold to drag)");
			const FString GrabHelp = TEXT("On: click to grab an item, then click again to place it. Off: hold to drag and release to place. Double press takes or stows an item in either mode.");
			Page->AddSlot().Padding(0, 6)[Findable(SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return Controls->bToggleGrab ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Controls->bToggleGrab = State == ECheckBoxState::Checked; ControlsEdited(); })
				.ToolTipText(FText::FromString(GrabHelp))
				[Description(GrabLabel)], GrabLabel, EOptionsCategory::Controls, GrabHelp, I)];
			for (auto Action : { A::Cancel, A::Drop }) Page->AddSlot().Padding(0,3)[MakeControlRow(Action)];
			Rows(TEXT("Item rotation"), {});
			const FText RotationHelp = FText::FromString(TEXT("Set how quickly items rotate. Unbind Increase and Decrease item rotation speed to keep this value fixed."));
			Page->AddSlot().Padding(0, 4, 0, 0)[Findable(SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)[SNew(STextBlock).Text(FText::FromString(TEXT("Item rotation speed"))).Font(Body).ToolTipText(RotationHelp)]
				+SVerticalBox::Slot().AutoHeight()[SNew(SSpinBox<float>).MinValue(15.f).MaxValue(360.f).Delta(15.f).ToolTipText(RotationHelp)
				.Value_Lambda([this]() { return Controls->TurnSpeed; })
				.OnValueChanged_Lambda([this](float Value) { Controls->SetTurnSpeed(Value); ControlsEdited(); })],
				TEXT("Item rotation speed"), EOptionsCategory::Controls, RotationHelp.ToString(), I)];
			for (auto Action : { A::RotateWithMouse, A::TurnLeft, A::TurnRight, A::FasterRotation, A::SlowerRotation })
				Page->AddSlot().Padding(0,3)[MakeControlRow(Action)];
			Rows(TEXT("Over the floor list, with no item being manipulated"), { A::ScrollFloorUp, A::ScrollFloorDown });
		}
		else for (int32 J = 0; J < static_cast<int32>(EInventoryControl::Count); ++J)
		{
			const auto Action = static_cast<EInventoryControl>(J);
			if (UInventoryInputSettings::IsBindable(Action) && UInventoryInputSettings::Section(Action) == Group)
			{
				Page->AddSlot().Padding(0, 3)[MakeControlRow(Action)];
				if (Action == EInventoryControl::PickUpWorld)
				{
					const FString ReplaceLabel = TEXT("Allow item replace when picking up objects");
					const FString ReplaceHelp = TEXT("Allow ground pickup to drop your held item when it cannot be stowed. When off, pickup is blocked in that situation. Items that can be stowed are replaced normally.");
					Page->AddSlot().Padding(0, 6)[Findable(SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return Controls->bAllowItemReplace ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Controls->bAllowItemReplace = State == ECheckBoxState::Checked; ControlsEdited(); })
						.ToolTipText(FText::FromString(ReplaceHelp))
						[Description(ReplaceLabel)], ReplaceLabel, EOptionsCategory::Controls, ReplaceHelp, I)];
				}
			}
		}
		if (Group == EControlSection::Movement)
		{
			Page->AddSlot().Padding(0, 14, 0, 0)[Findable(SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)[Description(TEXT("Mouse look sensitivity"))]
				+SVerticalBox::Slot().AutoHeight()[SNew(SSpinBox<float>).MinValue(.1f).MaxValue(5.f).Delta(.1f)
				.Value_Lambda([this]() { return Controls->LookSensitivity; })
				.OnValueChanged_Lambda([this](float Value) { Controls->LookSensitivity = Value; ControlsEdited(); })],
				TEXT("Mouse look sensitivity"), EOptionsCategory::Controls, TEXT("camera aim speed turn view"), I)];
		}
		InventorySections->AddSlot()[Page];
	}
	TSharedRef<SVerticalBox> ControlsPage = SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight()[Tabs]
		+SVerticalBox::Slot().FillHeight(1)[InventorySections.ToSharedRef()];
	const FString InvisibleHelp = TEXT("Zombies ignore your sight and footsteps, abandon pursuit and attacks, and cannot damage you. You remain visible on screen.");
	const FString HealthHelp = TEXT("A green bar above each zombie shows its remaining health.");
	const FString DetectionHelp = TEXT("A bar and label above each zombie show how aware it is of you. Yellow is suspicion, red means it has detected and sees you.");
	SAssignNew(DebugPage, SScrollBox)
		+SScrollBox::Slot().Padding(0,12)[Description(TEXT("Debug tools apply and save immediately. Your choices are restored when you start playing again."))]
		+SScrollBox::Slot().Padding(0,12)[Findable(SNew(SCheckBox)
			.IsEnabled_Lambda([this] { return DebugPlayer.IsValid(); })
			.IsChecked_Lambda([this] { return DebugPlayer.IsValid() && DebugPlayer->IsDebugInvisibleToZombies() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
			{
				if (!DebugPlayer.IsValid()) return;
				const bool bEnabled = State == ECheckBoxState::Checked;
				DebugPlayer->SetDebugInvisibleToZombies(bEnabled);
				auto* Settings = GetMutableDefault<UPrototypeDebugSettings>();
				Settings->bInvisibleToZombies = bEnabled;
				Settings->SaveConfig();
			})
			[Description(TEXT("Invisible to zombies"))], TEXT("Invisible to zombies"), EOptionsCategory::Debug, InvisibleHelp)]
		+SScrollBox::Slot()[Description(InvisibleHelp)]
		+SScrollBox::Slot().Padding(0,24,0,12)[Findable(DebugDisplayToggle(TEXT("Show zombie health bars"), &UPrototypeDebugSettings::bShowZombieHealth),
			TEXT("Show zombie health bars"), EOptionsCategory::Debug, HealthHelp)]
		+SScrollBox::Slot()[Description(HealthHelp)]
		+SScrollBox::Slot().Padding(0,24,0,12)[Findable(DebugDisplayToggle(TEXT("Show zombie detection level"), &UPrototypeDebugSettings::bShowZombieDetection),
			TEXT("Show zombie detection level"), EOptionsCategory::Debug, DetectionHelp)]
		+SScrollBox::Slot()[Description(DetectionHelp)];
#if !UE_BUILD_SHIPPING
	const FString DropHelp = TEXT("Lists every item in the game. Each click drops one on the floor in front of you, loaded and ready to pick up.");
	DebugPage->InsertSlot(1).Padding(0, 12)[Findable(SAssignNew(ItemSpawner, SItemSpawner).Player(Args._DebugPlayer),
		TEXT("Drop an item on the floor"), EOptionsCategory::Debug, DropHelp + TEXT(" spawn give gun weapon ammo magazine"))];
	DebugPage->InsertSlot(2).Padding(0, 0, 0, 12)[Description(DropHelp)];
#endif
	ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
		.BorderBackgroundColor(FLinearColor(.015f, .02f, .03f, 1.f)).Padding(24)
		[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
		[SNew(SBox).WidthOverride(1100).HeightOverride(760)
		[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor(.025f, .035f, .05f, 1.f)).Padding(24)
		[SAssignNew(Screens, SWidgetSwitcher)
			+SWidgetSwitcher::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)[SNew(SBox).WidthOverride(360)[Pause]]
			+SWidgetSwitcher::Slot()[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 15)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(TEXT("OPTIONS"))).Font(Heading)]
					+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[SNew(SBox).WidthOverride(420)
						[SAssignNew(SearchBox, SEditableTextBox).Font(Body).Padding(FMargin(12, 9))
							.HintText(FText::FromString(TEXT("Search all settings")))
							// Enter opens a setting, which moves the focus itself.
							.ClearKeyboardFocusOnCommit(false)
							.OnTextChanged_Lambda([this](const FText& Text) { UpdateSearch(Text.ToString()); })
							.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type How)
							{
								if (How != ETextCommit::OnEnter) return;
								if (const TArray<int32> Found = FindSettings(SearchText); !Found.IsEmpty()) OpenSetting(Found[0]);
							})]]
					+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Back"), FOnClicked::CreateLambda([this]() { HandleEscape(); return FReply::Handled(); }))]]
				+SVerticalBox::Slot().FillHeight(1)[SNew(SHorizontalBox)
					+SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 18, 0)[SNew(SBox).WidthOverride(150)[Navigation]]
					+SHorizontalBox::Slot().FillWidth(1)[SAssignNew(Pages, SWidgetSwitcher)
						+SWidgetSwitcher::Slot()[SAssignNew(Categories, SWidgetSwitcher)
						+SWidgetSwitcher::Slot()[ControlsPage]
						+SWidgetSwitcher::Slot()[Description(TEXT("Sound settings coming later."))]
						+SWidgetSwitcher::Slot()[MakeGraphicsPage()]
						+SWidgetSwitcher::Slot()[DebugPage.ToSharedRef()]]
						+SWidgetSwitcher::Slot()[SAssignNew(SearchResults, SScrollBox)]]]
				+SVerticalBox::Slot().AutoHeight().Padding(168, 12, 0, 8)[SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(Status); }).Font(Body).AutoWrapText(true)]
				+SVerticalBox::Slot().AutoHeight().Padding(168, 0)[SNew(SHorizontalBox)
					.Visibility_Lambda([this]() { return bConflictPending || bConfirmReset ? EVisibility::Visible : EVisibility::Collapsed; })
					+SHorizontalBox::Slot().AutoWidth()[SNew(SButton).ContentPadding(10)
						.OnClicked_Lambda([this]() { if (bConflictPending) AssignKey(PendingKey, true); else ResetControls(true); return FReply::Handled(); })
						[SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(bConflictPending ? TEXT("Replace") : TEXT("Reset everything")); }).Font(Body)]]
					+SHorizontalBox::Slot().AutoWidth().Padding(8, 0)[Button(TEXT("Cancel"), FOnClicked::CreateLambda([this]() { Rebinding = INDEX_NONE; bConflictPending = bConfirmReset = false; Status = TEXT("Cancelled."); return FReply::Handled(); }))]]
				+SVerticalBox::Slot().AutoHeight().Padding(168, 8, 0, 0)[SNew(SHorizontalBox)
					.Visibility_Lambda([this]() { return ActiveCategory == EOptionsCategory::Controls && !IsSearching() ? EVisibility::Visible : EVisibility::Collapsed; })
					+SHorizontalBox::Slot().FillWidth(1)[Description(TEXT("Select a binding. Del clears; Esc cancels."))]
					+SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Reset this section"), FOnClicked::CreateLambda([this]() { ResetControls(false); return FReply::Handled(); }))]
					+SHorizontalBox::Slot().AutoWidth().Padding(8, 0)[Button(TEXT("Reset all controls"), FOnClicked::CreateLambda([this]() { Rebinding = INDEX_NONE; bConflictPending = false; bConfirmReset = true; Status = TEXT("Restore all keys and control preferences?"); return FReply::Handled(); }))]]
				+SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 8)
				[SNew(SButton).ContentPadding(FMargin(14, 10))
					.IsEnabled_Lambda([this]() { return HasUnsavedChanges() && !IsCapturing() && !bConfirmReset; })
					.OnClicked_Lambda([this]() { ApplyControls(); return FReply::Handled(); })
					[SNew(STextBlock).Text(FText::FromString(TEXT("Apply changes"))).Font(Body)]]
			]
			+SWidgetSwitcher::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
					[SNew(STextBlock).Text(FText::FromString(TEXT("Unsaved changes"))).Font(Heading)]
				+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 20)
					[Description(TEXT("Save your changes before leaving Options?"))]
				+SVerticalBox::Slot().AutoHeight().Padding(0, 4)
					[Button(TEXT("Cancel"), FOnClicked::CreateLambda([this]() { CancelExit(); return FReply::Handled(); }))]
				+SVerticalBox::Slot().AutoHeight().Padding(0, 4)
					[Button(TEXT("Cancel and exit"), FOnClicked::CreateLambda([this]() { Controls->CopySettingsFrom(*AppliedControls.Get()); FinishOptions(); return FReply::Handled(); }))]
				+SVerticalBox::Slot().AutoHeight().Padding(0, 4)
					[Button(TEXT("Save and exit"), FOnClicked::CreateLambda([this]() { ApplyControls(); FinishOptions(); return FReply::Handled(); }))]
			]]]]]];
}

TSharedRef<SWidget> SPauseMenu::MakeGraphicsPage()
{
	const FString Help = TEXT("Raise or lower it until the figure on the left is hard to make out and the one on the right is clear. Saved immediately. The night is meant to be dark.");
	auto Save = [] { GetMutableDefault<UPrototypeDisplaySettings>()->SaveConfig(); };
	auto Show = [](int32 Value)
	{
		GetMutableDefault<UPrototypeDisplaySettings>()->Brightness = FMath::Clamp(Value, 0, UPrototypeDisplaySettings::MaxBrightness);
		UNightLightingSubsystem::RefreshBrightness();
	};
	return SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 8)[SNew(STextBlock).Text(FText::FromString(TEXT("Brightness"))).Font(Subheading)]
		+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)[Description(Help)]
		+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 12)[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[BrightnessSample(.006f, TEXT("Hard to make out"))]
			+SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[BrightnessSample(.016f, TEXT("Visible"))]
			+SHorizontalBox::Slot().AutoWidth()[BrightnessSample(.07f, TEXT("Clear"))]]
		+SVerticalBox::Slot().AutoHeight()[Findable(SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(SSpinBox<int32>).Font(Body)
				.MinValue(0).MaxValue(UPrototypeDisplaySettings::MaxBrightness)
				.Value_Lambda([] { return GetDefault<UPrototypeDisplaySettings>()->Brightness; })
				.OnValueChanged_Lambda(Show)
				.OnEndSliderMovement_Lambda([Show, Save](int32 Value) { Show(Value); Save(); })
				.OnValueCommitted_Lambda([Show, Save](int32 Value, ETextCommit::Type) { Show(Value); Save(); })]
			+SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)[SNew(SButton).ContentPadding(FMargin(14, 10))
				.OnClicked_Lambda([Show, Save] { Show(UPrototypeDisplaySettings::DefaultBrightness); Save(); return FReply::Handled(); })
				[SNew(STextBlock).Text(FText::FromString(TEXT("Reset brightness"))).Font(Body)]],
			TEXT("Brightness"), EOptionsCategory::Graphics, TEXT("gamma exposure dark darkness light picture screen display night"))];
}
TSharedRef<SWidget> SPauseMenu::Findable(const TSharedRef<SWidget>& Setting, const FString& Label, EOptionsCategory Category, const FString& Keywords, int32 Section)
{
	const int32 Index = SearchEntries.AddDefaulted();
	const TSharedRef<SWidget> Widget = SNew(SBorder).Padding(0)
		.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")))
		.BorderBackgroundColor_Lambda([this, Index]
		{
			const double Age = FPlatformTime::Seconds() - HighlightStart;
			const bool bShown = HighlightedEntry == Index && Age < HighlightSeconds;
			return FSlateColor(Accent.CopyWithNewOpacity(bShown ? .7f * (1.f - static_cast<float>(Age / HighlightSeconds)) : 0.f));
		})
		[Setting];
	FSettingSearchEntry& Entry = SearchEntries[Index];
	Entry.Label = Label; Entry.Keywords = Keywords; Entry.Category = Category; Entry.Section = Section; Entry.Widget = Widget;
	Entry.Place = CategoryNames[static_cast<int32>(Category)];
	if (Section != INDEX_NONE) Entry.Place += FString(TEXT(" > ")) + SectionNames[Section];
	return Widget;
}
TArray<int32> SPauseMenu::FindSettings(const FString& Text) const
{
	TArray<FString> Words;
	Text.ParseIntoArrayWS(Words);
	const FString Query = FString::Join(Words, TEXT(" "));
	// Names rank above matches in the tab name or description.
	TArray<TPair<int32, int32>> Ranked;
	for (int32 I = 0; I < SearchEntries.Num() && !Words.IsEmpty(); ++I)
	{
		const auto& Entry = SearchEntries[I];
		const FString Everything = Entry.Label + TEXT("\n") + Entry.Place + TEXT("\n") + Entry.Keywords;
		auto All = [&Words](const FString& In) { return !Words.ContainsByPredicate([&In](const FString& Word) { return !In.Contains(Word); }); };
		if (!All(Everything)) continue;
		const int32 Rank = Entry.Label.StartsWith(Query) ? 0 : Entry.Label.Contains(Query) ? 1 : All(Entry.Label) ? 2 : 3;
		Ranked.Emplace(Rank, I);
	}
	Ranked.StableSort([](const auto& L, const auto& R) { return L.Key < R.Key; });
	TArray<int32> Result;
	for (const auto& Found : Ranked) Result.Add(Found.Value);
	return Result;
}
void SPauseMenu::Search(const FString& Text)
{
	SearchBox->SetText(FText::FromString(Text));
	UpdateSearch(Text);
}
void SPauseMenu::UpdateSearch(const FString& Text)
{
	const FString Trimmed = Text.TrimStartAndEnd();
	if (Trimmed == SearchText) return;
	SearchText = Trimmed;
	Pages->SetActiveWidgetIndex(IsSearching() ? 1 : 0);
	if (!IsSearching()) return;
	Rebinding = INDEX_NONE; bConflictPending = bConfirmReset = false; Status.Empty();
	SearchResults->ClearChildren();
	SearchResults->ScrollToStart();
	const TArray<int32> Found = FindSettings(SearchText);
	SearchResults->AddSlot().Padding(0, 12, 0, 8)[Description(Found.IsEmpty()
		? FString::Printf(TEXT("No settings match \"%s\"."), *SearchText) : TEXT("Select a setting to go to it. Enter opens the first."))];
	for (int32 Index : Found)
		SearchResults->AddSlot().Padding(0, 3)[SNew(SButton).ContentPadding(FMargin(14, 8))
			.OnClicked_Lambda([this, Index] { OpenSetting(Index); return FReply::Handled(); })
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(SearchEntries[Index].Label)).Font(Body)]
				+SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)[SNew(STextBlock).Text(FText::FromString(SearchEntries[Index].Place)).Font(Small)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())]]];
}
void SPauseMenu::OpenSetting(int32 Index)
{
	if (!SearchEntries.IsValidIndex(Index)) return;
	const FSettingSearchEntry& Entry = SearchEntries[Index];
	ShowCategory(Entry.Category);
	if (Entry.Section != INDEX_NONE)
	{
		ShowInventorySection(Entry.Section);
		SectionPages[Entry.Section]->ScrollDescendantIntoView(Entry.Widget.Pin(), false, EDescendantScrollDestination::Center);
	}
	else if (Entry.Category == EOptionsCategory::Debug) DebugPage->ScrollDescendantIntoView(Entry.Widget.Pin(), false, EDescendantScrollDestination::IntoView);
	HighlightedEntry = Index; HighlightStart = FPlatformTime::Seconds();
}

TSharedRef<SWidget> SPauseMenu::MakeControlRow(EInventoryControl Action, const FString& OverrideLabel, const FString& Detail)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	Row->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Description(OverrideLabel.IsEmpty() ? UInventoryInputSettings::Label(Action) : OverrideLabel)];
	const FString Help = UInventoryInputSettings::HoverDescription(Action);
	const TSharedRef<SWidget> FindableRow = Findable(Row, OverrideLabel.IsEmpty() ? UInventoryInputSettings::Label(Action) : OverrideLabel,
		EOptionsCategory::Controls, Help + TEXT(" key binding"), static_cast<int32>(UInventoryInputSettings::Section(Action)));
	if (!Help.IsEmpty()) Row->SetToolTipText(FText::FromString(Help));
	if (!UInventoryInputSettings::IsBindable(Action))
	{
		Row->AddSlot().AutoWidth().Padding(4,0)[SNew(SBox).WidthOverride(180).MinDesiredHeight(44)
			[SNew(STextBlock).Text(FText::FromString(Controls->KeyLabel(Action))).Font(Body).Justification(ETextJustify::Center)]];
		return FindableRow;
	}
	for (int32 Slot = 0; Slot < 2; ++Slot)
		Row->AddSlot().AutoWidth().Padding(4, 0)[SNew(SBox).WidthOverride(180).MinDesiredHeight(44)
			[SNew(SButton).ContentPadding(FMargin(12, 9)).HAlign(HAlign_Center)
				.ToolTipText_Lambda([this, Action, Slot]()
				{
					const FKey Key = Controls->GetKey(Action, Slot);
					FString Text = Key.IsValid() ? Key.GetDisplayName().ToString() : TEXT("Unbound");
					const FString Help = UInventoryInputSettings::HoverDescription(Action);
					if (!Help.IsEmpty()) Text += TEXT("\n\n") + Help;
					return FText::FromString(Text);
				})
				.ButtonColorAndOpacity_Lambda([this, Action, Slot]() { return Rebinding == static_cast<int32>(Action) && RebindingSlot == Slot ? Accent : FLinearColor(.13f, .16f, .2f); })
				.OnClicked_Lambda([this, Action, Slot]() { Rebinding = static_cast<int32>(Action); RebindingSlot = Slot; bConflictPending = bConfirmReset = false; Status = TEXT("Press a replacement key. Delete clears; Escape cancels."); return FReply::Handled().SetUserFocus(SharedThis(this)); })
				[SNew(SScaleBox).Stretch(EStretch::ScaleToFit).StretchDirection(EStretchDirection::DownOnly)
				[SNew(STextBlock).Font(Body).Text_Lambda([this, Action, Slot]()
				{
					return FText::FromString(UInventoryInputSettings::ShortKeyLabel(Controls->GetKey(Action, Slot)));
				})]]]];
	return FindableRow;
}
bool SPauseMenu::HasUnsavedChanges() const
{
	return Controls.IsValid() && AppliedControls.IsValid() && !Controls->HasSameSettings(*AppliedControls.Get());
}
void SPauseMenu::ControlsEdited()
{
	Status = HasUnsavedChanges() ? TEXT("Unapplied changes.") : TEXT("No pending changes.");
}
void SPauseMenu::ApplyControls()
{
	if (!HasUnsavedChanges()) return;
	AppliedControls->CopySettingsFrom(*Controls.Get());
	if (bSaveControls) AppliedControls->SaveConfig();
	OnControlsChanged.ExecuteIfBound();
	Status = TEXT("Changes applied.");
}
void SPauseMenu::FinishOptions()
{
	bOptionsOpen = bConfirmExit = bConflictPending = bConfirmReset = false;
	Rebinding = INDEX_NONE;
	Screens->SetActiveWidgetIndex(0);
	FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
}
void SPauseMenu::CancelExit()
{
	bConfirmExit = false;
	Screens->SetActiveWidgetIndex(1);
	FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
}
void SPauseMenu::AssignKey(FKey Key, bool bReplace)
{
	if (!IsCapturing() || !Controls.IsValid()) return;
	if (Key == EKeys::Delete) Key = EKeys::Invalid;
	if (Controls->AssignKey(static_cast<EInventoryControl>(Rebinding), RebindingSlot, Key, bReplace, Status))
	{
		Rebinding = INDEX_NONE; bConflictPending = false; ControlsEdited(); Status = TEXT("Key updated. Apply to save.");
	}
	else
	{
		PendingKey = Key;
		bConflictPending = UInventoryInputSettings::Supports(static_cast<EInventoryControl>(Rebinding), Key)
			&& !Controls->Conflicts(static_cast<EInventoryControl>(Rebinding), Key).IsEmpty();
	}
}
void SPauseMenu::ResetControls(bool bAll)
{
	Rebinding = INDEX_NONE; bConflictPending = bConfirmReset = false;
	bool bComplete = true;
	if (bAll) Controls->ResetDefaults(); else bComplete = Controls->ResetSection(static_cast<EControlSection>(ActiveSection));
	ControlsEdited(); Status = bComplete ? TEXT("Defaults restored in draft. Apply to save.") : TEXT("Section reset. Keys used in another section were left unbound.");
}
void SPauseMenu::ShowOptions() { bOptionsOpen = true; Screens->SetActiveWidgetIndex(1); ShowCategory(EOptionsCategory::Controls); }
void SPauseMenu::ShowCategory(EOptionsCategory Category)
{
	Rebinding = INDEX_NONE; bConflictPending = bConfirmReset = false; Status.Empty(); ActiveCategory = Category; Search(FString());
	Categories->SetActiveWidgetIndex(static_cast<int32>(Category)); FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
}
void SPauseMenu::ShowInventorySection(int32 Section)
{
	if (Section < 0 || Section >= static_cast<int32>(EControlSection::Count)) return;
	Rebinding = INDEX_NONE; bConflictPending = bConfirmReset = false; Status.Empty(); ActiveSection = Section; Search(FString());
	InventorySections->SetActiveWidgetIndex(Section); FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
}
void SPauseMenu::HandleEscape()
{
	if (IsCapturing() || bConfirmReset) { Rebinding = INDEX_NONE; bConflictPending = bConfirmReset = false; Status = TEXT("Cancelled."); }
	else if (bConfirmExit) CancelExit();
	else if (IsSearching()) Search(FString());
	// Only from the keyboard: the Back button leaves Options even with the list open.
	else if (ItemSpawner && ItemSpawner->IsOpen() && ItemSpawner->HasFocusedDescendants()) ItemSpawner->SetOpen(false);
	else if (bOptionsOpen)
	{
		if (HasUnsavedChanges()) { bConfirmExit = true; Screens->SetActiveWidgetIndex(2); }
		else FinishOptions();
	}
	else { OnResume.ExecuteIfBound(); return; }
	FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
}
FReply SPauseMenu::OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Event)
{
	if (Event.IsRepeat()) return IsCapturing() ? FReply::Handled() : FReply::Unhandled();
	if ((IsCapturing() && Event.GetKey() == EKeys::Escape) || (!IsCapturing() && Controls->Matches(EInventoryControl::Back, Event.GetKey()))) { HandleEscape(); return FReply::Handled(); }
	if (!IsCapturing()) return FReply::Unhandled();
	AssignKey(Event.GetKey()); return FReply::Handled();
}
FReply SPauseMenu::OnKeyDown(const FGeometry&, const FKeyEvent&) { return FReply::Handled(); }
FReply SPauseMenu::OnPreviewMouseButtonDown(const FGeometry&, const FPointerEvent& Event)
{
	if (bConflictPending)
	{
		// Typing in the search bar must not choose a key.
		if (SearchBox->IsHovered()) { Rebinding = INDEX_NONE; bConflictPending = false; Status = TEXT("Cancelled."); }
		return FReply::Unhandled();
	}
	if (IsCapturing()) { AssignKey(Event.GetEffectingButton()); return FReply::Handled(); }
	if (Controls->Matches(EInventoryControl::Back, Event.GetEffectingButton())) { HandleEscape(); return FReply::Handled(); }
	return FReply::Unhandled();
}
FReply SPauseMenu::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	if (!IsCapturing()) return FReply::Unhandled();
	AssignKey(Event.GetWheelDelta() > 0 ? EKeys::MouseScrollUp : EKeys::MouseScrollDown); return FReply::Handled();
}
