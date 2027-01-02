#include "Gameplay/Procedural/HouseOriginalPlan.h"
#include "Gameplay/Procedural/HouseWalls.h"
#include "Math/RandomStream.h"

namespace
{
	void AssignRoomTypes(FHouseLayout& Layout, int32 EntranceRoom)
	{
		for (FHouseRoom& Room : Layout.Rooms) Room.RoomType = EHouseRoomType::Bedroom;
		Layout.Rooms[EntranceRoom].RoomType = EHouseRoomType::LivingRoom;
		int32 Kitchen = INDEX_NONE, BestArea = -1;
		for (const FHouseWall& Wall : Layout.Walls)
		{
			if (Wall.Opening != EHouseOpening::Door || Wall.RoomB == INDEX_NONE) continue;
			const int32 Other = Wall.RoomA == EntranceRoom ? Wall.RoomB : Wall.RoomB == EntranceRoom ? Wall.RoomA : INDEX_NONE;
			if (Other == INDEX_NONE) continue;
			const FIntPoint Size = Layout.Rooms[Other].Max - Layout.Rooms[Other].Min;
			if (Size.X * Size.Y > BestArea) { Kitchen = Other; BestArea = Size.X * Size.Y; }
		}
		if (Kitchen != INDEX_NONE) Layout.Rooms[Kitchen].RoomType = EHouseRoomType::Kitchen;
		if (Layout.Rooms.Num() >= 4)
		{
			int32 Bathroom = INDEX_NONE, Smallest = MAX_int32;
			for (int32 I = 0; I < Layout.Rooms.Num(); ++I)
			{
				if (Layout.Rooms[I].RoomType != EHouseRoomType::Bedroom) continue;
				const FIntPoint Size = Layout.Rooms[I].Max - Layout.Rooms[I].Min;
				if (Size.X * Size.Y < Smallest) { Bathroom = I; Smallest = Size.X * Size.Y; }
			}
			if (Bathroom != INDEX_NONE) Layout.Rooms[Bathroom].RoomType = EHouseRoomType::Bathroom;
		}
	}
}

bool FHouseOriginalPlan::Build(const FHouseGenerationSettings& S, FRandomStream& Random, FHouseLayout& Layout)
{
	Layout = FHouseLayout();
	Layout.FootprintCells = FIntPoint(S.WidthCells, S.DepthCells);
	FHouseRoom Root;
	Root.Max = FIntPoint(S.WidthCells, S.DepthCells);
	Layout.Rooms.Add(Root);
	while (Layout.Rooms.Num() < S.RoomCount)
	{
		struct FSplit { int32 Room; bool bAlongX; int32 Cut; };
		TArray<FSplit> Candidates;
		auto Capacity = [&](FIntPoint Size) { return (Size.X / S.MinRoomCells) * (Size.Y / S.MinRoomCells); };
		int32 TotalCapacity = 0;
		for (const FHouseRoom& Room : Layout.Rooms) TotalCapacity += Capacity(Room.Max - Room.Min);
		for (int32 Index = 0; Index < Layout.Rooms.Num(); ++Index)
		{
			const FIntPoint Size = Layout.Rooms[Index].Max - Layout.Rooms[Index].Min;
			// Preserve enough capacity to reach the requested count, even in tightly packed footprints.
			for (int32 Cut = S.MinRoomCells; Cut <= Size.X - S.MinRoomCells; ++Cut)
				if (TotalCapacity - Capacity(Size) + Capacity(FIntPoint(Cut, Size.Y)) + Capacity(FIntPoint(Size.X - Cut, Size.Y)) >= S.RoomCount)
					Candidates.Add({Index, true, Layout.Rooms[Index].Min.X + Cut});
			for (int32 Cut = S.MinRoomCells; Cut <= Size.Y - S.MinRoomCells; ++Cut)
				if (TotalCapacity - Capacity(Size) + Capacity(FIntPoint(Size.X, Cut)) + Capacity(FIntPoint(Size.X, Size.Y - Cut)) >= S.RoomCount)
					Candidates.Add({Index, false, Layout.Rooms[Index].Min.Y + Cut});
		}
		if (Candidates.IsEmpty()) break;
		const FSplit Split = Candidates[Random.RandRange(0, Candidates.Num() - 1)];
		FHouseRoom& First = Layout.Rooms[Split.Room];
		FHouseRoom Second = First;
		if (Split.bAlongX)
		{
			First.Max.X = Split.Cut;
			Second.Min.X = Split.Cut;
		}
		else
		{
			First.Max.Y = Split.Cut;
			Second.Min.Y = Split.Cut;
		}
		Layout.Rooms.Add(Second);
	}
	if (Layout.Rooms.Num() != S.RoomCount) return false;
	Layout.Walls = FHouseWalls::Build(Layout.FootprintCells, Layout.Rooms);
	TArray<int32> Entrances;
	for (int32 Index = 0; Index < Layout.Walls.Num(); ++Index)
	{
		const FHouseWall& Wall = Layout.Walls[Index];
		if (Wall.RoomB == INDEX_NONE && Wall.Start.Y == 0 && Wall.End.Y == 0 && FHouseWalls::FitsOpening(S, Wall, S.DoorWidth))
			Entrances.Add(Index);
	}
	if (Entrances.IsEmpty()) return false;
	FHouseWall& Entrance = Layout.Walls[Entrances[Random.RandRange(0, Entrances.Num() - 1)]];
	Entrance.Opening = EHouseOpening::Door;
	TSet<int32> Reached;
	Reached.Add(Entrance.RoomA);
	while (Reached.Num() < Layout.Rooms.Num())
	{
		TArray<int32> Frontier;
		for (int32 Index = 0; Index < Layout.Walls.Num(); ++Index)
		{
			const FHouseWall& Wall = Layout.Walls[Index];
			if (Wall.RoomB != INDEX_NONE && Reached.Contains(Wall.RoomA) != Reached.Contains(Wall.RoomB) &&
				FHouseWalls::FitsOpening(S, Wall, S.DoorWidth)) Frontier.Add(Index);
		}
		if (Frontier.IsEmpty()) break;
		FHouseWall& Door = Layout.Walls[Frontier[Random.RandRange(0, Frontier.Num() - 1)]];
		Door.Opening = EHouseOpening::Door;
		Reached.Add(Door.RoomA);
		Reached.Add(Door.RoomB);
	}
	if (Reached.Num() != Layout.Rooms.Num()) return false;
	for (FHouseWall& Wall : Layout.Walls)
	{
		if (Wall.Opening != EHouseOpening::None) continue;
		if (Wall.RoomB != INDEX_NONE && FHouseWalls::FitsOpening(S, Wall, S.DoorWidth) && Random.FRand() < S.ExtraConnectionChance)
			Wall.Opening = EHouseOpening::Door;
	}
	AssignRoomTypes(Layout, Entrance.RoomA);
	return true;
}
