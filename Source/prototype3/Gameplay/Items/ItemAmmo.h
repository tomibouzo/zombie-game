#pragma once

#include "CoreMinimal.h"
#include "ItemAmmo.generated.h"

class UItemDefinition;

/** What an item has to do with ammunition. Most items have nothing to do with it. */
UENUM(BlueprintType)
enum class EAmmoRole : uint8
{
	None,
	/** Loose rounds of one type. The item's quantity is the number of rounds, kept together in a cloth sack. */
	Rounds,
	/** Opened in the inventory, where it becomes a sack of rounds. */
	Box,
	Magazine,
	Gun
};

USTRUCT(BlueprintType)
struct PROTOTYPE3_API FItemAmmoData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo")
	EAmmoRole Role = EAmmoRole::None;
	/** The only rounds a box holds or a magazine accepts. For a gun, set this only when it is loaded by hand. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo")
	TObjectPtr<UItemDefinition> Rounds = nullptr;
	/** Rounds in a new box, a full magazine, or a full gun that is loaded by hand. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo", meta=(ClampMin="0"))
	int32 Capacity = 0;
	/** The only magazines this gun accepts. A new gun comes with the first one, full. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ammo")
	TArray<TObjectPtr<UItemDefinition>> Magazines;
};

/** How one gun shoots. Provisional values; a standard zombie has 60 health. */
USTRUCT(BlueprintType)
struct PROTOTYPE3_API FGunStats
{
	GENERATED_BODY()

	/** Damage of one bullet, or of one pellet. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0")) float Damage = 30.f;
	/** A hit staggers a zombie when this reaches its interrupt threshold (25). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0")) float Impact = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="1", ClampMax="32")) int32 Pellets = 1;
	/** Keeps firing while the button is held. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun") bool bAutomatic = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0.03", Units="s")) float FireInterval = .3f;
	/** One magazine change, or one round for a gun that is loaded by hand. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0.1", Units="s")) float ReloadSeconds = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="100", Units="cm")) float Range = 6000.f;
	/** Half angle of the shot cone without aiming, while standing still. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", Units="deg")) float HipSpread = 2.f;
	/** Added to it while walking, or while running. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", Units="deg")) float MovingSpread = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", Units="deg")) float RunningSpread = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", Units="deg")) float AimSpread = .25f;
	/** Every shot widens the cone by this much, up to the limit below. It narrows again once the firing stops. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", Units="deg")) float SpreadPerShot = .6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", Units="deg")) float MaxShotSpread = 3.f;
	/** Degrees the cone narrows per second. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0.1")) float SpreadRecovery = 5.f;
	/** The part of the widening above that remains while aiming. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", ClampMax="1")) float AimedShotSpread = .2f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", Units="deg")) float RecoilPitch = .9f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0.01", Units="s")) float AimSeconds = .18f;
	/** Degrees removed from the view while aiming. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0", ClampMax="60", Units="deg")) float AimZoom = 20.f;
	/** TEMPORARY until the stealth rework: multiplies each zombie's hearing radius (700 cm). 4.3 gives about 30 m. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0")) float Loudness = 4.3f;
	/** Pitch of the shared placeholder shot sound: lower sounds heavier. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Gun", meta=(ClampMin="0.2", ClampMax="3")) float SoundPitch = 1.3f;
};
