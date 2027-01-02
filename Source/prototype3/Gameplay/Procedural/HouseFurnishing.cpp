#include "Gameplay/Procedural/HouseFurnishing.h"
#include "Gameplay/Procedural/HouseRoomRules.h"
#include "Gameplay/Procedural/HouseHousehold.h"
#include "Math/RandomStream.h"
#include "Gameplay/Procedural/HouseSizing.h"
#include "Gameplay/Procedural/HouseNavigation.h"
#include "Gameplay/Procedural/HouseSpatial.h"

namespace
{
	FVector2D Facing(int32 Turns)
	{
		return FHouseSpatial::FurnitureFacing(Turns);
	}

	FBox2D RoomBounds(const FHouseGenerationSettings& S, const FHouseRoom& Room)
	{
		return FHouseSpatial::RoomBounds(S, Room, S.WallThickness * 0.5 + 5.0);
	}

	bool Overlaps(const FBox2D& A, const FBox2D& B)
	{
		return FHouseSpatial::Overlaps(A, B);
	}

	bool Contains(const FBox2D& Outer, const FBox2D& Inner)
	{
		return FHouseSpatial::Contains(Outer, Inner);
	}

	FBox2D AccessArea(const FHouseGenerationSettings& S, const FHouseFurniturePlacement& Item)
	{
		return FHouseSpatial::FurnitureAccess(S, Item);
	}

	FVector2D DoorCenter(const FHouseGenerationSettings& S, const FHouseWall& Wall)
	{
		return FHouseSpatial::DoorCenter(S, Wall);
	}

	FVector2D Inward(const FHouseRoom& Room, const FHouseWall& Wall)
	{
		return FHouseSpatial::DoorInward(Room, Wall);
	}

	bool Fits(const FHouseGenerationSettings& S, const FHouseLayout& L, const FHouseFurniturePlacement& Item, int32 IgnoreIndex = INDEX_NONE)
	{
		const FHouseRoom& Room = L.Rooms[Item.RoomIndex];
		const double Height = FHouseSpatial::FurnitureSize(S, Item).Z;
		if (Height > S.WallHeight - 10.0f) return false;
		const FBox2D Body = FHouseFurnishing::Footprint(S, Item);
		const FBox2D Access = AccessArea(S, Item);
		const FBox2D Bounds = RoomBounds(S, Room);
		// A piece being placed has no index yet, and nothing can belong to it.
		auto SameGroup = [&](const FHouseFurniturePlacement& Other, int32 OtherIndex)
		{
			return Item.GroupAnchor == OtherIndex || (IgnoreIndex != INDEX_NONE && Other.GroupAnchor == IgnoreIndex);
		};
		if (!Contains(Bounds, Body) || !Contains(Bounds, Access)) return false;
		for (int32 I = 0; I < L.Furniture.Num(); ++I)
		{
			const FHouseFurniturePlacement& Other = L.Furniture[I];
			if (I == IgnoreIndex || Other.RoomIndex != Item.RoomIndex) continue;
			const FBox2D OtherBody = FHouseFurnishing::Footprint(S, Other);
			if (SameGroup(Other, I))
			{
				// A chair belongs in the space its desk keeps free; only the bodies must stay apart.
				if (Overlaps(Body, OtherBody)) return false;
				continue;
			}
			if (Overlaps(Body.ExpandBy(5.0), OtherBody) || Overlaps(Access, OtherBody) || Overlaps(Body, AccessArea(S, Other))) return false;
		}
		for (const FHouseWall& Wall : L.Walls)
		{
			if (Wall.RoomA != Item.RoomIndex && Wall.RoomB != Item.RoomIndex) continue;
			const bool AlongX = Wall.Start.Y == Wall.End.Y;
			if (Wall.Opening == EHouseOpening::Door)
			{
				if (Overlaps(Body, FHouseSpatial::DoorAccess(S, Room, Wall))) return false;
			}
			// Low counters can sit beneath a window; tall pieces cannot cover it.
			for (const FHouseWindow& Window : Wall.Windows)
			{
				if (Height <= Window.SillHeight) continue;
				const FVector2D Center = FVector2D(Wall.Start) * S.CellSize +
					(AlongX ? FVector2D(Window.Offset, 0) : FVector2D(0, Window.Offset));
				const double Depth = S.WallThickness * 0.5 + 25;
				const FVector2D Half = AlongX ? FVector2D(Window.Width * 0.5 + 5, Depth) : FVector2D(Depth, Window.Width * 0.5 + 5);
				if (Overlaps(Body, FBox2D(Center - Half, Center + Half))) return false;
			}
		}
		return true;
	}

