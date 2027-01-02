#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Gameplay/Procedural/Encounter/HouseNightPlan.h"
#include "HouseLamp.generated.h"

class UPointLightComponent;
class UStaticMeshComponent;

/** A roof or desk lamp in a generated building. Most are dead; some work and some flicker.
 * Simple shapes for now, without collision, so it never affects movement or navigation. */
UCLASS(NotPlaceable)
class PROTOTYPE3_API AHouseLamp : public AActor
{
	GENERATED_BODY()
public:
	AHouseLamp();
	void Setup(const FHouseLampPlan& Plan);
	bool IsLit() const;

private:
	void SetLit(bool bLit);
	void Flicker();

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Stem;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Shade;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Bulb;
	UPROPERTY() TObjectPtr<UPointLightComponent> Light;
	EHouseLampState State = EHouseLampState::Dead;
	FRandomStream Random;
	FTimerHandle Timer;
	/** Changes left in the current burst of flickering. */
	int32 BurstLeft = 0;
};
