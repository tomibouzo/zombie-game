#include "Gameplay/Procedural/HouseBuildingType.h"
#include "Gameplay/Procedural/HouseFurnishing.h"
#include "Gameplay/Procedural/HouseHousehold.h"
#include "Gameplay/Procedural/HouseNavigation.h"
#include "Gameplay/Procedural/HouseRoomRules.h"
#include "Gameplay/Procedural/HouseSizing.h"
#include "Gameplay/Procedural/HouseStory.h"
#include "Gameplay/Procedural/HouseWalls.h"
#include "Gameplay/Procedural/HouseWindows.h"

// Checks on the settings before generation, and on the finished building after it.

bool FHouseLayoutGenerator::ValidateSettings(const FHouseGenerationSettings& S, FString& OutError)
{
	if (S.FurnitureArrangementAttempts < 1 || S.FurnitureArrangementAttempts > 8)
	{ OutError = TEXT("Furniture Arrangement Attempts must be between 1 and 8."); return false; }
	OutError.Reset();
	if (S.bUseGenerationRanges)
	{
		FHouseGenerationSettings Resolved;
		return ResolveRanges(S, Resolved, OutError) && ValidateSettings(Resolved, OutError);
	}
	if (S.MinRoomCells < 3 || S.MinRoomCells > 32 || S.WidthCells < 3 ||
		S.DepthCells < 3 || S.WidthCells > 64 || S.DepthCells > 64 ||
		S.RoomCount < 1 || S.RoomCount > 32 ||
		(S.Navigation.Pattern == EHouseLayoutPattern::LegacyRandom && S.RoomCount > (S.WidthCells / S.MinRoomCells) * (S.DepthCells / S.MinRoomCells)))
	{
		OutError = TEXT("Use a 3..64 cell footprint, minimum room side 3..32, and 1..32 rooms that fit the footprint.");
		return false;
	}
	const float Dimensions[] = {S.CellSize, S.WallHeight, S.WallThickness, S.SlabThickness,
		S.DoorWidth, S.DoorHeight, S.WindowWidth, S.WindowHeight, S.WindowSillHeight, S.WindowSpacing, S.WalkwayWidth};
	for (const float Value : Dimensions)
	{
		if (!FMath::IsFinite(Value) || Value <= 0.0f || Value > 10000.0f)
		{
			OutError = TEXT("Dimensions must be finite, positive, and no greater than 10000 cm.");
			return false;
		}
	}
	if (S.CellSize < 100.0f || S.CellSize > 500.0f || S.WallThickness > S.CellSize * 0.5f ||
		S.DoorWidth < 100.0f || S.DoorHeight < 210.0f || S.WindowWidth < 50.0f ||
		S.DoorHeight + S.WallThickness > S.WallHeight ||
		S.WindowSillHeight + S.WindowHeight + S.WallThickness > S.WallHeight ||
		(S.Navigation.Pattern == EHouseLayoutPattern::LegacyRandom && FMath::Max(S.DoorWidth, S.WindowWidth) + 2.0f * S.WallThickness > S.MinRoomCells * S.CellSize) ||
		!FMath::IsFinite(S.ExtraConnectionChance) || S.ExtraConnectionChance < 0.0f || S.ExtraConnectionChance > 1.0f)
	{
		OutError = TEXT("Check cell size (100..500 cm), opening clearances (door at least 100 x 210 cm), wall dimensions and connection chance (0..1).");
		return false;
	}
	if (!FMath::IsFinite(S.WindowSizeVariation) || S.WindowSizeVariation < 0 || S.WindowSizeVariation > 0.75f ||
		!FMath::IsFinite(S.WindowChance) || S.WindowChance < 0 || S.WindowChance > 1 || S.MaxWindowsPerWall < 0 || S.MaxWindowsPerWall > 6 ||
		S.WindowSpacing < S.WallThickness || S.WindowSpacing < 20 || S.WalkwayWidth < 80 || S.WalkwayWidth > S.DoorWidth ||
		(S.Navigation.Pattern == EHouseLayoutPattern::LegacyRandom && S.WalkwayWidth + S.WallThickness + 10 >= S.MinRoomCells * S.CellSize) || S.FurnitureRules.Num() > 64)
	{
		OutError = TEXT("Check window variation (0..0.75), chance (0..1), count (0..6), spacing, walkway width, and furniture rules (at most 64).");
		return false;
	}
	for (const FHouseFurnitureRule& Rule : S.FurnitureRules)
	{
		if (Rule.Type >= EHouseFurnitureType::Count || Rule.AllowedRooms.IsEmpty() || Rule.Size.ContainsNaN() ||
			Rule.Size.GetMin() <= 0 || Rule.Size.GetMax() > 10000 || !FMath::IsFinite(Rule.FrontClearance) || Rule.FrontClearance < 50 || Rule.FrontClearance > 1000)
		{
			OutError = TEXT("Furniture rules need a valid type, allowed rooms, positive bounded dimensions, and front clearance of 50..1000 cm.");
			return false;
		}
		if (Rule.MinimumDensity > EHouseFurnishingDensity::Full) { OutError = TEXT("Unknown furniture density."); return false; }
		for (EHouseRoomPurpose Purpose : Rule.AllowedPurposes)
			if (Purpose > EHouseRoomPurpose::Storage) { OutError = TEXT("Unknown furniture purpose."); return false; }
		for (EHouseFurnitureStyle Style : Rule.AllowedStyles)
			if (Style > EHouseFurnitureStyle::MixedSecondhand) { OutError = TEXT("Unknown furniture style."); return false; }
		for (EHouseRoomType Type : Rule.AllowedRooms)
			if (Type > EHouseRoomType::Storage) { OutError = TEXT("Unknown room type in furniture rule."); return false; }
	}
	return FHouseSizing::ValidateSettings(S, OutError) && FHouseHousehold::ValidateSettings(S, OutError) && FHouseNavigation::ValidateSettings(S, OutError) && FHouseRoomRules::ValidateSettings(S, OutError) && FHouseStory::ValidateSettings(S, OutError);
}

