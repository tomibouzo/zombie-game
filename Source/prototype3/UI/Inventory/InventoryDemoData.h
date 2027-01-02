#pragma once
#include "CoreMinimal.h"
#include "Gameplay/Player/Inventory/InventoryTypes.h"
class UInventoryComponent;

/** Saved item definitions with provisional inventory profiles, plus geometry fixtures.
 * Never mutates the saved assets. Profile dimensions are logical test units, not SI sizes.
 */
namespace InventoryDemo
{
	bool Populate(UInventoryComponent* Inventory);
	/** Guns other than the pistol, magazines, ammunition boxes and rounds. Logs and leaves out any missing asset. */
	TArray<FInventoryItemProfile> AmmoProfiles();
}
