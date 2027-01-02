#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "NightLightingSettings.generated.h"

/**
 * The shared night look: dim moonlight, near-black shadows and a few weak indoor lamps.
 * Edit in Project Settings > Game > Night Lighting. Moon, sky and exposure changes show
 * immediately during Play; lamp and roof changes apply to the next generated building.
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Night Lighting"))
class PROTOTYPE3_API UNightLightingSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

	/** Strength of the main light in every map. */
	UPROPERTY(Config, EditAnywhere, Category="Moon", meta=(ClampMin="0", UIMax="5")) float MoonIntensity = 1.3f;
	UPROPERTY(Config, EditAnywhere, Category="Moon") FLinearColor MoonColor = FLinearColor(.5f, .66f, 1.f);
	/** Degrees above the horizon. Lower angles reach further through windows and cast longer shadows. */
	UPROPERTY(Config, EditAnywhere, Category="Moon", meta=(ClampMin="5", ClampMax="90", Units="deg")) float MoonHeight = 45.f;
	/** Compass direction the light travels towards, the same in every map. */
	UPROPERTY(Config, EditAnywhere, Category="Moon", meta=(ClampMin="-180", ClampMax="180", Units="deg")) float MoonYaw = 150.f;

	/** Faint light from the open sky, so that shadows outside are not fully black. */
	UPROPERTY(Config, EditAnywhere, Category="Sky", meta=(ClampMin="0", UIMax="1")) float SkyIntensity = .15f;
	UPROPERTY(Config, EditAnywhere, Category="Sky") FLinearColor SkyColor = FLinearColor(.35f, .5f, 1.f);

	/** Share of the sky's light that reaches enclosed rooms, so that walls are not lost completely in the dark. */
	UPROPERTY(Config, EditAnywhere, Category="Brightness", meta=(ClampMin="0", ClampMax="1")) float IndoorFill = 1.f;
	/** Fixed picture brightness. Each +1 doubles it and each -1 halves it; it never adapts to the scene. */
	UPROPERTY(Config, EditAnywhere, Category="Brightness", meta=(UIMin="-4", UIMax="4")) float ExposureCompensation = 2.f;
	/** How far Options > Graphics > Brightness can move the picture each way. 1 allows half to double. */
	UPROPERTY(Config, EditAnywhere, Category="Brightness", meta=(ClampMin="0", ClampMax="2")) float PlayerBrightnessRange = 1.f;

	/** Lamps in generated buildings. Turn off to leave moonlight and the flashlight only. */
	UPROPERTY(Config, EditAnywhere, Category="Indoor lamps") bool bIndoorLamps = true;
	/** Share of lamps that still work. The rest are dead. */
	UPROPERTY(Config, EditAnywhere, Category="Indoor lamps", meta=(ClampMin="0", ClampMax="1", EditCondition="bIndoorLamps")) float WorkingShare = .35f;
	/** Share of working lamps that flicker. */
	UPROPERTY(Config, EditAnywhere, Category="Indoor lamps", meta=(ClampMin="0", ClampMax="1", EditCondition="bIndoorLamps")) float FlickeringShare = .6f;
	/** Share of flickering lamps that are on and cut out. The others are off and flash on. */
	UPROPERTY(Config, EditAnywhere, Category="Indoor lamps", meta=(ClampMin="0", ClampMax="1", EditCondition="bIndoorLamps")) float MostlyOnShare = .8f;
	UPROPERTY(Config, EditAnywhere, Category="Indoor lamps", meta=(ClampMin="0", EditCondition="bIndoorLamps")) float CeilingLampIntensity = 900.f;
	UPROPERTY(Config, EditAnywhere, Category="Indoor lamps", meta=(ClampMin="0", EditCondition="bIndoorLamps")) float DeskLampIntensity = 450.f;
	UPROPERTY(Config, EditAnywhere, Category="Indoor lamps", meta=(EditCondition="bIndoorLamps")) FLinearColor LampColor = FLinearColor(1.f, .62f, .32f);

	/** Open a hole in the roof of rooms with no steady lamp and no window facing the moon. */
	UPROPERTY(Config, EditAnywhere, Category="Roof holes") bool bRoofHoles = true;

	/** The direction moonlight travels, the same in every map. */
	FRotator MoonRotation() const { return FRotator(-MoonHeight, MoonYaw, 0); }
};