bool FHouseLayoutGenerator::Validate(const FHouseGenerationSettings& S, const FHouseLayout& Layout, FString& OutError)
{
	if (S.bUseGenerationRanges)
	{
		FHouseGenerationSettings Resolved;
		return ResolveRanges(S, Resolved, OutError) && Validate(Resolved, Layout, OutError);
	}
	if (!ValidateSettings(S, OutError)) return false;
	const FHouseBuildingType& Building = FHouseBuildingType::Get(S.Navigation.Pattern);
	if (Layout.Rooms.Num() != S.RoomCount)
	{
		OutError = TEXT("Room count does not match settings.");
		return false;
	}
	const FIntPoint Actual = FHouseSizing::Footprint(S, Layout);
	if (Actual.X < 1 || Actual.Y < 1 || Actual.X > S.WidthCells || Actual.Y > S.DepthCells)
	{ OutError = TEXT("Generated footprint is outside the requested envelope."); return false; }
	if (S.bRequireExactFootprint && Actual != FIntPoint(S.WidthCells, S.DepthCells))
	{ OutError = TEXT("Generated footprint does not equal the resolved width and depth."); return false; }
	TSet<FIntPoint> Occupied;
	for (const FHouseRoom& Room : Layout.Rooms)
	{
		if (Room.Min.X < 0 || Room.Min.Y < 0 || Room.Max.X <= Room.Min.X || Room.Max.Y <= Room.Min.Y ||
			Room.Max.X > Actual.X || Room.Max.Y > Actual.Y ||
			(S.Navigation.Pattern == EHouseLayoutPattern::LegacyRandom && (Room.Max.X - Room.Min.X < S.MinRoomCells || Room.Max.Y - Room.Min.Y < S.MinRoomCells)))
		{
			OutError = TEXT("Room is out of bounds or below minimum size.");
			return false;
		}
		for (int32 X = Room.Min.X; X < Room.Max.X; ++X)
			for (int32 Y = Room.Min.Y; Y < Room.Max.Y; ++Y)
			{
				const FIntPoint Cell(X, Y);
				if (Occupied.Contains(Cell)) { OutError = TEXT("Rooms overlap."); return false; }
				Occupied.Add(Cell);
			}
	}
	if (Occupied.Num() != Actual.X * Actual.Y)
	{
		OutError = TEXT("Rooms do not cover the footprint.");
		return false;
	}
	const TArray<FHouseWall> Expected = FHouseWalls::Build(Actual, Layout.Rooms);
	if (Expected.Num() != Layout.Walls.Num()) { OutError = TEXT("Missing or duplicated walls."); return false; }
	int32 EntranceCount = 0;
	TSet<int32> Reached;
	for (int32 Index = 0; Index < Expected.Num(); ++Index)
	{
		const FHouseWall& Wall = Layout.Walls[Index];
		const FHouseWall& Boundary = Expected[Index];
		if (Wall.Start != Boundary.Start || Wall.End != Boundary.End || Wall.RoomA != Boundary.RoomA || Wall.RoomB != Boundary.RoomB)
		{
			OutError = TEXT("Wall boundaries are missing, duplicated, or not in canonical order.");
			return false;
		}
		if (Wall.Opening != EHouseOpening::None && Wall.Opening != EHouseOpening::Door && Wall.Opening != EHouseOpening::Window)
		{
			OutError = TEXT("Unknown opening type.");
			return false;
		}
		if (Wall.Opening == EHouseOpening::Door && !FHouseWalls::FitsOpening(S, Wall, S.DoorWidth))
		{
			OutError = TEXT("Opening is too close to a wall junction.");
			return false;
		}
		if (!FHouseWindows::Validate(S, Wall, OutError)) return false;
		if (Wall.Opening == EHouseOpening::Door && Wall.RoomB == INDEX_NONE)
		{
			if (Layout.Rooms[Wall.RoomA].RoomType != Building.Entrance) { OutError = TEXT("Entrance must lead to the building's living room or reception."); return false; }
			++EntranceCount;
			Reached.Add(Wall.RoomA);
		}
	}
	if (EntranceCount != 1) { OutError = TEXT("House must have exactly one entrance."); return false; }
	for (int32 Pass = 0; Pass < Layout.Rooms.Num(); ++Pass)
		for (const FHouseWall& Wall : Layout.Walls)
			if (Wall.Opening == EHouseOpening::Door && Wall.RoomB != INDEX_NONE &&
				(Reached.Contains(Wall.RoomA) || Reached.Contains(Wall.RoomB)))
			{
				Reached.Add(Wall.RoomA);
				Reached.Add(Wall.RoomB);
			}
	if (Reached.Num() != Layout.Rooms.Num()) { OutError = TEXT("A room is unreachable from the entrance."); return false; }
	for (const FHouseRoom& Room : Layout.Rooms)
		if (Room.RoomType > EHouseRoomType::Storage) { OutError = TEXT("Unknown or incompatible room type."); return false; }
	if (!Building.CheckRooms(S, Layout, OutError)) return false;
	return FHouseSizing::Validate(S, Layout, OutError) && FHouseHousehold::Validate(S, Layout, OutError) && FHouseFurnishing::Validate(S, Layout, OutError) && FHouseRoomRules::Validate(S, Layout, OutError) && FHouseStory::Validate(S, Layout, OutError);
}
