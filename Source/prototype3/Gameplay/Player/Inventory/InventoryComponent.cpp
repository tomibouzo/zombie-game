#include "Gameplay/Player/Inventory/InventoryComponent.h"
#include "Gameplay/Items/ItemDefinition.h"

UInventoryComponent::UInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

int32 UInventoryComponent::FindItem(FGuid Id) const
{
	return Entries.IndexOfByPredicate([Id](const FInventoryEntry& Entry) { return Entry.Item.InstanceId == Id; });
}

EInventoryResult UInventoryComponent::RegisterProfile(const FInventoryItemProfile& Profile)
{
	if (!Profile.IsValid()) return EInventoryResult::InvalidProfile;
	if (Profiles.ContainsByPredicate([&](const FInventoryItemProfile& P) { return P.Id == Profile.Id; })) return EInventoryResult::DuplicateId;
	Profiles.Add(Profile);
	OnInventoryChanged.Broadcast();
	return EInventoryResult::Success;
}

EInventoryResult UInventoryComponent::AddPocket(const FInventoryPocket& Pocket)
{
	if (!FMath::IsFinite(Pocket.MaxItemMassKg) || Pocket.MaxItemMassKg < 0) return EInventoryResult::InvalidPocket;
	if (Pocket.Id.IsNone() || !InventoryGeometry::IsFinite(Pocket.Size) || Pocket.Size.X < 1 || Pocket.Size.Y < 1 || Pocket.Size.X > 1000000 || Pocket.Size.Y > 1000000) return EInventoryResult::InvalidPocket;
	if (Pockets.ContainsByPredicate([&](const FInventoryPocket& P) { return P.Id == Pocket.Id; })) return EInventoryResult::DuplicateId;
	Pockets.Add(Pocket);
	OnInventoryChanged.Broadcast();
	return EInventoryResult::Success;
}

bool UInventoryComponent::RemoveEmptyPocket(FName PocketId)
{
	if (Entries.ContainsByPredicate([PocketId](const FInventoryEntry& Entry) { return Entry.PocketId == PocketId; })) return false;
	if (Pockets.RemoveAll([PocketId](const FInventoryPocket& Pocket) { return Pocket.Id == PocketId; }) == 0) return false;
	OnInventoryChanged.Broadcast();
	return true;
}

bool UInventoryComponent::GetProfile(FName ProfileId, FInventoryItemProfile& OutProfile) const
{
	const FInventoryItemProfile* Profile = Profiles.FindByPredicate([&](const FInventoryItemProfile& P) { return P.Id == ProfileId; });
	OutProfile = Profile ? *Profile : FInventoryItemProfile();
	return Profile != nullptr;
}

bool UInventoryComponent::GetItem(FGuid InstanceId, FInventoryEntry& OutEntry) const
{
	const int32 Index = FindItem(InstanceId);
	OutEntry = Index != INDEX_NONE ? Entries[Index] : FInventoryEntry();
	return Index != INDEX_NONE;
}

EInventoryResult UInventoryComponent::ValidatePlacement(FName ProfileId, FName PocketId, FVector2D Position, double AngleDegrees, FGuid IgnoredId) const
{
	FInventoryItemProfile Profile;
	if (!GetProfile(ProfileId, Profile) || !Profile.IsValid()) return EInventoryResult::InvalidProfile;
	if (!FMath::IsFinite(AngleDegrees) || (!Profile.bAllowRotation && InventoryGeometry::NormalizeAngle(AngleDegrees) != 0)) return EInventoryResult::InvalidRotation;
	const FInventoryPocket* Pocket = Pockets.FindByPredicate([&](const FInventoryPocket& P) { return P.Id == PocketId; });
	if (!Pocket) return EInventoryResult::InvalidPocket;
	if (Profile.Definition)
	{
		if (Pocket->MaxItemMassKg > 0 && Profile.Definition->MassKg > Pocket->MaxItemMassKg) return EInventoryResult::TooHeavy;
		const auto Firearm = FGameplayTag::RequestGameplayTag(TEXT("Item.Category.Weapon.Firearm"), false);
		if (!Pocket->bAllowFirearms && Firearm.IsValid() && Profile.Definition->Category.MatchesTag(Firearm)) return EInventoryResult::Incompatible;
	}
	if (!InventoryGeometry::IsFinite(Position) || Position.X < 0 || Position.Y < 0 || Position.X > Pocket->Size.X || Position.Y > Pocket->Size.Y) return EInventoryResult::OutOfBounds;
	const auto Candidate = Profile.GetTransformedParts(Position, AngleDegrees);
	for (const auto& Part : Candidate)
	{
		for (FVector2D P : Part.Vertices)
			if (P.X < -InventoryGeometry::Tolerance || P.Y < -InventoryGeometry::Tolerance || P.X > Pocket->Size.X + InventoryGeometry::Tolerance || P.Y > Pocket->Size.Y + InventoryGeometry::Tolerance) return EInventoryResult::OutOfBounds;
	}
	for (const FInventoryEntry& Entry : Entries)
	{
		if (Entry.PocketId != PocketId || Entry.Item.InstanceId == IgnoredId) continue;
		FInventoryItemProfile Other;
		if (!GetProfile(Entry.ProfileId, Other)) return EInventoryResult::InvalidProfile;
		for (const auto& OtherPart : Other.GetTransformedParts(Entry.Position, Entry.AngleDegrees))
			for (const auto& Part : Candidate) if (Part.Overlaps(OtherPart)) return EInventoryResult::Occupied;
	}
	return EInventoryResult::Success;
}

