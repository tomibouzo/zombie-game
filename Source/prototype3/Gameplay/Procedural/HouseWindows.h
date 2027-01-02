#pragma once
#include "Gameplay/Procedural/HouseLayout.h"

/** Window openings on exterior walls. Each room has one window shape, shared by all its walls. */
class FHouseWindows
{
public:
	static void Generate(const FHouseGenerationSettings& S, FHouseLayout& Layout);
	static bool Validate(const FHouseGenerationSettings& S, const FHouseWall& Wall, FString& OutError);
};
