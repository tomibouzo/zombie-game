#include "Gameplay/Travel/ZoneTravelComponent.h"
#include "Gameplay/Travel/ZoneSave.h"
#include "Core/PlayerControllers/prototype3PlayerController.h"
#include "Gameplay/Items/ItemDefinition.h"
#include "GameFramework/Pawn.h"
#include "Gameplay/Items/World/DroppedItem.h"
#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Player/Inventory/PlayerItemUseComponent.h"
#include "Gameplay/Player/Vitals/PlayerVitalsComponent.h"
#include "Gameplay/Shelter/Build/ShelterBuildArea.h"
#include "Gameplay/Shelter/Interaction/ShelterInteractivePieces.h"
#include "EngineUtils.h"

namespace
{
bool InBase(const FVector& Location)
{
	return FMath::Abs(Location.X) < 5000;
}

bool PlaceAnywhere(UInventoryComponent& Inventory, const FInventoryEntry& Entry, FName PocketId)
{
	const auto* Pocket = Inventory.GetPockets().FindByPredicate([&](const FInventoryPocket& P) { return P.Id == PocketId; });
	FInventoryItemProfile Profile;
	if (!Pocket || !Inventory.GetProfile(Entry.ProfileId, Profile) || Profile.IsTooLongFor(Pocket->Size)) return false;
	const FVector2D Size = Pocket->Size;
	for (const double Angle : { Entry.AngleDegrees, 0., 90. })
		for (double Y = 0; Y <= Size.Y; Y += 4)
			for (double X = 0; X <= Size.X; X += 4)
				if (Inventory.CheckPlacement(Entry.ProfileId, PocketId, FVector2D(X, Y), Angle) == EInventoryResult::Success)
					return Inventory.AddItem(Entry.Item, Entry.ProfileId, PocketId, FVector2D(X, Y), Angle) == EInventoryResult::Success;
	return false;
}

void ReadSwitch(FBasePieceRecord& Record, AShelterPiece* Piece)
{
	if (auto* Door = Cast<AShelterDoorPiece>(Piece)) Record.bSwitchedOn = Door->IsOpen();
	if (auto* Lamp = Cast<AShelterLampPiece>(Piece)) Record.bSwitchedOn = Lamp->IsLit();
	if (auto* Chest = Cast<AShelterChestPiece>(Piece)) Record.ChestPocket = Chest->GetStoragePocket();
}

void ApplySwitch(AShelterPiece* Piece, APawn* Player, bool bEnabled)
{
	if (auto* Door = Cast<AShelterDoorPiece>(Piece))
		if (Door->IsOpen() != bEnabled) Door->Interact(Player);
	if (auto* Lamp = Cast<AShelterLampPiece>(Piece))
		if (Lamp->IsLit() != bEnabled) Lamp->Interact(Player);
}
}

UZoneSave* UZoneTravelComponent::Capture()
{
	if (!IsValid(Area) || !IsValid(Inventory) || !IsValid(Use) || !IsValid(Vitals)) return nullptr;
	// Finish the UI-only reservation before saving a held item from an open chest or bag.
	Use->CloseBackpack();
	auto* Data = NewObject<UZoneSave>();
	Data->Version = 1;
	Data->bMagazines = true;
	Data->Entries = Inventory->GetEntries();
	Data->Pockets = Inventory->GetPockets();
	Data->Backpack = Use->Backpack;
	Data->bEquipped = Use->IsBackpackEquipped();
	Data->Held = Use->GetHeldId();
	Data->bLightOn = Use->IsHeldLightOn();
	Data->Health = Vitals->GetCurrentHealth();
	Data->Stamina = Vitals->GetCurrentStamina();
	Data->bExhausted = Vitals->IsStaminaExhausted();
	Data->StaminaEaseSeconds = Vitals->GetStaminaEaseSeconds();

	for (const auto& Placement : Area->GetModel().Placements)
	{
		auto* Piece = Area->GetPieceAt(Placement.Slot);
		if (!IsValid(Piece)) return nullptr;
		auto& Record = Data->Pieces.AddDefaulted_GetRef();
		Record.Placement = Placement;
		Record.Definition = FSoftObjectPath(Piece->GetDefinition());
		ReadSwitch(Record, Piece);
		if (auto* Stock = Cast<AShelterStockPiece>(Piece))
		{
			if (!IsValid(Stock->GetStockItem())) return nullptr;
			Record.StockId = Stock->GetStockItem()->GetItem().InstanceId;
		}
	}
	for (TActorIterator<AShelterPiece> It(GetWorld()); It; ++It)
	{
		if (It->GetOwner() || It->IsPreview()) continue;
		if (auto* Door = Cast<AShelterDoorPiece>(*It)) Data->bDoorOpen = Door->IsOpen();
		if (auto* Lamp = Cast<AShelterLampPiece>(*It)) Data->bLampLit = Lamp->IsLit();
	}
	for (TActorIterator<ADroppedItem> It(GetWorld()); It; ++It)
	{
		// Stock pieces recreate their own physical item. Loose drops belong to the zone they landed in.
		if (!InBase(It->GetActorLocation()) || Cast<AShelterStockPiece>(It->GetOwner())) continue;
		auto& Drop = Data->Drops.AddDefaulted_GetRef();
		Drop.Item = It->GetItem();
		Drop.Profile = It->GetInventoryProfileId();
		Drop.Transform = It->GetActorTransform();
	}
	return Data;
}