	struct FPairing
	{
		EHouseFurnitureType Main, Companion;
		int32 Count;
		// Whether the companion may stand elsewhere in the room. A stray bedside table or chair looks wrong.
		bool bMayStandApart;
	};
	// Pieces that only make sense together. The main piece finds a place where its companions fit too.
	// Order matters for a shared main piece: the TV needs its wall before an armchair is added.
	const FPairing Pairings[] = {
		{EHouseFurnitureType::Bed, EHouseFurnitureType::BedsideTable, 2, false},
		{EHouseFurnitureType::SingleBed, EHouseFurnitureType::BedsideTable, 1, false},
		{EHouseFurnitureType::Desk, EHouseFurnitureType::Chair, 1, false},
		{EHouseFurnitureType::DiningTable, EHouseFurnitureType::DiningChair, 4, false},
		{EHouseFurnitureType::Sofa, EHouseFurnitureType::CoffeeTable, 1, false},
		{EHouseFurnitureType::Sofa, EHouseFurnitureType::TVStand, 1, false},
		{EHouseFurnitureType::Sofa, EHouseFurnitureType::Armchair, 1, true},
		{EHouseFurnitureType::KitchenCounter, EHouseFurnitureType::Fridge, 1, true},
		{EHouseFurnitureType::KitchenCounter, EHouseFurnitureType::Stove, 1, true},
		{EHouseFurnitureType::Toilet, EHouseFurnitureType::Sink, 1, true}};

	/** Places for a companion around its main piece, best first. */
	TArray<FHouseFurniturePlacement> CompanionSpots(const FHouseGenerationSettings& S, const FBox2D& Room, const FHouseFurniturePlacement& Main,
		int32 MainIndex, int32 RuleIndex, FRandomStream& Random)
	{
		const FHouseFurnitureRule& Rule = S.FurnitureRules[RuleIndex];
		const FVector MainSize = S.FurnitureRules[Main.RuleIndex].Size;
		const FVector2D Front = Facing(Main.QuarterTurns), Side(-Front.Y, Front.X);
		FHouseFurniturePlacement Item;
		Item.RoomIndex = Main.RoomIndex;
		Item.RuleIndex = RuleIndex;
		Item.Type = Rule.Type;
		Item.QuarterTurns = Main.QuarterTurns;
		Item.GroupAnchor = MainIndex;
		TArray<FHouseFurniturePlacement> Spots;
		if (Rule.Type == EHouseFurnitureType::DiningChair)
		{
			// Two seats on each long side and one at each end, facing the table.
			struct FSeat { int32 Side; double Offset; };
			for (const FSeat& Seat : {FSeat{0, .25}, FSeat{0, -.25}, FSeat{2, .25}, FSeat{2, -.25}, FSeat{1, 0}, FSeat{3, 0}})
			{
				const int32 Outward = (Main.QuarterTurns + Seat.Side) % 4;
				const FVector2D Out = Facing(Outward), Along(-Out.Y, Out.X);
				const double Reach = Seat.Side % 2 ? MainSize.X : MainSize.Y;
				Item.Center = Main.Center + Out * ((Reach + Rule.Size.Y) * 0.5 + 5) + Along * (Seat.Offset * MainSize.X);
				Item.QuarterTurns = (Outward + 2) % 4;
				for (const int32 Turn : {0, 1, 3})
				{
					Item.AccessTurns = (Outward + Turn) % 4;
					Spots.Add(Item);
				}
			}
		}
		else if (Rule.Type == EHouseFurnitureType::TVStand)
		{
			// Against the wall the sofa looks at.
			Item.QuarterTurns = (Main.QuarterTurns + 2) % 4;
			const FVector2D Wall = Room.GetCenter() + Front * (Room.GetExtent() - FVector2D(Rule.Size.Y * 0.5));
			for (const double Offset : {0.0, 40.0, -40.0})
			{
				Item.Center = (Front.X == 0 ? FVector2D(Main.Center.X, Wall.Y) : FVector2D(Wall.X, Main.Center.Y)) + Side * Offset;
				Spots.Add(Item);
			}
		}
		else if (Rule.Type == EHouseFurnitureType::Armchair)
		{
			// Beside the coffee table, turned towards it.
			const int32 First = Random.RandRange(0, 1) ? 1 : 3;
			for (const int32 Turn : {First, 4 - First})
			{
				Item.Center = Main.Center + Facing((Main.QuarterTurns + Turn) % 4) * ((MainSize.X + Rule.Size.Y) * 0.5 + 15) + Front * (MainSize.Y * 0.5 + 75);
				Item.QuarterTurns = (Main.QuarterTurns + Turn + 2) % 4;
				Spots.Add(Item);
			}
		}
		else if (Rule.Type == EHouseFurnitureType::Chair)
		{
			// Facing the desk, in the middle if possible, and reached from behind or from either side.
			Item.QuarterTurns = (Main.QuarterTurns + 2) % 4;
			const double Slide = FMath::Max(0.0, (MainSize.X - Rule.Size.X) * 0.5 - 5);
			for (const double Offset : {0.0, Slide, -Slide})
				for (const int32 Turn : {0, 1, 3})
				{
					Item.Center = Main.Center + Front * ((MainSize.Y + Rule.Size.Y) * 0.5 + 5) + Side * Offset;
					Item.AccessTurns = (Main.QuarterTurns + Turn) % 4;
					Spots.Add(Item);
				}
		}
		else if (Rule.Type == EHouseFurnitureType::CoffeeTable)
		{
			Item.Center = Main.Center + Front * ((MainSize.Y + Rule.Size.Y) * 0.5 + 45);
			Spots.Add(Item);
		}
		else
		{
			// Beside the main piece, with both backs on the same wall.
			const double First = Random.RandRange(0, 1) ? 1 : -1;
			for (const double Sign : {First, -First})
			{
				Item.Center = Main.Center + Side * (Sign * ((MainSize.X + Rule.Size.X) * 0.5 + 6)) + Front * ((Rule.Size.Y - MainSize.Y) * 0.5);
				Spots.Add(Item);
			}
		}
		return Spots;
	}
}

