#include "Gameplay/Items/ItemDefinition.h"

#include "Gameplay/Items/ItemActionData.h"

bool UItemDefinition::HasValidAmmo() const
{
	const bool bRounds = Ammo.Rounds && Ammo.Rounds->Ammo.Role == EAmmoRole::Rounds && Ammo.Capacity >= 1;
	switch (Ammo.Role)
	{
	case EAmmoRole::Box: return bRounds && Ammo.Capacity <= Ammo.Rounds->MaxStackSize;
	case EAmmoRole::Magazine: return bRounds;
	case EAmmoRole::Gun:
		for (const UItemDefinition* Magazine : Ammo.Magazines)
			if (!Magazine || Magazine->Ammo.Role != EAmmoRole::Magazine || !Magazine->HasValidAmmo()) return false;
		return bRounds || !Ammo.Magazines.IsEmpty();
	default: return true;
	}
}

bool UItemDefinition::IsValidDefinition() const
{
	const FGameplayTag ItemCategoryRoot = FGameplayTag::RequestGameplayTag(TEXT("Item.Category"), false);
	return !ItemId.IsNone()
		&& !DisplayName.IsEmpty()
		&& ItemCategoryRoot.IsValid()
		&& Category.MatchesTag(ItemCategoryRoot)
		&& FMath::IsFinite(MassKg)
		&& MassKg > 0.0
		&& MaxStackSize >= 1
		&& HasValidAmmo()
		&& (!PrimaryAction || PrimaryAction->IsValidActionData())
		&& (!SecondaryAction || SecondaryAction->IsValidActionData());
}
