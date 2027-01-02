#include "Gameplay/Procedural/HouseStory.h"
#include "Gameplay/Procedural/HouseFurnishing.h"
#include "Gameplay/Procedural/HouseSpatial.h"
#include "Gameplay/Procedural/HouseWalls.h"
#include "Math/RandomStream.h"

namespace
{
	using EStoryPiece = EHouseFurnitureType;
	using EStoryPose = EHouseFurniturePose;
	using EStoryDebris = EHouseDebrisType;

	/** How easily a piece is knocked over or pushed. Everything else is built in and never moves. */
	struct FHandling { float TipInRush, TipInStruggle, TipWhenRuined, PushInRush, PushInStruggle; float MaxYaw, MaxShift; };

	FHandling HandlingOf(EStoryPiece Type)
	{
		switch (Type)
		{
		case EStoryPiece::Chair: case EStoryPiece::DiningChair:
			return {.35f, .7f, .4f, .8f, 1, 70, 45};
		// Desks and bedside tables carry lamps, so they are pushed but never fall.
		case EStoryPiece::BedsideTable:
			return {0, 0, 0, .35f, .7f, 25, 12};
		case EStoryPiece::CoffeeTable: case EStoryPiece::ToyBox: case EStoryPiece::HallTable: case EStoryPiece::TVStand: case EStoryPiece::Armchair:
			return {.08f, .45f, .35f, .4f, .7f, 25, 20};
		case EStoryPiece::Wardrobe: case EStoryPiece::Bookshelf: case EStoryPiece::StorageShelf: case EStoryPiece::Dresser:
			return {0, .5f, .7f, .1f, .5f, 12, 10};
		case EStoryPiece::DiningTable:
			return {0, .4f, .25f, .3f, .7f, 18, 20};
		case EStoryPiece::Sofa: case EStoryPiece::Bed: case EStoryPiece::SingleBed: case EStoryPiece::Desk:
			return {0, 0, 0, .2f, .6f, 8, 10};
		default:
			return {0, 0, 0, 0, 0, 0, 0};
		}
	}

	void DisturbFurniture(const FHouseGenerationSettings& S, FHouseLayout& L, FRandomStream& Random)
	{
		const bool bStruggle = L.Event == EHouseEvent::Struggle;
		// Six months alone topple little by themselves; a building that is falling apart topples more.
		const float Ruin = L.Ruin == EHouseRuin::FallingApart ? 1 : L.Ruin == EHouseRuin::Decayed ? .25f : 0;
		for (int32 Index = 0; Index < L.Furniture.Num(); ++Index)
		{
			const FHouseFurniturePlacement Original = L.Furniture[Index];
			const FHandling H = HandlingOf(Original.Type);
			const float TipChance = (bStruggle ? H.TipInStruggle : H.TipInRush) + Ruin * H.TipWhenRuined;
			const float PushChance = (bStruggle ? H.PushInStruggle : H.PushInRush) + (Ruin == 1 && H.MaxYaw > 0 ? .3f : 0);
			// Drawn for every piece, so that one piece never changes the fate of the next.
			const float Tip = Random.FRand(), Push = Random.FRand();
			FRandomStream Piece(Random.RandRange(0, MAX_int32 - 1));
			const FVector Size = S.FurnitureRules[Original.RuleIndex].Size;
			const FVector2D Front = FHouseSpatial::FurnitureFacing(Original.QuarterTurns);
			const bool bSmall = Original.Type == EStoryPiece::Chair || Original.Type == EStoryPiece::DiningChair;
			bool bMoved = false;
			for (int32 Try = 0; Tip < TipChance && !bMoved && Try < 14; ++Try)
			{
				FHouseFurniturePlacement Item = Original;
				Item.AccessTurns = INDEX_NONE;
				Item.Pose = Piece.FRand() < .5f ? EStoryPose::FallenForward : EStoryPose::FallenSideways;
				Item.Yaw = bSmall ? Piece.FRandRange(-80, 80) : Piece.FRandRange(-10, 10);
				// A tall piece topples away from its wall; a chair is thrown anywhere nearby.
				if (bSmall) Item.Center = Original.Center + FVector2D(Piece.FRandRange(-130, 130), Piece.FRandRange(-130, 130));
				else if (Item.Pose == EStoryPose::FallenForward) Item.Center = Original.Center + Front * ((Size.Z - Size.Y) * .5 + Piece.FRandRange(5, 40));
				else Item.Center = Original.Center + Front * Piece.FRandRange(5, 40);
				bMoved = FHouseFurnishing::TryMove(S, L, Index, Item);
			}
			for (int32 Try = 0; Push < PushChance && !bMoved && Try < 6; ++Try)
			{
				FHouseFurniturePlacement Item = Original;
				// Smaller pushes need less room, so later tries are gentler.
				const float Strength = 1 - Try / 8.f;
				Item.Yaw = Piece.FRandRange(-H.MaxYaw, H.MaxYaw) * Strength;
				Item.Center = Original.Center + Front * Piece.FRandRange(0, H.MaxShift) * (bSmall ? -1 : 1)
					+ FVector2D(-Front.Y, Front.X) * (Piece.FRandRange(-.5f, .5f) * H.MaxShift * Strength);
				bMoved = FHouseFurnishing::TryMove(S, L, Index, Item);
			}
		}
	}