FBox2D FHouseFurnishing::Footprint(const FHouseGenerationSettings& S, const FHouseFurniturePlacement& Item)
{
	return FHouseSpatial::FurnitureBody(S, Item);
}

bool FHouseFurnishing::FindWalkPaths(const FHouseGenerationSettings& S, const FHouseLayout& L,
	int32 RoomIndex, TArray<TArray<FVector2D>>& OutPaths)
{
	OutPaths.Reset();
	const FHouseRoom& Room = L.Rooms[RoomIndex];
	const double Radius = S.WalkwayWidth * 0.5;
	const FBox2D Bounds = RoomBounds(S, Room).ExpandBy(-Radius);
	if (Bounds.GetSize().GetMin() <= 0) return false;
	TArray<FVector2D> Anchors;
	TArray<FBox2D> Obstacles;
	for (const FHouseWall& Wall : L.Walls)
		if (Wall.Opening == EHouseOpening::Door && (Wall.RoomA == RoomIndex || Wall.RoomB == RoomIndex))
			Anchors.Add(DoorCenter(S, Wall) + Inward(Room, Wall) * (S.WallThickness * 0.5 + 5 + Radius));
	for (int32 Index = 0; Index < L.Furniture.Num(); ++Index)
	{
		const FHouseFurniturePlacement& Item = L.Furniture[Index];
		if (Item.RoomIndex != RoomIndex) continue;
		const FBox2D Body = Footprint(S, Item);
		Obstacles.Add(Body.ExpandBy(Radius));
		if (Item.Pose != EHouseFurniturePose::Standing) continue;
		// A desk is reached through its chair, and a sofa past its table. Those pieces bring their own route.
		const FBox2D Access = AccessArea(S, Item);
		if (L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& Other)
			{ return Other.GroupAnchor == Index && Overlaps(Access, Footprint(S, Other)); })) continue;
		const FVector2D Front = Facing(FHouseSpatial::AccessTurns(Item));
		FVector2D Anchor = Item.Center + Front * (Body.GetExtent() + FVector2D(Radius + 1));
		if (L.Furniture.IsValidIndex(Item.GroupAnchor))
		{
			// Stand just clear of the main piece: a narrow bedside table is reached from beside the bed.
			const FBox2D Main = Footprint(S, L.Furniture[Item.GroupAnchor]).ExpandBy(Radius);
			if (Main.IsInsideOrOn(Anchor))
			{
				if (Front.X == 0) Anchor.X = Item.Center.X < Main.GetCenter().X ? Main.Min.X - 1 : Main.Max.X + 1;
				else Anchor.Y = Item.Center.Y < Main.GetCenter().Y ? Main.Min.Y - 1 : Main.Max.Y + 1;
			}
		}
		Anchors.Add(Anchor);
	}
	if (Anchors.IsEmpty()) return false;
	// Coordinate-compressed visibility grid. Its size depends on furniture/doors, not room dimensions.
	TArray<double> Xs{Bounds.Min.X, Bounds.Max.X}, Ys{Bounds.Min.Y, Bounds.Max.Y};
	for (const FVector2D& Point : Anchors)
	{
		if (!Bounds.IsInsideOrOn(Point)) return false;
		Xs.AddUnique(Point.X);
		Ys.AddUnique(Point.Y);
	}
	for (const FBox2D& Box : Obstacles)
	{
		for (const double X : {Box.Min.X - 1, Box.Max.X + 1}) if (X > Bounds.Min.X && X < Bounds.Max.X) Xs.AddUnique(X);
		for (const double Y : {Box.Min.Y - 1, Box.Max.Y + 1}) if (Y > Bounds.Min.Y && Y < Bounds.Max.Y) Ys.AddUnique(Y);
	}
	Xs.Sort();
	Ys.Sort();
	const int32 NX = Xs.Num(), NY = Ys.Num();
	auto PointAt = [&](int32 Index) { return FVector2D(Xs[Index % NX], Ys[Index / NX]); };
	auto IndexAt = [&](const FVector2D& Point) { return Ys.IndexOfByKey(Point.Y) * NX + Xs.IndexOfByKey(Point.X); };
	auto ClearSegment = [&](const FVector2D& A, const FVector2D& B)
	{
		for (const FBox2D& Box : Obstacles)
		{
			if (A.X == B.X && A.X >= Box.Min.X && A.X <= Box.Max.X && FMath::Max(A.Y, B.Y) >= Box.Min.Y && FMath::Min(A.Y, B.Y) <= Box.Max.Y) return false;
			if (A.Y == B.Y && A.Y >= Box.Min.Y && A.Y <= Box.Max.Y && FMath::Max(A.X, B.X) >= Box.Min.X && FMath::Min(A.X, B.X) <= Box.Max.X) return false;
		}
		return true;
	};
	const int32 Root = IndexAt(Anchors[0]);
	if (!ClearSegment(Anchors[0], Anchors[0])) return false;
	TArray<int32> Parents;
	Parents.Init(INDEX_NONE, NX * NY);
	Parents[Root] = Root;
	TArray<int32> Queue{Root};
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const int32 Current = Queue[Head];
		for (const FIntPoint Delta : {FIntPoint(-1, 0), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(0, 1)})
		{
			const int32 X = Current % NX + Delta.X, Y = Current / NX + Delta.Y;
			if (X < 0 || X >= NX || Y < 0 || Y >= NY) continue;
			const int32 Next = Y * NX + X;
			if (Parents[Next] != INDEX_NONE || !ClearSegment(PointAt(Current), PointAt(Next))) continue;
			Parents[Next] = Current;
			Queue.Add(Next);
		}
	}
	for (int32 I = 1; I < Anchors.Num(); ++I)
	{
		int32 Current = IndexAt(Anchors[I]);
		if (Parents[Current] == INDEX_NONE) return false;
		TArray<FVector2D>& Path = OutPaths.AddDefaulted_GetRef();
		while (Current != Root) { Path.Add(PointAt(Current)); Current = Parents[Current]; }
		Path.Add(Anchors[0]);
	}
	return true;
}

