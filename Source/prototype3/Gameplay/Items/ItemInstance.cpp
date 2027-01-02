#include "Gameplay/Items/ItemInstance.h"

#include "Gameplay/Items/ItemDefinition.h"

FItemInstance FItemInstance::Create(UItemDefinition* InDefinition, int32 InQuantity)
{
	FItemInstance Result;
	if (::IsValid(InDefinition) && InDefinition->IsValidDefinition()
		&& InQuantity >= 1 && InQuantity <= InDefinition->MaxStackSize)
	{
		Result.InstanceId = FGuid::NewGuid();
		Result.Definition = InDefinition;
		Result.Quantity = InQuantity;
		if (InDefinition->Ammo.Role == EAmmoRole::Magazine) Result.LoadedRounds = 0;
		else if (InDefinition->IsGun()) Result.UpdateFromOlderSave(false);
	}
	return Result;
}

int32 FItemInstance::GetCapacity() const
{
	if (!Definition) return 0;
	switch (Definition->Ammo.Role)
	{
	case EAmmoRole::Rounds: return Definition->MaxStackSize;
	case EAmmoRole::Gun: return Definition->IsLoadedByHand() ? Definition->Ammo.Capacity : Magazine ? Magazine->Ammo.Capacity : 0;
	case EAmmoRole::None: return 0;
	default: return Definition->Ammo.Capacity;
	}
}

int32 FItemInstance::GetRounds() const
{
	if (!Definition) return 0;
	switch (Definition->Ammo.Role)
	{
	case EAmmoRole::Rounds: return Quantity;
	case EAmmoRole::Box: return Definition->Ammo.Capacity;
	case EAmmoRole::None: return 0;
	default: return GetLoadedRounds(GetCapacity());
	}
}

int32 FItemInstance::GetRoom() const
{
	const bool bFillable = Definition && (Definition->Ammo.Role == EAmmoRole::Rounds || Definition->Ammo.Role == EAmmoRole::Magazine || Definition->IsLoadedByHand());
	return bFillable ? FMath::Max(0, GetCapacity() - GetRounds()) : 0;
}

void FItemInstance::SetRounds(int32 Count)
{
	if (Definition && Definition->Ammo.Role == EAmmoRole::Rounds) Quantity = Count;
	else LoadedRounds = Count;
}

UItemDefinition* FItemInstance::GetRoundType() const
{
	if (!Definition) return nullptr;
	if (Definition->Ammo.Role == EAmmoRole::Rounds) return Definition;
	return Magazine ? Magazine->Ammo.Rounds : Definition->Ammo.Rounds;
}

FString FItemInstance::GetLabel() const
{
	if (!Definition) return FString();
	const FString Name = Definition->DisplayName.ToString();
	switch (Definition->Ammo.Role)
	{
	case EAmmoRole::Rounds: return FString::Printf(TEXT("%s x%d"), *Name, Quantity);
	case EAmmoRole::Magazine:
	case EAmmoRole::Gun:
		if (GetCapacity() > 0) return FString::Printf(TEXT("%s (%d/%d)"), *Name, GetRounds(), GetCapacity());
		return Definition->IsGun() ? Name + TEXT(" (no magazine)") : Name;
	default: return Name;
	}
}

void FItemInstance::UpdateFromOlderSave(bool bHadMagazines)
{
	if (!Definition) return;
	// A limit lowered since the save must not make the whole slot unreadable.
	Quantity = FMath::Min(Quantity, Definition->MaxStackSize);
	if (bHadMagazines || !Definition->IsGun()) return;
	if (!Definition->IsLoadedByHand() && !Magazine)
	{
		Magazine = Definition->Ammo.Magazines[0];
		MagazineId = FGuid::NewGuid();
	}
	LoadedRounds = GetRounds();
}

bool FItemInstance::IsValid() const
{
	return InstanceId.IsValid()
		&& ::IsValid(Definition.Get())
		&& Definition->IsValidDefinition()
		&& Quantity >= 1
		&& Quantity <= Definition->MaxStackSize;
}
