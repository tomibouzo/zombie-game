#include "Gameplay/Procedural/Encounter/HouseNightPlan.h"
#include "Core/Lighting/NightLightingSettings.h"
#include "Gameplay/Procedural/HouseLayout.h"

bool FHouseNightPlan::HasDependableLamp(int32 RoomIndex) const
{
	return Lamps.ContainsByPredicate([RoomIndex](const FHouseLampPlan& Lamp) { return Lamp.RoomIndex == RoomIndex
		&& (Lamp.State == EHouseLampState::Steady || Lamp.State == EHouseLampState::CutsOut); });
}

bool FHouseNightPlan::HasMoonWindow(const FHouseLayout& Layout, int32 RoomIndex, const FVector& Moonlight)
{
	const FHouseRoom& Room = Layout.Rooms[RoomIndex];
	const FVector2D Travel = FVector2D(Moonlight).GetSafeNormal();
	for (const FHouseWall& Wall : Layout.Walls)
	{
		if (Wall.RoomB != INDEX_NONE || Wall.RoomA != RoomIndex || Wall.Windows.IsEmpty()) continue;
		// Into the room, across the wall. A window only helps when moonlight travels that way.
		const FVector2D Inward = Wall.Start.Y == Wall.End.Y
			? FVector2D(0, Wall.Start.Y == Room.Min.Y ? 1 : -1) : FVector2D(Wall.Start.X == Room.Min.X ? 1 : -1, 0);
		if ((Inward | Travel) > .3) return true;
	}
	return false;
}

FHouseNightPlan FHouseNightPlan::Make(const FHouseGenerationSettings& S, const FHouseLayout& Layout, int32 Seed,
	const FVector& Moonlight, const UNightLightingSettings& Lighting)
{
	FHouseNightPlan Plan;
	FRandomStream Random(static_cast<int32>(HashCombineFast(static_cast<uint32>(Seed), 0x4c414d50u)));
	auto AddLamp = [&](int32 Room, const FVector& Position, bool bDesk)
	{
		FHouseLampPlan& Lamp = Plan.Lamps.AddDefaulted_GetRef();
		Lamp.RoomIndex = Room;
		Lamp.Position = Position;
		Lamp.bDesk = bDesk;
		// Draw every value each time, so changing one share never reshuffles the other lamps.
		const float Works = Random.FRand(), Flickers = Random.FRand(), MostlyOn = Random.FRand();
		Lamp.Seed = Random.RandHelper(MAX_int32);
		if (Works < Lighting.WorkingShare)
			Lamp.State = Flickers >= Lighting.FlickeringShare ? EHouseLampState::Steady
				: MostlyOn < Lighting.MostlyOnShare ? EHouseLampState::CutsOut : EHouseLampState::FlashesOn;
	};
	auto RoomBox = [&](int32 Index)
	{
		const FHouseRoom& Room = Layout.Rooms[Index];
		return FBox2D(FVector2D(Room.Min) * S.CellSize, FVector2D(Room.Max) * S.CellSize).ExpandBy(-S.WallThickness * .5);
	};
	if (Lighting.bIndoorLamps)
	{
		for (int32 Index = 0; Index < Layout.Rooms.Num(); ++Index)
			AddLamp(Index, FVector(RoomBox(Index).GetCenter(), S.WallHeight), false);
		for (const FHouseFurniturePlacement& Item : Layout.Furniture)
			if (Item.Type == EHouseFurnitureType::Desk || Item.Type == EHouseFurnitureType::BedsideTable)
				AddLamp(Item.RoomIndex, FVector(Item.Center, S.FurnitureRules[Item.RuleIndex].Size.Z), true);
	}
	if (!Lighting.bRoofHoles) return Plan;

	const FVector2D Travel = FVector2D(Moonlight).GetSafeNormal();
	// How far moonlight moves sideways while it falls from the roof to the floor.
	const double Drift = S.WallHeight * FVector2D(Moonlight).Size() / FMath::Max(.1, -Moonlight.Z);
	for (int32 Index = 0; Index < Layout.Rooms.Num(); ++Index)
	{
		const float Width = Random.FRandRange(90, 160), Depth = Random.FRandRange(90, 160);
		if (Plan.HasDependableLamp(Index) || HasMoonWindow(Layout, Index, Moonlight)) continue;
		const FBox2D Room = RoomBox(Index);
		const FVector2D Half(FMath::Min<double>(Width * .5, Room.GetExtent().X - 20), FMath::Min<double>(Depth * .5, Room.GetExtent().Y - 20));
		if (Half.GetMin() < 20) continue;
		// Sit towards the moon's side, so that the patch of light lands on the floor and not only on the far wall.
		const FVector2D Reach = Room.GetExtent() - Half - FVector2D(20);
		const FVector2D Shift = -Travel * Drift * .5;
		const FVector2D Center = Room.GetCenter() + FVector2D(FMath::Clamp(Shift.X, -Reach.X, Reach.X), FMath::Clamp(Shift.Y, -Reach.Y, Reach.Y));
		const FBox2D Hole(Center - Half, Center + Half);
		Plan.RoofHoles.Add(Hole);
		// A roof lamp cannot hang from a hole. Move it to the far side of the room, or leave it out.
		for (int32 Lamp = Plan.Lamps.Num() - 1; Lamp >= 0; --Lamp)
		{
			FHouseLampPlan& Roof = Plan.Lamps[Lamp];
			if (Roof.RoomIndex != Index || Roof.bDesk || !Hole.ExpandBy(25).IsInside(FVector2D(Roof.Position))) continue;
			const FVector2D Side(Travel.X < 0 ? -1 : 1, Travel.Y < 0 ? -1 : 1);
			const FVector2D Moved = Room.GetCenter() + Side * (Room.GetExtent() - FVector2D(40));
			if (Hole.ExpandBy(25).IsInside(Moved)) Plan.Lamps.RemoveAt(Lamp);
			else Roof.Position = FVector(Moved, S.WallHeight);
		}
	}
	return Plan;
}
