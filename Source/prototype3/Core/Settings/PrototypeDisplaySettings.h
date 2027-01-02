#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "PrototypeDisplaySettings.generated.h"

/** Local picture preferences, saved independently of control bindings, maps and shelter saves. */
UCLASS(Config=GameUserSettings)
class PROTOTYPE3_API UPrototypeDisplaySettings : public UObject
{
	GENERATED_BODY()
public:
	static constexpr int32 DefaultBrightness = 50;
	static constexpr int32 MaxBrightness = 100;

	/** 0 to 100. The default, 50, leaves the designed night unchanged. */
	UPROPERTY(Config)
	int32 Brightness = DefaultBrightness;

	/** Exposure to add to the designed night, from -Range to +Range. Tolerates an edited settings file. */
	float ExposureOffset(float Range) const
	{
		return (FMath::Clamp(Brightness, 0, MaxBrightness) - DefaultBrightness) * Range / DefaultBrightness;
	}
};
