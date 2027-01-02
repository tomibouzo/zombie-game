#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "UI/Pause/SPauseMenu.h"
#include "Core/Lighting/NightLightingSettings.h"
#include "Core/Lighting/NightLightingSubsystem.h"
#include "Core/Settings/PrototypeDebugSettings.h"
#include "Core/Settings/PrototypeDisplaySettings.h"
#include "Engine/Engine.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Slate/WidgetRenderer.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Input/SCheckBox.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/STextBlock.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"

namespace
{
bool ContainsText(const TSharedRef<SWidget>& Widget, const FString& Text)
{
	if (Widget->GetType() == TEXT("STextBlock") && StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() == Text) return true;
	for (int32 I = 0; I < Widget->GetChildren()->Num(); ++I)
		if (ContainsText(Widget->GetChildren()->GetChildAt(I), Text)) return true;
	return false;
}
TSharedPtr<SButton> FindButton(const TSharedRef<SWidget>& Widget, const FString& Text)
{
	if (Widget->GetVisibility() == EVisibility::Collapsed) return nullptr;
	if (Widget->GetType() == TEXT("SWidgetSwitcher"))
		return FindButton(StaticCastSharedRef<SWidgetSwitcher>(Widget)->GetActiveWidget().ToSharedRef(), Text);
	if (Widget->GetType() == TEXT("SButton") && ContainsText(Widget, Text)) return StaticCastSharedRef<SButton>(Widget);
	for (int32 I = 0; I < Widget->GetChildren()->Num(); ++I)
		if (const auto Button = FindButton(Widget->GetChildren()->GetChildAt(I), Text)) return Button;
	return nullptr;
}
TSharedPtr<SButton> Binding(const TSharedRef<SWidget>& Widget, EInventoryControl Action, int32 Slot, const UInventoryInputSettings* Settings)
{
	if (Widget->GetType() == TEXT("SHorizontalBox") && Widget->GetChildren()->Num() == 3
		&& ContainsText(Widget->GetChildren()->GetChildAt(0), UInventoryInputSettings::Label(Action)))
	{
		const FKey K = Settings->GetKey(Action, Slot);
		return FindButton(Widget->GetChildren()->GetChildAt(Slot + 1),
			UInventoryInputSettings::ShortKeyLabel(K));
	}
	for (int32 I = 0; I < Widget->GetChildren()->Num(); ++I)
		if (const auto Button = Binding(Widget->GetChildren()->GetChildAt(I), Action, Slot, Settings)) return Button;
	return nullptr;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPauseMenuControlsTest, "Prototype.Inventory.PauseMenuControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPauseMenuControlsTest::RunTest(const FString&)
{
	using A = EInventoryControl;
	TStrongObjectPtr<UInventoryInputSettings> Settings(NewObject<UInventoryInputSettings>());
	Settings->ResetDefaults();
	int32 ResumeCount = 0, ExitCount = 0, Changes = 0;
	const auto Menu = SNew(SPauseMenu).Controls(Settings.Get()).SaveControls(false)
		.CanExitGame(true).CanExitDesktop(false)
		.OnResume(FSimpleDelegate::CreateLambda([&]() { ++ResumeCount; }))
		.OnExitGame(FSimpleDelegate::CreateLambda([&]() { ++ExitCount; }))
		.OnControlsChanged(FSimpleDelegate::CreateLambda([&]() { ++Changes; }));
	const auto* Draft = Menu->GetEditingControls();
	auto Click = [&](const FString& Label)
	{
		const auto Button = FindButton(Menu, Label);
		if (!TestTrue(*FString::Printf(TEXT("Button exists: %s"), *Label), Button.IsValid())) return;
		Button->SimulateClick();
	};
	auto Capture = [&](A Action, int32 Slot = 0)
	{
		const auto Button = Binding(Menu, Action, Slot, Draft);
		if (TestTrue(TEXT("Action has selectable key slot"), Button.IsValid())) Button->SimulateClick();
	};
	const FGeometry G = FGeometry::MakeRoot(FVector2D(1100,760), FSlateLayoutTransform());
	auto Key = [&](FKey K, bool Repeat = false) { Menu->OnPreviewKeyDown(G, FKeyEvent(K,FModifierKeysState(),0,Repeat,0,0)); };
	const auto Desktop = FindButton(Menu, TEXT("Exit to Desktop"));
	TestTrue(TEXT("Desktop exit disabled in editor"), Desktop.IsValid() && !Desktop->IsEnabled());
	Click(TEXT("Exit Game")); TestEqual(TEXT("Exit invokes delegate"), ExitCount, 1);
	Click(TEXT("Options"));
	Click(TEXT("Sound")); TestTrue(TEXT("Sound placeholder clickable"), Menu->GetCategory() == EOptionsCategory::Sound);
	Click(TEXT("Graphics")); TestTrue(TEXT("Graphics placeholder clickable"), Menu->GetCategory() == EOptionsCategory::Graphics);
	Click(TEXT("Controls")); Click(TEXT("Movement"));
	TestTrue(TEXT("Movement includes run"), ContainsText(Menu, UInventoryInputSettings::Label(A::Run)));
	Capture(A::Run, 1); Key(EKeys::J);
	TestTrue(TEXT("Second binding assigned"), Draft->GetKey(A::Run,1) == EKeys::J);
	TestTrue(TEXT("First binding unchanged"), Draft->GetKey(A::Run) == EKeys::LeftShift);
	Capture(A::Run, 1); Key(EKeys::Delete);
	TestFalse(TEXT("Delete clears just selected slot"), Draft->GetKey(A::Run,1).IsValid());
	Click(TEXT("Gameplay")); Capture(A::Toggle); Key(EKeys::W);
	TestTrue(TEXT("Conflict waits without changing keys"), Draft->GetKey(A::Toggle) == EKeys::I && Draft->GetKey(A::MoveForward) == EKeys::W);
	Click(TEXT("Cancel"));
	TestFalse(TEXT("Cancel exits capture"), Menu->IsCapturing());
	Capture(A::Toggle); Key(EKeys::W); Click(TEXT("Replace"));
	TestTrue(TEXT("Explicit replace assigns key"), Draft->GetKey(A::Toggle) == EKeys::W);
	TestFalse(TEXT("Explicit replace clears overlapping slot"), Draft->GetKey(A::MoveForward).IsValid());
	Capture(A::Toggle); Key(EKeys::K);
	TestTrue(TEXT("Nonconflicting key applies immediately"), Draft->GetKey(A::Toggle) == EKeys::K);
	Capture(A::Toggle); Key(EKeys::Escape);
	TestTrue(TEXT("Escape cancels capture and keeps Options"), Menu->IsOptionsOpen() && !Menu->IsCapturing());
	TestTrue(TEXT("Escape preserves prior assignment"), Draft->GetKey(A::Toggle) == EKeys::K);
	Click(TEXT("Item actions")); Capture(A::Primary); Key(EKeys::J);
	TestTrue(TEXT("Primary action can use arbitrary free keyboard key"), Draft->GetKey(A::Primary) == EKeys::J);
	Capture(A::Secondary);
	Menu->OnPreviewMouseButtonDown(G,FPointerEvent(0,FVector2D::ZeroVector,FVector2D::ZeroVector,TSet<FKey>(),EKeys::ThumbMouseButton,0,FModifierKeysState()));
	TestTrue(TEXT("Mouse action can be rebound"), Draft->GetKey(A::Secondary) == EKeys::ThumbMouseButton);
	Capture(A::Bandage); Key(EKeys::Q);
	TestTrue(TEXT("Different contexts can reuse a key"), Draft->GetKey(A::Bandage) == EKeys::Q && Draft->GetKey(A::TurnLeft) == EKeys::Q);
	Click(TEXT("Reset all controls"));
	TestTrue(TEXT("Reset all awaits confirmation"), Draft->GetKey(A::Toggle) == EKeys::K);
	Click(TEXT("Cancel")); TestTrue(TEXT("Cancelled reset preserves key"), Draft->GetKey(A::Toggle) == EKeys::K);
	Click(TEXT("Reset all controls")); Click(TEXT("Reset everything"));
	TestTrue(TEXT("Confirmed reset restores defaults"), Draft->GetKey(A::Toggle) == EKeys::I && Draft->GetKey(A::Primary) == EKeys::LeftMouseButton);
		TestEqual(TEXT("Draft edits do not notify controller"), Changes, 0);
	TestFalse(TEXT("Reset to original values clears dirty state"), Menu->HasUnsavedChanges());
	Capture(A::Primary); Key(EKeys::J);
	TestTrue(TEXT("Live settings unchanged before Apply"), Settings->GetKey(A::Primary) == EKeys::LeftMouseButton);
	Click(TEXT("Apply changes"));
	TestTrue(TEXT("Apply commits draft"), Settings->GetKey(A::Primary) == EKeys::J && !Menu->HasUnsavedChanges());
	TestEqual(TEXT("Apply notifies once"), Changes, 1);
	Capture(A::Primary); Key(EKeys::K);
	Click(TEXT("Back"));
	TestTrue(TEXT("Dirty exit requires decision"), Menu->IsConfirmingExit());
	Click(TEXT("Cancel"));
	TestTrue(TEXT("Cancel retains draft and returns to Options"), Menu->IsOptionsOpen() && !Menu->IsConfirmingExit() && Draft->GetKey(A::Primary) == EKeys::K);
	Key(EKeys::Escape); Key(EKeys::Escape);
	TestTrue(TEXT("Escape dismisses unsaved prompt without discarding"), !Menu->IsConfirmingExit() && Menu->HasUnsavedChanges());
	Key(EKeys::Escape); Click(TEXT("Cancel and exit"));
	TestTrue(TEXT("Discard leaves applied settings unchanged"), !Menu->IsOptionsOpen() && Settings->GetKey(A::Primary) == EKeys::J && !Menu->HasUnsavedChanges());
	Menu->ShowOptions(); Click(TEXT("Item actions")); Capture(A::Primary); Key(EKeys::K);
	Click(TEXT("Sound")); Click(TEXT("Back")); Click(TEXT("Save and exit"));
	TestTrue(TEXT("Save and exit works from another category"), !Menu->IsOptionsOpen() && Settings->GetKey(A::Primary) == EKeys::K);
	TestEqual(TEXT("Discard never notifies, save does"), Changes, 2);
	Menu->ShowOptions();
	Key(EKeys::Escape); TestFalse(TEXT("Back returns to Pause"), Menu->IsOptionsOpen());
	Key(EKeys::Escape,true); TestEqual(TEXT("Repeat does not resume"), ResumeCount,0);
	Key(EKeys::Escape); TestEqual(TEXT("Next Back resumes"), ResumeCount,1);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPauseMenuDefaultSettingsTest, "Prototype.Inventory.PauseMenuDefaultSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPauseMenuDefaultSettingsTest::RunTest(const FString&)
{
	using FMenuArguments = SPauseMenu::FArguments;
	alignas(FMenuArguments) uint8 Storage[sizeof(FMenuArguments)];
	FMemory::Memset(Storage,0xcd,sizeof(Storage));
	auto* Args = new (Storage) FMenuArguments;
	const bool Safe = Args->_Controls == nullptr && Args->_ItemUse == nullptr;
	Args->~FMenuArguments();
	if (!TestTrue(TEXT("Omitted settings pointers initialize to null"),Safe)) return false;
	auto* Settings = GetMutableDefault<UInventoryInputSettings>();
	TStrongObjectPtr<UInventoryInputSettings> Previous(DuplicateObject<UInventoryInputSettings>(Settings,GetTransientPackage()));
	ON_SCOPE_EXIT
	{
		for (TFieldIterator<FProperty> P(Settings->GetClass()); P; ++P)
			if (P->HasAnyPropertyFlags(CPF_Config)) P->CopyCompleteValue_InContainer(Settings,Previous.Get());
	};
	Settings->ResetDefaults();
	FString Error;
	Settings->TrySetKey(EInventoryControl::Toggle,EKeys::K,Error);
	Settings->TurnSpeed = 210;
	for (int32 Open = 0; Open < 2; ++Open)
	{
		const auto Menu = SNew(SPauseMenu).SaveControls(false);
		Menu->ShowOptions(); Menu->ShowInventorySection(3);
		TestTrue(TEXT("Default-backed menu resolves saved binding"),Binding(Menu,EInventoryControl::Toggle,0,Settings).IsValid());
		const auto Reset = FindButton(Menu,TEXT("Reset this section"));
		if (!TestTrue(TEXT("Section reset exists"),Reset.IsValid())) return false;
		Reset->SimulateClick(); Reset->SimulateClick();
		TestTrue(TEXT("Repeated section reset restores defaults"),Menu->GetEditingControls()->GetKey(EInventoryControl::Toggle) == EKeys::I);
				TestTrue(TEXT("Draft reset leaves live key unchanged"),Settings->GetKey(EInventoryControl::Toggle) == EKeys::K);
		Menu->ShowInventorySection(2);
		Reset->SimulateClick();
		TestEqual(TEXT("Inventory reset restores draft rotation speed"),Menu->GetEditingControls()->TurnSpeed,120.f);
		TestEqual(TEXT("Live rotation speed unchanged"),Settings->TurnSpeed,210.f);
	}
	return true;
}
namespace
{
TSharedPtr<SCheckBox> FindCheckBox(const TSharedRef<SWidget>& Widget, const FString& Text)
{
	if (Widget->GetType() == TEXT("SCheckBox") && ContainsText(Widget, Text)) return StaticCastSharedRef<SCheckBox>(Widget);
	for (int32 I = 0; I < Widget->GetChildren()->Num(); ++I)
		if (const auto Found = FindCheckBox(Widget->GetChildren()->GetChildAt(I), Text)) return Found;
	return nullptr;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FZombieDisplayTogglesTest, "Prototype.Inventory.ZombieDisplayToggles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FZombieDisplayTogglesTest::RunTest(const FString&)
{
	auto* Debug = GetMutableDefault<UPrototypeDebugSettings>();
	const bool bHealth = Debug->bShowZombieHealth, bDetection = Debug->bShowZombieDetection, bInvisible = Debug->bInvisibleToZombies;
	ON_SCOPE_EXIT { Debug->bShowZombieHealth = bHealth; Debug->bShowZombieDetection = bDetection; Debug->SaveConfig(); };
	Debug->bShowZombieHealth = Debug->bShowZombieDetection = true;
	const auto Menu = SNew(SPauseMenu).SaveControls(false);
	Menu->ShowOptions(); Menu->ShowCategory(EOptionsCategory::Debug);
	const auto Health = FindCheckBox(Menu, TEXT("Show zombie health bars"));
	const auto Detection = FindCheckBox(Menu, TEXT("Show zombie detection level"));
	if (!TestTrue(TEXT("Debug page has both zombie display switches"), Health.IsValid() && Detection.IsValid())) return false;
	TestTrue(TEXT("Switches reflect the saved choices"), Health->IsChecked() && Detection->IsChecked());
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(1100, 760), FSlateLayoutTransform());
	const FKeyEvent Accept(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0);
	auto Press = [&](const TSharedPtr<SCheckBox>& Box) { Box->OnKeyDown(Geometry, Accept); Box->OnKeyUp(Geometry, Accept); };
	Press(Health);
	TestTrue(TEXT("Health switch changes only health bars"), !Debug->bShowZombieHealth && Debug->bShowZombieDetection);
	Press(Detection); Press(Health);
	TestTrue(TEXT("Detection switch changes only detection"), Debug->bShowZombieHealth && !Debug->bShowZombieDetection);
	Debug->bShowZombieHealth = false; Debug->bShowZombieDetection = true;
	Debug->ReloadConfig();
	TestTrue(TEXT("Choices reload from saved configuration"), Debug->bShowZombieHealth && !Debug->bShowZombieDetection);
	TestEqual(TEXT("Invisibility choice is untouched"), Debug->bInvisibleToZombies, bInvisible);
	TestFalse(TEXT("Display choices leave no unsaved controls"), Menu->HasUnsavedChanges());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuickItemBindingsTest, "Prototype.Inventory.QuickItemBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuickItemBindingsTest::RunTest(const FString&)
{
	using A = EInventoryControl;
	TStrongObjectPtr<UInventoryInputSettings> S(NewObject<UInventoryInputSettings>()); S->ResetDefaults();
	FString Error;
		TestTrue(TEXT("Bandage defaults to G"),S->GetKey(A::Bandage) == EKeys::G);
	TestTrue(TEXT("World pickup and held drop have separate defaults"), S->GetKey(A::PickUpWorld) == EKeys::E && S->GetKey(A::DropHeld) == EKeys::P);
	TestFalse(TEXT("Replacement starts disabled"), S->bAllowItemReplace);
	TestFalse(TEXT("Pickup key cannot also activate a quick item"), S->TrySetKey(A::Bandage,EKeys::E,Error));
	TestFalse(TEXT("Escape action cannot be changed"),S->AssignKey(A::Back,0,EKeys::K,true,Error));
	TestFalse(TEXT("Escape cannot be claimed"),S->AssignKey(A::Primary,0,EKeys::Escape,true,Error));
	TestTrue(TEXT("Escape remains fixed"),S->Matches(A::Back,EKeys::Escape));
	TestFalse(TEXT("Floor scrolling cannot be rebound"), S->AssignKey(A::ScrollFloorUp,0,EKeys::K,true,Error));
	TestFalse(TEXT("Floor scrolling cannot be cleared"), S->AssignKey(A::ScrollFloorDown,0,EKeys::Invalid,true,Error));
	TestTrue(TEXT("Fixed floor wheel controls remain active"), S->Matches(A::ScrollFloorUp,EKeys::MouseScrollUp) && S->Matches(A::ScrollFloorDown,EKeys::MouseScrollDown));
	TestTrue(TEXT("Wheel speed controls coexist in drag context"), S->Matches(A::FasterRotation,EKeys::MouseScrollUp) && S->Matches(A::SlowerRotation,EKeys::MouseScrollDown));
	TestTrue(TEXT("Rotation wheel has no idle floor binding conflict"), S->Conflicts(A::FasterRotation,EKeys::MouseScrollUp).IsEmpty());
	TestTrue(TEXT("Unimplemented bindings unavailable"),!S->IsBindable(A::Food) && !S->IsBindable(A::Water) && !S->IsBindable(A::ToggleBackpack));
	TestFalse(TEXT("Quick item conflicts with movement"),S->TrySetKey(A::Bandage,EKeys::W,Error));
	TestFalse(TEXT("Quick item conflicts with primary"),S->TrySetKey(A::Bandage,EKeys::LeftMouseButton,Error));
	TestTrue(TEXT("Quick item can share inventory rotation key"),S->TrySetKey(A::Bandage,EKeys::Q,Error));
	TestTrue(TEXT("Second slot accepts mouse button"),S->AssignKey(A::Bandage,1,EKeys::ThumbMouseButton,false,Error));
	TestTrue(TEXT("Both slots activate the same fixed action"),S->Matches(A::Bandage,EKeys::Q) && S->Matches(A::Bandage,EKeys::ThumbMouseButton));
	TestTrue(TEXT("Replace can claim other action's second slot"),S->AssignKey(A::Secondary,0,EKeys::ThumbMouseButton,true,Error));
	TestFalse(TEXT("Only colliding slot cleared"),S->GetKey(A::Bandage,1).IsValid());
	TestTrue(TEXT("Noncolliding primary remains"),S->GetKey(A::Bandage) == EKeys::Q);
	TestTrue(TEXT("Old transfer actions retired"),!S->IsBindable(A::ToHands) && !S->IsBindable(A::ToQuick) && !S->IsBindable(A::ToBackpack));
	S->AssignKey(A::Primary,0,EKeys::I,true,Error);
	TestFalse(TEXT("Section reset reports a cross-section collision"),S->ResetSection(EControlSection::Gameplay));
	TestTrue(TEXT("Section reset preserves other section's custom key"),S->GetKey(A::Primary) == EKeys::I);
	TestFalse(TEXT("Conflicting default left unbound"),S->GetKey(A::Toggle).IsValid());
	S->bAllowItemReplace = true;
	S->ResetSection(EControlSection::ItemActions);
	TestFalse(TEXT("Item actions reset disables optional replacement"), S->bAllowItemReplace);
	return true;
}
namespace
{
void CollectSettings(const TSharedRef<SWidget>& Widget, TArray<TSharedRef<SWidget>>& Out)
{
	const FString Type = Widget->GetTypeAsString();
	if (Type == TEXT("SCheckBox") || Type.StartsWith(TEXT("SSpinBox"))) { Out.Add(Widget); return; }
	if (Type == TEXT("SWidgetSwitcher"))
	{
		// A switcher lists only its open page as a child; look through all of them.
		const auto Switcher = StaticCastSharedRef<SWidgetSwitcher>(Widget);
		for (int32 I = 0; I < Switcher->GetNumWidgets(); ++I) CollectSettings(Switcher->GetWidget(I).ToSharedRef(), Out);
		return;
	}
	for (int32 I = 0; I < Widget->GetChildren()->Num(); ++I) CollectSettings(Widget->GetChildren()->GetChildAt(I), Out);
}
bool HasDescendant(const TSharedRef<SWidget>& Widget, const TSharedRef<SWidget>& Wanted)
{
	if (Widget == Wanted) return true;
	for (int32 I = 0; I < Widget->GetChildren()->Num(); ++I)
		if (HasDescendant(Widget->GetChildren()->GetChildAt(I), Wanted)) return true;
	return false;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsSearchTest, "Prototype.Inventory.SettingsSearch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSettingsSearchTest::RunTest(const FString&)
{
	using A = EInventoryControl;
	TStrongObjectPtr<UInventoryInputSettings> Settings(NewObject<UInventoryInputSettings>());
	Settings->ResetDefaults();
	const auto Menu = SNew(SPauseMenu).Controls(Settings.Get()).SaveControls(false);
	Menu->ShowOptions();
	const auto& Entries = Menu->GetSearchEntries();
	auto First = [&](const TCHAR* Text) { const auto Found = Menu->FindSettings(Text); return Found.IsEmpty() ? FString() : Entries[Found[0]].Label; };

	// Coverage: every editable control and every checkbox or number in Options can be found.
	for (int32 I = 0; I < static_cast<int32>(A::Count); ++I)
		if (const auto Action = static_cast<A>(I); UInventoryInputSettings::IsBindable(Action))
			TestEqual(TEXT("Control found by its name"), First(*UInventoryInputSettings::Label(Action)), UInventoryInputSettings::Label(Action));
	TArray<TSharedRef<SWidget>> Editable;
	CollectSettings(Menu, Editable);
	TestTrue(TEXT("Every tab was looked through"), Editable.Num() >= 8);
	for (const auto& Setting : Editable)
		TestTrue(TEXT("Checkbox or number is searchable"), Entries.ContainsByPredicate([&](const FSettingSearchEntry& Entry)
			{ return Entry.Widget.IsValid() && HasDescendant(Entry.Widget.Pin().ToSharedRef(), Setting); }));

	TestEqual(TEXT("Case and spacing are ignored"), First(TEXT("  HEALTH   bars ")), FString(TEXT("Show zombie health bars")));
	TestEqual(TEXT("Other words find a setting"), First(TEXT("gamma")), FString(TEXT("Brightness")));
	TestTrue(TEXT("Every word must match"), Menu->FindSettings(TEXT("brightness zombie")).IsEmpty());
	TestTrue(TEXT("Empty search finds nothing"), Menu->FindSettings(TEXT("  ")).IsEmpty());

	// Results from each kind of tab lead to that tab.
	auto Open = [&](const TCHAR* Text, const TCHAR* Label)
	{
		Menu->Search(Text);
		const auto Button = FindButton(Menu, Label);
		if (TestTrue(TEXT("Result is listed"), Menu->IsSearching() && Button.IsValid())) Button->SimulateClick();
		TestFalse(TEXT("Opening a result ends the search"), Menu->IsSearching());
	};
	Open(TEXT("detection"), TEXT("Show zombie detection level"));
	TestTrue(TEXT("Debug result opens Debug"), Menu->GetCategory() == EOptionsCategory::Debug);
	Open(TEXT("bright"), TEXT("Brightness"));
	TestTrue(TEXT("Brightness result opens Graphics"), Menu->GetCategory() == EOptionsCategory::Graphics);
	Open(TEXT("rotate piece"), TEXT("Rotate piece"));
	TestTrue(TEXT("Control result opens its section"), Menu->GetCategory() == EOptionsCategory::Controls
		&& Binding(Menu, A::BuildRotate, 0, Menu->GetEditingControls()).IsValid() && FindButton(Menu, TEXT("Reset this section")).IsValid());

	// Typing never reaches the game or assigns a key, and Escape backs out one step at a time.
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(1100, 760), FSlateLayoutTransform());
	const auto Row = Binding(Menu, A::BuildRotate, 0, Menu->GetEditingControls());
	if (Row.IsValid()) Row->SimulateClick();
	TestTrue(TEXT("Key capture started"), Menu->IsCapturing());
	Menu->Search(TEXT("w"));
	TestFalse(TEXT("Searching cancels key capture"), Menu->IsCapturing());
	const FKeyEvent Letter(EKeys::W, FModifierKeysState(), 0, false, 0, 0);
	TestFalse(TEXT("Menu lets the search bar see letters"), Menu->OnPreviewKeyDown(Geometry, Letter).IsEventHandled());
	TestTrue(TEXT("Menu stops letters before the game"), Menu->OnKeyDown(Geometry, Letter).IsEventHandled());
	TestFalse(TEXT("No control was changed"), Menu->HasUnsavedChanges());
	const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
	Menu->OnPreviewKeyDown(Geometry, Escape);
	TestTrue(TEXT("Escape clears the search first"), !Menu->IsSearching() && Menu->IsOptionsOpen());
	Menu->OnPreviewKeyDown(Geometry, Escape);
	TestFalse(TEXT("Escape then leaves Options"), Menu->IsOptionsOpen());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBrightnessSettingTest, "Prototype.Inventory.BrightnessSetting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBrightnessSettingTest::RunTest(const FString&)
{
	auto* Display = GetMutableDefault<UPrototypeDisplaySettings>();
	const int32 Previous = Display->Brightness;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		Display->Brightness = Previous; Display->SaveConfig();
		World->DestroyWorld(false); GEngine->DestroyWorldContext(World);
	};
	const auto* Night = GetDefault<UNightLightingSettings>();
	const float Designed = Night->ExposureCompensation, Range = Night->PlayerBrightnessRange;
	Display->Brightness = UPrototypeDisplaySettings::DefaultBrightness;
	auto* Lighting = World->GetSubsystem<UNightLightingSubsystem>();
	if (!TestNotNull(TEXT("Night lighting runs in a game world"), Lighting)) return false;
	Lighting->ApplyNight();
	const TActorIterator<APostProcessVolume> Volume(World);
	if (!TestTrue(TEXT("Night exposure exists"), static_cast<bool>(Volume))) return false;
	auto Shown = [&] { return Volume->Settings.AutoExposureBias; };
	TestEqual(TEXT("Default keeps the designed night"), Shown(), Designed);

	const auto Menu = SNew(SPauseMenu).SaveControls(false);
	Menu->ShowOptions(); Menu->ShowCategory(EOptionsCategory::Graphics);
	Display->Brightness = UPrototypeDisplaySettings::MaxBrightness; UNightLightingSubsystem::RefreshBrightness();
	TestEqual(TEXT("Maximum adds the whole range"), Shown(), Designed + Range);
	Display->Brightness = 0; UNightLightingSubsystem::RefreshBrightness();
	TestEqual(TEXT("Minimum removes the whole range"), Shown(), Designed - Range);
	Lighting->ApplyNight();
	TestEqual(TEXT("Reapplying the night keeps the choice"), Shown(), Designed - Range);
	Display->Brightness = 100000;
	TestEqual(TEXT("An edited file cannot exceed the range"), Display->ExposureOffset(Range), Range);

	Display->Brightness = 70; Display->SaveConfig(); Display->Brightness = 0; Display->ReloadConfig();
	TestEqual(TEXT("Choice reloads from saved configuration"), Display->Brightness, 70);
	const auto Reset = FindButton(Menu, TEXT("Reset brightness"));
	if (!TestTrue(TEXT("Graphics has a brightness reset"), Reset.IsValid())) return false;
	Reset->SimulateClick();
	TestEqual(TEXT("Reset restores the designed night at once"), Shown(), Designed);
	Display->Brightness = 0; Display->ReloadConfig();
	TestEqual(TEXT("Reset is saved"), Display->Brightness, UPrototypeDisplaySettings::DefaultBrightness);
	TestFalse(TEXT("Brightness leaves no unsaved controls"), Menu->HasUnsavedChanges());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOptionsVisualTest, "Prototype.Inventory.OptionsCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOptionsVisualTest::RunTest(const FString&)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("InventoryCapture")))
	{
		AddInfo(TEXT("Image capture skipped: use -InventoryCapture with a rendering RHI."));
		return true;
	}
	auto* Display = GetMutableDefault<UPrototypeDisplaySettings>();
	const int32 Previous = Display->Brightness;
	ON_SCOPE_EXIT { Display->Brightness = Previous; };
	const auto Menu = SNew(SPauseMenu).SaveControls(false);
	FWidgetRenderer Renderer(true);
	auto Capture = [&](const TCHAR* Filename)
	{
		// Scrolling to a setting takes a frame after its page is first laid out.
		for (int32 I = 0; I < 3; ++I) Renderer.DrawWidget(Menu, FVector2D(1280, 900));
		TStrongObjectPtr<UTextureRenderTarget2D> Target(Renderer.DrawWidget(Menu, FVector2D(1280, 900)));
		TArray<FColor> Pixels;
		FReadSurfaceDataFlags ReadFlags;
		ReadFlags.SetLinearToGamma(false);
		if (!TestTrue(TEXT("UI pixels readable"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, ReadFlags))) return;
		// The renderer encodes display gamma twice; undo one so that dark colors are true to the screen.
		for (FColor& Pixel : Pixels) Pixel = FLinearColor(Pixel).ToFColor(false);
		TArray64<uint8> PNG;
		FImageUtils::PNGCompressImageArray(1280, 900, Pixels, PNG);
		TestTrue(TEXT("Screenshot saved"), FFileHelper::SaveArrayToFile(PNG, *(FPaths::ProjectSavedDir() / TEXT("InventoryVerification") / Filename)));
	};
	Menu->ShowOptions();
	Menu->Search(TEXT("zombie")); Capture(TEXT("options-search.png"));
	Menu->OpenSetting(Menu->FindSettings(TEXT("decrease item rotation"))[0]); Capture(TEXT("options-found.png"));
	Menu->ShowCategory(EOptionsCategory::Graphics);
	for (int32 Level : { 0, 50, 100 })
	{
		Display->Brightness = Level;
		Capture(*FString::Printf(TEXT("options-brightness-%d.png"), Level));
	}
	return true;
}
#endif