bool FHouseFurnishing::Generate(const FHouseGenerationSettings& S, FHouseLayout& L, FString& OutError)
{
	L.Furniture.Reset();
	L.SkippedFurnitureCount = 0;
	L.FurnitureArrangementsTried = 0;
	L.FurnitureRoomsImproved = 0;
	if (S.FurnitureArrangementAttempts < 1 || S.FurnitureArrangementAttempts > 8)
	{ OutError = TEXT("Furniture Arrangement Attempts must be between 1 and 8."); return false; }
	if (!S.bGenerateFurniture)
	{
		for (int32 I = 0; I < L.Rooms.Num(); ++I)
			if (!FHouseRoomRules::ValidateFurniture(S, L, I, OutError)) return false;
		return true;
	}
	FRandomStream Random(static_cast<int32>(static_cast<uint32>(S.Seed) ^ 0x61C88647u));
	TArray<int32> RuleOrder;
	for (int32 I = 0; I < S.FurnitureRules.Num(); ++I) RuleOrder.Add(I);
	auto IsBed = [](EHouseFurnitureType Type) { return Type == EHouseFurnitureType::Bed || Type == EHouseFurnitureType::SingleBed; };
	RuleOrder.StableSort([&](int32 A, int32 B)
	{
		if (IsBed(S.FurnitureRules[A].Type) != IsBed(S.FurnitureRules[B].Type)) return IsBed(S.FurnitureRules[A].Type);
		return S.Household.Profile != EHouseholdProfile::None && S.FurnitureRules[A].bEssential && !S.FurnitureRules[B].bEssential;
	});
	// Planned buildings never keep a bathroom without a toilet, when the catalogue offers one for it.
	auto NeedsToilet = [&](int32 RoomIndex)
	{
		if (S.Navigation.Pattern == EHouseLayoutPattern::LegacyRandom || L.Rooms[RoomIndex].RoomType != EHouseRoomType::Bathroom) return false;
		return RuleOrder.ContainsByPredicate([&](int32 I)
			{ return S.FurnitureRules[I].Type == EHouseFurnitureType::Toilet && FHouseRoomRules::WantsFurniture(S, L.Rooms[RoomIndex], RoomIndex, I); });
	};
	auto MustHave = [&](int32 RoomIndex, EHouseFurnitureType Type)
	{
		return FHouseRoomRules::RequiresFurniture(S, L.Rooms[RoomIndex], Type) || (Type == EHouseFurnitureType::Toilet && NeedsToilet(RoomIndex));
	};
	const int32 PrimaryRoom = FHouseNavigation::Measure(L).DeepestRoom;
	for (int32 RoomIndex = 0; RoomIndex < L.Rooms.Num(); ++RoomIndex)
	{
		const FBox2D Room = RoomBounds(S, L.Rooms[RoomIndex]);
		auto TryArrangement = [&](FRandomStream& ArrangementRandom, bool bFullGroups, bool bCornersFirst, bool bBathFirst)
		{
			TArray<int32> RoomOrder;
			for (int32 RuleIndex : RuleOrder)
				if (FHouseRoomRules::WantsFurniture(S, L.Rooms[RoomIndex], RoomIndex, RuleIndex)) RoomOrder.Add(RuleIndex);
			RoomOrder.StableSort([&](int32 A, int32 B)
			{
				return MustHave(RoomIndex, S.FurnitureRules[A].Type) && !MustHave(RoomIndex, S.FurnitureRules[B].Type);
			});
			// A bath only fits before the smaller pieces. The last attempt puts the toilet first, in case both cannot fit.
			if (bBathFirst)
				RoomOrder.StableSort([&](int32 A, int32 B)
				{ return S.FurnitureRules[A].Type == EHouseFurnitureType::Bathtub && S.FurnitureRules[B].Type != EHouseFurnitureType::Bathtub; });
			auto RuleFor = [&](EHouseFurnitureType Type)
			{ return RoomOrder.IndexOfByPredicate([&](int32 I) { return S.FurnitureRules[I].Type == Type; }); };
			// A companion never goes before its main piece, whatever the catalogue order or requirements say.
			for (const FPairing& Pair : Pairings)
			{
				const int32 Main = RuleFor(Pair.Main), Companion = RuleFor(Pair.Companion);
				if (Main == INDEX_NONE || Companion == INDEX_NONE || Companion > Main) continue;
				const int32 MainRule = RoomOrder[Main];
				RoomOrder.RemoveAt(Main);
				RoomOrder.Insert(MainRule, Companion);
			}
			for (int32 RuleIndex : RoomOrder)
			{
				const FHouseFurnitureRule& Rule = S.FurnitureRules[RuleIndex];
				if (L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& F)
					{ return F.RoomIndex == RoomIndex && F.RuleIndex == RuleIndex && F.GroupAnchor != INDEX_NONE; })) continue;
				bool bNeedsMain = false;
				for (const FPairing& Pair : Pairings)
					bNeedsMain |= Pair.Companion == Rule.Type && !Pair.bMayStandApart && RuleFor(Pair.Main) != INDEX_NONE;
				if (bNeedsMain && !MustHave(RoomIndex, Rule.Type))
				{
					++L.SkippedFurnitureCount;
					continue;
				}
				TArray<FHouseFurniturePlacement> Candidates;
				for (int32 Turn = 0; Turn < 4; ++Turn)
				{
					FHouseFurniturePlacement Item;
					Item.RoomIndex = RoomIndex;
					Item.RuleIndex = RuleIndex;
					Item.Type = Rule.Type;
					Item.QuarterTurns = Turn;
					const FVector2D Half = Footprint(S, Item).GetExtent();
					const FBox2D Centers(Room.Min + Half, Room.Max - Half);
					if (Centers.GetSize().GetMin() < 0) continue;
					if (Rule.bPreferCenter)
					{
						for (const double X : {0.35, 0.5, 0.65})
							for (const double Y : {0.35, 0.5, 0.65})
							{
								Item.Center = Centers.Min + Centers.GetSize() * FVector2D(X, Y);
								Candidates.Add(Item);
							}
					}
					// Small kitchens have room for a table only against a wall.
					if (!Rule.bPreferCenter || Rule.Type == EHouseFurnitureType::DiningTable)
					{
						for (int32 Sample = 0; Sample <= 12; ++Sample)
						{
							const double T = Sample / 12.0;
							if (Turn == 0 || Turn == 2) Item.Center = FVector2D(FMath::Lerp(Centers.Min.X, Centers.Max.X, T), Turn == 0 ? Centers.Min.Y : Centers.Max.Y);
							else Item.Center = FVector2D(Turn == 1 ? Centers.Max.X : Centers.Min.X, FMath::Lerp(Centers.Min.Y, Centers.Max.Y, T));
							Candidates.Add(Item);
						}
					}
				}
				for (int32 I = Candidates.Num() - 1; I > 0; --I) Candidates.Swap(I, ArrangementRandom.RandRange(0, I));
				if (bCornersFirst)
				{
					// Tight rooms: groups in corners leave longer stretches of wall for the rest.
					auto InCorner = [&](const FHouseFurniturePlacement& Item)
					{
						const FBox2D Body = Footprint(S, Item);
						return (Body.Min.X - Room.Min.X < 1 || Room.Max.X - Body.Max.X < 1) && (Body.Min.Y - Room.Min.Y < 1 || Room.Max.Y - Body.Max.Y < 1);
					};
					Candidates.StableSort([&](const FHouseFurniturePlacement& A, const FHouseFurniturePlacement& B) { return InCorner(A) && !InCorner(B); });
				}
				struct FCompanion { int32 RuleIndex, Count; };
				TArray<FCompanion> Companions;
				int32 FullGroup = 0;
				for (const FPairing& Pair : Pairings)
				{
					const int32 Companion = Pair.Main == Rule.Type ? RuleFor(Pair.Companion) : INDEX_NONE;
					if (Companion == INDEX_NONE) continue;
					const int32 Count = bFullGroups ? Pair.Count : 1;
					Companions.Add({RoomOrder[Companion], Count});
					FullGroup += Count;
				}
				// Keep the first place where the whole group fits, or else the place that fits most of it.
				const int32 MainIndex = L.Furniture.Num();
				TArray<FHouseFurniturePlacement> BestGroup;
				for (const FHouseFurniturePlacement& Item : Candidates)
				{
					auto TryAdd = [&](const FHouseFurniturePlacement& Piece)
					{
						if (!Fits(S, L, Piece)) return false;
						L.Furniture.Add(Piece);
						TArray<TArray<FVector2D>> Paths;
						if (FindWalkPaths(S, L, RoomIndex, Paths)) return true;
						L.Furniture.Pop();
						return false;
					};
					if (!TryAdd(Item)) continue;
					for (const FCompanion& Companion : Companions)
					{
						int32 Placed = 0;
						for (const FHouseFurniturePlacement& Spot : CompanionSpots(S, Room, Item, MainIndex, Companion.RuleIndex, ArrangementRandom))
						{
							if (Placed == Companion.Count) break;
							if (TryAdd(Spot)) ++Placed;
						}
					}
					const int32 Size = L.Furniture.Num() - MainIndex;
					if (Size > BestGroup.Num())
					{
						BestGroup.Reset();
						for (int32 I = MainIndex; I < L.Furniture.Num(); ++I) BestGroup.Add(L.Furniture[I]);
					}
					L.Furniture.SetNum(MainIndex);
					if (Size == FullGroup + 1) break;
				}
				L.Furniture.Append(BestGroup);
				if (BestGroup.IsEmpty()) ++L.SkippedFurnitureCount;
			}
		};
		const int32 SkippedBefore = L.SkippedFurnitureCount;
		bool bRoomImproved = false;
		auto FurnishRoom = [&]()
		{
			const int32 Prefix = L.Furniture.Num();
			const int32 InitialSkipped = L.SkippedFurnitureCount;
			TArray<FHouseFurniturePlacement> Best;
			int32 BestMissing = MAX_int32, BestSkipped = MAX_int32;
			bool bImproved = false;
			for (int32 Attempt = 0; Attempt < S.FurnitureArrangementAttempts; ++Attempt)
			{
				L.Furniture.SetNum(Prefix);
				L.SkippedFurnitureCount = InitialSkipped;
				// Retry streams cannot perturb the original random sequence used by later rooms.
				FRandomStream Retry(static_cast<int32>(static_cast<uint32>(S.Seed) ^
					(0x9e3779b9u * (RoomIndex + 1)) ^ (0x85ebca6bu * Attempt) ^
					(0xc2b2ae35u * static_cast<uint32>(L.Rooms[RoomIndex].Purpose))));
				// When the full groups push other pieces out, settle for one bedside table.
				TryArrangement(Attempt == 0 ? Random : Retry, Attempt == 0, Attempt >= 2, Attempt + 1 < S.FurnitureArrangementAttempts);
				++L.FurnitureArrangementsTried;
				const auto& CurrentRoom = L.Rooms[RoomIndex];
				auto HasType = [&](EHouseFurnitureType Type)
				{ return L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& F) { return F.RoomIndex == RoomIndex && F.Type == Type; }); };
				int32 Missing = 0;
				for (uint8 Type = 0; Type < static_cast<uint8>(EHouseFurnitureType::Count); ++Type)
					if (MustHave(RoomIndex, static_cast<EHouseFurnitureType>(Type)) && !HasType(static_cast<EHouseFurnitureType>(Type))) ++Missing;
				const bool bNeedsBed = S.Navigation.Pattern != EHouseLayoutPattern::LegacyRandom &&
					CurrentRoom.RoomType == EHouseRoomType::Bedroom && !CurrentRoom.bUnfurnished &&
					CurrentRoom.Purpose != EHouseRoomPurpose::Office && CurrentRoom.Purpose != EHouseRoomPurpose::Storage;
				if (bNeedsBed && !HasType(EHouseFurnitureType::Bed) && !HasType(EHouseFurnitureType::SingleBed)) ++Missing;
				// A bath must not cost the room its sink.
				if (HasType(EHouseFurnitureType::Bathtub) && !HasType(EHouseFurnitureType::Sink) && RuleOrder.ContainsByPredicate([&](int32 I)
					{ return S.FurnitureRules[I].Type == EHouseFurnitureType::Sink && FHouseRoomRules::WantsFurniture(S, CurrentRoom, RoomIndex, I); })) ++Missing;
				// Office fallback must keep its desk even if another arrangement fits more optional pieces.
				if (CurrentRoom.Purpose == EHouseRoomPurpose::Office && !CurrentRoom.bUnfurnished && !HasType(EHouseFurnitureType::Desk)) ++Missing;
				const int32 Skipped = L.SkippedFurnitureCount - InitialSkipped;
				if (Missing < BestMissing || (Missing == BestMissing && Skipped < BestSkipped))
				{
					Best.Reset();
					for (int32 I = Prefix; I < L.Furniture.Num(); ++I) Best.Add(L.Furniture[I]);
					BestMissing = Missing; BestSkipped = Skipped;
					bImproved |= Attempt > 0;
				}
				if (Missing == 0 && Skipped == 0) break;
			}
			L.Furniture.SetNum(Prefix);
			L.Furniture.Append(Best);
			L.SkippedFurnitureCount = InitialSkipped + BestSkipped;
			// A bedroom-to-office fallback replaces this room's earlier result, not a second room.
			L.FurnitureRoomsImproved += static_cast<int32>(bImproved) - static_cast<int32>(bRoomImproved);
			bRoomImproved = bImproved;
		};
		FurnishRoom();
		// Validate before an optional bedroom becomes an office: fallback must not evade a requirement.
		if (!FHouseRoomRules::ValidateFurniture(S, L, RoomIndex, OutError)) return false;
		if (NeedsToilet(RoomIndex) && !L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& I) { return I.RoomIndex == RoomIndex && I.Type == EHouseFurnitureType::Toilet; }))
		{
			OutError = FString::Printf(TEXT("Bathroom %d cannot fit a toilet with safe access. Increase its room dimensions or reduce toilet size/clearance."), RoomIndex);
			return false;
		}
		FHouseRoom& R = L.Rooms[RoomIndex];
		const bool bBedroom = R.RoomType == EHouseRoomType::Bedroom && R.Purpose != EHouseRoomPurpose::Office && R.Purpose != EHouseRoomPurpose::Storage;
		if (S.Navigation.Pattern == EHouseLayoutPattern::LegacyRandom || !bBedroom || R.bUnfurnished || L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& I) { return I.RoomIndex == RoomIndex && IsBed(I.Type); })) continue;
		// An absent/style-filtered bed rule is a catalogue issue, not evidence that the room is too small.
		bool bEligibleBed = false;
		for (int32 I : RuleOrder) bEligibleBed |= IsBed(S.FurnitureRules[I].Type) && FHouseHousehold::WantsFurniture(S, R, RoomIndex, I);
		if (!bEligibleBed)
		{
			OutError = FString::Printf(TEXT("Bedroom %d has no eligible bed rule. Reset Furniture Rules To Defaults or add a bed matching its purpose/style."), RoomIndex);
			return false;
		}
		const bool bRequired = R.Purpose == EHouseRoomPurpose::PrimaryBedroom || R.Purpose == EHouseRoomPurpose::ChildBedroom ||
			(R.Purpose == EHouseRoomPurpose::Default && RoomIndex == PrimaryRoom);
		if (bRequired)
		{
			OutError = FString::Printf(TEXT("Required bedroom %d cannot fit a bed with safe access. Increase its room dimensions or reduce bed size/clearance."), RoomIndex);
			return false;
		}
		R.Purpose = EHouseRoomPurpose::Office;
		FHouseRoomRules::Refresh(S, L);
		if (S.Navigation.Pattern != EHouseLayoutPattern::LegacyRandom && !FHouseSizing::Fits(S, R, R.Max - R.Min, false))
		{
			OutError = FString::Printf(TEXT("Bedroom %d cannot fit a bed and does not meet office size limits."), RoomIndex);
			return false;
		}
		L.Furniture.RemoveAll([&](const FHouseFurniturePlacement& I) { return I.RoomIndex == RoomIndex; });
		L.SkippedFurnitureCount = SkippedBefore;
		FurnishRoom();
		if (!FHouseRoomRules::ValidateFurniture(S, L, RoomIndex, OutError)) return false;
		if (!L.Furniture.ContainsByPredicate([&](const FHouseFurniturePlacement& I) { return I.RoomIndex == RoomIndex && I.Type == EHouseFurnitureType::Desk; }))
		{
			OutError = FString::Printf(TEXT("Room %d cannot fit a bed or an office desk. Check dimensions and furniture rules."), RoomIndex);
			return false;
		}
	}
	return true;
}