EInventoryResult UInventoryComponent::CheckPlacement(FName ProfileId, FName PocketId, FVector2D Position, double AngleDegrees) const
{
	return ValidatePlacement(ProfileId, PocketId, Position, AngleDegrees, FGuid());
}

EInventoryResult UInventoryComponent::CheckMove(FGuid InstanceId, FName PocketId, FVector2D Position, double AngleDegrees, bool bAllowReserved) const
{
	if (IsReserved(InstanceId) && !bAllowReserved) return EInventoryResult::InUse;
	const int32 Index = FindItem(InstanceId);
	if (Index == INDEX_NONE) return EInventoryResult::NotFound;
	if (!Entries[Index].Item.IsValid()) return EInventoryResult::InvalidItem;
	return ValidatePlacement(Entries[Index].ProfileId, PocketId, Position, AngleDegrees, InstanceId);
}

EInventoryResult UInventoryComponent::AddItem(const FItemInstance& Item, FName ProfileId, FName PocketId, FVector2D Position, double AngleDegrees)
{
	if (!Item.IsValid()) return EInventoryResult::InvalidItem;
	if (FindItem(Item.InstanceId) != INDEX_NONE) return EInventoryResult::DuplicateId;
	FInventoryItemProfile Profile;
	if (!GetProfile(ProfileId, Profile) || Profile.Definition != Item.Definition) return EInventoryResult::InvalidProfile;
	const EInventoryResult Result = CheckPlacement(ProfileId, PocketId, Position, AngleDegrees);
	if (Result != EInventoryResult::Success) return Result;
	FInventoryEntry Entry;
	Entry.Item = Item;
	Entry.ProfileId = ProfileId;
	Entry.PocketId = PocketId;
	Entry.Position = Position;
	Entry.AngleDegrees = InventoryGeometry::NormalizeAngle(AngleDegrees);
	Entries.Add(Entry);
	OnInventoryChanged.Broadcast();
	return EInventoryResult::Success;
}

EInventoryResult UInventoryComponent::MoveItem(FGuid InstanceId, FName PocketId, FVector2D Position, double AngleDegrees, bool bAllowReserved)
{
	const EInventoryResult Result = CheckMove(InstanceId, PocketId, Position, AngleDegrees, bAllowReserved);
	if (Result != EInventoryResult::Success) return Result;
	FInventoryEntry& Entry = Entries[FindItem(InstanceId)];
	AngleDegrees = InventoryGeometry::NormalizeAngle(AngleDegrees);
	if (Entry.PocketId == PocketId && Entry.Position == Position && Entry.AngleDegrees == AngleDegrees) return EInventoryResult::Success;
	Entry.PocketId = PocketId;
	Entry.Position = Position;
	Entry.AngleDegrees = AngleDegrees;
	OnInventoryChanged.Broadcast();
	return EInventoryResult::Success;
}

EInventoryResult UInventoryComponent::RemoveItem(FGuid InstanceId, FItemInstance& OutItem, bool bAllowReserved)
{
	OutItem = FItemInstance();
	if (IsReserved(InstanceId) && !bAllowReserved) return EInventoryResult::InUse;
	const int32 Index = FindItem(InstanceId);
	if (Index == INDEX_NONE) return EInventoryResult::NotFound;
	OutItem = Entries[Index].Item;
	Entries.RemoveAt(Index);
	ReservedItems.Remove(InstanceId);
	OnInventoryChanged.Broadcast();
	return EInventoryResult::Success;
}

