#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Gameplay/Player/Inventory/InventoryTypes.h"
#include "InventoryComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FInventoryChangedDelegate);

/** Local, in-memory placement rules. Profiles/pockets are immutable once registered. */
UCLASS(ClassGroup=(Inventory), meta=(BlueprintSpawnableComponent))
class PROTOTYPE3_API UInventoryComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UInventoryComponent();
	UPROPERTY(BlueprintAssignable, Category="Inventory")
	FInventoryChangedDelegate OnInventoryChanged;
	UFUNCTION(BlueprintCallable, Category="Inventory")
	EInventoryResult RegisterProfile(const FInventoryItemProfile& Profile);
	UFUNCTION(BlueprintCallable, Category="Inventory")
	EInventoryResult AddPocket(const FInventoryPocket& Pocket);
	bool RemoveEmptyPocket(FName PocketId);
	/** Caller hands over the instance after success. Duplicate IDs in this inventory are rejected. */
	UFUNCTION(BlueprintCallable, Category="Inventory")
	EInventoryResult AddItem(const FItemInstance& Item, FName ProfileId, FName PocketId, FVector2D Position, double AngleDegrees);
	UFUNCTION(BlueprintCallable, Category="Inventory")
	EInventoryResult MoveItem(FGuid InstanceId, FName PocketId, FVector2D Position, double AngleDegrees, bool bAllowReserved = false);
	/** Removes the whole instance and returns it. Failed operations return an invalid output. */
	UFUNCTION(BlueprintCallable, Category="Inventory")
	EInventoryResult RemoveItem(FGuid InstanceId, FItemInstance& OutItem, bool bAllowReserved = false);
	/** Preview for a new item. CheckMove ignores only the moving instance's silhouette. */
	UFUNCTION(BlueprintPure, Category="Inventory")
	EInventoryResult CheckPlacement(FName ProfileId, FName PocketId, FVector2D Position, double AngleDegrees) const;
	UFUNCTION(BlueprintPure, Category="Inventory")
	EInventoryResult CheckMove(FGuid InstanceId, FName PocketId, FVector2D Position, double AngleDegrees, bool bAllowReserved = false) const;
	UFUNCTION(BlueprintPure, Category="Inventory")
	bool GetItem(FGuid InstanceId, FInventoryEntry& OutEntry) const;
	UFUNCTION(BlueprintPure, Category="Inventory")
	bool GetProfile(FName ProfileId, FInventoryItemProfile& OutProfile) const;
	/** The shape of this item type, or null. Registering another profile makes the pointer invalid. */
	const FInventoryItemProfile* FindProfile(const UItemDefinition* Definition) const;
	UFUNCTION(BlueprintPure, Category="Inventory")
	TArray<FInventoryEntry> GetEntries() const { return Entries; }
	UFUNCTION(BlueprintPure, Category="Inventory")
	TArray<FInventoryPocket> GetPockets() const { return Pockets; }
	/** Held items keep their storage space reserved until stowed or consumed. */
	bool ReserveItem(FGuid Id);
	void ReleaseItem(FGuid Id) { ReservedItems.Remove(Id); }
	bool IsReserved(FGuid Id) const { return ReservedItems.Contains(Id); }
	bool ConsumeReservedItem(FGuid Id);
	/** Changes the rounds stored in a firearm the player owns. */
	bool SetLoadedRounds(FGuid Id, int32 Rounds);
	/** Moves as many rounds as fit from a sack into a sack, magazine or hand-loaded gun of the same type. An empty sack is gone. */
	int32 MoveRounds(FGuid Sack, FGuid Target, int32 Limit = MAX_int32);
	/** Adds rounds that come from outside this inventory, up to the free room. Returns how many were taken. */
	int32 AddRounds(FGuid Target, const UItemDefinition* Rounds, int32 Count);
	/** The box becomes a sack of its rounds in the same place, after filling sacks already in that storage. */
	EInventoryResult OpenBox(FGuid Box);
	/** Puts a stored magazine in the gun. The one that was inside takes its place, with the rounds it has left. */
	EInventoryResult SwapMagazine(FGuid Gun, FGuid Magazine);
	/** Takes the magazine out of a gun and puts it, with its rounds, in the first free space of a storage. */
	EInventoryResult EjectMagazine(FGuid Gun, FName Pocket);
	bool FindSpace(FGuid Id, FName Pocket, FVector2D& OutPosition) const;
private:
	friend class UZoneTravelComponent;
	TSet<FGuid> ReservedItems;
	UPROPERTY(Transient)
	TArray<FInventoryItemProfile> Profiles;
	UPROPERTY(Transient)
	TArray<FInventoryPocket> Pockets;
	UPROPERTY(Transient)
	TArray<FInventoryEntry> Entries;
	int32 FindItem(FGuid Id) const;
	EInventoryResult ValidatePlacement(FName ProfileId, FName PocketId, FVector2D Position, double AngleDegrees, FGuid IgnoredId) const;
};
