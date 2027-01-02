#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class APawn;
class SEditableTextBox;
class SScrollBox;
class UItemDefinition;

/** Debug list of every item in the game, with its own filter. Clicking one drops it in front of the player. */
class SItemSpawner : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SItemSpawner) : _Player(nullptr) {}
		SLATE_ARGUMENT(APawn*, Player)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args);
	void SetOpen(bool bOpen);
	bool IsOpen() const { return bListOpen; }
	void Filter(const FString& Text);
	/** The items listed now, best match first. */
	const TArray<UItemDefinition*>& GetShown() const { return Shown; }
	void Drop(UItemDefinition* Definition);
private:
	TWeakObjectPtr<APawn> Player;
	TArray<TStrongObjectPtr<UItemDefinition>> Items;
	TArray<UItemDefinition*> Shown;
	TMap<const UItemDefinition*, int32> DropCounts;
	TSharedPtr<SEditableTextBox> FilterBox;
	TSharedPtr<SScrollBox> List;
	FString Result;
	bool bListOpen = false;
	void RefreshList(const FString& Text);
	TSharedRef<SWidget> MakeRow(UItemDefinition* Definition);
};