bool UInventoryComponent::ReserveItem(FGuid Id)
{
	if (FindItem(Id) == INDEX_NONE || IsReserved(Id)) return false;
	ReservedItems.Add(Id);
	return true;
}

bool UInventoryComponent::SetLoadedRounds(FGuid Id, int32 Rounds)
{
	const int32 Index = FindItem(Id);
	if (Index == INDEX_NONE || Rounds < 0) return false;
	Entries[Index].Item.LoadedRounds = Rounds;
	return true;
}

const FInventoryItemProfile* UInventoryComponent::FindProfile(const UItemDefinition* Definition) const
{
	return Profiles.FindByPredicate([Definition](const FInventoryItemProfile& Profile) { return Profile.Definition == Definition; });
}

int32 UInventoryComponent::AddRounds(FGuid Target, const UItemDefinition* Rounds, int32 Count)
{
	const int32 Index = FindItem(Target);
	if (Index == INDEX_NONE || !Rounds || Entries[Index].Item.GetRoundType() != Rounds) return 0;
	FItemInstance& Item = Entries[Index].Item;
	const int32 Added = FMath::Clamp(Count, 0, Item.GetRoom());
	if (Added == 0) return 0;
	Item.SetRounds(Item.GetRounds() + Added);
	OnInventoryChanged.Broadcast();
	return Added;
}

int32 UInventoryComponent::MoveRounds(FGuid Sack, FGuid Target, int32 Limit)
{
	const int32 From = FindItem(Sack);
	if (From == INDEX_NONE || Sack == Target || !Entries[From].Item.IsValid() || Entries[From].Item.Definition->Ammo.Role != EAmmoRole::Rounds) return 0;
	const int32 To = FindItem(Target);
	if (To == INDEX_NONE || Entries[To].Item.GetRoundType() != Entries[From].Item.Definition) return 0;
	FItemInstance& Source = Entries[From].Item;
	FItemInstance& Destination = Entries[To].Item;
	const int32 Moved = FMath::Min3(Limit, Source.Quantity, Destination.GetRoom());
	if (Moved <= 0) return 0;
	// Both sides change before anyone is told, so no listener can see a round twice.
	Destination.SetRounds(Destination.GetRounds() + Moved);
	Source.Quantity -= Moved;
	if (Source.Quantity <= 0)
	{
		Entries.RemoveAt(From);
		ReservedItems.Remove(Sack);
	}
	OnInventoryChanged.Broadcast();
	return Moved;
}

EInventoryResult UInventoryComponent::OpenBox(FGuid Box)
{
	const int32 Index = FindItem(Box);
	if (Index == INDEX_NONE) return EInventoryResult::NotFound;
	FInventoryEntry& Entry = Entries[Index];
	if (!Entry.Item.IsValid() || Entry.Item.Definition->Ammo.Role != EAmmoRole::Box) return EInventoryResult::InvalidItem;
	UItemDefinition* Rounds = Entry.Item.Definition->Ammo.Rounds;
	const FInventoryItemProfile* Sack = FindProfile(Rounds);
	if (!Sack) return EInventoryResult::InvalidProfile;
	const EInventoryResult Fits = ValidatePlacement(Sack->Id, Entry.PocketId, Entry.Position, Entry.AngleDegrees, Box);
	if (Fits != EInventoryResult::Success) return Fits;
	int32 Left = Entry.Item.Definition->Ammo.Capacity;
	for (FInventoryEntry& Other : Entries)
	{
		if (Other.PocketId != Entry.PocketId || Other.Item.Definition != Rounds || IsReserved(Other.Item.InstanceId)) continue;
		const int32 Added = FMath::Min(Left, Other.Item.GetRoom());
		Other.Item.Quantity += Added;
		Left -= Added;
	}
	if (Left > 0)
	{
		// The same owned thing, opened: whoever holds it still does.
		Entry.Item.Definition = Rounds;
		Entry.Item.Quantity = Left;
		Entry.ProfileId = Sack->Id;
	}
	else
	{
		Entries.RemoveAt(Index);
		ReservedItems.Remove(Box);
	}
	OnInventoryChanged.Broadcast();
	return EInventoryResult::Success;
}

