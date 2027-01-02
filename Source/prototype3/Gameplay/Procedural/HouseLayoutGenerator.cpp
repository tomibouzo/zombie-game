#include "Gameplay/Procedural/HouseBuildingType.h"
#include "Gameplay/Procedural/HouseFurnishing.h"
#include "Gameplay/Procedural/HouseHousehold.h"
#include "Gameplay/Procedural/HouseNavigation.h"
#include "Gameplay/Procedural/HouseRoomLists.h"
#include "Gameplay/Procedural/HouseRoomRules.h"
#include "Gameplay/Procedural/HouseSizing.h"
#include "Gameplay/Procedural/HouseStory.h"
#include "Gameplay/Procedural/HouseWindows.h"
#include "Math/RandomStream.h"

// The main building generator. Each step below is a separate part with one job.

namespace
{
	void DescribeBuilding(const FHouseGenerationSettings& S, FHouseLayout& L)
	{
		L.Navigation = FHouseNavigation::Measure(L);
		L.Navigation.Summary = FHouseNavigation::Describe(S, L.Navigation);
		const FIntPoint Actual = FHouseSizing::Footprint(S, L);
		if (S.bRequireExactFootprint)
			L.SizeSummary = FString::Printf(TEXT("Exact footprint %d x %d cells (%.1f x %.1f m); %d rooms including hallways. Room labels show clear internal dimensions."),
				Actual.X, Actual.Y, Actual.X * S.CellSize / 100.f, Actual.Y * S.CellSize / 100.f, L.Rooms.Num());
		else
			L.SizeSummary = FString::Printf(TEXT("%.1f x %.1f m | %.1f m2 footprint | envelope %.1f x %.1f m. Room labels show clear internal dimensions."),
				Actual.X * S.CellSize / 100.f, Actual.Y * S.CellSize / 100.f, Actual.X * Actual.Y * FMath::Square(S.CellSize / 100.f), S.WidthCells * S.CellSize / 100.f, S.DepthCells * S.CellSize / 100.f);
	}
}

bool FHouseLayoutGenerator::Generate(const FHouseGenerationSettings& S, FHouseLayout& OutLayout, FString& OutError)
{
	OutLayout = FHouseLayout();
	if (S.bUseGenerationRanges)
	{
		FHouseGenerationSettings Resolved;
		return ResolveRanges(S, Resolved, OutError) && Generate(Resolved, OutLayout, OutError);
	}
	if (!ValidateSettings(S, OutError)) return false;

	const FHouseBuildingType& Building = FHouseBuildingType::Get(S.Navigation.Pattern);
	FRandomStream Random(S.Seed);
	for (int32 Attempt = 0; Attempt < Building.PlanAttempts; ++Attempt)
	{
		FHouseLayout Layout;
		// 1. Rooms, walls and doors: the only step that depends on the type of building.
		if (!Building.Plan(S, Random, Layout, OutError)) continue;
		// 2. Who lives here, and what each bedroom is for.
		if (!FHouseHousehold::Assign(S, Layout, OutError)) return false;
		// 3. Room tags and spawn permissions.
		FHouseRoomRules::Refresh(S, Layout);
		// 4. Windows.
		FHouseWindows::Generate(S, Layout);
		// 5. Furniture.
		if (!FHouseFurnishing::Generate(S, Layout, OutError)) return false;
		// 6. What happened here, and how far it has decayed.
		FHouseStory::Tell(S, Layout);
		// 7. Measurements, then a full check. Never expose an incomplete or disconnected building.
		DescribeBuilding(S, Layout);
		if (Validate(S, Layout, OutError))
		{
			OutLayout = MoveTemp(Layout);
			return true;
		}
		// Another partition cannot satisfy a broken room rule; report it instead of trying again.
		if (Building.PlanAttempts > 1 && !FHouseRoomRules::Validate(S, Layout, OutError)) return false;
	}
	return false;
}

