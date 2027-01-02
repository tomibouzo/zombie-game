#pragma once

#include "CoreMinimal.h"

struct FHouseGenerationSettings;
struct FHouseLayout;
class UNightLightingSettings;

enum class EHouseLampState : uint8 { Dead, Steady, CutsOut, FlashesOn };

struct FHouseLampPlan
{
	int32 RoomIndex = INDEX_NONE;
	/** Local to the house: the ceiling above a roof lamp, or the surface under a desk lamp. */
	FVector Position = FVector::ZeroVector;
	bool bDesk = false;
	EHouseLampState State = EHouseLampState::Dead;
	int32 Seed = 0;
};

/** Which lamps a generated building has and where moonlight needs a way in. Data only; the same
 * building seed gives the same plan, and the layout itself is never changed. */
struct PROTOTYPE3_API FHouseNightPlan
{
	TArray<FHouseLampPlan> Lamps;
	/** Local centimetres, always inside a single room's walls. */
	TArray<FBox2D> RoofHoles;

	/** Moonlight is the direction the light travels, local to the house. */
	static FHouseNightPlan Make(const FHouseGenerationSettings& S, const FHouseLayout& Layout, int32 Seed,
		const FVector& Moonlight, const UNightLightingSettings& Lighting);
	static bool HasMoonWindow(const FHouseLayout& Layout, int32 RoomIndex, const FVector& Moonlight);
	/** A steady lamp, or one that is mostly on. */
	bool HasDependableLamp(int32 RoomIndex) const;
};