bool UZoneTravelComponent::Restore(const UZoneSave& Data)
{
	if (Data.Version != 1 || !Data.Backpack.IsValid() || !FMath::IsFinite(Data.Health)
		|| !FMath::IsFinite(Data.Stamina)) return false;

	// Validate against current definitions and placement rules before replacing the starter loadout.
	auto* Candidate = NewObject<UInventoryComponent>(this);
	Candidate->Profiles = Inventory->Profiles;
	TSet<FName> PocketIds;
	for (const auto& Pocket : Data.Pockets)
	{
		if (Candidate->AddPocket(Pocket) != EInventoryResult::Success) return false;
		PocketIds.Add(Pocket.Id);
	}
	for (const auto& Pocket : Inventory->Pockets)
		if (!PocketIds.Remove(Pocket.Id)) return false;
	// A chest owns exactly one extra pocket. Every saved pocket must have a live owner on load.
	for (const auto& Record : Data.Pieces)
		if (!Record.ChestPocket.IsNone() && !PocketIds.Remove(Record.ChestPocket)) return false;
	if (!PocketIds.IsEmpty()) return false;
	TSet<FGuid> Ids;
	Ids.Add(Data.Backpack.InstanceId);
	// Work on copies: a failed load must leave the saved data as it was.
	auto Entries = Data.Entries;
	auto Drops = Data.Drops;
	for (auto& Entry : Entries) Entry.Item.UpdateFromOlderSave(Data.bMagazines);
	for (auto& Drop : Drops) Drop.Item.UpdateFromOlderSave(Data.bMagazines);
	// A magazine inside a gun is the same owned thing it was outside.
	auto AddMagazine = [&Ids](const FItemInstance& Item)
	{
		if (!Item.Magazine) return true;
		bool bKnown = false;
		if (Item.MagazineId.IsValid()) Ids.Add(Item.MagazineId, &bKnown);
		return Item.MagazineId.IsValid() && !bKnown;
	};
	// Items can be larger now than when the save was made. Those find another place below.
	TArray<FInventoryEntry> Misplaced;
	for (const auto& Entry : Entries)
	{
		if (Ids.Contains(Entry.Item.InstanceId)) return false;
		const EInventoryResult Result = Candidate->AddItem(Entry.Item, Entry.ProfileId, Entry.PocketId, Entry.Position, Entry.AngleDegrees);
		if (Result == EInventoryResult::OutOfBounds || Result == EInventoryResult::Occupied) Misplaced.Add(Entry);
		else if (Result != EInventoryResult::Success) return false;
		Ids.Add(Entry.Item.InstanceId);
		if (!AddMagazine(Entry.Item)) return false;
	}
	// The same storage first, then the backpack, then the floor next to the player. Nothing is ever lost.
	TArray<FBaseDropRecord> Fallen;
	for (const auto& Entry : Misplaced)
	{
		if (Entry.Item.InstanceId == Data.Held)
		{
			if (Candidate->AddItem(Entry.Item, Entry.ProfileId, UPlayerItemUseComponent::HandsPocketId(), FVector2D(5000), 0) != EInventoryResult::Success) return false;
			continue;
		}
		if (PlaceAnywhere(*Candidate, Entry, Entry.PocketId) || PlaceAnywhere(*Candidate, Entry, TEXT("Backpack"))) continue;
		const APawn* Pawn = PC->GetPawn();
		if (!Pawn) return false;
		auto& Drop = Fallen.AddDefaulted_GetRef();
		Drop.Item = Entry.Item;
		Drop.Profile = Entry.ProfileId;
		const float Yaw = Fallen.Num() * 70.f;
		Drop.Transform = FTransform(FRotator(0, Yaw, 0), Pawn->GetActorLocation() + FRotator(0, Yaw, 0).Vector() * 50);
	}
	if (Data.Held.IsValid())
	{
		FInventoryEntry Held;
		if (!Candidate->GetItem(Data.Held, Held)
			|| Data.Pieces.ContainsByPredicate([&Held](const auto& Piece) { return Piece.ChestPocket == Held.PocketId; })
			|| !Candidate->ReserveItem(Data.Held)) return false;
	}
	for (const auto& Drop : Drops)
	{
		FInventoryItemProfile Profile;
		if (!Drop.Item.IsValid() || Ids.Contains(Drop.Item.InstanceId) || !Inventory->GetProfile(Drop.Profile, Profile)
			|| Profile.Definition != Drop.Item.Definition || !InBase(Drop.Transform.GetLocation())) return false;
		Ids.Add(Drop.Item.InstanceId);
		if (!AddMagazine(Drop.Item)) return false;
	}
	Drops.Append(Fallen);
	// Undo in reverse support order if any actor cannot be reconstructed.
	TArray<ADroppedItem*> Spawned;
	TArray<FShelterSlot> Placed;
	auto RollBack = [&]()
	{
		for (auto* Drop : Spawned) Drop->Destroy();
		for (int32 Index = Placed.Num()-1; Index >= 0; --Index) Area->RemoveAt(Placed[Index]);
		return false;
	};
	// A roof can be older than the wall now holding it up, so retry unsupported roofs after the other pieces.
	TArray<const FBasePieceRecord*> Waiting;
	for (const auto& Record : Data.Pieces) Waiting.Add(&Record);
	for (int32 Next = 0, Postponed = 0; Next < Waiting.Num(); ++Next)
	{
		const auto& Record = *Waiting[Next];
		const auto& At = Record.Placement;
		const auto* Definition = Record.Definition.LoadSynchronous();
		if (!Definition || Definition->PieceId != At.PieceId) return RollBack();
		const EShelterBuildResult Result = Area->PlacePiece(At.Slot, Definition, At.Turns);
		if (Result == EShelterBuildResult::UnsupportedRoof && ++Postponed <= Waiting.Num() - Next)
		{
			Waiting.Add(&Record);
			continue;
		}
		if (Result != EShelterBuildResult::Success) return RollBack();
		Postponed = 0;
		Placed.Add(At.Slot);
		auto* PlacedPiece = Area->GetPieceAt(At.Slot);
		if (auto* Stock = Cast<AShelterStockPiece>(PlacedPiece))
		{
			if (!Stock->GetStockItem() || !Record.StockId.IsValid() || Ids.Contains(Record.StockId)) return RollBack();
			Stock->GetStockItem()->Item.InstanceId = Record.StockId;
			Ids.Add(Record.StockId);
		}
		if (!PlacedPiece || (!Record.ChestPocket.IsNone() && !PlacedPiece->IsA<AShelterChestPiece>()))
			return RollBack();
	}
	for (const auto& Drop : Drops)
	{
		auto* Actor = ADroppedItem::RestoreWorldItem(GetWorld(), Drop.Item, Drop.Profile, Drop.Transform);
		if (!Actor) return RollBack();
		Spawned.Add(Actor);
	}

	Use->ClearHeld();
	Inventory->Entries = MoveTemp(Candidate->Entries);
	Inventory->Pockets = MoveTemp(Candidate->Pockets);
	Inventory->ReservedItems = MoveTemp(Candidate->ReservedItems);
	Use->Backpack = Data.Backpack;
	Use->bBackpackEquipped = Data.bEquipped;
	Use->HeldId = Data.Held;
	Use->bHeldLightOn = Data.bLightOn;
	Use->HeldLightItem = Data.Held;
	Use->UpdateVisual();
	Inventory->OnInventoryChanged.Broadcast();
	Vitals->RestoreVitals(Data.Health, Data.Stamina, Data.bExhausted, Data.StaminaEaseSeconds);
	for (const auto& Record : Data.Pieces)
	{
		auto* Piece = Area->GetPieceAt(Record.Placement.Slot);
		ApplySwitch(Piece, PC->GetPawn(), Record.bSwitchedOn);
		if (auto* Chest = Cast<AShelterChestPiece>(Piece); Chest && !Record.ChestPocket.IsNone())
			Chest->BindRestoredPocket(*Inventory, Record.ChestPocket);
	}
	for (TActorIterator<AShelterPiece> It(GetWorld()); It; ++It)
		if (!It->GetOwner() && !It->IsPreview())
			ApplySwitch(*It, PC->GetPawn(), It->IsA<AShelterDoorPiece>() ? Data.bDoorOpen : Data.bLampLit);
	if (!Fallen.IsEmpty()) Use->ShowNotice(TEXT("Some items no longer fit. They are on the floor next to you."));
	return true;
}
