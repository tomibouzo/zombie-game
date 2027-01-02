#include "Gameplay/Procedural/HouseBuildingType.h"
#include "Gameplay/Procedural/HouseNavigation.h"
#include "Gameplay/Procedural/HouseOfficePlan.h"
#include "Gameplay/Procedural/HouseOriginalPlan.h"
#include "Gameplay/Procedural/HouseResidentialPlan.h"
#include "Gameplay/Procedural/HouseWalls.h"

namespace
{
	bool CheckHouseRooms(const FHouseGenerationSettings&, const FHouseLayout& L, FString& Error)
	{
		int32 Counts[5] = {};
		for (const FHouseRoom& Room : L.Rooms)
		{
			if (Room.RoomType > EHouseRoomType::Hallway) { Error = TEXT("Unknown or incompatible room type."); return false; }
			++Counts[static_cast<int32>(Room.RoomType)];
		}
		if (Counts[0] != 1 || Counts[1] != (L.Rooms.Num() >= 2 ? 1 : 0) || Counts[3] != (L.Rooms.Num() >= 4 ? 1 : 0))
		{ Error = TEXT("Room type counts do not match the house program."); return false; }
		return true;
	}

	bool PlanHouse(const FHouseGenerationSettings& S, FRandomStream&, FHouseLayout& L, FString& Error)
	{
		TArray<FIntPoint> Connections;
		return FHouseResidentialPlan::Build(S, L, Connections, Error) && FHouseWalls::BuildPlanned(S, L, Connections, Error);
	}

	bool CheckPlannedHouse(const FHouseGenerationSettings& S, const FHouseLayout& L, FString& Error)
	{
		if (!CheckHouseRooms(S, L, Error)) return false;
		if (!L.Rooms.ContainsByPredicate([](const FHouseRoom& Room) { return Room.RoomType == EHouseRoomType::Bedroom; }))
		{ Error = TEXT("Planned houses require at least one bedroom."); return false; }
		return FHouseNavigation::ValidatePlan(S, L, Error);
	}

	bool PlanOffice(const FHouseGenerationSettings& S, FRandomStream&, FHouseLayout& L, FString& Error)
	{
		TArray<FIntPoint> Connections;
		return FHouseOfficePlan::Build(S, L, Connections, Error) && FHouseWalls::BuildPlanned(S, L, Connections, Error);
	}

	bool CheckOffice(const FHouseGenerationSettings&, const FHouseLayout& L, FString& Error)
	{
		return FHouseOfficePlan::Validate(L, Error);
	}

	bool PlanOriginal(const FHouseGenerationSettings& S, FRandomStream& Random, FHouseLayout& L, FString& Error)
	{
		if (FHouseOriginalPlan::Build(S, Random, L)) return true;
		Error = TEXT("Could not fit a connected layout in 64 attempts. Reduce room count/opening width or enlarge the footprint.");
		return false;
	}
}

const FHouseBuildingType& FHouseBuildingType::Get(EHouseLayoutPattern Pattern)
{
	static const FHouseBuildingType House = {EHouseRoomType::LivingRoom, 1, PlanHouse, CheckPlannedHouse};
	static const FHouseBuildingType Office = {EHouseRoomType::Reception, 1, PlanOffice, CheckOffice};
	static const FHouseBuildingType Original = {EHouseRoomType::LivingRoom, 64, PlanOriginal, CheckHouseRooms};
	switch (Pattern)
	{
	case EHouseLayoutPattern::ConnectedOffice: return Office;
	case EHouseLayoutPattern::LegacyRandom: return Original;
	default: return House;
	}
}
