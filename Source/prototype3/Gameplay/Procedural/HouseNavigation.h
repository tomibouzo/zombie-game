#pragma once

#include "Gameplay/Procedural/HouseLayout.h"

/** Route settings, door-graph measurements and house connection rules; independent of world/mesh state. */
class PROTOTYPE3_API FHouseNavigation
{
public:
	static int32 MinimumRoomCount(const FHouseGenerationSettings& Settings);
	static int32 TargetDepth(const FHouseNavigationSettings& Settings);
	static bool ValidateSettings(const FHouseGenerationSettings& Settings, FString& OutError);
	static FHouseNavigationReport Measure(const FHouseLayout& Layout);
	/** Doorway grammar; sharing a solid wall does not imply a connection. */
	static bool IsResidentialConnectionAllowed(EHouseRoomType A, EHouseRoomType B);
	/** Route depth, dead ends and allowed doors of a planned house. */
	static bool ValidatePlan(const FHouseGenerationSettings& Settings, const FHouseLayout& Layout, FString& OutError);
	static FString Describe(const FHouseGenerationSettings& Settings, const FHouseNavigationReport& Report);
};
