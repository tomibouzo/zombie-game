#pragma once

#include "CoreMinimal.h"

class ADroppedItem;
class APawn;
class UInventoryComponent;
class UItemDefinition;

/** Testing help behind Pause > Options > Debug: puts any item of the game on the floor. */
namespace DebugItemDrop
{
	/** Every item asset under Content, by name. New assets appear here on their own. */
	PROTOTYPE3_API TArray<UItemDefinition*> FindItems();
	/** Why this item cannot be dropped yet, or empty. A new asset also needs a floor model and a backpack shape. */
	PROTOTYPE3_API FString GetProblem(const UItemDefinition* Definition, const UInventoryComponent* Inventory);
	/** A free piece of floor within reach, in front of the player when possible. Works while the game is paused. */
	PROTOTYPE3_API FTransform FindPlace(APawn* Player, const FVector& HalfExtent);
	/** Drops a new item, ready to use: guns and magazines are full, and a sack holds as many rounds as it can. */
	PROTOTYPE3_API ADroppedItem* Drop(UItemDefinition* Definition, APawn* Player, FString& Error);
}
