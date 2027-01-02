#pragma once
#include "Gameplay/Procedural/HouseLayout.h"

/** Wall boundaries between rooms, and the doors cut into them. */
class FHouseWalls
{
public:
	/** One wall per shared or exterior edge, in a fixed order. */
	static TArray<FHouseWall> Build(FIntPoint Footprint, const TArray<FHouseRoom>& Rooms);
	static float Length(const FHouseGenerationSettings& S, const FHouseWall& Wall);
	static bool FitsOpening(const FHouseGenerationSettings& S, const FHouseWall& Wall, float Width);
	/** Builds the walls of a planned layout and opens its front door and its planned inner doors. */
	static bool BuildPlanned(const FHouseGenerationSettings& S, FHouseLayout& L, const TArray<FIntPoint>& Connections, FString& Error);
};
