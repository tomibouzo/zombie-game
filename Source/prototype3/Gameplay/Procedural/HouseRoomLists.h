#pragma once
#include "Gameplay/Procedural/HouseLayout.h"

/** What each room of a home should contain, beyond its basic furniture. */
class PROTOTYPE3_API FHouseRoomLists
{
public:
	/** Adds the listed pieces a furniture catalogue does not have yet. Existing rules keep their place and values. */
	static void AddMissing(TArray<FHouseFurnitureRule>& Rules);
};
