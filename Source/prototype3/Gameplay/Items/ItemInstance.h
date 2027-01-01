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

	/** Rounds in a firearm. Negative means never recorded, as in older saves and new items: a full magazine. */
	UPROPERTY(BlueprintReadOnly, Category="Item")
	int32 LoadedRounds = INDEX_NONE;

	int32 GetLoadedRounds(int32 MagazineSize) const { return LoadedRounds < 0 ? MagazineSize : FMath::Min(LoadedRounds, MagazineSize); }

	/** Returns an invalid instance if the definition or requested quantity is invalid. */
	static FItemInstance Create(UItemDefinition* InDefinition, int32 InQuantity = 1);

	bool IsValid() const;
};
