#pragma once

#include "CoreMinimal.h"
#include "ItemInstance.generated.h"

class UItemDefinition;

/** One owned item or future homogeneous stack; placement belongs to its container. */
USTRUCT(BlueprintType)
struct PROTOTYPE3_API FItemInstance
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Item")
	FGuid InstanceId;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	TObjectPtr<UItemDefinition> Definition = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	int32 Quantity = 0;

	/** Rounds in a magazine, or ready in a gun. Negative means never recorded, as in older saves: full. */
	UPROPERTY(BlueprintReadOnly, Category="Item")
	int32 LoadedRounds = INDEX_NONE;

	/** The magazine inside a gun. It keeps its own identity while it is there. Empty when the gun has none. */
	UPROPERTY(BlueprintReadOnly, Category="Item")
	TObjectPtr<UItemDefinition> Magazine = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	FGuid MagazineId;

	int32 GetLoadedRounds(int32 MagazineSize) const { return LoadedRounds < 0 ? MagazineSize : FMath::Min(LoadedRounds, MagazineSize); }

	/** Rounds this box, magazine or gun holds when full, or the most this sack can hold. Zero for a gun without a magazine. */
	int32 GetCapacity() const;
	/** Rounds inside now, whatever kind of ammunition item this is. */
	int32 GetRounds() const;
	/** Rounds that could still be added by hand, to a sack, a magazine or a gun without magazines. */
	int32 GetRoom() const;
	void SetRounds(int32 Count);
	/** The only rounds this item holds, or null. */
	UItemDefinition* GetRoundType() const;
	/** The name, with the number of rounds where that matters. */
	FString GetLabel() const;
	/** Brings an item from an older save up to date: a gun saved before magazines existed gets one with the same rounds. */
	void UpdateFromOlderSave(bool bHadMagazines);

	/** A new gun is loaded, a new magazine is empty. Returns an invalid instance if the definition or requested quantity is invalid. */
	static FItemInstance Create(UItemDefinition* InDefinition, int32 InQuantity = 1);

	bool IsValid() const;
};