bool FHouseLayoutGenerator::GenerateWithRetries(const FHouseGenerationSettings& Requested,
	FHouseGenerationSettings& EffectiveSettings, FHouseLayout& OutLayout, int32& Attempts, FString& OutError)
{
	OutLayout = FHouseLayout();
	Attempts = 0;
	if (!ResolveRanges(Requested, EffectiveSettings, OutError)) return false;
	// Homes saved before the room lists existed get the missing pieces too.
	if (EffectiveSettings.bUseRoomLists && EffectiveSettings.Household.Profile != EHouseholdProfile::None)
		FHouseRoomLists::AddMissing(EffectiveSettings.FurnitureRules);
	// Repair the common preset/count mismatch, but do not disguise malformed values.
	if (!EffectiveSettings.bRequireExactFootprint && Requested.RoomCount >= 1 && Requested.RoomCount <= 32 &&
		Requested.Navigation.Pattern <= EHouseLayoutPattern::DeepBranches &&
		Requested.Navigation.Difficulty <= EHouseNavigationDifficulty::Custom &&
		FHouseNavigation::TargetDepth(Requested.Navigation) >= 2 && FHouseNavigation::TargetDepth(Requested.Navigation) <= 12)
		EffectiveSettings.RoomCount = FMath::Max(Requested.RoomCount, FHouseNavigation::MinimumRoomCount(Requested));
	// Validate against the permitted envelope first, while still rejecting invalid input dimensions.
	const bool bCanGrow = !EffectiveSettings.bRequireExactFootprint && Requested.bAllowLargerFootprint && Requested.Navigation.Pattern != EHouseLayoutPattern::LegacyRandom && Requested.Navigation.Pattern != EHouseLayoutPattern::ConnectedOffice &&
		Requested.WidthCells >= 3 && Requested.WidthCells <= 64 && Requested.DepthCells >= 3 && Requested.DepthCells <= 64;
	FHouseGenerationSettings ValidationSettings = EffectiveSettings;
	if (bCanGrow)
	{
		ValidationSettings.WidthCells = FMath::Max(24, Requested.WidthCells);
		ValidationSettings.DepthCells = FMath::Max(24, Requested.DepthCells);
	}
	if (!ValidateSettings(ValidationSettings, OutError))
	{
		if (EffectiveSettings.bRequireExactFootprint)
			OutError = FString::Printf(TEXT("Resolved %d x %d cells and %d rooms: %s"),
				EffectiveSettings.WidthCells, EffectiveSettings.DepthCells, EffectiveSettings.RoomCount, *OutError);
		return false;
	}
	for (int32 Attempt = 0; Attempt < 16; ++Attempt)
	{
		++Attempts;
		// Try the requested envelope first; changing seed alone cannot solve an undersized footprint.
		if (bCanGrow && Attempt == 4)
		{
			EffectiveSettings.WidthCells = ValidationSettings.WidthCells;
			EffectiveSettings.DepthCells = ValidationSettings.DepthCells;
		}
		EffectiveSettings.Seed = static_cast<int32>(static_cast<uint32>(Requested.Seed) + 0x9E3779B9u * static_cast<uint32>(Attempt));
		if (Generate(EffectiveSettings, OutLayout, OutError))
		{
			OutError.Reset();
			return true;
		}
	}
	OutError = FString::Printf(TEXT("No suitable house found after %d seed attempts (%d x %d cells, %d rooms%s). Last reason: %s"),
		Attempts, EffectiveSettings.WidthCells, EffectiveSettings.DepthCells, EffectiveSettings.RoomCount,
		EffectiveSettings.bRequireExactFootprint ? TEXT(", exact resolved values") : TEXT(""), *OutError);
	return false;
}

bool FHouseLayoutGenerator::ResolveRanges(const FHouseGenerationSettings& Requested,
	FHouseGenerationSettings& Resolved, FString& OutError)
{
	Resolved = Requested;
	OutError.Reset();
	if (!Requested.bUseGenerationRanges) return true;
	const FHouseGenerationRanges& R = Requested.GenerationRanges;
	auto Valid = [](const FHouseIntegerRange& Bounds, int32 Minimum, int32 Maximum)
	{
		return Bounds.Min >= Minimum && Bounds.Max <= Maximum && Bounds.Min <= Bounds.Max;
	};
	if (!Valid(R.WidthCells, 3, 64) || !Valid(R.DepthCells, 3, 64) || !Valid(R.RoomCount, 1, 32))
	{
		OutError = TEXT("Generation ranges require Min <= Max, width/depth of 3..64 cells, and 1..32 rooms. Equal bounds select a fixed value.");
		return false;
	}
	// A separate stream keeps range selection independent of layout/furniture draws and retry seeds.
	FRandomStream Random(static_cast<int32>(static_cast<uint32>(Requested.Seed) ^ 0xA511E9B3u));
	Resolved.WidthCells = Random.RandRange(R.WidthCells.Min, R.WidthCells.Max);
	Resolved.DepthCells = Random.RandRange(R.DepthCells.Min, R.DepthCells.Max);
	Resolved.RoomCount = Random.RandRange(R.RoomCount.Min, R.RoomCount.Max);
	Resolved.bUseGenerationRanges = false;
	Resolved.bRequireExactFootprint = true;
	Resolved.bAllowLargerFootprint = false;
	return true;
}