	/** Scatters debris in one room. */
	class FScatter
	{
	public:
		FScatter(const FHouseGenerationSettings& InS, FHouseLayout& InL, int32 InRoom, FRandomStream& InRandom)
			: S(InS), L(InL), RoomIndex(InRoom), Random(InRandom), Bounds(FHouseSpatial::RoomBounds(InS, InL.Rooms[InRoom], InS.WallThickness * .5 + 1)),
			Zones(FHouseStory::LootFreeZones(InS, InL, InRoom))
		{
			for (const FHouseFurniturePlacement& Item : L.Furniture)
				if (Item.RoomIndex == RoomIndex) Bodies.Add(FHouseSpatial::FurnitureBody(S, Item));
		}

		FVector2D Anywhere() { return FVector2D(Random.FRandRange(Bounds.Min.X, Bounds.Max.X), Random.FRandRange(Bounds.Min.Y, Bounds.Max.Y)); }

		/** Lies on the floor. Returns false when it does not fit there. */
		bool Lay(EStoryDebris Type, FVector2D Center, FVector Size, float Yaw)
		{
			FHouseDebris Piece;
			Piece.Type = Type;
			Piece.RoomIndex = RoomIndex;
			Piece.Center = FVector(Center.X, Center.Y, Size.Z * .5);
			Piece.Size = Size;
			Piece.Yaw = Yaw;
			const FBox2D Box = FHouseStory::Footprint(Piece);
			if (!FHouseSpatial::Contains(Bounds, Box)) return false;
			if (Bodies.ContainsByPredicate([&](const FBox2D& Body) { return FHouseSpatial::Overlaps(Body, Box); })) return false;
			if (FHouseStory::IsRaised(Piece) && !Zones.ContainsByPredicate([&](const FBox2D& Zone) { return FHouseSpatial::Contains(Zone, Box); })) return false;
			L.Debris.Add(Piece);
			return true;
		}

		/** Flat pieces near a point, or anywhere. Each has its own height, so overlapping ones do not flicker. */
		void Flat(EStoryDebris Type, int32 Count, FVector2D Smallest, FVector2D Largest, const FVector2D* Near = nullptr, double Reach = 0)
		{
			for (int32 Placed = 0, Try = 0; Placed < Count && Try < Count * 5; ++Try)
			{
				const FVector2D Center = Near ? *Near + FVector2D(Random.FRandRange(-Reach, Reach), Random.FRandRange(-Reach, Reach)) : Anywhere();
				const double Width = Random.FRandRange(Smallest.X, Largest.X), Depth = Random.FRandRange(Smallest.Y, Largest.Y), Height = Random.FRandRange(.6f, 2);
				if (Lay(Type, Center, FVector(Width, Depth, Height), Random.FRandRange(-90, 90))) ++Placed;
			}
		}

