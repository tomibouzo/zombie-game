#include "Gameplay/Procedural/HouseWindows.h"
#include "Gameplay/Procedural/HouseWalls.h"
#include "Math/RandomStream.h"

void FHouseWindows::Generate(const FHouseGenerationSettings& S, FHouseLayout& Layout)
{
	FRandomStream Random(static_cast<int32>(static_cast<uint32>(S.Seed) ^ 0x3C6EF372u));
	// Sample one profile per room, independently of wall counts and placement decisions.
	FRandomStream Profiles(static_cast<int32>(static_cast<uint32>(S.Seed) ^ 0xA54FF53Au));
	TArray<FHouseWindow> RoomWindows;
	for (const FHouseRoom& Room : Layout.Rooms)
	{
		const EHouseRoomType Type = Room.RoomType;
		FHouseWindow Window;
		const float WidthFactor = Type == EHouseRoomType::LivingRoom ? 1.3f : Type == EHouseRoomType::Bathroom ? 0.65f : 1.0f;
		Window.Width = FMath::Max(50.0f, S.WindowWidth * WidthFactor * Profiles.FRandRange(1 - S.WindowSizeVariation, 1 + S.WindowSizeVariation));
		Window.SillHeight = FMath::Clamp(S.WindowSillHeight + (Type == EHouseRoomType::Bathroom ? 60.0f : 0.0f) +
			Profiles.FRandRange(-20, 20) * S.WindowSizeVariation, 50.0f, S.WallHeight - S.WallThickness - 50.0f);
		Window.Height = FMath::Clamp(S.WindowHeight * (Type == EHouseRoomType::Bathroom ? 0.65f : 1.0f) *
			Profiles.FRandRange(1 - S.WindowSizeVariation, 1 + S.WindowSizeVariation), 50.0f, S.WallHeight - S.WallThickness - Window.SillHeight);
		RoomWindows.Add(Window);
	}
	for (FHouseWall& Wall : Layout.Walls)
	{
		if (Wall.RoomB != INDEX_NONE || S.MaxWindowsPerWall == 0 || Random.FRand() >= S.WindowChance) continue;
		const FHouseWindow& Profile = RoomWindows[Wall.RoomA];
		const float Length = FHouseWalls::Length(S, Wall);
		TArray<FVector2D> Intervals;
		if (Wall.Opening == EHouseOpening::Door)
		{
			Intervals.Add(FVector2D(S.WallThickness, (Length - S.DoorWidth) * 0.5f - S.WindowSpacing));
			Intervals.Add(FVector2D((Length + S.DoorWidth) * 0.5f + S.WindowSpacing, Length - S.WallThickness));
		}
		else Intervals.Add(FVector2D(S.WallThickness, Length - S.WallThickness));
		for (const FVector2D& Interval : Intervals)
		{
			const int32 Capacity = FMath::Min(S.MaxWindowsPerWall - Wall.Windows.Num(),
				FMath::FloorToInt((Interval.Y - Interval.X + S.WindowSpacing) / (Profile.Width + S.WindowSpacing)));
			if (Capacity <= 0) continue;
			const int32 Count = Random.RandRange(1, Capacity);
			const float SlotWidth = (Interval.Y - Interval.X - (Count - 1) * S.WindowSpacing) / Count;
			for (int32 I = 0; I < Count; ++I)
			{
				FHouseWindow Window = Profile;
				// Evenly spaced centres keep the facade orderly; narrow intervals omit windows
				// instead of shrinking an individual opening away from its room's profile.
				Window.Offset = Interval.X + I * (SlotWidth + S.WindowSpacing) + SlotWidth * 0.5f;
				Wall.Windows.Add(Window);
			}
		}
		if (!Wall.Windows.IsEmpty() && Wall.Opening != EHouseOpening::Door) Wall.Opening = EHouseOpening::Window;
	}
}

bool FHouseWindows::Validate(const FHouseGenerationSettings& S, const FHouseWall& Wall, FString& OutError)
{
	if (Wall.Opening == EHouseOpening::Window && Wall.RoomB != INDEX_NONE)
	{
		OutError = TEXT("Windows must be on exterior walls.");
		return false;
	}
	if ((Wall.RoomB != INDEX_NONE && !Wall.Windows.IsEmpty()) || Wall.Windows.Num() > S.MaxWindowsPerWall ||
		(Wall.Opening == EHouseOpening::None && !Wall.Windows.IsEmpty()) || (Wall.Opening == EHouseOpening::Window && Wall.Windows.IsEmpty()))
	{
		OutError = TEXT("Invalid window list or interior window.");
		return false;
	}
	float PreviousRight = -S.WindowSpacing;
	for (const FHouseWindow& Window : Wall.Windows)
	{
		const float Left = Window.Offset - Window.Width * 0.5f, Right = Window.Offset + Window.Width * 0.5f;
		const float Length = FHouseWalls::Length(S, Wall);
		const bool HitsDoor = Wall.Opening == EHouseOpening::Door &&
			Right > (Length - S.DoorWidth) * 0.5f - S.WindowSpacing + 0.01f && Left < (Length + S.DoorWidth) * 0.5f + S.WindowSpacing - 0.01f;
		if (!FMath::IsFinite(Window.Offset) || !FMath::IsFinite(Window.Width) || !FMath::IsFinite(Window.Height) || !FMath::IsFinite(Window.SillHeight) ||
			Window.Width < 49.99f || Window.Height < 49.99f || Window.SillHeight < 49.99f ||
			Window.SillHeight + Window.Height > S.WallHeight - S.WallThickness + 0.01f ||
			Left < S.WallThickness - 0.01f || Right > Length - S.WallThickness + 0.01f || Left < PreviousRight + S.WindowSpacing - 0.01f || HitsDoor)
		{
			OutError = TEXT("Window is out of bounds or overlaps another opening/junction.");
			return false;
		}
		PreviousRight = Right;
	}
	return true;
}
