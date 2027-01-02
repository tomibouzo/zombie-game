#pragma once
#include "Gameplay/Procedural/HouseLayout.h"

/** The first random layout: cut a rectangle into rooms, join them with doors, then name the rooms. */
class FHouseOriginalPlan
{
public:
	/** One attempt. Random continues across attempts; false means this partition did not work out. */
	static bool Build(const FHouseGenerationSettings& S, FRandomStream& Random, FHouseLayout& Layout);
};