		/** Plaster and brick that came down, a few steps across and never higher than a foot can step over. */
		void RubblePile()
		{
			for (int32 Try = 0; Try < 12; ++Try)
			{
				const FVector2D Center = Anywhere();
				if (!Zones.ContainsByPredicate([&](const FBox2D& Zone) { return Zone.IsInsideOrOn(Center); })) continue;
				int32 Placed = 0;
				for (int32 Chunk = 0; Chunk < 9; ++Chunk)
				{
					const double Reach = 12 + Chunk * 5;
					const FVector2D Spot = Center + FVector2D(Random.FRandRange(-Reach, Reach), Random.FRandRange(-Reach, Reach));
					const double Width = Random.FRandRange(8, 30), Depth = Random.FRandRange(8, 24), Height = Random.FRandRange(4, 12);
					Placed += Lay(EStoryDebris::Rubble, Spot, FVector(Width, Depth, Height), Random.FRandRange(-90, 90));
				}
				if (Placed > 2) return;
			}
		}

		/** A thin patch on a wall of this room, clear of its door and windows. */
		void WallPatch(EStoryDebris Type, double Width, double Height, double Bottom)
		{
			TArray<const FHouseWall*> Walls;
			for (const FHouseWall& Wall : L.Walls) if (Wall.RoomA == RoomIndex || Wall.RoomB == RoomIndex) Walls.Add(&Wall);
			for (int32 Try = 0; Try < 6 && Walls.Num(); ++Try)
			{
				const FHouseWall& Wall = *Walls[Random.RandRange(0, Walls.Num() - 1)];
				const double Length = FHouseWalls::Length(S, Wall), Margin = S.WallThickness * .5 + Width * .5 + 1;
				if (Length < Margin * 2) continue;
				const double Along = Random.FRandRange(Margin, Length - Margin);
				if (Wall.Opening == EHouseOpening::Door && FMath::Abs(Along - Length * .5) < (S.DoorWidth + Width) * .5) continue;
				if (Wall.Windows.ContainsByPredicate([&](const FHouseWindow& Window) { return FMath::Abs(Along - Window.Offset) < (Window.Width + Width) * .5; })) continue;
				const double Depth = Random.FRandRange(.6f, 2);
				OnWall(Wall, Type, Along, FVector(Width, Depth, Height), Bottom + Height * .5, 0);
				return;
			}
		}

		/** Planks nailed over a window from the inside. They leave gaps, so moonlight still gets in. */
		void BoardWindows(float Chance)
		{
			for (const FHouseWall& Wall : L.Walls)
			{
				if (Wall.RoomA != RoomIndex || Wall.RoomB != INDEX_NONE) continue;
				for (const FHouseWindow& Window : Wall.Windows)
				{
					if (Random.FRand() >= Chance) continue;
					const int32 Planks = Random.RandRange(2, 3);
					for (int32 Plank = 0; Plank < Planks; ++Plank)
						OnWall(Wall, EStoryDebris::Plank, Window.Offset + Random.FRandRange(-4, 4), FVector(Window.Width + 24, 3, 13),
							Window.SillHeight + Window.Height * (Plank + .5) / Planks, Random.FRandRange(-7, 7));
				}
			}
		}

		/** Glass on the floor under this room's windows. */
		void BreakWindows(float Chance)
		{
			for (const FHouseWall& Wall : L.Walls)
			{
				if (Wall.RoomA != RoomIndex || Wall.RoomB != INDEX_NONE) continue;
				for (const FHouseWindow& Window : Wall.Windows)
				{
					if (Random.FRand() >= Chance) continue;
					const FVector2D Under = PointAt(Wall, Window.Offset) + FHouseSpatial::DoorInward(L.Rooms[RoomIndex], Wall) * 45;
					Flat(EStoryDebris::Glass, Random.RandRange(4, 7), FVector2D(4, 3), FVector2D(13, 9), &Under, 32);
				}
			}
		}

