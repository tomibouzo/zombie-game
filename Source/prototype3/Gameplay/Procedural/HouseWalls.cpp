#include "Gameplay/Procedural/HouseWalls.h"

namespace
{
	void AddWall(TArray<FHouseWall>& Walls, FIntPoint Start, FIntPoint End, int32 A, int32 B = INDEX_NONE)
	{
		FHouseWall Wall;
		Wall.Start = Start;
		Wall.End = End;
		Wall.RoomA = A;
		Wall.RoomB = B;
		Walls.Add(Wall);
	}
}

TArray<FHouseWall> FHouseWalls::Build(FIntPoint Footprint, const TArray<FHouseRoom>& Rooms)
{
	TArray<FHouseWall> Walls;
	for (int32 A = 0; A < Rooms.Num(); ++A)
	{
		const FHouseRoom& R = Rooms[A];
		if (R.Min.X == 0) AddWall(Walls, R.Min, FIntPoint(0, R.Max.Y), A);
		if (R.Min.Y == 0) AddWall(Walls, R.Min, FIntPoint(R.Max.X, 0), A);
		if (R.Max.X == Footprint.X) AddWall(Walls, FIntPoint(R.Max.X, R.Min.Y), R.Max, A);
		if (R.Max.Y == Footprint.Y) AddWall(Walls, FIntPoint(R.Min.X, R.Max.Y), R.Max, A);
		for (int32 B = A + 1; B < Rooms.Num(); ++B)
		{
			const FHouseRoom& Other = Rooms[B];
			const int32 LowY = FMath::Max(R.Min.Y, Other.Min.Y);
			const int32 HighY = FMath::Min(R.Max.Y, Other.Max.Y);
			if (LowY < HighY && (R.Max.X == Other.Min.X || Other.Max.X == R.Min.X))
			{
				const int32 X = R.Max.X == Other.Min.X ? R.Max.X : R.Min.X;
				AddWall(Walls, FIntPoint(X, LowY), FIntPoint(X, HighY), A, B);
			}
			const int32 LowX = FMath::Max(R.Min.X, Other.Min.X);
			const int32 HighX = FMath::Min(R.Max.X, Other.Max.X);
			if (LowX < HighX && (R.Max.Y == Other.Min.Y || Other.Max.Y == R.Min.Y))
			{
				const int32 Y = R.Max.Y == Other.Min.Y ? R.Max.Y : R.Min.Y;
				AddWall(Walls, FIntPoint(LowX, Y), FIntPoint(HighX, Y), A, B);
			}
		}
	}
	return Walls;
}

float FHouseWalls::Length(const FHouseGenerationSettings& S, const FHouseWall& Wall)
{
	return (Wall.End.X - Wall.Start.X + Wall.End.Y - Wall.Start.Y) * S.CellSize;
}

bool FHouseWalls::FitsOpening(const FHouseGenerationSettings& S, const FHouseWall& Wall, float Width)
{
	// Keep openings clear of perpendicular walls at corners and T junctions.
	return Length(S, Wall) >= Width + 2.0f * S.WallThickness;
}

bool FHouseWalls::BuildPlanned(const FHouseGenerationSettings& S, FHouseLayout& L, const TArray<FIntPoint>& Connections, FString& Error)
{
	L.Walls = Build(L.FootprintCells, L.Rooms);
	int32 Connected = 0;
	for (FHouseWall& Wall : L.Walls)
	{
		const bool bEntrance = Wall.RoomA == 0 && Wall.RoomB == INDEX_NONE && Wall.Start.Y == 0 && Wall.End.Y == 0;
		const bool bPlannedDoor = Connections.Contains(FIntPoint(Wall.RoomA, Wall.RoomB)) || Connections.Contains(FIntPoint(Wall.RoomB, Wall.RoomA));
		if (!bEntrance && !bPlannedDoor) continue;
		if (!FitsOpening(S, Wall, S.DoorWidth)) { Error = TEXT("A planned door does not fit its shared boundary."); return false; }
		Wall.Opening = EHouseOpening::Door;
		if (bPlannedDoor) ++Connected;
	}
	if (Connected != Connections.Num()) { Error = TEXT("A planned room connection has no shared wall."); return false; }
	return true;
}
