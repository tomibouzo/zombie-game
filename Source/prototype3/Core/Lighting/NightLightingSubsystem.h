#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "NightLightingSubsystem.generated.h"

class APostProcessVolume;
class UTextureCube;

/**
 * Applies UNightLightingSettings when Play begins. The saved maps keep their bright working
 * light, so levels stay easy to edit. The unused template maps are left alone.
 */
UCLASS()
class PROTOTYPE3_API UNightLightingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	UNightLightingSubsystem();
	virtual void OnWorldBeginPlay(UWorld& World) override;
	void ApplyNight();
	/** Shows the player's saved brightness in every running world. */
	static void RefreshBrightness();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void ApplyBrightness();
	UPROPERTY() TObjectPtr<UTextureCube> FlatSky;
	UPROPERTY(Transient) TObjectPtr<APostProcessVolume> Exposure;
};
