#include "Gameplay/Procedural/HouseLayout.h"
#include "Gameplay/Procedural/HouseRoomLists.h"

FHouseGenerationSettings::FHouseGenerationSettings()
{
	auto Rule = [&](EHouseFurnitureType Type, EHouseRoomType Room, FVector Size, bool bCenter = false)
	{
		FHouseFurnitureRule Item;
		Item.Type = Type;
		Item.AllowedRooms.Add(Room);
		Item.Size = Size;
		Item.bPreferCenter = bCenter;
		FurnitureRules.Add(Item);
	};
	Rule(EHouseFurnitureType::Bed, EHouseRoomType::Bedroom, FVector(160, 200, 60));
	Rule(EHouseFurnitureType::Wardrobe, EHouseRoomType::Bedroom, FVector(120, 60, 200));
	Rule(EHouseFurnitureType::Sofa, EHouseRoomType::LivingRoom, FVector(200, 90, 90));
	Rule(EHouseFurnitureType::CoffeeTable, EHouseRoomType::LivingRoom, FVector(100, 60, 45), true);
	Rule(EHouseFurnitureType::KitchenCounter, EHouseRoomType::Kitchen, FVector(180, 65, 90));
	Rule(EHouseFurnitureType::Fridge, EHouseRoomType::Kitchen, FVector(70, 70, 180));
	Rule(EHouseFurnitureType::Sink, EHouseRoomType::Bathroom, FVector(65, 50, 85));
	Rule(EHouseFurnitureType::Toilet, EHouseRoomType::Bathroom, FVector(60, 75, 80));
	FurnitureRules[0].AllowedPurposes = {EHouseRoomPurpose::PrimaryBedroom};
	FurnitureRules[1].AllowedPurposes = {EHouseRoomPurpose::PrimaryBedroom, EHouseRoomPurpose::GuestBedroom, EHouseRoomPurpose::ChildBedroom};
	FurnitureRules[1].bEssential = false;
	FurnitureRules[3].bEssential = false;
	auto HouseholdRule = [&](EHouseFurnitureType Type, FVector Size, TArray<EHouseRoomPurpose> Purposes, bool Essential)
	{
		Rule(Type, EHouseRoomType::Bedroom, Size);
		FHouseFurnitureRule& Added = FurnitureRules.Last();
		Added.AllowedPurposes = MoveTemp(Purposes);
		Added.bHouseholdOnly = true;
		Added.bEssential = Essential;
	};
	HouseholdRule(EHouseFurnitureType::SingleBed, FVector(95, 190, 55), {EHouseRoomPurpose::GuestBedroom, EHouseRoomPurpose::ChildBedroom}, true);
	HouseholdRule(EHouseFurnitureType::Desk, FVector(120, 60, 75), {EHouseRoomPurpose::Office}, true);
	HouseholdRule(EHouseFurnitureType::Chair, FVector(50, 50, 85), {EHouseRoomPurpose::Office}, true);
	HouseholdRule(EHouseFurnitureType::BedsideTable, FVector(45, 40, 50), {EHouseRoomPurpose::PrimaryBedroom, EHouseRoomPurpose::GuestBedroom}, false);
	HouseholdRule(EHouseFurnitureType::ToyBox, FVector(70, 40, 45), {EHouseRoomPurpose::ChildBedroom}, false);
	HouseholdRule(EHouseFurnitureType::StorageShelf, FVector(100, 40, 160), {EHouseRoomPurpose::Storage, EHouseRoomPurpose::Office}, true);
	HouseholdRule(EHouseFurnitureType::Desk, FVector(100, 50, 75), {EHouseRoomPurpose::ChildBedroom}, false);
	FurnitureRules.Last().MinimumDensity = EHouseFurnishingDensity::Full;
	for (auto& Furniture : FurnitureRules)
	{
		if (Furniture.Type==EHouseFurnitureType::Sofa || Furniture.Type==EHouseFurnitureType::CoffeeTable) Furniture.AllowedRooms.Add(EHouseRoomType::Reception);
		if (Furniture.Type==EHouseFurnitureType::Desk || Furniture.Type==EHouseFurnitureType::Chair || Furniture.Type==EHouseFurnitureType::StorageShelf) Furniture.AllowedRooms.Add(EHouseRoomType::Office);
		if (Furniture.Type==EHouseFurnitureType::StorageShelf) Furniture.AllowedRooms.Add(EHouseRoomType::Storage);
	}
	FHouseRoomLists::AddMissing(FurnitureRules);
}

void FHouseGenerationSettings::InitializeGenerationRanges()
{
	if (!bUseGenerationRanges || bGenerationRangesInitialized) return;
	GenerationRanges.WidthCells = FHouseIntegerRange(WidthCells, WidthCells);
	GenerationRanges.DepthCells = FHouseIntegerRange(DepthCells, DepthCells);
	GenerationRanges.RoomCount = FHouseIntegerRange(RoomCount, RoomCount);
	bGenerationRangesInitialized = true;
}

void FHouseGenerationSettings::PreserveLoadedGenerationRanges()
{
	const FHouseGenerationRanges Defaults;
	const auto Different = [](const FHouseIntegerRange& A, const FHouseIntegerRange& B) { return A.Min != B.Min || A.Max != B.Max; };
	// Migration for maps saved before the initialization marker existed, including disabled custom ranges.
	if (bUseGenerationRanges || Different(GenerationRanges.WidthCells, Defaults.WidthCells)
		|| Different(GenerationRanges.DepthCells, Defaults.DepthCells) || Different(GenerationRanges.RoomCount, Defaults.RoomCount))
		bGenerationRangesInitialized = true;
}