bool FHouseFurnishing::TryMove(const FHouseGenerationSettings& S, FHouseLayout& L, int32 Index, const FHouseFurniturePlacement& Moved)
{
	const FHouseFurniturePlacement Before = L.Furniture[Index];
	L.Furniture[Index] = Moved;
	TArray<TArray<FVector2D>> Paths;
	if (Fits(S, L, Moved, Index) && FindWalkPaths(S, L, Moved.RoomIndex, Paths)) return true;
	L.Furniture[Index] = Before;
	return false;
}

bool FHouseFurnishing::Validate(const FHouseGenerationSettings& S, const FHouseLayout& L, FString& OutError)
{
	for (int32 Index = 0; Index < L.Furniture.Num(); ++Index)
	{
		const FHouseFurniturePlacement& Item = L.Furniture[Index];
		if (!S.bGenerateFurniture || !L.Rooms.IsValidIndex(Item.RoomIndex) || !S.FurnitureRules.IsValidIndex(Item.RuleIndex) ||
			Item.QuarterTurns < 0 || Item.QuarterTurns > 3 || Item.AccessTurns < INDEX_NONE || Item.AccessTurns > 3 || Item.Center.ContainsNaN() ||
			Item.Pose > EHouseFurniturePose::FallenSideways || !FMath::IsFinite(Item.Yaw))
		{
			OutError = TEXT("Invalid furniture placement data.");
			return false;
		}
		const FHouseFurnitureRule& Rule = S.FurnitureRules[Item.RuleIndex];
		if (Item.Type != Rule.Type || !FHouseRoomRules::WantsFurniture(S, L.Rooms[Item.RoomIndex], Item.RoomIndex, Item.RuleIndex))
		{
			OutError = TEXT("Furniture does not match the room type/rule.");
			return false;
		}
		if (Item.GroupAnchor == INDEX_NONE) continue;
		// Only real pairs may share space, so a bad link cannot hide an overlap.
		bool bPaired = false;
		if (Item.GroupAnchor >= 0 && Item.GroupAnchor < Index && L.Furniture[Item.GroupAnchor].RoomIndex == Item.RoomIndex)
			for (const FPairing& Pair : Pairings)
				bPaired |= Pair.Companion == Item.Type && Pair.Main == L.Furniture[Item.GroupAnchor].Type;
		if (!bPaired)
		{
			OutError = TEXT("Furniture is grouped with a piece it does not belong to.");
			return false;
		}
	}
	for (int32 Index = 0; Index < L.Furniture.Num(); ++Index)
		if (!Fits(S, L, L.Furniture[Index], Index)) { OutError = TEXT("Furniture overlaps a wall, door, window, access area, or another item."); return false; }
	for (int32 Room = 0; Room < L.Rooms.Num(); ++Room)
	{
		TArray<TArray<FVector2D>> Paths;
		if (!FindWalkPaths(S, L, Room, Paths)) { OutError = TEXT("Furniture blocks a doorway or a required walking route."); return false; }
	}
	return true;
}
