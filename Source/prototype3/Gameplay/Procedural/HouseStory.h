#pragma once
#include "Gameplay/Procedural/HouseLayout.h"

/** Shows what happened in a finished building and how far it has decayed: furniture knocked out of place,
 * then debris on floors and walls. Walking routes, doorways and the space kept for loot always survive. */
class PROTOTYPE3_API FHouseStory
{
public:
	static void Tell(const FHouseGenerationSettings& S, FHouseLayout& L);
	static bool ValidateSettings(const FHouseGenerationSettings& S, FString& OutError);
	static bool Validate(const FHouseGenerationSettings& S, const FHouseLayout& L, FString& OutError);
	/** Raised pieces could hide loot, so they only lie where loot never spawns. */
	static bool IsRaised(const FHouseDebris& Piece) { return Piece.Size.Z > 3; }
	/** Axis-aligned floor rectangle around a piece. */
	static FBox2D Footprint(const FHouseDebris& Piece);
	/** Floor that loot already avoids: in front of furniture and around doorways. */
	static TArray<FBox2D> LootFreeZones(const FHouseGenerationSettings& S, const FHouseLayout& L, int32 RoomIndex);
};
