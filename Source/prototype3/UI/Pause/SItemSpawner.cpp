#include "UI/Pause/SItemSpawner.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "Gameplay/Items/World/DebugItemDrop.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
const FSlateFontInfo ItemFont = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 16);
const FSlateFontInfo NoteFont = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13);

/** The last part of the category tag, such as Firearm. */
FString CategoryName(const UItemDefinition& Definition)
{
	FString Name = Definition.Category.ToString();
	int32 Dot;
	if (Name.FindLastChar(TEXT('.'), Dot)) Name.RightChopInline(Dot + 1);
	return Name;
}
/** Everything the filter looks at, so that "gun" or "ammo" lists the whole group. */
FString FilterText(const UItemDefinition& Definition)
{
	const TCHAR* Group = Definition.IsGun() ? TEXT("gun weapon") : Definition.Ammo.Role != EAmmoRole::None ? TEXT("ammo ammunition") : TEXT("");
	return FString::Join(TArray<FString>{ Definition.DisplayName.ToString(), Definition.ItemId.ToString(), CategoryName(Definition), Group }, TEXT("\n"));
}
}

void SItemSpawner::Construct(const FArguments& Args)
{
	Player = Args._Player;
	ChildSlot[SNew(SVerticalBox)
		+SVerticalBox::Slot().AutoHeight()[SNew(SButton).ContentPadding(FMargin(14, 10))
			.IsEnabled_Lambda([this] { return Player.IsValid(); })
			.OnClicked_Lambda([this] { SetOpen(!bListOpen); return FReply::Handled(); })
			[SNew(SHorizontalBox)
				+SHorizontalBox::Slot().FillWidth(1)[SNew(STextBlock).Text(FText::FromString(TEXT("Drop an item on the floor"))).Font(ItemFont)]
				+SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Font(ItemFont)
					.Text_Lambda([this] { return FText::FromString(bListOpen ? TEXT("\u25B2") : TEXT("\u25BC")); })]]]
		+SVerticalBox::Slot().AutoHeight()[SNew(SBorder).Padding(8)
			.BorderImage(FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"))).BorderBackgroundColor(FLinearColor(.012f, .018f, .027f))
			.Visibility_Lambda([this] { return bListOpen ? EVisibility::Visible : EVisibility::Collapsed; })
			[SNew(SVerticalBox)
				+SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)[SAssignNew(FilterBox, SEditableTextBox).Font(ItemFont).Padding(FMargin(12, 9))
					.HintText(FText::FromString(TEXT("Filter items")))
					// Enter can be pressed again to drop another one.
					.ClearKeyboardFocusOnCommit(false)
					.OnTextChanged_Lambda([this](const FText& Text) { RefreshList(Text.ToString()); })
					.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type How)
					{
						if (How == ETextCommit::OnEnter && !Shown.IsEmpty()) Drop(Shown[0]);
					})]
				+SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(270)[SAssignNew(List, SScrollBox)]]
				+SVerticalBox::Slot().AutoHeight().Padding(4, 6, 0, 0)[SNew(STextBlock).Font(NoteFont).AutoWrapText(true)
					.Text_Lambda([this] { return FText::FromString(Result); })]]]];
}

void SItemSpawner::SetOpen(bool bOpen)
{
	if (bOpen == bListOpen) return;
	bListOpen = bOpen;
	if (!bOpen) return;
	Items.Reset();
	for (UItemDefinition* Definition : DebugItemDrop::FindItems()) Items.Emplace(Definition);
	Result = TEXT("Click an item to drop one, or press Enter for the first. Click again for more.");
	Filter(FString());
	FSlateApplication::Get().SetKeyboardFocus(FilterBox);
}

void SItemSpawner::Filter(const FString& Text)
{
	FilterBox->SetText(FText::FromString(Text));
	RefreshList(Text);
}

void SItemSpawner::RefreshList(const FString& Text)
{
	TArray<FString> Words;
	Text.ParseIntoArrayWS(Words);
	Shown.Reset();
	for (const auto& Item : Items)
	{
		const FString Everything = FilterText(*Item);
		if (!Words.ContainsByPredicate([&](const FString& Word) { return !Everything.Contains(Word); })) Shown.Add(Item.Get());
	}
	// Names that begin with the text come first; the rest stay in alphabetical order.
	const FString Start = FString::Join(Words, TEXT(" "));
	Shown.StableSort([&](const UItemDefinition& A, const UItemDefinition& B)
		{ return A.DisplayName.ToString().StartsWith(Start) && !B.DisplayName.ToString().StartsWith(Start); });
	List->ClearChildren();
	List->ScrollToStart();
	if (Shown.IsEmpty()) List->AddSlot().Padding(4, 8)[SNew(STextBlock).Text(FText::FromString(TEXT("No items match."))).Font(ItemFont)];
	for (UItemDefinition* Definition : Shown) List->AddSlot().Padding(0, 2)[MakeRow(Definition)];
}

TSharedRef<SWidget> SItemSpawner::MakeRow(UItemDefinition* Definition)
{
	const FString Problem = DebugItemDrop::GetProblem(Definition, Player.IsValid() ? Player->FindComponentByClass<UInventoryComponent>() : nullptr);
	// The filter keeps the keyboard while items are clicked.
	return SNew(SButton).ContentPadding(FMargin(12, 7)).IsFocusable(false).IsEnabled(Problem.IsEmpty())
		.OnClicked_Lambda([this, Definition] { Drop(Definition); return FReply::Handled(); })
		[SNew(SHorizontalBox)
			+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Text(Definition->DisplayName).Font(ItemFont)]
			+SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Font(NoteFont).ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text_Lambda([this, Definition, Note = Problem.IsEmpty() ? CategoryName(*Definition) : Problem]
				{
					const int32* Count = DropCounts.Find(Definition);
					return FText::FromString(Count ? FString::Printf(TEXT("%d dropped"), *Count) : Note);
				})]];
}

void SItemSpawner::Drop(UItemDefinition* Definition)
{
	FString Error;
	if (const ADroppedItem* Dropped = DebugItemDrop::Drop(Definition, Player.Get(), Error))
	{
		++DropCounts.FindOrAdd(Definition);
		Result = FString::Printf(TEXT("Dropped %s."), *Dropped->GetItem().GetLabel());
	}
	else Result = Error;
}
