#pragma once
#include "Gameplay/Procedural/HouseLayout.h"

struct FRandomStream;

/**
 * What makes one kind of building different from another. Everything else (household, room rules, windows,
 * furniture, checks) is shared and runs in FHouseLayoutGenerator::Generate for every type.
 * To add a building type: write its plan, then add one entry in HouseBuildingType.cpp.
 */
struct FHouseBuildingType
{
	/** Room behind the front door. */
	EHouseRoomType Entrance = EHouseRoomType::LivingRoom;
	/** Plans tried with one seed before giving up. */
	int32 PlanAttempts = 1;
	/** Places rooms, walls and doors. */
	bool (*Plan)(const FHouseGenerationSettings& S, FRandomStream& Random, FHouseLayout& L, FString& Error) = nullptr;
	/** Checks that the building has the rooms and connections its type needs. */
	bool (*CheckRooms)(const FHouseGenerationSettings& S, const FHouseLayout& L, FString& Error) = nullptr;

	static const FHouseBuildingType& Get(EHouseLayoutPattern Pattern);
};
