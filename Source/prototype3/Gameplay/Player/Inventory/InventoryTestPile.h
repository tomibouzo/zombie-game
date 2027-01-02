#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InventoryTestPile.generated.h"

class UInventoryComponent;
class ADroppedItem;

/** Session-only mixed floor items for the prototype inventory test area. */
UCLASS(Config=Game)
class PROTOTYPE3_API AInventoryTestPile : public AActor
{
	GENERATED_BODY()
public:
	AInventoryTestPile();
	virtual void Tick(float DeltaSeconds) override;
	UPROPERTY(Config, EditAnywhere, Category="Inventory test pile", meta=(ClampMin="23", ClampMax="128"))
	int32 ItemCount = 44;
	UPROPERTY(Config, EditAnywhere, Category="Inventory test pile")
	int32 RandomSeed = 7307;
	/** Spawn once for this session; uses the same world items and pickup path as ordinary drops. */
	bool SpawnForPlayer(APawn* Player);
	/** One of each gun, magazine and ammunition box, plus loose rounds, around the player in any map. Returns how many appeared. */
	static int32 DropGunKit(APawn* Player);
	/** True on a computer that has the file Saved/StartWithGuns.txt. Git ignores Saved, so this stays off everywhere else. */
	static bool StartsWithGuns();
	/** One of each gun that is too large for the backpack, on the floor in front of the player. Returns how many appeared. */
	static int32 DropLargeGuns(APawn* Player);
	/** Tops the player up to one of each gun that fits the backpack, two of each box and two of each magazine, one of them full. False if anything did not fit. */
	static bool GiveGuns(UInventoryComponent& Inventory, FName Backpack, TConstArrayView<FName> QuickPockets);
	const TArray<TWeakObjectPtr<ADroppedItem>>& GetSpawnedItems() const { return SpawnedItems; }
private:
	UPROPERTY(Transient) TObjectPtr<UInventoryComponent> Catalog;
	TArray<TWeakObjectPtr<ADroppedItem>> SpawnedItems;
	bool bSpawnAttempted = false;
	float WaitSeconds = 0;
};
