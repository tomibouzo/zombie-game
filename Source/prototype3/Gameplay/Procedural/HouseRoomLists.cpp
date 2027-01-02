#include "Gameplay/Procedural/HouseRoomLists.h"

void FHouseRoomLists::AddMissing(TArray<FHouseFurnitureRule>& Rules)
{
	using EType = EHouseFurnitureType;
	using ERoom = EHouseRoomType;
	using EPurpose = EHouseRoomPurpose;
	auto Add = [&](EType Type, FVector Size, ERoom Room, TArray<EPurpose> Purposes, bool bEssential, float Clearance, bool bCenter = false,
		EHouseFurnishingDensity Density = EHouseFurnishingDensity::Standard)
	{
		FHouseFurnitureRule Rule;
		Rule.Type = Type;
		Rule.Size = Size;
		Rule.AllowedRooms.Add(Room);
		Rule.AllowedPurposes = MoveTemp(Purposes);
		Rule.bHouseholdOnly = true;
		Rule.bEssential = bEssential;
		Rule.MinimumDensity = Density;
		Rule.FrontClearance = Clearance;
		Rule.bPreferCenter = bCenter;
		if (Rules.Num() < 64 && !Rules.ContainsByPredicate([&](const FHouseFurnitureRule& Other)
			{ return Other.Type == Rule.Type && Other.AllowedRooms == Rule.AllowedRooms && Other.AllowedPurposes == Rule.AllowedPurposes; }))
			Rules.Add(Rule);
	};
	// Essential pieces also appear in sparse homes. Sizes are width, depth, height in centimetres,
	// then the free space kept in front. Small pieces keep little, so that loot still has floor to land on.
	Add(EType::TVStand, FVector(140, 45, 55), ERoom::LivingRoom, {}, true, 50);
	Add(EType::Armchair, FVector(85, 85, 85), ERoom::LivingRoom, {}, false, 60);
	Add(EType::Bookshelf, FVector(90, 35, 190), ERoom::LivingRoom, {}, false, 55);

	Add(EType::Stove, FVector(60, 65, 90), ERoom::Kitchen, {}, true, 80);
	Add(EType::DiningTable, FVector(120, 80, 75), ERoom::Kitchen, {}, true, 70, true);
	Add(EType::DiningChair, FVector(45, 50, 90), ERoom::Kitchen, {}, true, 55);

	Add(EType::Bathtub, FVector(160, 70, 55), ERoom::Bathroom, {}, true, 60);

	Add(EType::Dresser, FVector(100, 45, 85), ERoom::Bedroom, {EPurpose::PrimaryBedroom, EPurpose::GuestBedroom}, false, 60);
	Add(EType::Bookshelf, FVector(80, 30, 120), ERoom::Bedroom, {EPurpose::ChildBedroom}, false, 55);
	// Children's rooms only get a desk at Full density, so its chair waits for the same.
	Add(EType::Chair, FVector(45, 45, 80), ERoom::Bedroom, {EPurpose::ChildBedroom}, false, 60, false, EHouseFurnishingDensity::Full);

	Add(EType::HallTable, FVector(80, 30, 80), ERoom::Hallway, {}, false, 50);
}