		/** Blood where it happened, and a trail where someone was dragged along the way out. */
		void Struggle()
		{
			const FVector2D Spot = Anywhere();
			Flat(EStoryDebris::Blood, Random.RandRange(2, 4), FVector2D(25, 20), FVector2D(75, 55), &Spot, 70);
			WallPatch(EStoryDebris::Blood, Random.FRandRange(25, 60), Random.FRandRange(30, 70), Random.FRandRange(50, 110));
			TArray<TArray<FVector2D>> Paths;
			if (!FHouseFurnishing::FindWalkPaths(S, L, RoomIndex, Paths) || Paths.IsEmpty()) return;
			const TArray<FVector2D>& Path = Paths[Random.RandRange(0, Paths.Num() - 1)];
			for (int32 Point = 1; Point < Path.Num(); ++Point)
			{
				const FVector2D Step = Path[Point] - Path[Point - 1];
				const double Length = FMath::Max(FMath::Abs(Step.X), FMath::Abs(Step.Y));
				for (double At = 0; At < Length; At += Random.FRandRange(22, 48))
				{
					const double Long = Random.FRandRange(16, 44), Wide = Random.FRandRange(9, 20), Height = Random.FRandRange(.6f, 2);
					Lay(EStoryDebris::Blood, Path[Point - 1] + Step * (At / Length) + FVector2D(Random.FRandRange(-6, 6), Random.FRandRange(-6, 6)),
						FVector(Long, Wide, Height), (FMath::Abs(Step.X) > FMath::Abs(Step.Y) ? 0 : 90) + Random.FRandRange(-12, 12));
				}
			}
		}

		/** One raised piece wherever it is out of the way of loot. */
		void Raised(EStoryDebris Type, FVector Size)
		{
			for (int32 Try = 0; Try < 20; ++Try) if (Lay(Type, Anywhere(), Size, Random.FRandRange(-90, 90))) return;
		}

	private:
		FVector2D PointAt(const FHouseWall& Wall, double Along) const
		{
			return FVector2D(Wall.Start) * S.CellSize + (Wall.Start.Y == Wall.End.Y ? FVector2D(Along, 0) : FVector2D(0, Along));
		}

		void OnWall(const FHouseWall& Wall, EStoryDebris Type, double Along, FVector Size, double Height, float Pitch)
		{
			const FVector2D Face = PointAt(Wall, Along) + FHouseSpatial::DoorInward(L.Rooms[RoomIndex], Wall) * ((S.WallThickness + Size.Y) * .5);
			FHouseDebris& Piece = L.Debris.AddDefaulted_GetRef();
			Piece.Type = Type;
			Piece.RoomIndex = RoomIndex;
			Piece.Center = FVector(Face.X, Face.Y, Height);
			Piece.Size = Size;
			Piece.Yaw = Wall.Start.Y == Wall.End.Y ? 0 : 90;
			Piece.Pitch = Pitch;
		}

		const FHouseGenerationSettings& S;
		FHouseLayout& L;
		const int32 RoomIndex;
		FRandomStream& Random;
		const FBox2D Bounds;
		TArray<FBox2D> Zones, Bodies;
	};
}

FBox2D FHouseStory::Footprint(const FHouseDebris& Piece)
{
	const double Angle = FMath::DegreesToRadians(Piece.Yaw), Cos = FMath::Abs(FMath::Cos(Angle)), Sin = FMath::Abs(FMath::Sin(Angle));
	const FVector2D Half = FVector2D(Piece.Size.X * Cos + Piece.Size.Y * Sin, Piece.Size.X * Sin + Piece.Size.Y * Cos) * .5;
	const FVector2D Center(Piece.Center.X, Piece.Center.Y);
	return FBox2D(Center - Half, Center + Half);
}

TArray<FBox2D> FHouseStory::LootFreeZones(const FHouseGenerationSettings& S, const FHouseLayout& L, int32 RoomIndex)
{
	TArray<FBox2D> Zones;
	for (const FHouseFurniturePlacement& Item : L.Furniture)
		if (Item.RoomIndex == RoomIndex) Zones.Add(FHouseSpatial::FurnitureAccess(S, Item));
	for (const FHouseWall& Wall : L.Walls)
		if (Wall.Opening == EHouseOpening::Door && (Wall.RoomA == RoomIndex || Wall.RoomB == RoomIndex))
			Zones.Add(FHouseSpatial::DoorAccess(S, L.Rooms[RoomIndex], Wall));
	return Zones;
}

