#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Object.h"
#include "ItemActionData.generated.h"

/** Semantic item action data. Physical key bindings belong to player controls settings. */
UCLASS(Abstract, BlueprintType, EditInlineNew, DefaultToInstanced)
class PROTOTYPE3_API UItemActionData : public UObject
{
	GENERATED_BODY()

public:
	virtual bool IsValidActionData() const { return true; }
};

/** A timed consumable: hold for UseSeconds, then the item is spent and its effects apply once. Independent of the input button. */
UCLASS(BlueprintType, EditInlineNew)
class PROTOTYPE3_API UHealingItemActionData : public UItemActionData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Item|Healing", meta=(ClampMin="0.01", Units="s"))
	float UseSeconds = 3.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Item|Healing", meta=(ClampMin="0.001"))
	double HealAmount = 0.0;
	/** Refills stamina, and running and sprinting then cost less for this long. Zero leaves stamina alone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Item|Stamina", meta=(ClampMin="0", Units="s"))
	float StaminaEaseSeconds = 0.0f;

	virtual bool IsValidActionData() const override;
};

/** Declares an intended use while its execution and tuning are still future work. */
UCLASS(BlueprintType, EditInlineNew)
class PROTOTYPE3_API UIntentItemActionData : public UItemActionData
{
	GENERATED_BODY()

public:
	/** A concrete Item.Action tag; this is not an input binding or an executable handler. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Item|Action", meta=(Categories="Item.Action"))
	FGameplayTag ActionTag;

	virtual bool IsValidActionData() const override;
};
