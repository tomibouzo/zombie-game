#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "UI/Inventory/InventoryInputSettings.h"
#include "UObject/StrongObjectPtr.h"

class UPlayerItemUseComponent;
class UItemUseSettings;
class SEditableTextBox;
class SItemSpawner;
class SScrollBox;
class SWidgetSwitcher;
class Aprototype3Character;

enum class EOptionsCategory : uint8 { Controls, Inventory = Controls, Sound, Graphics, Debug };

/** One setting the search bar can find, and where it lives. */
struct FSettingSearchEntry
{
	FString Label;
	FString Place;
	/** Other words that should find it, such as its description. */
	FString Keywords;
	EOptionsCategory Category = EOptionsCategory::Controls;
	/** Section of Controls; unused by the other categories. */
	int32 Section = INDEX_NONE;
	TWeakPtr<SWidget> Widget;
};

/** Pause and key assignment screens, owned by the local player controller. */
class SPauseMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPauseMenu)
		: _Controls(nullptr), _ItemUse(nullptr), _DebugPlayer(nullptr), _CanExitGame(false), _CanExitDesktop(false), _SaveControls(true) {}
		SLATE_ARGUMENT(UInventoryInputSettings*, Controls)
		SLATE_ARGUMENT(UPlayerItemUseComponent*, ItemUse)
		SLATE_ARGUMENT(Aprototype3Character*, DebugPlayer)
		SLATE_ARGUMENT(bool, CanExitGame)
		SLATE_ARGUMENT(bool, CanExitDesktop)
		SLATE_ARGUMENT(bool, SaveControls)
		SLATE_EVENT(FSimpleDelegate, OnResume)
		SLATE_EVENT(FSimpleDelegate, OnExitGame)
		SLATE_EVENT(FSimpleDelegate, OnExitDesktop)
		SLATE_EVENT(FSimpleDelegate, OnControlsChanged)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent&) override;
	virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent&) override;
	virtual FReply OnPreviewMouseButtonDown(const FGeometry&, const FPointerEvent&) override;
	virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override;
	void HandleEscape();
	void ShowOptions();
	void ShowCategory(EOptionsCategory Category);
	void ShowInventorySection(int32 Section);
	/** Puts Text in the search bar and lists the settings that match it. */
	void Search(const FString& Text);
	bool IsSearching() const { return !SearchText.IsEmpty(); }
	/** Indices into GetSearchEntries, best match first. Every word must match. */
	TArray<int32> FindSettings(const FString& Text) const;
	const TArray<FSettingSearchEntry>& GetSearchEntries() const { return SearchEntries; }
	/** Opens the tab holding a setting, scrolls to it and highlights it briefly. */
	void OpenSetting(int32 Entry);
	const TSharedPtr<SItemSpawner>& GetItemSpawner() const { return ItemSpawner; }
	bool IsOptionsOpen() const { return bOptionsOpen; }
	EOptionsCategory GetCategory() const { return ActiveCategory; }
	bool IsCapturing() const { return Rebinding != INDEX_NONE; }
	bool HasUnsavedChanges() const;
	bool IsConfirmingExit() const { return bConfirmExit; }
	const UInventoryInputSettings* GetEditingControls() const { return Controls.Get(); }
private:
	TStrongObjectPtr<UInventoryInputSettings> Controls;
	TWeakObjectPtr<UInventoryInputSettings> AppliedControls;
	TWeakObjectPtr<UPlayerItemUseComponent> ItemUse;
	TWeakObjectPtr<Aprototype3Character> DebugPlayer;
	TSharedPtr<SWidgetSwitcher> Screens;
	TSharedPtr<SWidgetSwitcher> Categories;
	TSharedPtr<SWidgetSwitcher> InventorySections;
	/** Shows the chosen tab, or the search results over it. */
	TSharedPtr<SWidgetSwitcher> Pages;
	TSharedPtr<SEditableTextBox> SearchBox;
	TSharedPtr<SScrollBox> SearchResults;
	TArray<TSharedPtr<SScrollBox>> SectionPages;
	TSharedPtr<SScrollBox> DebugPage;
	TSharedPtr<SItemSpawner> ItemSpawner;
	TArray<FSettingSearchEntry> SearchEntries;
	FString SearchText;
	int32 HighlightedEntry = INDEX_NONE;
	double HighlightStart = 0;
	EOptionsCategory ActiveCategory = EOptionsCategory::Inventory;
	int32 ActiveSection = 0;
	FSimpleDelegate OnResume, OnExitGame, OnExitDesktop, OnControlsChanged;
	bool bOptionsOpen = false;
	bool bSaveControls = true;
	int32 Rebinding = INDEX_NONE;
	int32 RebindingSlot = 0;
	FKey PendingKey;
	bool bConflictPending = false;
	bool bConfirmReset = false;
	bool bConfirmExit = false;
	FString Status;
	void AssignKey(FKey Key, bool bReplace = false);
	void ResetControls(bool bAll);
	void ControlsEdited();
	void ApplyControls();
	void FinishOptions();
	void CancelExit();
	void UpdateSearch(const FString& Text);
	/** Wraps a setting so that the search bar can find it. Use this for every setting added to Options. */
	TSharedRef<SWidget> Findable(const TSharedRef<SWidget>& Setting, const FString& Label, EOptionsCategory Category,
		const FString& Keywords = FString(), int32 Section = INDEX_NONE);
	TSharedRef<SWidget> MakeGraphicsPage();
	TSharedRef<SWidget> MakeControlRow(EInventoryControl Action, const FString& Label = FString(), const FString& Detail = FString());
};