void FHouseStory::Tell(const FHouseGenerationSettings& S, FHouseLayout& L)
{
	if (!S.Story.bTellStory || S.Navigation.Pattern == EHouseLayoutPattern::LegacyRandom) return;
	FRandomStream Random(static_cast<int32>(static_cast<uint32>(S.Seed) ^ 0x3C6EF372u));
	// Both rolls always happen, so choosing one by hand does not change the rest of the building.
	const float EventRoll = Random.FRand(), RuinRoll = Random.FRand() * (S.Story.WellKeptShare + S.Story.DecayedShare + S.Story.FallingApartShare);
	L.Event = S.Story.Event != EHouseEvent::None ? S.Story.Event : EventRoll < S.Story.StruggleShare ? EHouseEvent::Struggle : EHouseEvent::LeftInARush;
	L.Ruin = S.Story.Ruin != EHouseRuin::None ? S.Story.Ruin : RuinRoll < S.Story.WellKeptShare ? EHouseRuin::WellKept :
		RuinRoll < S.Story.WellKeptShare + S.Story.DecayedShare ? EHouseRuin::Decayed : EHouseRuin::FallingApart;
	const bool bHome = S.Household.Profile != EHouseholdProfile::None;
	const bool bStruggle = L.Event == EHouseEvent::Struggle, bFallingApart = L.Ruin == EHouseRuin::FallingApart, bDecayed = L.Ruin != EHouseRuin::WellKept;
	// Workplaces keep their furniture where it is for now: their rooms have little floor to spare for loot.
	if (bHome) DisturbFurniture(S, L, Random);

	// The struggle ended in the room with the most fallen furniture.
	int32 Scene = 0, MostFallen = -1;
	for (int32 Room = 0; Room < L.Rooms.Num(); ++Room)
	{
		int32 Fallen = 0;
		for (const FHouseFurniturePlacement& Item : L.Furniture) Fallen += Item.RoomIndex == Room && Item.Pose != EStoryPose::Standing;
		if (Fallen > MostFallen) { Scene = Room; MostFallen = Fallen; }
	}
	for (int32 Room = 0; Room < L.Rooms.Num(); ++Room)
	{
		FRandomStream RoomRandom(Random.RandRange(0, MAX_int32 - 1));
		FScatter Scatter(S, L, Room, RoomRandom);
		const EHouseRoomType Type = L.Rooms[Room].RoomType;
		if (bStruggle)
		{
			if (Room == Scene) Scatter.Struggle();
			else if (RoomRandom.FRand() < .25f) Scatter.Flat(EStoryDebris::Blood, RoomRandom.RandRange(1, 2), FVector2D(15, 12), FVector2D(45, 35));
			Scatter.BoardWindows(.4f);
			if (RoomRandom.FRand() < .4f) Scatter.Raised(EStoryDebris::Plank, FVector(70, 13, 4));
		}
		else
		{
			// Drawers emptied in a hurry, and a bag nobody came back for.
			for (const FHouseFurniturePlacement& Item : L.Furniture)
			{
				if (Item.RoomIndex != Room || (Item.Type != EStoryPiece::Wardrobe && Item.Type != EStoryPiece::Dresser && Item.Type != EStoryPiece::Bed && Item.Type != EStoryPiece::SingleBed)) continue;
				if (RoomRandom.FRand() >= .7f) continue;
				const FVector2D Near = Item.Center + FHouseSpatial::FurnitureFacing(Item.QuarterTurns) * (S.FurnitureRules[Item.RuleIndex].Size.Y * .5 + 40);
				Scatter.Flat(EStoryDebris::Clothes, RoomRandom.RandRange(1, 3), FVector2D(28, 22), FVector2D(60, 42), &Near, 45);
			}
			if (bHome && RoomRandom.FRand() < (Type == EHouseRoomType::Hallway || Type == EHouseRoomType::LivingRoom ? .5f : .15f))
				Scatter.Raised(EStoryDebris::Bag, FVector(52, 28, 26));
		}
		const int32 Papers = Type == EHouseRoomType::Bathroom ? 0 : bStruggle ? RoomRandom.RandRange(0, 3) : RoomRandom.RandRange(1, 5);
		Scatter.Flat(EStoryDebris::Paper, Papers, FVector2D(15, 21), FVector2D(21, 30));

		// Decay. A well kept building has little more than a damp spot here and there.
		const int32 Patches = bFallingApart ? RoomRandom.RandRange(3, 5) : bDecayed ? RoomRandom.RandRange(1, 3) : RoomRandom.FRand() < .25f ? 1 : 0;
		for (int32 Patch = 0; Patch < Patches; ++Patch)
		{
			const double Width = RoomRandom.FRandRange(35, bDecayed ? 120 : 60), Height = RoomRandom.FRandRange(25, bFallingApart ? 150 : bDecayed ? 90 : 40);
			// Damp rises from the floor or comes down from the roof.
			Scatter.WallPatch(EStoryDebris::Mould, Width, Height, RoomRandom.FRand() < .5f ? 0 : S.WallHeight - Height);
		}
		if (!bDecayed) continue;
		Scatter.BreakWindows(bFallingApart ? .7f : .3f);
		if (bFallingApart) Scatter.Flat(EStoryDebris::Mould, RoomRandom.RandRange(1, 2), FVector2D(40, 30), FVector2D(110, 80));
		const int32 Piles = bFallingApart ? RoomRandom.RandRange(2, 3) : RoomRandom.FRand() < .5f ? 1 : 0;
		for (int32 Pile = 0; Pile < Piles; ++Pile) Scatter.RubblePile();
		if (bFallingApart) Scatter.Raised(EStoryDebris::Plank, FVector(RoomRandom.FRandRange(60, 110), 13, 4));
	}
}