EInventoryResult UInventoryComponent::SwapMagazine(FGuid GunId, FGuid MagazineId)
{
	const int32 GunIndex = FindItem(GunId), MagazineIndex = FindItem(MagazineId);
	if (GunIndex == INDEX_NONE || MagazineIndex == INDEX_NONE) return EInventoryResult::NotFound;
	if (IsReserved(MagazineId)) return EInventoryResult::InUse;
	FItemInstance& Gun = Entries[GunIndex].Item;
	FInventoryEntry& Stored = Entries[MagazineIndex];
	if (!Gun.IsValid() || !Gun.Definition->IsGun() || !Stored.Item.IsValid() || !Gun.Definition->Ammo.Magazines.Contains(Stored.Item.Definition))
		return EInventoryResult::Incompatible;
	FItemInstance Inserted = Stored.Item, Removed;
	if (Gun.Magazine)
	{
		const FInventoryItemProfile* Profile = FindProfile(Gun.Magazine);
		if (!Profile) return EInventoryResult::InvalidProfile;
		const EInventoryResult Fits = ValidatePlacement(Profile->Id, Stored.PocketId, Stored.Position, Stored.AngleDegrees, MagazineId);
		if (Fits != EInventoryResult::Success) return Fits;
		Removed.InstanceId = Gun.MagazineId;
		Removed.Definition = Gun.Magazine;
		Removed.Quantity = 1;
		Removed.LoadedRounds = Gun.GetRounds();
		Stored.ProfileId = Profile->Id;
	}
	Gun.Magazine = Inserted.Definition;
	Gun.MagazineId = Inserted.InstanceId;
	Gun.LoadedRounds = Inserted.GetRounds();
	if (Removed.Definition) Stored.Item = Removed;
	else Entries.RemoveAt(MagazineIndex);
	OnInventoryChanged.Broadcast();
	return EInventoryResult::Success;
}

EInventoryResult UInventoryComponent::EjectMagazine(FGuid GunId, FName PocketId)
{
	const int32 Index = FindItem(GunId);
	const auto* Pocket = Pockets.FindByPredicate([&](const auto& P) { return P.Id == PocketId; });
	if (Index == INDEX_NONE) return EInventoryResult::NotFound;
	if (!Pocket) return EInventoryResult::InvalidPocket;
	const FItemInstance& Gun = Entries[Index].Item;
	const FInventoryItemProfile* Profile = Gun.Magazine ? FindProfile(Gun.Magazine) : nullptr;
	if (!Profile) return EInventoryResult::InvalidItem;
	for (const double Angle : { 0., 90. })
		for (double Y = 0; Y <= Pocket->Size.Y; Y += 4)
			for (double X = 0; X <= Pocket->Size.X; X += 4)
			{
				if (ValidatePlacement(Profile->Id, PocketId, FVector2D(X, Y), Angle, FGuid()) != EInventoryResult::Success) continue;
				FInventoryEntry Stored;
				Stored.Item.InstanceId = Gun.MagazineId;
				Stored.Item.Definition = Gun.Magazine;
				Stored.Item.Quantity = 1;
				Stored.Item.LoadedRounds = Gun.GetRounds();
				Stored.ProfileId = Profile->Id; Stored.PocketId = PocketId;
				Stored.Position = FVector2D(X, Y); Stored.AngleDegrees = Angle;
				Entries[Index].Item.Magazine = nullptr;
				Entries[Index].Item.MagazineId.Invalidate();
				Entries[Index].Item.LoadedRounds = 0;
				Entries.Add(Stored);
				OnInventoryChanged.Broadcast();
				return EInventoryResult::Success;
			}
	return EInventoryResult::Occupied;
}

bool UInventoryComponent::ConsumeReservedItem(FGuid Id)
{
	const int32 Index = FindItem(Id);
	if (Index == INDEX_NONE || !IsReserved(Id) || !Entries[Index].Item.IsValid()) return false;
	if (--Entries[Index].Item.Quantity == 0) Entries.RemoveAt(Index);
	ReservedItems.Remove(Id);
	OnInventoryChanged.Broadcast();
	return true;
}

bool UInventoryComponent::FindSpace(FGuid Id, FName PocketId, FVector2D& OutPosition) const
{
	const auto* Pocket = Pockets.FindByPredicate([&](const auto& P) { return P.Id == PocketId; });
	FInventoryEntry Entry;
	if (!Pocket || !GetItem(Id, Entry)) return false;
	// Prototype auto-transfer samples positions; ordinary dragging remains continuous.
	for (double Y = 0; Y <= Pocket->Size.Y; Y += 4)
		for (double X = 0; X <= Pocket->Size.X; X += 4)
			if (CheckMove(Id, PocketId, FVector2D(X, Y), Entry.AngleDegrees) == EInventoryResult::Success)
			{
				OutPosition = FVector2D(X, Y);
				return true;
			}
	return false;
}