bool FHouseStory::ValidateSettings(const FHouseGenerationSettings& S, FString& OutError)
{
	const FHouseStorySettings& Story = S.Story;
	auto Share = [](float Value, float Largest) { return FMath::IsFinite(Value) && Value >= 0 && Value <= Largest; };
	if (Story.Event > EHouseEvent::Struggle || Story.Ruin > EHouseRuin::FallingApart || !Share(Story.StruggleShare, 1) ||
		!Share(Story.WellKeptShare, 100) || !Share(Story.DecayedShare, 100) || !Share(Story.FallingApartShare, 100) ||
		Story.WellKeptShare + Story.DecayedShare + Story.FallingApartShare <= 0)
	{
		OutError = TEXT("Story needs a struggle share of 0..1 and ruin shares of 0..100, with at least one above zero.");
		return false;
	}
	return true;
}

bool FHouseStory::Validate(const FHouseGenerationSettings& S, const FHouseLayout& L, FString& OutError)
{
	TArray<TArray<FBox2D>> Zones;
	for (int32 Room = 0; Room < L.Rooms.Num(); ++Room) Zones.Add(LootFreeZones(S, L, Room));
	for (const FHouseDebris& Piece : L.Debris)
	{
		if (Piece.Type >= EStoryDebris::Count || !L.Rooms.IsValidIndex(Piece.RoomIndex) || Piece.Center.ContainsNaN() || Piece.Size.ContainsNaN() ||
			Piece.Size.GetMin() <= 0 || !FMath::IsFinite(Piece.Yaw) || !FMath::IsFinite(Piece.Pitch))
		{
			OutError = TEXT("Invalid debris data.");
			return false;
		}
		const FBox2D Box = Footprint(Piece);
		if (!FHouseSpatial::Contains(FHouseSpatial::RoomBounds(S, L.Rooms[Piece.RoomIndex]), Box))
		{
			OutError = TEXT("Debris lies outside its room.");
			return false;
		}
		const bool bOnFloor = Piece.Center.Z <= Piece.Size.Z * .5 + 1;
		if (bOnFloor && IsRaised(Piece) && Piece.Type != EStoryDebris::Mould &&
			!Zones[Piece.RoomIndex].ContainsByPredicate([&](const FBox2D& Zone) { return FHouseSpatial::Contains(Zone.ExpandBy(.01), Box); }))
		{
			OutError = TEXT("Debris could hide loot.");
			return false;
		}
	}
	return true;
}
